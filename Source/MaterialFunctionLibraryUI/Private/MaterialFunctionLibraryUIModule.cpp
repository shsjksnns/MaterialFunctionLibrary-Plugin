#include "MaterialFunctionLibraryUIModule.h"

#include "SMaterialFunctionLibraryPanel.h"
#include "MaterialFunctionLibraryDependencies.h"
#include "MaterialFunctionLibraryDragDropOp.h"

#include "ContentBrowserDelegates.h"
#include "ContentBrowserModule.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "Framework/Notifications/NotificationManager.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformFileManager.h"
#include "Interfaces/IPluginManager.h"
#include "Styling/SlateBrush.h"
#include "Styling/SlateStyle.h"
#include "Styling/SlateStyleRegistry.h"
#include "ToolMenus.h"
#include "Widgets/Notifications/SNotificationList.h"
#include "Widgets/SWindow.h"

#define LOCTEXT_NAMESPACE "MaterialFunctionLibraryUI"

IMPLEMENT_MODULE(FMaterialFunctionLibraryUIModule, MaterialFunctionLibraryUI)

namespace
{
	const FName LibraryStyleSetName(TEXT("MaterialFunctionLibraryStyle"));
	const FName LibraryIconName(TEXT("MaterialFunctionLibrary.OpenLibrary"));

	FDelegateHandle LibraryDropHandle;
	FDelegateHandle LibraryDragOverHandle;

	bool IsLibraryDrag(const FAssetViewDragAndDropExtender::FPayload& Payload)
	{
		return Payload.DragDropOp.IsValid() && Payload.DragDropOp->IsOfType<FMaterialFunctionLibraryDragDropOp>();
	}

	bool HandleLibraryDragOver(const FAssetViewDragAndDropExtender::FPayload& Payload)
	{
		return IsLibraryDrag(Payload);
	}

	bool HandleLibraryDrop(const FAssetViewDragAndDropExtender::FPayload& Payload)
	{
		UE_LOG(LogTemp, Log, TEXT("[MFLDrop] Drop: isLibraryDrag=%d paths=%d"),
			IsLibraryDrag(Payload) ? 1 : 0, Payload.PackagePaths.Num());

		if (!IsLibraryDrag(Payload) || Payload.PackagePaths.Num() == 0)
		{
			return false;
		}

		// PackagePaths holds the folder(s) currently shown by the Content Browser view that received the drop.
		// Content Browser virtual paths carry the virtual mount root prefix ("/All"), so normalize it away
		// before using the value as a real package path.
		FString DestinationFolder = Payload.PackagePaths[0].ToString();
		if (DestinationFolder.StartsWith(TEXT("/All/")))
		{
			DestinationFolder = DestinationFolder.RightChop(4);
		}

		if (!DestinationFolder.StartsWith(TEXT("/Game")))
		{
			UE_LOG(LogTemp, Warning, TEXT("[MFLDrop] Dropped outside project content: %s"), *DestinationFolder);
			return false;
		}

		const TSharedPtr<FMaterialFunctionLibraryDragDropOp> Operation = StaticCastSharedPtr<FMaterialFunctionLibraryDragDropOp>(Payload.DragDropOp);
		UE_LOG(LogTemp, Log, TEXT("[MFLDrop] Copying %d asset(s) to %s (with material function dependencies)"), Operation->PackagePaths.Num(), *DestinationFolder);
		// Copy the functions plus the material functions they call (from the library) and re-point the
		// calls at the new local copies, so nothing ends up as "Unspecified Function".
		const int32 CopiedCount = MaterialFunctionLibraryDeps::CopyWithDependencies(Operation->PackagePaths, DestinationFolder, /*bLibraryDependenciesOnly=*/true);

		FNotificationInfo Info(FText::Format(
			LOCTEXT("CopiedStatus", "Copied {0} material function(s) to {1}"),
			FText::AsNumber(CopiedCount), FText::FromString(DestinationFolder)));
		Info.ExpireDuration = 4.f;
		FSlateNotificationManager::Get().AddNotification(Info);

		return CopiedCount > 0;
	}
}

void FMaterialFunctionLibraryUIModule::StartupModule()
{
	const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("MaterialFunctionLibraryUI"));
	const FString BaseDir = Plugin.IsValid()
		? Plugin->GetBaseDir()
		: FPaths::ProjectPluginsDir() / TEXT("MaterialFunctionLibraryUI");
	const FString IconPath = BaseDir / TEXT("Resources/Icon128.png");

	StyleSet = MakeShareable(new FSlateStyleSet(LibraryStyleSetName));
	StyleSet->Set(LibraryIconName, new FSlateImageBrush(IconPath, FVector2D(40.f, 40.f)));
	StyleSet->Set(TEXT("MaterialFunctionLibrary.RowIcon"), new FSlateImageBrush(IconPath, FVector2D(16.f, 16.f)));
	FSlateStyleRegistry::RegisterSlateStyle(*StyleSet);

	UToolMenus::RegisterStartupCallback(FSimpleMulticastDelegate::FDelegate::CreateRaw(this, &FMaterialFunctionLibraryUIModule::RegisterMenus));

	// Also reachable without the toolbar (diagnostics / automation).
	static FAutoConsoleCommand OpenLibraryCommand(
		TEXT("MFLL.OpenLibrary"),
		TEXT("Opens the Material Function Library panel."),
		FConsoleCommandDelegate::CreateRaw(this, &FMaterialFunctionLibraryUIModule::OpenLibraryWindow));

	// Register a Content Browser drop handler: dropping library assets on the asset view copies them
	// into the folder currently shown (the Content Browser refuses to move engine content, so the
	// plugin performs the copy itself).
	FContentBrowserModule& ContentBrowserModule = FModuleManager::LoadModuleChecked<FContentBrowserModule>(TEXT("ContentBrowser"));
	FAssetViewDragAndDropExtender Extender(
		FAssetViewDragAndDropExtender::FOnDropDelegate::CreateStatic(&HandleLibraryDrop),
		FAssetViewDragAndDropExtender::FOnDragOverDelegate::CreateStatic(&HandleLibraryDragOver));
	LibraryDropHandle = Extender.OnDropDelegate.GetHandle();
	LibraryDragOverHandle = Extender.OnDragOverDelegate.GetHandle();
	ContentBrowserModule.GetAssetViewDragAndDropExtenders().Add(Extender);

	UE_LOG(LogTemp, Log, TEXT("[MaterialFunctionLibraryUI] Module started. BaseDir=%s"), *BaseDir);

	// Log how many function packages exist on disk so tests can compare projects.
	{
		const TSharedPtr<IPlugin> LibraryPlugin = IPluginManager::Get().FindPlugin(TEXT("MaterialFunctionLibrary"));
		const FString LibraryContentDir = LibraryPlugin.IsValid() ? LibraryPlugin->GetContentDir() : FString();
		if (!LibraryContentDir.IsEmpty())
		{
			TArray<FString> FunctionFiles;
			FPlatformFileManager::Get().GetPlatformFile().FindFilesRecursively(FunctionFiles, *(LibraryContentDir / TEXT("Functions")), TEXT(".uasset"));
			UE_LOG(LogTemp, Log, TEXT("[MFLPanel] Library disk packages: %d"), FunctionFiles.Num());
		}
	}
}

void FMaterialFunctionLibraryUIModule::RegisterMenus()
{
	FToolMenuOwnerScoped OwnerScoped(this);

	UToolMenu* Toolbar = UToolMenus::Get()->ExtendMenu(TEXT("LevelEditor.LevelEditorToolBar.PlayToolBar"));
	if (!Toolbar)
	{
		UE_LOG(LogTemp, Warning, TEXT("[MaterialFunctionLibraryUI] Could not extend the level editor toolbar."));
		return;
	}

	FToolMenuSection& Section = Toolbar->FindOrAddSection(TEXT("MaterialFunctionLibrary"));

	FToolMenuEntry Entry = FToolMenuEntry::InitToolBarButton(
		TEXT("MaterialFunctionLibrary.Open"),
		FUIAction(FExecuteAction::CreateRaw(this, &FMaterialFunctionLibraryUIModule::OpenLibraryWindow)),
		LOCTEXT("OpenLibraryLabel", ""),
		LOCTEXT("OpenLibraryTooltip", "Material Function Library: browse the shared material functions and drag them into your project."),
		FSlateIcon(LibraryStyleSetName, LibraryIconName));

	Section.AddEntry(Entry);
}

void FMaterialFunctionLibraryUIModule::OpenLibraryWindow()
{
	// Reuse the already opened panel instead of creating duplicates on every toolbar click.
	if (LibraryWindow.IsValid())
	{
		LibraryWindow.Pin()->ShowWindow();
		LibraryWindow.Pin()->BringToFront(true);
		return;
	}

	TSharedRef<SWindow> Window = SNew(SWindow)
		.Title(LOCTEXT("LibraryWindowTitle", "Material Function Library"))
		.ClientSize(FVector2D(560.f, 700.f))
		.SupportsMaximize(true)
		.SupportsMinimize(false)
		.SizingRule(ESizingRule::UserSized);

	Window->SetContent(SNew(SMaterialFunctionLibraryPanel));
	Window->SetOnWindowClosed(FOnWindowClosed::CreateRaw(this, &FMaterialFunctionLibraryUIModule::HandleLibraryWindowClosed));
	LibraryWindow = Window;

	// Attach the panel as a native child window of the editor main window: it stays above the
	// editor (it cannot slip behind the viewport) and follows the editor when it is minimized.
	TSharedPtr<SWindow> ParentWindow = FSlateApplication::Get().GetActiveTopLevelWindow();
	if (ParentWindow.IsValid() && ParentWindow != Window)
	{
		FSlateApplication::Get().AddWindowAsNativeChild(Window, ParentWindow.ToSharedRef());
	}
	else
	{
		FSlateApplication::Get().AddWindow(Window);
	}

	Window->BringToFront(true);
}

void FMaterialFunctionLibraryUIModule::HandleLibraryWindowClosed(const TSharedRef<SWindow>& ClosedWindow)
{
	LibraryWindow.Reset();
}

void FMaterialFunctionLibraryUIModule::ShutdownModule()
{
	UToolMenus::UnRegisterStartupCallback(this);
	UToolMenus::UnregisterOwner(this);

	if (FContentBrowserModule* ContentBrowserModule = FModuleManager::GetModulePtr<FContentBrowserModule>(TEXT("ContentBrowser")))
	{
		TArray<FAssetViewDragAndDropExtender>& Extenders = ContentBrowserModule->GetAssetViewDragAndDropExtenders();
		for (int32 Index = Extenders.Num() - 1; Index >= 0; --Index)
		{
			if (Extenders[Index].OnDropDelegate.GetHandle() == LibraryDropHandle)
			{
				Extenders.RemoveAt(Index);
			}
		}
	}

	if (StyleSet.IsValid())
	{
		FSlateStyleRegistry::UnRegisterSlateStyle(*StyleSet);
		StyleSet.Reset();
	}

	UE_LOG(LogTemp, Log, TEXT("[MaterialFunctionLibraryUI] Module shut down."));
}

#undef LOCTEXT_NAMESPACE

#include "MaterialFunctionLibraryUIModule.h"

#include "MaterialFunctionLibraryDependencies.h"
#include "MaterialFunctionLibraryDragDropOp.h"
#include "SMaterialFunctionLibraryPanel.h"

#include "ContentBrowserDelegates.h"
#include "ContentBrowserModule.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Containers/Ticker.h"
#include "Framework/Docking/TabManager.h"
#include "Framework/Notifications/NotificationManager.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformFileManager.h"
#include "HAL/PlatformMisc.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/MessageDialog.h"
#include "Styling/SlateBrush.h"
#include "Styling/SlateStyle.h"
#include "Styling/SlateStyleRegistry.h"
#include "ToolMenus.h"
#include "Widgets/Docking/SDockTab.h"
#include "Widgets/Notifications/SNotificationList.h"

#define LOCTEXT_NAMESPACE "MaterialFunctionLibraryUI"

IMPLEMENT_MODULE(FMaterialFunctionLibraryUIModule, MaterialFunctionLibraryUI)

namespace
{
	const FName LibraryStyleSetName(TEXT("MaterialFunctionLibraryStyle"));
	const FName LibraryIconName(TEXT("MaterialFunctionLibrary.OpenLibrary"));
	const FName LibraryTabName(TEXT("MaterialFunctionLibraryPanel"));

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
		if (!IsLibraryDrag(Payload) || Payload.PackagePaths.Num() == 0)
		{
			return false;
		}

		// Content Browser virtual paths carry the "/All" mount prefix; strip it to get a real path.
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
		const TArray<FString> Selected = Operation->PackagePaths;
		const FString DestinationCopy = DestinationFolder;

		const TArray<FString> Dependencies = MaterialFunctionLibraryDeps::CollectMaterialFunctionDependencies(Selected);
		TArray<FString> MissingDependencies;
		for (const FString& Dependency : Dependencies)
		{
			if (!MaterialFunctionLibraryDeps::ProjectHasAssetNamed(FPaths::GetBaseFilename(Dependency)))
			{
				MissingDependencies.Add(Dependency);
			}
		}

		auto DoCopy = [](const TArray<FString>& Paths, const FString& Dest)
		{
			const int32 CopiedCount = MaterialFunctionLibraryDeps::CopyExact(Paths, Dest);
			UE_LOG(LogTemp, Log, TEXT("[MFLDrop] Copied %d asset(s) to %s"), CopiedCount, *Dest);

			// The copies are written to disk directly, so the Content Browser only shows them after the
			// asset registry rescans that folder. Do it here so they appear immediately.
			if (IAssetRegistry* AssetRegistry = IAssetRegistry::Get())
			{
				AssetRegistry->ScanPathsSynchronous({ Dest }, /*bForceRescan=*/true);
			}

			FNotificationInfo Info(FText::Format(
				LOCTEXT("CopiedStatus", "Copied {0} material function(s) to {1}"),
				FText::AsNumber(CopiedCount), FText::FromString(Dest)));
			Info.ExpireDuration = 4.f;
			FSlateNotificationManager::Get().AddNotification(Info);
		};

		if (MissingDependencies.Num() == 0)
		{
			DoCopy(Selected, DestinationCopy);
			return true;
		}

		// Defer the modal prompt: showing a dialog inside Slate's drop handling leaves the drag state
		// stuck, which made later drags silently fail.
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
			[Selected, MissingDependencies, DestinationCopy, DoCopy](float) -> bool
			{
				const FText Message = FText::Format(
					LOCTEXT("DependencyPromptExport", "选中的材质函数套用了以下函数，但当前项目里没有：\n  - {0}\n\n是否把它们一起复制到 {1}？\n（选择“否”则只复制选中的函数，套用处会显示 Unspecified Function）"),
					FText::FromString(MaterialFunctionLibraryDeps::DescribeAssetNames(MissingDependencies)),
					FText::FromString(DestinationCopy));

				TArray<FString> ToCopy = Selected;
				if (FMessageDialog::Open(EAppMsgType::YesNo, Message) == EAppReturnType::Yes)
				{
					ToCopy.Append(MissingDependencies);
				}
				DoCopy(ToCopy, DestinationCopy);
				return false;
			}), 0.0f);

		return true;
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

	// The panel is a dock tab inside the editor: it never covers the Content Browser and drag and
	// drop from the Content Browser into it happens inside the same window.
	FGlobalTabmanager::Get()
		->RegisterNomadTabSpawner(LibraryTabName, FOnSpawnTab::CreateRaw(this, &FMaterialFunctionLibraryUIModule::SpawnLibraryTab))
		.SetDisplayName(LOCTEXT("LibraryTabTitle", "Material Function Library"))
		.SetTooltipText(LOCTEXT("LibraryTabTooltip", "Shared material function library"))
		.SetIcon(FSlateIcon(LibraryStyleSetName, LibraryIconName))
		.SetAutoGenerateMenuEntry(false);

	UToolMenus::RegisterStartupCallback(FSimpleMulticastDelegate::FDelegate::CreateRaw(this, &FMaterialFunctionLibraryUIModule::RegisterMenus));

	// Verification hook: with MFL_SELFTEST set the panel opens automatically so the automated
	// import/delete/re-import cycle in the panel can run. No effect in normal use.
	if (!FPlatformMisc::GetEnvironmentVariable(TEXT("MFL_SELFTEST")).IsEmpty())
	{
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([this](float) -> bool
		{
			OpenLibraryWindow();
			return false;
		}), 1.0f);
	}

	static FAutoConsoleCommand OpenLibraryCommand(
		TEXT("MFLL.OpenLibrary"),
		TEXT("Opens the Material Function Library tab."),
		FConsoleCommandDelegate::CreateRaw(this, &FMaterialFunctionLibraryUIModule::OpenLibraryWindow));

	// Content Browser drop handler for dragging library assets into the project.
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

TSharedRef<SDockTab> FMaterialFunctionLibraryUIModule::SpawnLibraryTab(const FSpawnTabArgs& Args)
{
	return SNew(SDockTab)
		.TabRole(ETabRole::NomadTab)
		[
			SNew(SMaterialFunctionLibraryPanel)
		];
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
		LOCTEXT("OpenLibraryTooltip", "Material Function Library: open the shared material function panel."),
		FSlateIcon(LibraryStyleSetName, LibraryIconName));

	Section.AddEntry(Entry);

	// Also expose it in the 工具 (Tools) menu: useful for users and for automated verification.
	if (UToolMenu* ToolsMenu = UToolMenus::Get()->ExtendMenu(TEXT("LevelEditor.MainMenu.Tools")))
	{
		FToolMenuSection& MenuSection = ToolsMenu->FindOrAddSection(TEXT("MaterialFunctionLibrary"));
		MenuSection.AddMenuEntry(
			"MaterialFunctionLibrary.OpenFromMenu",
			LOCTEXT("OpenLibraryMenuLabel", "Material Function Library"),
			LOCTEXT("OpenLibraryMenuTooltip", "Open the shared material function library panel."),
			FSlateIcon(LibraryStyleSetName, LibraryIconName),
			FUIAction(FExecuteAction::CreateRaw(this, &FMaterialFunctionLibraryUIModule::OpenLibraryWindow)));
	}
}

void FMaterialFunctionLibraryUIModule::OpenLibraryWindow()
{
	FGlobalTabmanager::Get()->TryInvokeTab(LibraryTabName);
}

void FMaterialFunctionLibraryUIModule::ShutdownModule()
{
	FGlobalTabmanager::Get()->UnregisterNomadTabSpawner(LibraryTabName);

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

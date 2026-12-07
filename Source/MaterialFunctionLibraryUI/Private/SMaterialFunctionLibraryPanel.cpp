#include "SMaterialFunctionLibraryPanel.h"
#include "MaterialFunctionLibraryDependencies.h"
#include "MaterialFunctionLibraryDragDropOp.h"

#include "AssetRegistry/IAssetRegistry.h"
#include "AssetToolsModule.h"
#include "DragAndDrop/AssetDragDropOp.h"
#include "Editor.h"
#include "EditorAssetLibrary.h"
#include "Framework/Notifications/NotificationManager.h"
#include "HAL/PlatformFileManager.h"
#include "Interfaces/IPluginManager.h"
#include "Materials/MaterialFunction.h"
#include "Misc/MessageDialog.h"
#include "Misc/Paths.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "UObject/SoftObjectPath.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SSeparator.h"
#include "Widgets/Notifications/SNotificationList.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Views/SListView.h"
#include "Widgets/Views/STableRow.h"

#define LOCTEXT_NAMESPACE "MaterialFunctionLibraryPanel"

namespace
{
	const FString LibraryRootPath(TEXT("/MaterialFunctionLibrary"));
	const FString LibraryImportPath(TEXT("/MaterialFunctionLibrary/Functions/Imported"));

	const FSlateIcon PanelRowIcon(FName(TEXT("MaterialFunctionLibraryStyle")), FName(TEXT("MaterialFunctionLibrary.RowIcon")));
	const FSlateIcon PanelHeaderIcon(FName(TEXT("MaterialFunctionLibraryStyle")), FName(TEXT("MaterialFunctionLibrary.OpenLibrary")));

	bool IsMaterialFunctionAsset(const FAssetData& Asset)
	{
		return Asset.AssetClassPath == UMaterialFunction::StaticClass()->GetClassPathName();
	}

	void QueryMaterialFunctionsUnder(const FString& RootPath, TArray<FAssetData>& OutAssets)
	{
		IAssetRegistry* AssetRegistry = IAssetRegistry::Get();
		if (!AssetRegistry)
		{
			return;
		}

		FARFilter Filter;
		Filter.PackagePaths.Add(FName(*RootPath));
		Filter.bRecursivePaths = true;
		Filter.ClassPaths.Add(UMaterialFunction::StaticClass()->GetClassPathName());
		AssetRegistry->GetAssets(Filter, OutAssets);
	}

	FString GetLibraryContentDir()
	{
		const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("MaterialFunctionLibrary"));
		return Plugin.IsValid()
			? Plugin->GetContentDir()
			: (FPaths::EnginePluginsDir() / TEXT("MaterialFunctionLibrary/Content"));
	}

	/**
	 * Lists the library assets by walking the plugin content folder on disk. The asset registry is
	 * cached per editor instance, so another project that adds/removes functions can leave a stale
	 * view behind; the panel must not depend on it for the list.
	 */
	void QueryMaterialFunctionPackagesOnDisk(TArray<FString>& OutPackagePaths)
	{
		const FString ContentDir = GetLibraryContentDir();
		const FString FunctionsDir = ContentDir / TEXT("Functions");

		TArray<FString> Files;
		FPlatformFileManager::Get().GetPlatformFile().FindFilesRecursively(Files, *FunctionsDir, TEXT(".uasset"));

		for (FString File : Files)
		{
			FString Relative = File.Mid(ContentDir.Len());
			Relative.ReplaceInline(TEXT("\\"), TEXT("/"));
			if (Relative.StartsWith(TEXT("/")))
			{
				Relative.RightChopInline(1);
			}
			Relative.RemoveFromEnd(TEXT(".uasset"));
			OutPackagePaths.Add(FString(TEXT("/MaterialFunctionLibrary/")) + Relative);
		}
	}

	FAssetData ResolveAssetData(const FString& PackagePath)
	{
		if (PackagePath.IsEmpty())
		{
			return FAssetData();
		}

		const FString ObjectPath = PackagePath + TEXT(".") + FPaths::GetBaseFilename(PackagePath);
		if (IAssetRegistry* AssetRegistry = IAssetRegistry::Get())
		{
			const FAssetData Found = AssetRegistry->GetAssetByObjectPath(FSoftObjectPath(ObjectPath));
			if (Found.IsValid())
			{
				return Found;
			}
		}

		// Not in this editor's registry yet (another project just wrote it): load it directly.
		if (UObject* LoadedObject = UEditorAssetLibrary::LoadAsset(PackagePath))
		{
			return FAssetData(LoadedObject);
		}
		return FAssetData();
	}
}

void SMaterialFunctionLibraryPanel::Construct(const FArguments& InArgs)
{
	RefreshList();

	ChildSlot
	[
		SNew(SVerticalBox)

		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(10.f, 10.f, 10.f, 4.f)
		[
			SNew(SHorizontalBox)

			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			[
				SNew(SImage).Image(PanelHeaderIcon.GetIcon())
			]

			+ SHorizontalBox::Slot()
			.FillWidth(1.f)
			.VAlign(VAlign_Center)
			.Padding(8.f, 0.f)
			[
				SNew(STextBlock)
				.Text(GetStatusText())
				.Font(FCoreStyle::GetDefaultFontStyle("Bold", 11))
			]

			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			[
				SNew(SButton)
				.Text(LOCTEXT("RefreshButton", "Refresh"))
				.OnClicked_Lambda([this]()
				{
					RefreshList();
					return FReply::Handled();
				})
			]
		]

		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(10.f, 0.f)
		[
			SNew(SSeparator)
		]

		+ SVerticalBox::Slot()
		.FillHeight(1.f)
		.Padding(6.f, 4.f)
		[
			SAssignNew(ListView, SListView<TSharedPtr<FAssetData>>)
			.ListItemsSource(&Items)
			.OnGenerateRow(this, &SMaterialFunctionLibraryPanel::GenerateRow)
			.OnMouseButtonDoubleClick_Lambda([](TSharedPtr<FAssetData> Item)
			{
				if (Item.IsValid())
				{
					if (UObject* AssetObject = Item->GetAsset())
					{
						if (GEditor)
						{
							GEditor->GetEditorSubsystem<UAssetEditorSubsystem>()->OpenEditorForAsset(AssetObject);
						}
					}
				}
			})
		]

		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(10.f, 4.f, 10.f, 10.f)
		[
			SNew(STextBlock)
			.AutoWrapText(true)
			.ColorAndOpacity(FSlateColor(FLinearColor(0.65f, 0.65f, 0.65f, 1.f)))
			.Text(LOCTEXT("HintText", "Drag one or more functions into a Content Browser folder to copy them into the current project (the library stays intact). Hold Ctrl to select several rows first. Drop material functions from the Content Browser here to add a copy to the library."))
		]
	];
}

FText SMaterialFunctionLibraryPanel::GetStatusText() const
{
	if (!StatusText.IsEmpty())
	{
		return StatusText;
	}
	return FText::Format(LOCTEXT("DefaultStatus", "{0} material functions"), FText::AsNumber(Items.Num()));
}

void SMaterialFunctionLibraryPanel::RefreshList()
{
	// The library lives in an engine plugin folder shared by every project. Other editors (or the
	// same editor after another project imported a function) can change it on disk at any time, so
	// force a re-scan of that content folder; otherwise newly added functions would stay invisible
	// in this project until the editor is restarted.
	if (IAssetRegistry* AssetRegistry = IAssetRegistry::Get())
	{
		AssetRegistry->ScanPathsSynchronous({ LibraryRootPath }, /*bForceRescan=*/true);
	}

	// Refresh the registry as well (Content Browser drag/drop uses it), but build the list from the
	// filesystem so every project shows exactly the same set of functions immediately.
	if (IAssetRegistry* AssetRegistry = IAssetRegistry::Get())
	{
		AssetRegistry->ScanPathsSynchronous({ LibraryRootPath }, /*bForceRescan=*/true);
	}

	TArray<FString> PackagePaths;
	QueryMaterialFunctionPackagesOnDisk(PackagePaths);

	TArray<FAssetData> FoundAssets;
	for (const FString& PackagePath : PackagePaths)
	{
		const FAssetData AssetData = ResolveAssetData(PackagePath);
		if (AssetData.IsValid() && IsMaterialFunctionAsset(AssetData))
		{
			FoundAssets.Add(AssetData);
		}
	}

	FoundAssets.Sort([](const FAssetData& A, const FAssetData& B)
	{
		return A.AssetName.LexicalLess(B.AssetName);
	});

	Items.Reset();
	for (const FAssetData& AssetData : FoundAssets)
	{
		Items.Add(MakeShared<FAssetData>(AssetData));
	}

	StatusText = FText::Format(LOCTEXT("StatusFormat", "{0} material functions in the library"), FText::AsNumber(Items.Num()));
	UE_LOG(LogTemp, Log, TEXT("[MFLPanel] RefreshList: %d material functions from %d package(s) on disk"), Items.Num(), PackagePaths.Num());
	if (ListView.IsValid())
	{
		ListView->RequestListRefresh();
	}
}

TSharedRef<ITableRow> SMaterialFunctionLibraryPanel::GenerateRow(TSharedPtr<FAssetData> Item, const TSharedRef<STableViewBase>& OwnerTable)
{
	return SNew(STableRow<TSharedPtr<FAssetData>>, OwnerTable)
		.Padding(FMargin(2.f))
		.OnDragDetected_Lambda([this, Item](const FGeometry&, const FPointerEvent&)
		{
			return HandleRowDragDetected(Item);
		})
		[
			SNew(SHorizontalBox)

			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(2.f, 0.f)
			[
				SNew(SImage).Image(PanelRowIcon.GetIcon())
			]

			+ SHorizontalBox::Slot()
			.FillWidth(1.f)
			.VAlign(VAlign_Center)
			.Padding(6.f, 0.f)
			[
				SNew(STextBlock)
				.Text(FText::FromName(Item->AssetName))
				.ToolTipText(FText::FromString(Item->GetObjectPathString()))
			]

			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(2.f, 0.f)
			[
				SNew(SButton)
				.ContentPadding(FMargin(6.f, 1.f))
				.ToolTipText(LOCTEXT("RemoveTooltip", "Remove this material function from the library (affects every project)."))
				.OnClicked_Lambda([this, Item]()
				{
					RemoveFromLibrary(Item);
					return FReply::Handled();
				})
				[
					SNew(STextBlock)
					.Text(LOCTEXT("RemoveLabel", "Remove"))
				]
			]
		];
}

FReply SMaterialFunctionLibraryPanel::HandleRowDragDetected(const TSharedPtr<FAssetData>& Item)
{
	// Drag exactly the rows the user grabbed: the dragged row alone, or the whole current
	// selection when the dragged row is part of that selection (multi-select with Ctrl).
	TArray<TSharedPtr<FAssetData>> RowsToDrag;
	if (Item.IsValid())
	{
		const FString DraggedPath = Item->GetObjectPathString();
		bool bDraggedRowIsSelected = false;
		TArray<TSharedPtr<FAssetData>> SelectedRows;
		if (ListView.IsValid())
		{
			SelectedRows = ListView->GetSelectedItems();
			for (const TSharedPtr<FAssetData>& Selected : SelectedRows)
			{
				if (Selected.IsValid() && Selected->GetObjectPathString() == DraggedPath)
				{
					bDraggedRowIsSelected = true;
					break;
				}
			}
		}

		if (bDraggedRowIsSelected)
		{
			RowsToDrag = SelectedRows;
		}
		else
		{
			RowsToDrag.Add(Item);
		}
	}

	// The drag carries the package paths of the ORIGINAL library assets. The Content Browser drop handler
	// registered by this plugin copies them into the folder the user is browsing, so no temporary folder
	// appears in the project, the library is never moved, and multi-selection copies several at once.
	TArray<FString> PackagePaths;
	for (const TSharedPtr<FAssetData>& Row : RowsToDrag)
	{
		if (Row.IsValid())
		{
			PackagePaths.Add(Row->GetObjectPathString());
		}
	}

	if (PackagePaths.Num() == 0)
	{
		return FReply::Unhandled();
	}

	UE_LOG(LogTemp, Log, TEXT("[MFLDrop] BeginDragDrop with %d path(s), first=%s"), PackagePaths.Num(), *PackagePaths[0]);
	return FReply::Handled().BeginDragDrop(FMaterialFunctionLibraryDragDropOp::New(PackagePaths));
}

void SMaterialFunctionLibraryPanel::RemoveFromLibrary(const TSharedPtr<FAssetData>& Item)
{
	if (!Item.IsValid())
	{
		return;
	}

	const FText Prompt = FText::Format(
		LOCTEXT("RemoveConfirm", "Remove '{0}' from the material function library?\n\nThis deletes the asset from the plugin, so every project using the engine loses it. This cannot be undone."),
		FText::FromName(Item->AssetName));

	if (FMessageDialog::Open(EAppMsgType::YesNo, Prompt) != EAppReturnType::Yes)
	{
		return;
	}

	const FString AssetPath = Item->GetObjectPathString();
	const bool bDeleted = UEditorAssetLibrary::DeleteAsset(AssetPath);

	RefreshList();

	StatusText = bDeleted
		? FText::Format(LOCTEXT("RemovedStatus", "Removed {0} from the library"), FText::FromName(Item->AssetName))
		: FText::Format(LOCTEXT("RemoveFailedStatus", "Could not remove {0}"), FText::FromName(Item->AssetName));

	FNotificationInfo Info(StatusText);
	Info.ExpireDuration = 4.f;
	FSlateNotificationManager::Get().AddNotification(Info);
}

void SMaterialFunctionLibraryPanel::ImportDroppedAssets(const TArray<FAssetData>& Assets)
{
	UEditorAssetLibrary::MakeDirectory(LibraryImportPath);

	// Copy the dropped functions together with every material function they call, and re-point the
	// calls at the new library copies. Otherwise the imported function would keep referencing the
	// original project paths and show "Unspecified Function" in other projects.
	TArray<FString> SourcePaths;
	for (const FAssetData& SourceAsset : Assets)
	{
		SourcePaths.Add(SourceAsset.GetObjectPathString());
	}

	const int32 ImportedCount = MaterialFunctionLibraryDeps::CopyWithDependencies(SourcePaths, LibraryImportPath, /*bLibraryDependenciesOnly=*/false);

	RefreshList();

	StatusText = FText::Format(LOCTEXT("ImportedStatus", "Added {0} material function(s) to the library"), FText::AsNumber(ImportedCount));

	FNotificationInfo Info(StatusText);
	Info.ExpireDuration = 4.f;
	FSlateNotificationManager::Get().AddNotification(Info);
}

FReply SMaterialFunctionLibraryPanel::OnDragOver(const FGeometry& MyGeometry, const FDragDropEvent& DragDropEvent)
{
	if (DragDropEvent.GetOperationAs<FAssetDragDropOp>().IsValid())
	{
		return FReply::Handled();
	}
	return FReply::Unhandled();
}

FReply SMaterialFunctionLibraryPanel::OnDrop(const FGeometry& MyGeometry, const FDragDropEvent& DropEvent)
{
	TSharedPtr<FAssetDragDropOp> AssetOperation = DropEvent.GetOperationAs<FAssetDragDropOp>();
	if (!AssetOperation.IsValid())
	{
		return FReply::Unhandled();
	}

	TArray<FAssetData> MaterialFunctions;
	for (const FAssetData& AssetData : AssetOperation->GetAssets())
	{
		if (IsMaterialFunctionAsset(AssetData))
		{
			MaterialFunctions.Add(AssetData);
		}
	}

	if (MaterialFunctions.Num() == 0)
	{
		return FReply::Unhandled();
	}

	ImportDroppedAssets(MaterialFunctions);
	return FReply::Handled();
}

#undef LOCTEXT_NAMESPACE

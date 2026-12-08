#include "SMaterialFunctionLibraryPanel.h"
#include "MaterialFunctionLibraryDependencies.h"
#include "MaterialFunctionLibraryDragDropOp.h"

#include "AssetRegistry/IAssetRegistry.h"
#include "AssetToolsModule.h"
#include "Containers/Ticker.h"
#include "ContentBrowserDataDragDropOp.h"
#include "ContentBrowserItem.h"
#include "IContentBrowserSingleton.h"
#include "DragAndDrop/AssetDragDropOp.h"
#include "Editor.h"
#include "EditorAssetLibrary.h"
#include "Framework/Notifications/NotificationManager.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformFileManager.h"
#include "HAL/PlatformMisc.h"
#include "Input/DragAndDrop.h"
#include "Interfaces/IPluginManager.h"
#include "Materials/MaterialFunction.h"
#include "Misc/MessageDialog.h"
#include "Misc/PackageName.h"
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

	FString NormalizePackagePath(const FString& InPath)
	{
		FString Path = InPath;
		int32 DotIndex = INDEX_NONE;
		if (Path.FindLastChar(TEXT('.'), DotIndex))
		{
			Path = Path.Left(DotIndex);
		}
		return Path;
	}
}

void SMaterialFunctionLibraryPanel::Construct(const FArguments& InArgs)
{
	RefreshList();
	LastLibraryFingerprint = ComputeLibraryFingerprint();
	AutoRefreshTickerHandle = FTSTicker::GetCoreTicker().AddTicker(
		FTickerDelegate::CreateSP(this, &SMaterialFunctionLibraryPanel::TickAutoRefresh), 2.0f);

	// Automated verification hook: runs deterministic checks when MFL_SELFTEST is set
	// (values: "1" full cycle, "import"/"delete" cross-project scenarios). No effect in normal use.
	SelfTestMode = FPlatformMisc::GetEnvironmentVariable(TEXT("MFL_SELFTEST"));
	if (!SelfTestMode.IsEmpty())
	{
		FTSTicker::GetCoreTicker().AddTicker(
			FTickerDelegate::CreateSP(this, &SMaterialFunctionLibraryPanel::TickSelfTest), 4.0f);
	}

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
			.Padding(0.f, 0.f, 6.f, 0.f)
			[
				SNew(SButton)
				.Text(LOCTEXT("AddSelectedButton", "Add Selected"))
				.ToolTipText(LOCTEXT("AddSelectedTooltip", "把内容浏览器中选中的材质函数添加到库（不依赖拖拽）"))
				.OnClicked_Lambda([this]()
				{
					ImportSelectedFromContentBrowser();
					return FReply::Handled();
				})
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
			// Package name (not object path): the drag carries a stable package identity.
			PackagePaths.Add(Row->PackageName.ToString());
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

	const FString AssetName = Item->AssetName.ToString();

	// Warn when another project (or the current one) still references this function.
	const TArray<FString> Referencers = MaterialFunctionLibraryDeps::CollectExternalReferencers({ AssetName });
	if (Referencers.Num() > 0)
	{
		const FText Warning = FText::Format(
			LOCTEXT("DeleteReferencedWarning", "该材质函数仍被以下内容引用：\n  - {0}\n\n删除后这些引用会失效（显示 Unspecified Function）。是否仍然删除？"),
			FText::FromString(FString::Join(Referencers, TEXT("\n  - "))));
		if (FMessageDialog::Open(EAppMsgType::YesNo, Warning) != EAppReturnType::Yes)
		{
			return;
		}
	}

	// Delete the function and any dependency it brought in that nothing else uses, so the plugin
	// folder is really clean (and a later import asks about the dependency again).
	const int32 DeletedCount = MaterialFunctionLibraryDeps::DeleteLibraryFunctionWithUnusedDependencies(AssetName);
	UE_LOG(LogTemp, Log, TEXT("[MFLRemove] Removed %d asset(s) named %s"), DeletedCount, *AssetName);

	RefreshList();

	// A stale row (the file was already removed by another editor or an earlier click) must not be
	// reported as a failure: check the disk state instead of the delete count.
	const bool bGone = !MaterialFunctionLibraryDeps::LibraryHasAssetNamed(AssetName);
	const bool bDeleted = bGone || DeletedCount > 0;

	StatusText = bDeleted
		? FText::Format(LOCTEXT("RemovedStatus", "Removed {0} from the library"), FText::FromName(Item->AssetName))
		: FText::Format(LOCTEXT("RemoveFailedStatus", "Could not remove {0} (the file is in use, close the other editor and retry)"), FText::FromName(Item->AssetName));

	FNotificationInfo Info(StatusText);
	Info.ExpireDuration = 4.f;
	FSlateNotificationManager::Get().AddNotification(Info);
}

void SMaterialFunctionLibraryPanel::ImportDroppedAssets(const TArray<FAssetData>& Assets)
{
	UEditorAssetLibrary::MakeDirectory(LibraryImportPath);
	UE_LOG(LogTemp, Log, TEXT("[MFLImport] Drop received: %d asset(s)"), Assets.Num());

	TArray<FString> SourcePaths;
	for (const FAssetData& SourceAsset : Assets)
	{
		const FString PackagePath = SourceAsset.PackageName.ToString();
		if (!PackagePath.IsEmpty())
		{
			SourcePaths.Add(PackagePath);
			UE_LOG(LogTemp, Log, TEXT("[MFLImport] Source: %s"), *PackagePath);
		}
	}

	if (SourcePaths.Num() == 0)
	{
		return;
	}

	// Which functions does the dropped content call?
	TArray<FString> MissingDependencies;
	TArray<FString> ExistingDependencies;
	const bool bHasDependencies = CollectImportDependencies(SourcePaths, MissingDependencies, ExistingDependencies);
	if (!bHasDependencies)
	{
		FinishImport(SourcePaths);
		return;
	}

	UE_LOG(LogTemp, Log, TEXT("[MFLImport] Dependencies missing=%d existing=%d - prompting"),
		MissingDependencies.Num(), ExistingDependencies.Num());
	PendingImportPaths = SourcePaths;
	PendingMissingDependencies = MissingDependencies;
	PendingExistingDependencies = ExistingDependencies;
	if (!ImportPromptTickerHandle.IsValid())
	{
		ImportPromptTickerHandle = FTSTicker::GetCoreTicker().AddTicker(
			FTickerDelegate::CreateSP(this, &SMaterialFunctionLibraryPanel::TickProcessPendingImport), 0.0f);
	}
}

bool SMaterialFunctionLibraryPanel::CollectImportDependencies(const TArray<FString>& SourcePaths,
	TArray<FString>& OutMissing, TArray<FString>& OutExisting) const
{
	OutMissing.Reset();
	OutExisting.Reset();
	const TArray<FString> Dependencies = MaterialFunctionLibraryDeps::CollectMaterialFunctionDependencies(SourcePaths);
	for (const FString& Dependency : Dependencies)
	{
		if (MaterialFunctionLibraryDeps::LibraryHasAssetNamed(FPaths::GetBaseFilename(Dependency)))
		{
			OutExisting.Add(Dependency);
		}
		else
		{
			OutMissing.Add(Dependency);
		}
	}
	return Dependencies.Num() > 0;
}

void SMaterialFunctionLibraryPanel::ImportSelectedFromContentBrowser()
{
	TArray<FAssetData> SelectedAssets;
	IContentBrowserSingleton::Get().GetSelectedAssets(SelectedAssets);

	TArray<FAssetData> MaterialFunctions;
	for (const FAssetData& AssetData : SelectedAssets)
	{
		if (IsMaterialFunctionAsset(AssetData))
		{
			MaterialFunctions.Add(AssetData);
		}
	}

	if (MaterialFunctions.Num() == 0)
	{
		StatusText = LOCTEXT("NoBrowserSelection", "内容浏览器中没有选中材质函数");

		FNotificationInfo Info(StatusText);
		Info.ExpireDuration = 4.f;
		FSlateNotificationManager::Get().AddNotification(Info);
		return;
	}

	ImportDroppedAssets(MaterialFunctions);
}

bool SMaterialFunctionLibraryPanel::TickProcessPendingImport(float DeltaSeconds)
{
	ImportPromptTickerHandle.Reset();

	const FString MissingList = PendingMissingDependencies.Num() > 0
		? MaterialFunctionLibraryDeps::DescribeAssetNames(PendingMissingDependencies)
		: FString(TEXT("（无）"));
	const FString ExistingList = PendingExistingDependencies.Num() > 0
		? MaterialFunctionLibraryDeps::DescribeAssetNames(PendingExistingDependencies)
		: FString(TEXT("（无）"));

	const FText Message = FText::Format(
		LOCTEXT("DependencyPromptImport", "选中的材质函数套用了以下函数。\n\n缺少、将一起添加：\n  - {0}\n\n已在库中（跳过）：\n  - {1}\n\n是否一起添加缺少的函数？\n（选择“否”只添加选中的函数，套用处会显示 Unspecified Function）"),
		FText::FromString(MissingList), FText::FromString(ExistingList));

	TArray<FString> ToCopy = PendingImportPaths;
	if (PendingMissingDependencies.Num() > 0)
	{
		if (FMessageDialog::Open(EAppMsgType::YesNo, Message) == EAppReturnType::Yes)
		{
			ToCopy.Append(PendingMissingDependencies);
		}
	}
	else
	{
		FMessageDialog::Open(EAppMsgType::Ok, Message);
	}

	PendingImportPaths.Reset();
	PendingMissingDependencies.Reset();
	PendingExistingDependencies.Reset();
	FinishImport(ToCopy);
	return false;
}

void SMaterialFunctionLibraryPanel::FinishImport(const TArray<FString>& AssetPaths)
{
	const int32 ImportedCount = MaterialFunctionLibraryDeps::CopyExact(AssetPaths, LibraryImportPath);
	UE_LOG(LogTemp, Log, TEXT("[MFLImport] Copied %d asset(s)"), ImportedCount);

	RefreshList();

	StatusText = FText::Format(LOCTEXT("ImportedStatus", "Added {0} material function(s) to the library"), FText::AsNumber(ImportedCount));

	FNotificationInfo Info(StatusText);
	Info.ExpireDuration = 4.f;
	FSlateNotificationManager::Get().AddNotification(Info);
}

bool SMaterialFunctionLibraryPanel::TickAutoRefresh(float DeltaSeconds)
{
	const int64 CurrentFingerprint = ComputeLibraryFingerprint();
	if (CurrentFingerprint != LastLibraryFingerprint)
	{
		LastLibraryFingerprint = CurrentFingerprint;
		RefreshList();
		UE_LOG(LogTemp, Log, TEXT("[MFLPanel] Auto refresh: library changed on disk"));
	}
	return true;
}

bool SMaterialFunctionLibraryPanel::TickSelfTest(float DeltaSeconds)
{
	const FString Mode = SelfTestMode;
	const TArray<FString> WatchedNames = { TEXT("323232"), TEXT("2323232") };
	UE_LOG(LogTemp, Log, TEXT("[MFLSelfTest] running mode='%s'"), *Mode);

	if (Mode == TEXT("promptcheck"))
	{
		TArray<FString> ProjectA = MaterialFunctionLibraryDeps::FindProjectMaterialFunctionsNamed({ TEXT("323232") });
		ProjectA.Sort([](const FString& Left, const FString& Right)
		{
			return Left.Contains(TEXT("DepTest")) && !Right.Contains(TEXT("DepTest"));
		});
		const TArray<FString> ProjectB = MaterialFunctionLibraryDeps::FindProjectMaterialFunctionsNamed({ TEXT("2323232") });

		if (ProjectA.Num() > 0 && ProjectB.Num() > 0)
		{
			MaterialFunctionLibraryDeps::DeleteLibraryAssetsByAssetName({ TEXT("323232"), TEXT("2323232") });
			TArray<FString> Missing;
			TArray<FString> Existing;
			bool bPrompt = CollectImportDependencies({ ProjectA[0] }, Missing, Existing);
			UE_LOG(LogTemp, Log, TEXT("[MFLPrompt] initial: prompt=%d missing=%d existing=%d"), bPrompt ? 1 : 0, Missing.Num(), Existing.Num());

			// First add: user answers "yes", so the dependency is imported too.
			MaterialFunctionLibraryDeps::CopyExact({ ProjectA[0] }, LibraryImportPath);
			MaterialFunctionLibraryDeps::CopyExact({ ProjectB[0] }, LibraryImportPath);
			Missing.Reset();
			Existing.Reset();
			bPrompt = CollectImportDependencies({ ProjectA[0] }, Missing, Existing);
			UE_LOG(LogTemp, Log, TEXT("[MFLPrompt] afterAdd: prompt=%d missing=%d existing=%d"), bPrompt ? 1 : 0, Missing.Num(), Existing.Num());

			// Delete through the panel path (cascades the unused dependency).
			MaterialFunctionLibraryDeps::DeleteLibraryFunctionWithUnusedDependencies(TEXT("323232"));
			Missing.Reset();
			Existing.Reset();
			bPrompt = CollectImportDependencies({ ProjectA[0] }, Missing, Existing);
			UE_LOG(LogTemp, Log, TEXT("[MFLPrompt] afterDelete: prompt=%d missing=%d existing=%d"), bPrompt ? 1 : 0, Missing.Num(), Existing.Num());

			// Second add.
			MaterialFunctionLibraryDeps::CopyExact({ ProjectA[0] }, LibraryImportPath);
			Missing.Reset();
			Existing.Reset();
			bPrompt = CollectImportDependencies({ ProjectA[0] }, Missing, Existing);
			UE_LOG(LogTemp, Log, TEXT("[MFLPrompt] secondAdd: prompt=%d missing=%d existing=%d"), bPrompt ? 1 : 0, Missing.Num(), Existing.Num());
		}
		RefreshList();
		return false;
	}

	if (Mode == TEXT("staletest"))
	{
		const TArray<FString> ProjectA = MaterialFunctionLibraryDeps::FindProjectMaterialFunctionsNamed({ TEXT("323232") });
		const TArray<FString> ProjectB = MaterialFunctionLibraryDeps::FindProjectMaterialFunctionsNamed({ TEXT("2323232") });
		if (ProjectA.Num() > 0)
		{
			MaterialFunctionLibraryDeps::CopyExact({ ProjectA[0] }, LibraryImportPath);
		}
		if (ProjectB.Num() > 0)
		{
			MaterialFunctionLibraryDeps::CopyExact({ ProjectB[0] }, LibraryImportPath);
		}

		// Simulate the file already gone (removed by another editor) but the row still clicked.
		MaterialFunctionLibraryDeps::DeleteLibraryAssetsByAssetName({ TEXT("323232"), TEXT("2323232") });
		const int32 SecondAttempt = MaterialFunctionLibraryDeps::DeleteLibraryFunctionWithUnusedDependencies(TEXT("323232"));
		const bool bStillThere = MaterialFunctionLibraryDeps::LibraryHasAssetNamed(TEXT("323232"));
		UE_LOG(LogTemp, Log, TEXT("[MFLStale] secondAttempt=%d stillThere=%d -> treatedAsSuccess=%d"),
			SecondAttempt, bStillThere ? 1 : 0, (!bStillThere || SecondAttempt > 0) ? 1 : 0);

		RefreshList();
		return false;
	}

	if (Mode == TEXT("objdel"))
	{
		const TArray<FString> ProjectA = MaterialFunctionLibraryDeps::FindProjectMaterialFunctionsNamed({ TEXT("323232") });
		const TArray<FString> ProjectB = MaterialFunctionLibraryDeps::FindProjectMaterialFunctionsNamed({ TEXT("2323232") });
		UE_LOG(LogTemp, Log, TEXT("[MFLObjDel] projectA=%d projectB=%d filesBefore=%d"),
			ProjectA.Num(), ProjectB.Num(), MaterialFunctionLibraryDeps::CountLibraryFunctionFiles());

		if (ProjectA.Num() > 0)
		{
			MaterialFunctionLibraryDeps::CopyExact({ ProjectA[0] }, LibraryImportPath);
		}
		if (ProjectB.Num() > 0)
		{
			MaterialFunctionLibraryDeps::CopyExact({ ProjectB[0] }, LibraryImportPath);
		}

		const FString LibraryA = TEXT("/MaterialFunctionLibrary/Functions/Imported/323232");
		UObject* LoadedA = UEditorAssetLibrary::LoadAsset(LibraryA);
		UObject* LoadedB = UEditorAssetLibrary::LoadAsset(TEXT("/MaterialFunctionLibrary/Functions/Imported/2323232"));
		const FString FileA = FPackageName::LongPackageNameToFilename(LibraryA, FPackageName::GetAssetPackageExtension());
		const bool bFileBefore = FPaths::FileExists(FileA);

		const int32 RemovedCount = MaterialFunctionLibraryDeps::DeleteLibraryFunctionWithUnusedDependencies(TEXT("323232"));

		const bool bFileAfter = FPaths::FileExists(FileA);
		const bool bInnerLeft = MaterialFunctionLibraryDeps::LibraryHasAssetNamed(TEXT("2323232"));
		UE_LOG(LogTemp, Log, TEXT("[MFLObjDel] loaded=%d/%d fileBefore=%d removed=%d fileAfter=%d innerLeft=%d filesAfter=%d"),
			LoadedA ? 1 : 0, LoadedB ? 1 : 0, bFileBefore ? 1 : 0, RemovedCount,
			bFileAfter ? 1 : 0, bInnerLeft ? 1 : 0, MaterialFunctionLibraryDeps::CountLibraryFunctionFiles());

		RefreshList();
		return false;
	}

	if (Mode == TEXT("cascade"))
	{
		TArray<FString> ProjectA = MaterialFunctionLibraryDeps::FindProjectMaterialFunctionsNamed({ TEXT("323232") });
		ProjectA.Sort([](const FString& A, const FString& B)
		{
			return A.Contains(TEXT("DepTest")) && !B.Contains(TEXT("DepTest"));
		});
		const TArray<FString> ProjectB = MaterialFunctionLibraryDeps::FindProjectMaterialFunctionsNamed({ TEXT("2323232") });
		if (ProjectA.Num() > 0 && ProjectB.Num() > 0)
		{
			for (int32 Round = 1; Round <= 3; ++Round)
			{
				MaterialFunctionLibraryDeps::DeleteLibraryAssetsByAssetName({ TEXT("323232"), TEXT("2323232") });

				// First add: A alone, then (like the prompt's "yes") B as well.
				const TArray<FString> Deps = MaterialFunctionLibraryDeps::CollectMaterialFunctionDependencies({ ProjectA[0] });
				int32 Missing = 0;
				for (const FString& Dependency : Deps)
				{
					if (!MaterialFunctionLibraryDeps::LibraryHasAssetNamed(FPaths::GetBaseFilename(Dependency)))
					{
						++Missing;
					}
				}
				MaterialFunctionLibraryDeps::CopyExact({ ProjectA[0] }, LibraryImportPath);
				MaterialFunctionLibraryDeps::CopyExact({ ProjectB[0] }, LibraryImportPath);
				const int32 FilesAfterAdd = MaterialFunctionLibraryDeps::CountLibraryFunctionFiles();

				// Remove A from the panel path: must also drop B because only A used it.
				const int32 Removed = MaterialFunctionLibraryDeps::DeleteLibraryFunctionWithUnusedDependencies(TEXT("323232"));
				const bool bInnerStillThere = MaterialFunctionLibraryDeps::LibraryHasAssetNamed(TEXT("2323232"));
				const int32 FilesAfterDelete = MaterialFunctionLibraryDeps::CountLibraryFunctionFiles();

				UE_LOG(LogTemp, Log, TEXT("[MFLCascade] round%d addMissing=%d filesAfterAdd=%d removed=%d innerLeft=%d filesAfterDelete=%d"),
					Round, Missing, FilesAfterAdd, Removed, bInnerStillThere ? 1 : 0, FilesAfterDelete);
			}
		}
		RefreshList();
		return false;
	}

	if (Mode == TEXT("deletelocked"))
	{
		const TArray<FString> ProjectAssets = MaterialFunctionLibraryDeps::FindProjectMaterialFunctionsNamed({ TEXT("323232") });
		if (ProjectAssets.Num() > 0)
		{
			MaterialFunctionLibraryDeps::CopyExact({ ProjectAssets[0] }, LibraryImportPath);
		}

		const FString LibraryFunction = TEXT("/MaterialFunctionLibrary/Functions/Imported/323232");
		UObject* LoadedAsset = UEditorAssetLibrary::LoadAsset(LibraryFunction);
		const FString PackageFile = FPackageName::LongPackageNameToFilename(LibraryFunction, FPackageName::GetAssetPackageExtension());
		const bool bFileBefore = FPaths::FileExists(PackageFile);

		const int32 DeletedCount = MaterialFunctionLibraryDeps::DeleteLibraryAssetsByAssetName({ TEXT("323232") });
		const bool bFileAfter = FPaths::FileExists(PackageFile);

		UE_LOG(LogTemp, Log, TEXT("[MFLLocked] loaded=%d fileBefore=%d deleted=%d fileAfter=%d"),
			LoadedAsset ? 1 : 0, bFileBefore ? 1 : 0, DeletedCount, bFileAfter ? 1 : 0);
		RefreshList();
		return false;
	}


	if (Mode == TEXT("deprepeat"))
	{
		const TArray<FString> BothNames = { TEXT("323232"), TEXT("2323232") };
		TArray<FString> ProjectAssets = MaterialFunctionLibraryDeps::FindProjectMaterialFunctionsNamed({ TEXT("323232") });
		// Prefer the copy that lives next to its dependency so the call target resolves.
		ProjectAssets.Sort([](const FString& A, const FString& B)
		{
			return A.Contains(TEXT("DepTest")) && !B.Contains(TEXT("DepTest"));
		});
		if (ProjectAssets.Num() == 0)
		{
			UE_LOG(LogTemp, Log, TEXT("[MFLDepRepeat] no project 323232 available"));
			return false;
		}
		const TArray<FString> Source = { ProjectAssets[0] };

		for (int32 Round = 1; Round <= 3; ++Round)
		{
			MaterialFunctionLibraryDeps::DeleteLibraryAssetsByAssetName(BothNames);
			const bool bHasInner = MaterialFunctionLibraryDeps::LibraryHasAssetNamed(TEXT("2323232"));
			const int32 FilesAfterDelete = MaterialFunctionLibraryDeps::CountLibraryFunctionFiles();

			const TArray<FString> Deps = MaterialFunctionLibraryDeps::CollectMaterialFunctionDependencies(Source);
			int32 MissingCount = 0;
			FString MissingList;
			for (const FString& Dependency : Deps)
			{
				const FString Name = FPaths::GetBaseFilename(Dependency);
				if (!MaterialFunctionLibraryDeps::LibraryHasAssetNamed(Name))
				{
					++MissingCount;
					MissingList += (MissingList.IsEmpty() ? TEXT("") : TEXT(", ")) + Name;
				}
			}

			MaterialFunctionLibraryDeps::CopyExact(Source, LibraryImportPath);
			UE_LOG(LogTemp, Log, TEXT("[MFLDepRepeat] round%d hasInner=%d filesAfterDelete=%d deps=%d missing=%d [%s]"),
				Round, bHasInner ? 1 : 0, FilesAfterDelete, Deps.Num(), MissingCount, *MissingList);
		}

		RefreshList();
		return false;
	}


	if (Mode == TEXT("stress"))
	{
		const FString Inner = TEXT("/Game/TestDrag/2323232");
		const FString Outer = TEXT("/Game/TestDrag/323232");
		const FString LibImport = TEXT("/MaterialFunctionLibrary/Functions/Imported");
		const int32 Baseline = MaterialFunctionLibraryDeps::CountLibraryFunctionFiles();

		for (int32 Cycle = 1; Cycle <= 5; ++Cycle)
		{
			const int32 Imported = MaterialFunctionLibraryDeps::CopyExact({ Inner, Outer }, LibImport);
			const int32 AfterImport = MaterialFunctionLibraryDeps::CountLibraryFunctionFiles();
			const int32 Deleted = MaterialFunctionLibraryDeps::DeleteLibraryAssetsByAssetName({ TEXT("2323232"), TEXT("323232") });
			const int32 AfterDelete = MaterialFunctionLibraryDeps::CountLibraryFunctionFiles();
			UE_LOG(LogTemp, Log, TEXT("[MFLStress] cycle%d baseline=%d imported=%d filesAfterImport=%d deleted=%d filesAfterDelete=%d"),
				Cycle, Baseline, Imported, AfterImport, Deleted, AfterDelete);
		}

		// Final import + export: identity must survive all the delete/add cycles.
		MaterialFunctionLibraryDeps::CopyExact({ Inner, Outer }, LibImport);
		const FString FinalDest = TEXT("/Game/TestExportFinal");
		UEditorAssetLibrary::MakeDirectory(FinalDest);
		const int32 Exported = MaterialFunctionLibraryDeps::CopyExact({ LibImport / TEXT("323232") }, FinalDest);
		if (IAssetRegistry* AssetRegistry = IAssetRegistry::Get())
		{
			AssetRegistry->ScanPathsSynchronous({ FinalDest }, /*bForceRescan=*/true);
		}
		if (UMaterialFunction* ExportedFunction = Cast<UMaterialFunction>(UEditorAssetLibrary::LoadAsset(FinalDest / TEXT("323232"))))
		{
			UE_LOG(LogTemp, Log, TEXT("[MFLStress] final exported=%d name=%s description=%s"),
				Exported, *ExportedFunction->GetName(), *ExportedFunction->Description);
		}

		RefreshList();
		return false;
	}

	if (Mode == TEXT("exportx3"))
	{
		const FString Source = TEXT("/MaterialFunctionLibrary/Functions/Imported/323232");
		const FString Dest = TEXT("/Game/TestRepl");
		UEditorAssetLibrary::MakeDirectory(Dest);

		for (int32 Attempt = 1; Attempt <= 3; ++Attempt)
		{
			const int32 Copied = MaterialFunctionLibraryDeps::CopyExact({ Source }, Dest);
			if (IAssetRegistry* AssetRegistry = IAssetRegistry::Get())
			{
				AssetRegistry->ScanPathsSynchronous({ Dest }, /*bForceRescan=*/true);
			}

			FString ExportedName = TEXT("<none>");
			FString ExportedDescription;
			if (UMaterialFunction* ExportedFunction = Cast<UMaterialFunction>(UEditorAssetLibrary::LoadAsset(Dest / TEXT("323232"))))
			{
				ExportedName = ExportedFunction->GetName();
				ExportedDescription = ExportedFunction->Description;
			}

			TArray<FString> Files;
			FPlatformFileManager::Get().GetPlatformFile().FindFilesRecursively(Files, *FPackageName::LongPackageNameToFilename(Dest, TEXT("")), TEXT(".uasset"));
			UE_LOG(LogTemp, Log, TEXT("[MFLRepl] attempt%d copied=%d name=%s description=%s files=%d"),
				Attempt, Copied, *ExportedName, *ExportedDescription, Files.Num());
		}

		RefreshList();
		return false;
	}

	if (Mode == TEXT("roundtrip"))
	{
		const FString Inner = TEXT("/Game/TestDrag/2323232");
		const FString Outer = TEXT("/Game/TestDrag/323232");
		const FString LibImport = TEXT("/MaterialFunctionLibrary/Functions/Imported");
		const FString ExportDest = TEXT("/Game/TestExport");

		UEditorAssetLibrary::MakeDirectory(ExportDest);
		const int32 Imported = MaterialFunctionLibraryDeps::CopyExact({ Inner, Outer }, LibImport);
		UE_LOG(LogTemp, Log, TEXT("[MFLRoundTrip] imported=%d files=%d"), Imported, MaterialFunctionLibraryDeps::CountLibraryFunctionFiles());

		const int32 Exported = MaterialFunctionLibraryDeps::CopyExact({ LibImport / TEXT("323232") }, ExportDest);
		if (IAssetRegistry* AssetRegistry = IAssetRegistry::Get())
		{
			AssetRegistry->ScanPathsSynchronous({ ExportDest }, /*bForceRescan=*/true);
		}

		if (UMaterialFunction* ExportedFunction = Cast<UMaterialFunction>(UEditorAssetLibrary::LoadAsset(ExportDest / TEXT("323232"))))
		{
			UE_LOG(LogTemp, Log, TEXT("[MFLRoundTrip] exported=%d name=%s description=%s"),
				Exported, *ExportedFunction->GetName(), *ExportedFunction->Description);
		}
		else
		{
			UE_LOG(LogTemp, Log, TEXT("[MFLRoundTrip] exported=%d but the exported asset did not load"), Exported);
		}

		RefreshList();
		return false;
	}


	if (Mode == TEXT("export"))
	{
		const FString Source = TEXT("/MaterialFunctionLibrary/Functions/Imported/323232");
		const FString Dest = TEXT("/Game/TestExport");
		const int32 Copied = MaterialFunctionLibraryDeps::CopyExact({ Source }, Dest);
		if (IAssetRegistry* AssetRegistry = IAssetRegistry::Get())
		{
			AssetRegistry->ScanPathsSynchronous({ Dest }, /*bForceRescan=*/true);
		}

		const FString PackageFile = FPackageName::LongPackageNameToFilename(Dest / TEXT("323232"), FPackageName::GetAssetPackageExtension());
		const bool bOnDisk = FPaths::FileExists(PackageFile);
		bool bRegistered = false;
		if (IAssetRegistry* AssetRegistry = IAssetRegistry::Get())
		{
			const FAssetData Found = AssetRegistry->GetAssetByObjectPath(FSoftObjectPath(Dest / TEXT("323232.323232")));
			bRegistered = Found.IsValid();
		}
		UE_LOG(LogTemp, Log, TEXT("[MFLSelfTest] export: copied=%d onDisk=%d registered=%d path=%s"),
			Copied, bOnDisk ? 1 : 0, bRegistered ? 1 : 0, *PackageFile);

		RefreshList();
		return false;
	}

	// Cross-project scenarios: "import" copies the user's two functions into the library;
	// "delete" removes them again (this is what another running editor must survive).
	if (Mode == TEXT("import") || Mode == TEXT("importone") || Mode == TEXT("delete"))
	{
		if (Mode == TEXT("import") || Mode == TEXT("importone"))
		{
			const TArray<FString> ProjectAssets = MaterialFunctionLibraryDeps::FindProjectMaterialFunctionsNamed(WatchedNames);
			// "importone" imports only the first watched function (323232) so its dependency stays out.
			TArray<FString> ToImport;
			for (const FString& ProjectAsset : ProjectAssets)
			{
				if (FPaths::GetBaseFilename(ProjectAsset).Equals(WatchedNames[0], ESearchCase::IgnoreCase))
				{
					ToImport.Add(ProjectAsset);
					break;
				}
			}
			if (ToImport.Num() == 0 && ProjectAssets.Num() > 0)
			{
				ToImport.Add(ProjectAssets[0]);
			}
			UE_LOG(LogTemp, Log, TEXT("[MFLSelfTest] import: found %d project asset(s), importing %d"), ProjectAssets.Num(), ToImport.Num());

			// Dependency detection must find the functions these ones call (graph based).
			const TArray<FString> Deps = MaterialFunctionLibraryDeps::CollectMaterialFunctionDependencies(ToImport);
			UE_LOG(LogTemp, Log, TEXT("[MFLSelfTest] import: deps=%d [%s]"), Deps.Num(), *FString::Join(Deps, TEXT(", ")));

			const int32 Copied = MaterialFunctionLibraryDeps::CopyExact(ToImport, LibraryImportPath);
			UE_LOG(LogTemp, Log, TEXT("[MFLSelfTest] import: copied=%d files=%d"), Copied, MaterialFunctionLibraryDeps::CountLibraryFunctionFiles());
		}
		else
		{
			const TArray<FString> Referencers = MaterialFunctionLibraryDeps::CollectExternalReferencers(WatchedNames);
			UE_LOG(LogTemp, Log, TEXT("[MFLSelfTest] delete: referencers=%d [%s]"), Referencers.Num(), *FString::Join(Referencers, TEXT(", ")));
			const int32 Deleted = MaterialFunctionLibraryDeps::DeleteLibraryAssetsByAssetName(WatchedNames);
			UE_LOG(LogTemp, Log, TEXT("[MFLSelfTest] delete: deleted=%d files=%d"), Deleted, MaterialFunctionLibraryDeps::CountLibraryFunctionFiles());
		}
		RefreshList();
		return false;
	}
	// Make sure the test assets exist on disk (created and saved by this test, not by the user).
	auto EnsureTestAsset = [](const FString& Folder, const FString& Name) -> FString
	{
		const FString PackagePath = Folder / Name;
		if (!UEditorAssetLibrary::DoesAssetExist(PackagePath))
		{
			FAssetToolsModule& AssetToolsModule = FModuleManager::LoadModuleChecked<FAssetToolsModule>(TEXT("AssetTools"));
			if (UObject* NewAsset = AssetToolsModule.Get().CreateAsset(Name, Folder, UMaterialFunction::StaticClass(), nullptr))
			{
				UEditorAssetLibrary::SaveAsset(NewAsset->GetPathName(), false);
			}
		}
		return PackagePath;
	};

	const FString TestA = EnsureTestAsset(TEXT("/Game/TestDrag"), TEXT("MF_SelfTestA"));
	const FString TestB = EnsureTestAsset(TEXT("/Game/TestDrag"), TEXT("MF_SelfTestB"));

	const TArray<FString> TwoAssets = { TestA, TestB };
	const int32 Before = MaterialFunctionLibraryDeps::CountLibraryFunctionFiles();

	// Step 0: importing the same functions twice must reuse them (no _1/_2 suffixes).
	const int32 FirstPass = MaterialFunctionLibraryDeps::CopyExact(TwoAssets, LibraryImportPath);
	const int32 AfterFirst = MaterialFunctionLibraryDeps::CountLibraryFunctionFiles();
	const int32 SecondPass = MaterialFunctionLibraryDeps::CopyExact(TwoAssets, LibraryImportPath);
	const int32 AfterSecond = MaterialFunctionLibraryDeps::CountLibraryFunctionFiles();
	UE_LOG(LogTemp, Log, TEXT("[MFLSelfTest] step0 repeat import: %d->%d files, %d->%d files"), FirstPass, AfterFirst, SecondPass, AfterSecond);

	const int32 Copied1 = MaterialFunctionLibraryDeps::CopyExact(TwoAssets, LibraryImportPath);
	const int32 AfterCopy = MaterialFunctionLibraryDeps::CountLibraryFunctionFiles();
	UE_LOG(LogTemp, Log, TEXT("[MFLSelfTest] step1 copy2 copied=%d files %d->%d"), Copied1, Before, AfterCopy);

	const int32 DeletedCount = MaterialFunctionLibraryDeps::DeleteLibraryAssetsByAssetName({ TEXT("MF_SelfTestA"), TEXT("MF_SelfTestB") });
	const int32 AfterDelete = MaterialFunctionLibraryDeps::CountLibraryFunctionFiles();
	UE_LOG(LogTemp, Log, TEXT("[MFLSelfTest] step2 deleted=%d files=%d"), DeletedCount, AfterDelete);

	const TArray<FString> OneAsset = { TestA };
	const int32 Copied2 = MaterialFunctionLibraryDeps::CopyExact(OneAsset, LibraryImportPath);
	const int32 AfterReAdd = MaterialFunctionLibraryDeps::CountLibraryFunctionFiles();
	UE_LOG(LogTemp, Log, TEXT("[MFLSelfTest] step3 readd copied=%d files=%d"), Copied2, AfterReAdd);

	MaterialFunctionLibraryDeps::DeleteLibraryAssetsByAssetName({ TEXT("MF_SelfTestA") });
	UE_LOG(LogTemp, Log, TEXT("[MFLSelfTest] step4 cleanup files=%d"), MaterialFunctionLibraryDeps::CountLibraryFunctionFiles());

	RefreshList();
	return false;
}

int64 SMaterialFunctionLibraryPanel::ComputeLibraryFingerprint() const
{
	TArray<FString> Files;
	FPlatformFileManager::Get().GetPlatformFile().FindFilesRecursively(Files, *(GetLibraryContentDir() / TEXT("Functions")), TEXT(".uasset"));
	// Directory enumeration order is not stable; sort so the fingerprint only changes on real edits.
	Files.Sort();

	int64 Fingerprint = Files.Num();
	for (const FString& File : Files)
	{
		const int64 FileSize = IFileManager::Get().FileSize(*File);
		const FDateTime Timestamp = IFileManager::Get().GetTimeStamp(*File);
		Fingerprint = HashCombine(Fingerprint, GetTypeHash(File));
		Fingerprint = HashCombine(Fingerprint, GetTypeHash(FileSize));
		Fingerprint = HashCombine(Fingerprint, GetTypeHash(Timestamp.GetTicks()));
	}
	return Fingerprint;
}

FReply SMaterialFunctionLibraryPanel::OnDragOver(const FGeometry& MyGeometry, const FDragDropEvent& DragDropEvent)
{
	// Accept every drag operation here so the panel never shows the "forbidden" cursor; OnDrop only
	// imports material functions and ignores anything else.
	if (DragDropEvent.GetOperation().IsValid())
	{
		return FReply::Handled();
	}
	return FReply::Unhandled();
}

FReply SMaterialFunctionLibraryPanel::OnDrop(const FGeometry& MyGeometry, const FDragDropEvent& DropEvent)
{
	UE_LOG(LogTemp, Log, TEXT("[MFLImport] OnDrop: operationValid=%d assetDragOp=%d contentDataOp=%d"),
		DropEvent.GetOperation().IsValid() ? 1 : 0,
		DropEvent.GetOperationAs<FAssetDragDropOp>().IsValid() ? 1 : 0,
		DropEvent.GetOperationAs<FContentBrowserDataDragDropOp>().IsValid() ? 1 : 0);

	TArray<FAssetData> MaterialFunctions;

	if (const TSharedPtr<FAssetDragDropOp> AssetOperation = DropEvent.GetOperationAs<FAssetDragDropOp>())
	{
		for (const FAssetData& AssetData : AssetOperation->GetAssets())
		{
			UE_LOG(LogTemp, Log, TEXT("[MFLImport] Legacy asset: %s class=%s"), *AssetData.GetObjectPathString(), *AssetData.AssetClassPath.ToString());
			if (IsMaterialFunctionAsset(AssetData))
			{
				MaterialFunctions.Add(AssetData);
			}
		}
	}

	if (MaterialFunctions.Num() == 0)
	{
		if (const TSharedPtr<FContentBrowserDataDragDropOp> DataOperation = DropEvent.GetOperationAs<FContentBrowserDataDragDropOp>())
		{
			for (const FContentBrowserItem& Item : DataOperation->GetDraggedFiles())
			{
				const FString PackagePath = NormalizePackagePath(Item.GetInternalPath().ToString());
				UE_LOG(LogTemp, Log, TEXT("[MFLImport] Content data item: %s"), *PackagePath);

				const FAssetData AssetData = ResolveAssetData(PackagePath);
				if (AssetData.IsValid() && IsMaterialFunctionAsset(AssetData))
				{
					MaterialFunctions.Add(AssetData);
				}
			}
		}
	}

	if (MaterialFunctions.Num() == 0)
	{
		UE_LOG(LogTemp, Warning, TEXT("[MFLImport] Drop contained no material functions"));
		return FReply::Unhandled();
	}

	ImportDroppedAssets(MaterialFunctions);
	return FReply::Handled();
}

#undef LOCTEXT_NAMESPACE

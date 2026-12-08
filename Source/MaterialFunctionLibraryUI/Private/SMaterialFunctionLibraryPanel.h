#pragma once

#include "CoreMinimal.h"
#include "AssetRegistry/AssetData.h"
#include "Containers/Ticker.h"
#include "Widgets/SCompoundWidget.h"

template <typename ItemType> class SListView;
class ITableRow;
class STableViewBase;
class FDragDropOperation;

/**
 * Panel listing every material function stored in the MaterialFunctionLibrary plugin.
 *
 * Dragging a row starts an asset drag containing COPIES of the functions, so dropping
 * them into the Content Browser imports them into the project without ever moving or
 * modifying the originals inside the plugin.
 *
 * Dropping material functions from the Content Browser onto the panel copies them into
 * the plugin ("/MaterialFunctionLibrary/Functions/Imported").
 */
class SMaterialFunctionLibraryPanel : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SMaterialFunctionLibraryPanel) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	virtual FReply OnDragOver(const FGeometry& MyGeometry, const FDragDropEvent& DragDropEvent) override;
	virtual FReply OnDrop(const FGeometry& MyGeometry, const FDragDropEvent& DragDropEvent) override;

private:
	void RefreshList();
	TSharedRef<ITableRow> GenerateRow(TSharedPtr<FAssetData> Item, const TSharedRef<STableViewBase>& OwnerTable);
	FReply HandleRowDragDetected(const TSharedPtr<FAssetData>& Item);
	void HandleDoubleClick(TSharedPtr<FAssetData> Item);
	void RemoveFromLibrary(const TSharedPtr<FAssetData>& Item);
	void ImportDroppedAssets(const TArray<FAssetData>& Assets);
	bool CollectImportDependencies(const TArray<FString>& SourcePaths, TArray<FString>& OutMissing, TArray<FString>& OutExisting) const;
	void ImportSelectedFromContentBrowser();
	void FinishImport(const TArray<FString>& AssetPaths);
	bool TickProcessPendingImport(float DeltaSeconds);
	bool TickSelfTest(float DeltaSeconds);
	FText GetStatusText() const;

	/** Polls the library folder so functions added by another project show up automatically. */
	bool TickAutoRefresh(float DeltaSeconds);
	int64 ComputeLibraryFingerprint() const;

	TArray<TSharedPtr<FAssetData>> Items;
	TSharedPtr<SListView<TSharedPtr<FAssetData>>> ListView;
	FText StatusText;
	FTSTicker::FDelegateHandle AutoRefreshTickerHandle;
	mutable int64 LastLibraryFingerprint = 0;
	FString SelfTestMode;
	TArray<FString> PendingImportPaths;
	TArray<FString> PendingMissingDependencies;
	TArray<FString> PendingExistingDependencies;
	FTSTicker::FDelegateHandle ImportPromptTickerHandle;
};

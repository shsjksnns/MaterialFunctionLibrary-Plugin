#pragma once

#include "CoreMinimal.h"
#include "Input/DragAndDrop.h"

/**
 * Drag operation used by the Material Function Library panel.
 * It carries the package paths of the library assets; the Content Browser drop handler registered by
 * the plugin copies them into the folder the user is browsing (no temporary folder, no move of originals).
 */
class FMaterialFunctionLibraryDragDropOp : public FDragDropOperation
{
public:
	DRAG_DROP_OPERATOR_TYPE(FMaterialFunctionLibraryDragDropOp, FDragDropOperation)

	TArray<FString> PackagePaths;

	static TSharedRef<FMaterialFunctionLibraryDragDropOp> New(const TArray<FString>& InPackagePaths);

	virtual TSharedPtr<SWidget> GetDefaultDecorator() const override;
};

namespace MaterialFunctionLibraryDrop
{
	/** Copies the given library assets into DestinationFolder, returns how many were copied. */
	int32 CopyAssetsToFolder(const TArray<FString>& PackagePaths, const FString& DestinationFolder);
}

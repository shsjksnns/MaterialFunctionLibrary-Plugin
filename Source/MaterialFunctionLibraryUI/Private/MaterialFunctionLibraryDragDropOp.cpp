#include "MaterialFunctionLibraryDragDropOp.h"

#include "AssetToolsModule.h"
#include "EditorAssetLibrary.h"
#include "Misc/Paths.h"
#include "Styling/AppStyle.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "MaterialFunctionLibraryDragDropOp"

TSharedRef<FMaterialFunctionLibraryDragDropOp> FMaterialFunctionLibraryDragDropOp::New(const TArray<FString>& InPackagePaths)
{
	TSharedRef<FMaterialFunctionLibraryDragDropOp> Operation = MakeShared<FMaterialFunctionLibraryDragDropOp>();
	Operation->PackagePaths = InPackagePaths;
	return Operation;
}

TSharedPtr<SWidget> FMaterialFunctionLibraryDragDropOp::GetDefaultDecorator() const
{
	return SNew(SBorder)
		.BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.GroupBorder")))
		.Padding(FMargin(8.f, 4.f))
		[
			SNew(STextBlock)
			.Text(FText::Format(
				LOCTEXT("DragDecoratorFormat", "{0} material function(s) to copy"),
				FText::AsNumber(PackagePaths.Num())))
		];
}

int32 MaterialFunctionLibraryDrop::CopyAssetsToFolder(const TArray<FString>& PackagePaths, const FString& DestinationFolder)
{
	FAssetToolsModule& AssetToolsModule = FModuleManager::LoadModuleChecked<FAssetToolsModule>(TEXT("AssetTools"));

	int32 CopiedCount = 0;
	for (const FString& PackagePath : PackagePaths)
	{
		UObject* OriginalObject = UEditorAssetLibrary::LoadAsset(PackagePath);
		if (!OriginalObject)
		{
			UE_LOG(LogTemp, Warning, TEXT("[MFLDrop] LoadAsset failed for %s"), *PackagePath);
			continue;
		}

		const FString BaseName = FPaths::GetBaseFilename(PackagePath);
		FString FinalName = BaseName;
		int32 Suffix = 0;
		while (UEditorAssetLibrary::DoesAssetExist(DestinationFolder / FinalName))
		{
			++Suffix;
			FinalName = FString::Printf(TEXT("%s_%d"), *BaseName, Suffix);
		}

		if (UObject* DuplicatedObject = AssetToolsModule.Get().DuplicateAsset(FinalName, DestinationFolder, OriginalObject))
		{
			UEditorAssetLibrary::SaveAsset(DuplicatedObject->GetPathName(), false);
			++CopiedCount;
			UE_LOG(LogTemp, Log, TEXT("[MFLDrop] Copied %s -> %s"), *PackagePath, *DuplicatedObject->GetPathName());
		}
		else
		{
			UE_LOG(LogTemp, Warning, TEXT("[MFLDrop] DuplicateAsset failed for %s into %s"), *PackagePath, *DestinationFolder);
		}
	}

	return CopiedCount;
}

#undef LOCTEXT_NAMESPACE

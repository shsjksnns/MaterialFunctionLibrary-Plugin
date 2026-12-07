#include "MaterialFunctionLibraryDependencies.h"

#include "AssetRegistry/IAssetRegistry.h"
#include "AssetToolsModule.h"
#include "EditorAssetLibrary.h"
#include "Materials/MaterialExpressionMaterialFunctionCall.h"
#include "Materials/MaterialFunction.h"
#include "Misc/Paths.h"

namespace
{
	bool IsMaterialFunctionPackage(IAssetRegistry* AssetRegistry, const FString& PackageName)
	{
		if (!AssetRegistry || PackageName.IsEmpty())
		{
			return false;
		}

		TArray<FAssetData> Assets;
		AssetRegistry->GetAssetsByPackageName(FName(*PackageName), Assets, true);
		for (const FAssetData& AssetData : Assets)
		{
			if (AssetData.AssetClassPath == UMaterialFunction::StaticClass()->GetClassPathName())
			{
				return true;
			}
		}
		return false;
	}

	void CollectDependency(IAssetRegistry* AssetRegistry, const FString& PackageName, bool bLibraryDependenciesOnly, TSet<FString>& Visited, TArray<FString>& OutPackages)
	{
		if (PackageName.IsEmpty() || Visited.Contains(PackageName))
		{
			return;
		}
		if (bLibraryDependenciesOnly && !PackageName.StartsWith(TEXT("/MaterialFunctionLibrary/")))
		{
			return;
		}
		if (!IsMaterialFunctionPackage(AssetRegistry, PackageName))
		{
			return;
		}

		Visited.Add(PackageName);
		OutPackages.Add(PackageName);

		TArray<FAssetDependency> Dependencies;
		AssetRegistry->GetDependencies(FAssetIdentifier(FName(*PackageName)), Dependencies, UE::AssetRegistry::EDependencyCategory::Package);
		for (const FAssetDependency& Dependency : Dependencies)
		{
			CollectDependency(AssetRegistry, Dependency.AssetId.PackageName.ToString(), bLibraryDependenciesOnly, Visited, OutPackages);
		}
	}
}

int32 MaterialFunctionLibraryDeps::CopyWithDependencies(const TArray<FString>& SourceAssetPaths, const FString& DestinationFolder, bool bLibraryDependenciesOnly)
{
	IAssetRegistry* AssetRegistry = IAssetRegistry::Get();
	if (!AssetRegistry || SourceAssetPaths.Num() == 0)
	{
		return 0;
	}

	UEditorAssetLibrary::MakeDirectory(DestinationFolder);

	// Build the dependency closure (the selected functions first, then every material function they call).
	TArray<FString> Closure;
	TSet<FString> Visited;
	for (const FString& SourcePath : SourceAssetPaths)
	{
		if (SourcePath.IsEmpty() || Visited.Contains(SourcePath))
		{
			continue;
		}

		Visited.Add(SourcePath);
		Closure.Add(SourcePath);

		TArray<FAssetDependency> Dependencies;
		AssetRegistry->GetDependencies(FAssetIdentifier(FName(*SourcePath)), Dependencies, UE::AssetRegistry::EDependencyCategory::Package);
		for (const FAssetDependency& Dependency : Dependencies)
		{
			CollectDependency(AssetRegistry, Dependency.AssetId.PackageName.ToString(), bLibraryDependenciesOnly, Visited, Closure);
		}
	}

	FAssetToolsModule& AssetToolsModule = FModuleManager::LoadModuleChecked<FAssetToolsModule>(TEXT("AssetTools"));

	TMap<FString, UMaterialFunction*> Remap;
	TArray<UMaterialFunction*> CopiedFunctions;
	int32 CopiedCount = 0;

	for (const FString& PackageName : Closure)
	{
		UMaterialFunction* OriginalFunction = Cast<UMaterialFunction>(UEditorAssetLibrary::LoadAsset(PackageName));
		if (!OriginalFunction)
		{
			UE_LOG(LogTemp, Warning, TEXT("[MFLDeps] Could not load %s"), *PackageName);
			continue;
		}

		const FString BaseName = FPaths::GetBaseFilename(PackageName);
		FString FinalName = BaseName;
		int32 Suffix = 0;
		while (UEditorAssetLibrary::DoesAssetExist(DestinationFolder / FinalName))
		{
			++Suffix;
			FinalName = FString::Printf(TEXT("%s_%d"), *BaseName, Suffix);
		}

		UMaterialFunction* DuplicatedFunction = Cast<UMaterialFunction>(
			AssetToolsModule.Get().DuplicateAsset(FinalName, DestinationFolder, OriginalFunction));
		if (!DuplicatedFunction)
		{
			UE_LOG(LogTemp, Warning, TEXT("[MFLDeps] DuplicateAsset failed for %s"), *PackageName);
			continue;
		}

		Remap.Add(PackageName, DuplicatedFunction);
		CopiedFunctions.Add(DuplicatedFunction);
		++CopiedCount;
	}

	// Re-point the function calls inside the copies at the new local copies. Without this the
	// copies would keep referencing the original project paths (Unspecified Function elsewhere).
	for (UMaterialFunction* CopiedFunction : CopiedFunctions)
	{
		bool bChanged = false;
		CopiedFunction->Modify();

		for (const TObjectPtr<UMaterialExpression>& ExpressionPtr : CopiedFunction->GetExpressions())
		{
			UMaterialExpressionMaterialFunctionCall* FunctionCall = Cast<UMaterialExpressionMaterialFunctionCall>(ExpressionPtr.Get());
			if (!FunctionCall)
			{
				continue;
			}

			UMaterialFunctionInterface* CurrentFunction = FunctionCall->MaterialFunction;
			const FString CurrentPath = CurrentFunction ? CurrentFunction->GetOutermost()->GetName() : FString();

			if (UMaterialFunction* const* NewFunction = Remap.Find(CurrentPath))
			{
				FunctionCall->Modify();
				FunctionCall->SetMaterialFunction(*NewFunction);
				FunctionCall->PostEditChange();
				bChanged = true;
			}
			else if (!CurrentFunction)
			{
				// A missing reference (already "Unspecified"): match by asset name against the copies.
				const FString MissingName = FPaths::GetBaseFilename(CurrentPath);
				for (const TPair<FString, UMaterialFunction*>& Pair : Remap)
				{
					if (MissingName.IsEmpty() || FPaths::GetBaseFilename(Pair.Key).Equals(MissingName, ESearchCase::IgnoreCase))
					{
						FunctionCall->Modify();
						FunctionCall->SetMaterialFunction(Pair.Value);
						FunctionCall->PostEditChange();
						bChanged = true;
						break;
					}
				}
			}
		}

		if (bChanged)
		{
			CopiedFunction->PostEditChange();
			UEditorAssetLibrary::SaveAsset(CopiedFunction->GetPathName(), false);
		}
	}

	return CopiedCount;
}

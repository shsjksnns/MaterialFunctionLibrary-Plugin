#include "MaterialFunctionLibraryDependencies.h"

#include "AssetRegistry/IAssetRegistry.h"
#include "AssetToolsModule.h"
#include "EditorAssetLibrary.h"
#include "Materials/MaterialExpressionMaterialFunctionCall.h"
#include "Materials/MaterialFunction.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformFileManager.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"

namespace
{
	// Defined further down; forward declared so the dependency collection can walk real graphs.
	UMaterialFunction* LoadMaterialFunction(const FString& PackageName);
	void WalkFunctionDependencies(UMaterialFunction* Function, TSet<FString>& Visited, TArray<FString>& OutPackages);
	FString FindLibraryPackageByName(const FString& AssetName);
	void RemoveSuffixedDuplicates(const FString& BaseName, const FString& KeepPackage);
	FString GetLibraryFunctionsDir();
}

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

	bool HasAssetNamedUnderRoot(const FString& AssetName, const FString& RootPath)
	{		IAssetRegistry* AssetRegistry = IAssetRegistry::Get();
		if (!AssetRegistry || AssetName.IsEmpty())
		{
			return false;
		}

		FARFilter Filter;
		Filter.PackagePaths.Add(FName(*RootPath));
		Filter.bRecursivePaths = true;
		Filter.ClassPaths.Add(UMaterialFunction::StaticClass()->GetClassPathName());

		TArray<FAssetData> Assets;
		AssetRegistry->GetAssets(Filter, Assets);
		for (const FAssetData& AssetData : Assets)
		{
			if (AssetData.AssetName.ToString().Equals(AssetName, ESearchCase::IgnoreCase))
			{
				return true;
			}
		}
		return false;
	}

	FString MakeUniqueAssetName(const FString& BaseName, const FString& DestinationFolder)
	{
		FString FinalName = BaseName;
		int32 Suffix = 0;
		// Check both the asset registry and the package on disk: after deleting an asset the registry
		// can lag behind, and duplicating onto an existing package silently fails.
		while (UEditorAssetLibrary::DoesAssetExist(DestinationFolder / FinalName)
			|| FPackageName::DoesPackageExist(DestinationFolder / FinalName))
		{
			++Suffix;
			FinalName = FString::Printf(TEXT("%s_%d"), *BaseName, Suffix);
		}
		return FinalName;
	}
}

TArray<FString> MaterialFunctionLibraryDeps::CollectMaterialFunctionDependencies(const TArray<FString>& PackagePaths)
{
	TArray<FString> Result;
	TSet<FString> Visited;
	for (const FString& Path : PackagePaths)
	{
		Visited.Add(Path);
	}

	// Authoritative source: walk the actual function graphs. The asset registry lags behind for
	// freshly saved functions, which is why dependency prompts used to be missing.
	for (const FString& Path : PackagePaths)
	{
		if (UMaterialFunction* Function = LoadMaterialFunction(Path))
		{
			WalkFunctionDependencies(Function, Visited, Result);
		}
	}

	// Registry based dependencies as a complement (covers references the graph walk cannot see yet).
	IAssetRegistry* AssetRegistry = IAssetRegistry::Get();
	if (!AssetRegistry)
	{
		return Result;
	}

	TArray<FString> Queue = PackagePaths;
	while (Queue.Num() > 0)
	{
		const FString Current = Queue.Pop();

		TArray<FAssetDependency> Dependencies;
		AssetRegistry->GetDependencies(FAssetIdentifier(FName(*Current)), Dependencies, UE::AssetRegistry::EDependencyCategory::Package);
		for (const FAssetDependency& Dependency : Dependencies)
		{
			const FString DependencyPackage = Dependency.AssetId.PackageName.ToString();
			if (DependencyPackage.IsEmpty() || Visited.Contains(DependencyPackage))
			{
				continue;
			}
			Visited.Add(DependencyPackage);

			if (IsMaterialFunctionPackage(AssetRegistry, DependencyPackage))
			{
				Result.Add(DependencyPackage);
				Queue.Add(DependencyPackage);
			}
		}
	}

	return Result;
}

bool MaterialFunctionLibraryDeps::LibraryHasAssetNamed(const FString& AssetName)
{
	// The disk is authoritative here: after a delete the asset registry can still report the
	// package, which used to suppress the "add the referenced function too?" prompt.
	TArray<FString> Files;
	FPlatformFileManager::Get().GetPlatformFile().FindFilesRecursively(Files, *GetLibraryFunctionsDir(), TEXT(".uasset"));
	for (const FString& File : Files)
	{
		if (FPaths::GetBaseFilename(File).Equals(AssetName, ESearchCase::IgnoreCase))
		{
			return true;
		}
	}
	return HasAssetNamedUnderRoot(AssetName, TEXT("/MaterialFunctionLibrary"));
}

bool MaterialFunctionLibraryDeps::ProjectHasAssetNamed(const FString& AssetName)
{
	return HasAssetNamedUnderRoot(AssetName, TEXT("/Game"));
}

FString MaterialFunctionLibraryDeps::DescribeAssetNames(const TArray<FString>& PackagePaths)
{
	TArray<FString> Names;
	Names.Reserve(PackagePaths.Num());
	for (const FString& PackagePath : PackagePaths)
	{
		Names.Add(FPaths::GetBaseFilename(PackagePath));
	}
	Names.Sort();
	return FString::Join(Names, TEXT("\n  - "));
}

int32 MaterialFunctionLibraryDeps::CopyExact(const TArray<FString>& PackagePaths, const FString& DestinationFolder)
{
	if (PackagePaths.Num() == 0)
	{
		return 0;
	}

	UEditorAssetLibrary::MakeDirectory(DestinationFolder);
	FAssetToolsModule& AssetToolsModule = FModuleManager::LoadModuleChecked<FAssetToolsModule>(TEXT("AssetTools"));

	TMap<FString, UMaterialFunction*> Remap;
	TArray<UMaterialFunction*> CopiedFunctions;
	int32 CopiedCount = 0;

	for (FString PackageName : PackagePaths)
	{
		// Accept object paths as well as package paths; everything below works on package names.
		PackageName = FPackageName::ObjectPathToPackageName(PackageName);
		if (PackageName.IsEmpty())
		{
			continue;
		}
		// LoadAsset wants an object path; callers pass package paths, so try both forms.
		const FString ObjectPath = PackageName + TEXT(".") + FPaths::GetBaseFilename(PackageName);
		UMaterialFunction* OriginalFunction = Cast<UMaterialFunction>(UEditorAssetLibrary::LoadAsset(PackageName));
		if (!OriginalFunction)
		{
			OriginalFunction = Cast<UMaterialFunction>(UEditorAssetLibrary::LoadAsset(ObjectPath));
		}
		if (!OriginalFunction)
		{
			OriginalFunction = Cast<UMaterialFunction>(LoadObject<UMaterialFunction>(nullptr, *ObjectPath));
		}
		if (!OriginalFunction)
		{
			UE_LOG(LogTemp, Warning, TEXT("[MFLDeps] Could not load %s"), *PackageName);
			continue;
		}

		const FString BaseName = FPaths::GetBaseFilename(PackageName);

		// Numeric test-style names ("323232_1") are folded back to their base ("323232") when the
		// library does not have the base name yet, so repeated copies never pile up suffixes.
		FString EffectiveBaseName = BaseName;
		{
			int32 UnderscoreIndex = INDEX_NONE;
			if (BaseName.FindLastChar(TEXT('_'), UnderscoreIndex) && UnderscoreIndex > 0)
			{
				const FString Prefix = BaseName.Left(UnderscoreIndex);
				const FString Suffix = BaseName.Mid(UnderscoreIndex + 1);
				if (Prefix.IsNumeric() && Suffix.IsNumeric() && FindLibraryPackageByName(Prefix).IsEmpty())
				{
					EffectiveBaseName = Prefix;
				}
			}
		}

		// Reuse an existing library function with the same name instead of piling up "_1/_2" copies.
		const FString ExistingPackage = FindLibraryPackageByName(EffectiveBaseName);
		if (!ExistingPackage.IsEmpty() && ExistingPackage != PackageName)
		{
			if (UMaterialFunction* ExistingFunction = LoadMaterialFunction(ExistingPackage))
			{
				Remap.Add(PackageName, ExistingFunction);
				CopiedFunctions.Add(ExistingFunction);
				++CopiedCount;
				UE_LOG(LogTemp, Log, TEXT("[MFLDeps] Reused existing library function %s for %s"), *ExistingPackage, *PackageName);
				continue;
			}
		}

		// Prefer the plain asset name. Dragging/copying the same function again must not create
		// "_1/_2" copies, so an existing same-named material function in the destination is replaced.
		FString FinalName = EffectiveBaseName;
		const FString DesiredPackage = DestinationFolder / EffectiveBaseName;
		if (DesiredPackage != PackageName
			&& (UEditorAssetLibrary::DoesAssetExist(DesiredPackage) || FPackageName::DoesPackageExist(DesiredPackage)))
		{
			if (UMaterialFunction* ExistingFunction = LoadMaterialFunction(DesiredPackage))
			{
				UE_LOG(LogTemp, Log, TEXT("[MFLDeps] Replacing existing %s"), *DesiredPackage);
				const FString ExistingPath = ExistingFunction->GetPathName();
				UEditorAssetLibrary::DeleteAsset(ExistingPath);

				const FString ExistingFile = FPackageName::LongPackageNameToFilename(
					FPackageName::ObjectPathToPackageName(ExistingPath), FPackageName::GetAssetPackageExtension());
				IFileManager::Get().Delete(*ExistingFile, false, true, true);
			}
			else
			{
				FinalName = MakeUniqueAssetName(EffectiveBaseName, DestinationFolder);
			}
		}
		UE_LOG(LogTemp, Log, TEXT("[MFLDeps] Duplicate source=%s (object %s) -> requestedName=%s"),
			*PackageName, *OriginalFunction->GetName(), *FinalName);
		UMaterialFunction* DuplicatedFunction = Cast<UMaterialFunction>(
			AssetToolsModule.Get().DuplicateAsset(FinalName, DestinationFolder, OriginalFunction));
		if (!DuplicatedFunction)
		{
			// Last resort: force a unique name so a stale registry entry cannot make the copy fail.
			const FString ForcedName = FString::Printf(TEXT("%s_%s"), *FPaths::GetBaseFilename(PackageName), *FGuid::NewGuid().ToString(EGuidFormats::Digits).Left(6));
			DuplicatedFunction = Cast<UMaterialFunction>(
				AssetToolsModule.Get().DuplicateAsset(ForcedName, DestinationFolder, OriginalFunction));
		}
		if (!DuplicatedFunction)
		{
			UE_LOG(LogTemp, Warning, TEXT("[MFLDeps] DuplicateAsset failed for %s"), *PackageName);
			continue;
		}

		Remap.Add(PackageName, DuplicatedFunction);

		// Save and verify the package really exists on disk before reporting success.
		UEditorAssetLibrary::SaveAsset(DuplicatedFunction->GetPathName(), false);
		const FString NewPackageName = FPackageName::ObjectPathToPackageName(DuplicatedFunction->GetPathName());
		const FString PackageFile = FPackageName::LongPackageNameToFilename(NewPackageName, FPackageName::GetAssetPackageExtension());
		const bool bOnDisk = FPaths::FileExists(PackageFile);
		UE_LOG(LogTemp, Log, TEXT("[MFLDeps] Copied %s -> %s (onDisk=%d)"), *PackageName, *NewPackageName, bOnDisk ? 1 : 0);
		if (!bOnDisk)
		{
			// Duplicate happened in memory only: undo it so the caller does not count a phantom copy.
			UEditorAssetLibrary::DeleteAsset(DuplicatedFunction->GetPathName());
			Remap.Remove(PackageName);
			continue;
		}

		CopiedFunctions.Add(DuplicatedFunction);
		++CopiedCount;

		// Remove stale "_1/_2" leftovers of the same function so the library stays tidy.
		RemoveSuffixedDuplicates(EffectiveBaseName, NewPackageName);
	}

	// Re-point the function calls inside the copies at the new copies, so nested functions resolve.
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
		}

		if (bChanged)
		{
			CopiedFunction->PostEditChange();
			UEditorAssetLibrary::SaveAsset(CopiedFunction->GetPathName(), false);
		}
	}

	// Release the temporary objects right away so other editors are not blocked from deleting.
	CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);

	return CopiedCount;
}

namespace
{
	FString GetLibraryFunctionsDir()
	{
		const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("MaterialFunctionLibrary"));
		const FString ContentDir = Plugin.IsValid()
			? Plugin->GetContentDir()
			: (FPaths::EnginePluginsDir() / TEXT("MaterialFunctionLibrary/Content"));
		return ContentDir / TEXT("Functions");
	}

	bool MatchesAssetName(const FString& FileBaseName, const FString& Name)
	{
		if (FileBaseName.Equals(Name, ESearchCase::IgnoreCase))
		{
			return true;
		}
		if (FileBaseName.StartsWith(Name + TEXT("_"), ESearchCase::IgnoreCase))
		{
			return FileBaseName.Mid(Name.Len() + 1).IsNumeric();
		}
		return false;
	}

	/** Loads a material function from a package path (tries package path and object path). */
	UMaterialFunction* LoadMaterialFunction(const FString& PackageName)
	{
		const FString ObjectPath = PackageName + TEXT(".") + FPaths::GetBaseFilename(PackageName);
		UMaterialFunction* Function = Cast<UMaterialFunction>(UEditorAssetLibrary::LoadAsset(PackageName));
		if (!Function)
		{
			Function = Cast<UMaterialFunction>(UEditorAssetLibrary::LoadAsset(ObjectPath));
		}
		if (!Function)
		{
			Function = Cast<UMaterialFunction>(LoadObject<UMaterialFunction>(nullptr, *ObjectPath));
		}
		return Function;
	}

	/** Walks the function graph and collects the material functions it actually calls. */
	void WalkFunctionDependencies(UMaterialFunction* Function, TSet<FString>& Visited, TArray<FString>& OutPackages)
	{
		if (!Function)
		{
			return;
		}
		const int32 ExpressionCount = Function->GetExpressions().Num();
		UE_LOG(LogTemp, Log, TEXT("[MFLDeps] Walk %s: %d expression(s)"), *Function->GetName(), ExpressionCount);
		for (const TObjectPtr<UMaterialExpression>& ExpressionPtr : Function->GetExpressions())
		{
			UMaterialExpressionMaterialFunctionCall* FunctionCall = Cast<UMaterialExpressionMaterialFunctionCall>(ExpressionPtr.Get());
			if (!FunctionCall)
			{
				continue;
			}
			UMaterialFunction* CalledFunction = Cast<UMaterialFunction>(FunctionCall->MaterialFunction);
			if (!CalledFunction)
			{
				UE_LOG(LogTemp, Warning, TEXT("[MFLDeps] Walk %s: function call without a resolvable material function"), *Function->GetName());
				continue;
			}
			const FString CalledPackage = CalledFunction->GetOutermost()->GetName();
			if (Visited.Contains(CalledPackage))
			{
				continue;
			}
			Visited.Add(CalledPackage);
			OutPackages.Add(CalledPackage);
			WalkFunctionDependencies(CalledFunction, Visited, OutPackages);
		}
	}

	/** Finds a library package by its asset name (any sub folder). */
	FString FindLibraryPackageByName(const FString& AssetName)
	{
		const FString FunctionsDir = GetLibraryFunctionsDir();
		TArray<FString> Files;
		FPlatformFileManager::Get().GetPlatformFile().FindFilesRecursively(Files, *FunctionsDir, TEXT(".uasset"));
		for (const FString& File : Files)
		{
			if (!FPaths::GetBaseFilename(File).Equals(AssetName, ESearchCase::IgnoreCase))
			{
				continue;
			}
			FString Relative = File.Mid(FunctionsDir.Len());
			Relative.ReplaceInline(TEXT("\\"), TEXT("/"));
			if (Relative.StartsWith(TEXT("/")))
			{
				Relative.RightChopInline(1);
			}
			Relative.RemoveFromEnd(TEXT(".uasset"));
			return FString(TEXT("/MaterialFunctionLibrary/Functions/")) + Relative;
		}
		return FString();
	}

	/** Removes stale "_1/_2/..." duplicates of a name, keeping the given package. */
	void RemoveSuffixedDuplicates(const FString& BaseName, const FString& KeepPackage)
	{
		const FString FunctionsDir = GetLibraryFunctionsDir();
		TArray<FString> Files;
		FPlatformFileManager::Get().GetPlatformFile().FindFilesRecursively(Files, *FunctionsDir, TEXT(".uasset"));
		for (const FString& File : Files)
		{
			const FString FileBaseName = FPaths::GetBaseFilename(File);
			if (FileBaseName.Equals(BaseName, ESearchCase::IgnoreCase)
				|| !FileBaseName.StartsWith(BaseName + TEXT("_"), ESearchCase::IgnoreCase)
				|| !FileBaseName.Mid(BaseName.Len() + 1).IsNumeric())
			{
				continue;
			}

			FString Relative = File.Mid(FunctionsDir.Len());
			Relative.ReplaceInline(TEXT("\\"), TEXT("/"));
			if (Relative.StartsWith(TEXT("/")))
			{
				Relative.RightChopInline(1);
			}
			Relative.RemoveFromEnd(TEXT(".uasset"));
			const FString PackagePath = FString(TEXT("/MaterialFunctionLibrary/Functions/")) + Relative;
			if (PackagePath == KeepPackage)
			{
				continue;
			}

			UEditorAssetLibrary::DeleteAsset(PackagePath);
			IFileManager::Get().Delete(*File, false, true, true);
			UE_LOG(LogTemp, Log, TEXT("[MFLDeps] Removed stale duplicate %s"), *PackagePath);
		}
	}
}

int32 MaterialFunctionLibraryDeps::DeleteLibraryAssetsByAssetName(const TArray<FString>& AssetNames)
{
	const FString FunctionsDir = GetLibraryFunctionsDir();
	TArray<FString> Files;
	FPlatformFileManager::Get().GetPlatformFile().FindFilesRecursively(Files, *FunctionsDir, TEXT(".uasset"));

	// Unload deleted packages first, otherwise the editor keeps the file mapped and the delete fails.
	CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);

	int32 DeletedCount = 0;
	for (const FString& File : Files)
	{
		const FString BaseName = FPaths::GetBaseFilename(File);
		bool bMatches = false;
		for (const FString& Name : AssetNames)
		{
			if (MatchesAssetName(BaseName, Name))
			{
				bMatches = true;
				break;
			}
		}
		if (!bMatches)
		{
			continue;
		}

		// Ask the editor to remove the package first (releases the file), then force-delete the file so
		// a stale registry entry can never leave the asset behind.
		FString Relative = File.Mid(FunctionsDir.Len());
		Relative.ReplaceInline(TEXT("\\"), TEXT("/"));
		if (Relative.StartsWith(TEXT("/")))
		{
			Relative.RightChopInline(1);
		}
		Relative.RemoveFromEnd(TEXT(".uasset"));
		const FString PackagePath = FString(TEXT("/MaterialFunctionLibrary/Functions/")) + Relative;

		UEditorAssetLibrary::DeleteAsset(PackagePath);

		// Retry once after a garbage collection: a mapped package can briefly hold the file open.
		bool bDeletedByFileManager = IFileManager::Get().Delete(*File, false, true, true);
		if (IFileManager::Get().FileExists(*File))
		{
			CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
			bDeletedByFileManager |= IFileManager::Get().Delete(*File, false, true, true);
		}
		const bool bRemoved = !IFileManager::Get().FileExists(*File);
		UE_LOG(LogTemp, Log, TEXT("[MFLDeps] Delete attempt %s: fileManager=%d removed=%d"),
			*PackagePath, bDeletedByFileManager ? 1 : 0, bRemoved ? 1 : 0);

		if (bRemoved)
		{
			++DeletedCount;
			UE_LOG(LogTemp, Log, TEXT("[MFLDeps] Deleted library asset %s (package %s)"), *File, *PackagePath);
		}
		else
		{
			UE_LOG(LogTemp, Warning, TEXT("[MFLDeps] Could not delete %s (file locked by another process)"), *File);
		}
	}

	// Refresh the registry so the Content Browser (Engine/Plugins/MaterialFunctionLibrary) drops the
	// deleted assets immediately instead of showing stale entries.
	if (IAssetRegistry* AssetRegistry = IAssetRegistry::Get())
	{
		AssetRegistry->ScanPathsSynchronous({ TEXT("/MaterialFunctionLibrary") }, /*bForceRescan=*/true);
	}

	return DeletedCount;
}

int32 MaterialFunctionLibraryDeps::DeleteLibraryFunctionWithUnusedDependencies(const FString& AssetName)
{
	const FString LibraryPackage = FindLibraryPackageByName(AssetName);
	if (LibraryPackage.IsEmpty())
	{
		return 0;
	}

	const TArray<FString> Dependencies = CollectMaterialFunctionDependencies({ LibraryPackage });
	int32 RemovedCount = DeleteLibraryAssetsByAssetName({ AssetName });

	for (const FString& Dependency : Dependencies)
	{
		const FString DependencyName = FPaths::GetBaseFilename(Dependency);
		if (FindLibraryPackageByName(DependencyName).IsEmpty())
		{
			continue;
		}

		bool bStillUsed = false;
		for (const FString& Referencer : CollectExternalReferencers({ DependencyName }))
		{
			if (Referencer.Contains(TEXT("/MaterialFunctionLibrary")))
			{
				// Another library function still calls it.
				if (!Referencer.Contains(AssetName))
				{
					bStillUsed = true;
					break;
				}
			}
			else
			{
				// A project asset references it directly.
				bStillUsed = true;
				break;
			}
		}

		if (!bStillUsed)
		{
			RemovedCount += DeleteLibraryAssetsByAssetName({ DependencyName });
			UE_LOG(LogTemp, Log, TEXT("[MFLDeps] Removed unused dependency %s of %s"), *DependencyName, *AssetName);
		}
	}

	return RemovedCount;
}

int32 MaterialFunctionLibraryDeps::CountLibraryFunctionFiles()
{
	TArray<FString> Files;
	FPlatformFileManager::Get().GetPlatformFile().FindFilesRecursively(Files, *GetLibraryFunctionsDir(), TEXT(".uasset"));
	return Files.Num();
}

TArray<FString> MaterialFunctionLibraryDeps::CollectExternalReferencers(const TArray<FString>& AssetNames)
{
	TArray<FString> Result;
	IAssetRegistry* AssetRegistry = IAssetRegistry::Get();
	if (!AssetRegistry)
	{
		return Result;
	}

	const FString FunctionsDir = GetLibraryFunctionsDir();
	TArray<FString> Files;
	FPlatformFileManager::Get().GetPlatformFile().FindFilesRecursively(Files, *FunctionsDir, TEXT(".uasset"));

	for (const FString& File : Files)
	{
		const FString BaseName = FPaths::GetBaseFilename(File);
		bool bMatches = false;
		for (const FString& Name : AssetNames)
		{
			if (MatchesAssetName(BaseName, Name))
			{
				bMatches = true;
				break;
			}
		}
		if (!bMatches)
		{
			continue;
		}

		FString Relative = File.Mid(FunctionsDir.Len());
		Relative.ReplaceInline(TEXT("\\"), TEXT("/"));
		if (Relative.StartsWith(TEXT("/")))
		{
			Relative.RightChopInline(1);
		}
		Relative.RemoveFromEnd(TEXT(".uasset"));
		const FString PackagePath = FString(TEXT("/MaterialFunctionLibrary/Functions/")) + Relative;

		TArray<FAssetIdentifier> Referencers;
		AssetRegistry->GetReferencers(FAssetIdentifier(FName(*PackagePath)), Referencers, UE::AssetRegistry::EDependencyCategory::Package);
		for (const FAssetIdentifier& Referencer : Referencers)
		{
			const FString ReferencerName = Referencer.PackageName.ToString();
			if ((ReferencerName.StartsWith(TEXT("/Game")) || ReferencerName.StartsWith(TEXT("/MaterialFunctionLibrary")))
				&& ReferencerName != PackagePath)
			{
				Result.AddUnique(ReferencerName);
			}
		}
	}

	return Result;
}

TArray<FString> MaterialFunctionLibraryDeps::FindProjectMaterialFunctionsNamed(const TArray<FString>& AssetNames)
{
	TArray<FString> Result;
	IAssetRegistry* AssetRegistry = IAssetRegistry::Get();
	if (!AssetRegistry)
	{
		return Result;
	}

	FARFilter Filter;
	Filter.PackagePaths.Add(FName(TEXT("/Game")));
	Filter.bRecursivePaths = true;
	Filter.ClassPaths.Add(UMaterialFunction::StaticClass()->GetClassPathName());

	TArray<FAssetData> Assets;
	AssetRegistry->GetAssets(Filter, Assets);
	for (const FAssetData& AssetData : Assets)
	{
		const FString AssetName = AssetData.AssetName.ToString();
		for (const FString& Wanted : AssetNames)
		{
			if (AssetName.Equals(Wanted, ESearchCase::IgnoreCase))
			{
				Result.AddUnique(AssetData.PackageName.ToString());
				break;
			}
		}
	}
	return Result;
}

#pragma once

#include "CoreMinimal.h"

/**
 * Helpers for copying material functions together with the material functions they call.
 *
 * A MaterialFunctionCall expression stores an absolute package path (for example
 * /Game/OldProject/MF_Foo). Copying a function without the functions it calls leaves the call
 * pointing at a package that does not exist in the destination project, which shows up as
 * "Unspecified Function". These helpers gather the dependency set, copy it and re-point the
 * calls inside the copies at the new packages.
 */
namespace MaterialFunctionLibraryDeps
{
	/** Recursively collects the material-function packages referenced by the given assets. */
	TArray<FString> CollectMaterialFunctionDependencies(const TArray<FString>& PackagePaths);

	/** True when the library plugin already contains a material function with this asset name. */
	bool LibraryHasAssetNamed(const FString& AssetName);

	/** True when the current project (/Game) already contains a material function with this asset name. */
	bool ProjectHasAssetNamed(const FString& AssetName);

	/** Human readable list of asset names for a prompt. */
	FString DescribeAssetNames(const TArray<FString>& PackagePaths);

	/**
	 * Copies exactly the given material functions into DestinationFolder (no implicit dependency
	 * recursion) and re-points the function calls between the copies at the new packages.
	 * Returns the number of assets that were copied.
	 */
	int32 CopyExact(const TArray<FString>& PackagePaths, const FString& DestinationFolder);

	/**
	 * Deletes library material functions by displayed name, including every suffixed duplicate
	 * (A, A_1, A_2 ...) and the package files on disk. Returns how many were removed.
	 */
	int32 DeleteLibraryAssetsByAssetName(const TArray<FString>& AssetNames);

	/**
	 * Deletes a library function and, afterwards, every library dependency that it brought in and
	 * that no other library function or project asset references any more. Returns removed count.
	 */
	int32 DeleteLibraryFunctionWithUnusedDependencies(const FString& AssetName);

	/** Number of .uasset files currently inside the library Functions folder. */
	int32 CountLibraryFunctionFiles();

	/**
	 * Finds projects assets (not library) that reference library material functions with the given
	 * displayed names. Used to warn before deleting something another project still uses.
	 */
	TArray<FString> CollectExternalReferencers(const TArray<FString>& AssetNames);

	/** Finds project (/Game) material function package paths by displayed asset name. */
	TArray<FString> FindProjectMaterialFunctionsNamed(const TArray<FString>& AssetNames);
}

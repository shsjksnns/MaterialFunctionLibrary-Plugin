#pragma once

#include "CoreMinimal.h"

/**
 * Helpers that copy material functions together with the material functions they call.
 *
 * A MaterialFunctionCall expression stores an absolute package path (for example
 * /Game/OldProject/MF_Foo). Copying only the outer function into another project therefore
 * leaves the call pointing at a package that does not exist there, which shows up as
 * "Unspecified Function". These helpers gather the dependency closure, copy every function
 * into the destination folder and re-point the calls inside the copies at the new packages.
 */
namespace MaterialFunctionLibraryDeps
{
	/**
	 * Copies the given material functions plus their material-function dependencies into
	 * DestinationFolder and re-targets the function calls inside the copies.
	 *
	 * @param SourceAssetPaths      Package paths (/Game/... or /MaterialFunctionLibrary/...) to copy.
	 * @param DestinationFolder     Content folder that receives the copies.
	 * @param bLibraryDependenciesOnly When true only dependencies that live in the library are copied
	 *                                 (used when exporting to a project); when false every material
	 *                                 function dependency is copied (used when importing into the library).
	 * @return Number of assets that were copied.
	 */
	int32 CopyWithDependencies(const TArray<FString>& SourceAssetPaths, const FString& DestinationFolder, bool bLibraryDependenciesOnly);
}

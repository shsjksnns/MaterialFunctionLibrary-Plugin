#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleInterface.h"

class FSlateStyleSet;

/**
 * Editor module for the Material Function Library UI plugin.
 * Adds a toolbar button to the level editor that opens a panel listing the
 * material functions stored in the engine-level MaterialFunctionLibrary content plugin.
 */
class FMaterialFunctionLibraryUIModule : public IModuleInterface
{
public:
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

private:
	void RegisterMenus();
	void OpenLibraryWindow();

	TSharedPtr<FSlateStyleSet> StyleSet;
};

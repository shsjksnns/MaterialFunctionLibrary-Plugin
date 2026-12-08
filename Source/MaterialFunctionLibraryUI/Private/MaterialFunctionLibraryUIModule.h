#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleInterface.h"

class FSlateStyleSet;
class SDockTab;
class FSpawnTabArgs;

/**
 * Editor module for the Material Function Library UI plugin.
 * Registers a dock tab inside the level editor that lists the material functions stored in the
 * engine-level MaterialFunctionLibrary content plugin, and a toolbar button that opens the tab.
 */
class FMaterialFunctionLibraryUIModule : public IModuleInterface
{
public:
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

private:
	void RegisterMenus();
	void OpenLibraryWindow();
	TSharedRef<SDockTab> SpawnLibraryTab(const FSpawnTabArgs& Args);

	TSharedPtr<FSlateStyleSet> StyleSet;
};

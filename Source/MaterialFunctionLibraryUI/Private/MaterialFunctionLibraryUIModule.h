#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleInterface.h"

class FSlateStyleSet;
class SWindow;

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
	void HandleLibraryWindowClosed(const TSharedRef<SWindow>& ClosedWindow);

	/** The one panel window; reused on every toolbar click so it never goes behind the editor. */
	TWeakPtr<SWindow> LibraryWindow;

	TSharedPtr<FSlateStyleSet> StyleSet;
};

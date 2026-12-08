using UnrealBuildTool;

public class MaterialFunctionLibraryUI : ModuleRules
{
	public MaterialFunctionLibraryUI(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"UnrealEd",
			"Slate",
			"SlateCore",
			"InputCore",
			"ToolMenus",
			"AssetRegistry",
			"AssetTools",
			"ContentBrowser",
			"ContentBrowserData",
			"Projects",
			"EditorStyle",
			"EditorScriptingUtilities"
		});

		PrivateDependencyModuleNames.AddRange(new string[] { });
	}
}

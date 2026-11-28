using UnrealBuildTool;

public class UMG2XML2UMGEditor : ModuleRules
{
	public UMG2XML2UMGEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"UMG2XML2UMG",
		});

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"CoreUObject",
			"Engine",
			"UMG",
			"Slate",
			"SlateCore",
			"UnrealEd",
			"ToolMenus",
			"UMGEditor",
			"Kismet",
			"AssetTools",
			"DesktopPlatform",
			"LevelEditor",
			"ApplicationCore",
			"XmlParser",
			"BlueprintGraph",
		});
	}
}

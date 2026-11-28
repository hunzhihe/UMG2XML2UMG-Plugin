using UnrealBuildTool;

public class UMG2XML2UMG : ModuleRules
{
	public UMG2XML2UMG(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"UMG",
			"Slate",
			"SlateCore",
			"XmlParser",
			"DeveloperSettings",
		});
	}
}

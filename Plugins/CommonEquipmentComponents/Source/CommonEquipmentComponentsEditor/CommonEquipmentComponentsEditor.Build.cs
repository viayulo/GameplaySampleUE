using UnrealBuildTool;

public class CommonEquipmentComponentsEditor : ModuleRules
{
	public CommonEquipmentComponentsEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PrivateDependencyModuleNames.AddRange([
			"AssetDefinition",
			"AssetTools",
			"CommonEquipmentComponents",
			"Core",
			"CoreUObject",
			"Engine",
			"GameplayModularEquipment",
			"GameplayModularEquipmentEditor",
			"GameplayTags",
			"InputCore",
			"Projects",
			"PropertyEditor",
			"Slate",
			"SlateCore",
			"ToolMenus",
			"UnrealEd"
		]);
	}
}

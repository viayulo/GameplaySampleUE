using UnrealBuildTool;

public class GameplayModularEquipmentEditor : ModuleRules
{
	public GameplayModularEquipmentEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange([
			"AssetDefinition",
			"AssetTools",
			"Core",
			"CoreUObject",
			"Engine",
			"GameplayModularEquipment",
			"UnrealEd"
		]);

		PrivateDependencyModuleNames.AddRange([
			"GameplayTags",
			"InputCore",
			"Projects",
			"PropertyEditor",
			"Slate",
			"SlateCore"
		]);

		SetupGameplayDebuggerSupport(Target);
	}
}

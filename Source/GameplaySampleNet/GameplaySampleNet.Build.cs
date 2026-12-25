using UnrealBuildTool;

public class GameplaySampleNet : ModuleRules
{
	public GameplaySampleNet(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PrivateDependencyModuleNames.AddRange([
			"Core",
			"CoreUObject",
			"Engine",
			"NetCore",
			"UnrealEd",
			"UMG",
			"InputCore",
			"ApplicationCore",
			"AssetRegistry",
			"CQTest",
			"GameplayTags",
			"GameplayAbilities",
			"GameplayCameras",
			"AIModule",
			"StateTreeModule",
			"StateTreeEditorModule",
			"PropertyBindingUtils",
			"GameplayStateTreeModule",
			"CommonEquipmentAI",
			"GameplayTasks",
			"GameplayModularEquipment",
			"GameplayModularEquipmentGAS",
			"GameplayModularEquipmentXR",
			"CommonEquipmentComponents",
			"CommonEquipmentUI",
			"CommonEquipmentProjectile",
			"CommonEquipmentProjectileGAS",
			"GameplayMassProjectile",
			"GameplayMassProjectileGAS",
			"MassCore",
			"MassEntity",
			"MassSpawner"
		]);
		SetupIrisSupport(Target);
	}
}

using UnrealBuildTool;

public class CommonEquipmentProjectileGAS : ModuleRules
{
	public CommonEquipmentProjectileGAS(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange([
			"Core",
			"CoreUObject",
			"Engine",
			"GameplayTags",
			"GameplayModularEquipment",
			"CommonEquipmentComponents",
			"GameplayMassProjectile",
			"MassCore",
			"MassEntity",
			"MassSpawner",
			"PhysicsCore",
			"CommonEquipmentProjectile",
			"GameplayModularEquipmentGAS",
			"GameplayMassProjectileGAS",
			"GameplayAbilities",
			"GameplayTasks"
		]);
	}
}

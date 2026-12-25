using UnrealBuildTool;

public class CommonEquipmentProjectile : ModuleRules
{
	public CommonEquipmentProjectile(ReadOnlyTargetRules Target) : base(Target)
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
			"PhysicsCore"
		]);
	}
}

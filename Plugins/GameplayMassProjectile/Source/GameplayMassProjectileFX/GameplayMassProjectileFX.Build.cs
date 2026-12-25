using UnrealBuildTool;

public class GameplayMassProjectileFX : ModuleRules
{
	public GameplayMassProjectileFX(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange([
			"Core",
			"CoreUObject",
			"Engine",
			"GameplayMassProjectile",
			"MassCommon",
			"MassEntity",
			"MassSimulation",
			"MassSpawner",
			"Niagara",
			"PhysicsCore"
		]);

		PrivateDependencyModuleNames.AddRange([
			"GameplayTags",
			"MassCore"
		]);
	}
}

using UnrealBuildTool;

public class GameplayMassProjectileGAS : ModuleRules
{
	public GameplayMassProjectileGAS(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange([
			"Core",
			"CoreUObject",
			"Engine",
			"GameplayAbilities",
			"GameplayTags",
			"GameplayMassProjectile",
			"MassCore",
			"MassEntity",
			"MassSpawner"
		]);

		PrivateDependencyModuleNames.AddRange([]);
	}
}

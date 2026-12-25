using UnrealBuildTool;

public class GameplayMassProjectile : ModuleRules
{
	public GameplayMassProjectile(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange([
			"Core",
			"CoreUObject",
			"Engine",
			"MassCore",
			"MassEntity",
			"MassCommon",
			"MassSpawner",
			"MassSimulation",
			"PhysicsCore",
			"GameplayTags",
			"NetCore",
			"DeveloperSettings"
		]);

		PrivateDependencyModuleNames.AddRange(["RenderCore"]);

		SetupGameplayDebuggerSupport(Target);
		SetupIrisSupport(Target);
	}
}

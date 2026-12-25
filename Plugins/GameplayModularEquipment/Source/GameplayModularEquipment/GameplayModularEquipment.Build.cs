using UnrealBuildTool;

public class GameplayModularEquipment : ModuleRules
{
	public GameplayModularEquipment(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"GameplayTags",
			"NetCore",
			"DeveloperSettings"
		});

		PrivateDependencyModuleNames.AddRange(new string[] { });

		SetupGameplayDebuggerSupport(Target);
		SetupIrisSupport(Target);
	}
}

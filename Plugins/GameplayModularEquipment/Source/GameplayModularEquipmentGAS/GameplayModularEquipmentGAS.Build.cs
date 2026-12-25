using UnrealBuildTool;

public class GameplayModularEquipmentGAS : ModuleRules
{
	public GameplayModularEquipmentGAS(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"GameplayModularEquipment",
			"GameplayAbilities",
			"GameplayTasks",
			"GameplayTags",
			"NetCore"
		});

		PrivateDependencyModuleNames.AddRange(new string[] { });

		SetupGameplayDebuggerSupport(Target);
		SetupIrisSupport(Target);
	}
}

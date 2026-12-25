using UnrealBuildTool;

public class CommonEquipmentComponents : ModuleRules
{
	public CommonEquipmentComponents(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"GameplayTags",
			"EnhancedInput",
			"GameplayModularEquipment"
		});

		PrivateDependencyModuleNames.Add("NetCore");

		SetupGameplayDebuggerSupport(Target);
	}
}

using UnrealBuildTool;

public class CommonEquipmentUI : ModuleRules
{
	public CommonEquipmentUI(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"GameplayTags",
			"UMG",
			"Slate",
			"SlateCore",
			"FieldNotification",
			"ModelViewViewModel",
			"GameplayModularEquipment",
			"CommonEquipmentComponents"
		});

		PrivateDependencyModuleNames.AddRange(new string[] { });

		SetupGameplayDebuggerSupport(Target);
	}
}

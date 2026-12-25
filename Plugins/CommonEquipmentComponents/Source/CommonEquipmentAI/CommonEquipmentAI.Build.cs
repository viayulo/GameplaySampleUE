using UnrealBuildTool;

public class CommonEquipmentAI : ModuleRules
{
	public CommonEquipmentAI(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange([
			"Core", "CoreUObject", "Engine", "GameplayTags", "AIModule",
			"StateTreeModule", "GameplayStateTreeModule", "GameplayModularEquipment"
		]);
		if (Target.bBuildEditor)
		{
			PrivateDependencyModuleNames.AddRange(["StateTreeEditorModule", "PropertyBindingUtils"]);
		}
	}
}

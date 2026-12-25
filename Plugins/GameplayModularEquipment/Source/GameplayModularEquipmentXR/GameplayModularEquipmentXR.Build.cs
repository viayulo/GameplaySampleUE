using UnrealBuildTool;

public class GameplayModularEquipmentXR : ModuleRules
{
	public GameplayModularEquipmentXR(ReadOnlyTargetRules target) : base(target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(["Core", "CoreUObject", "Engine", "GameplayTags", "GameplayModularEquipment"]);
	}
}

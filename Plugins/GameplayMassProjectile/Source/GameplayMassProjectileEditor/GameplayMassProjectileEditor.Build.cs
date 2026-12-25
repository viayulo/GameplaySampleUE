using UnrealBuildTool;

public class GameplayMassProjectileEditor : ModuleRules
{
	public GameplayMassProjectileEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange([
			"Core",
			"CoreUObject",
			"Engine",
			"GameplayMassProjectile",
			"GameplayMassProjectileFX",
			"MassCore",
			"MassEntity",
			"MassEntityEditor",
			"MassSpawner",
			"DataValidation",
			"UnrealEd"
		]);

		PrivateDependencyModuleNames.AddRange([
			"AssetDefinition",
			"AssetRegistry",
			"AssetTools",
			"Niagara",
			"NiagaraEditor",
			"Projects",
			"Slate",
			"SlateCore"
		]);
	}
}

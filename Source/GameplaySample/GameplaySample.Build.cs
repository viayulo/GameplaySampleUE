// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class GameplaySample : ModuleRules
{
	public GameplaySample(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(["Core", "CoreUObject", "Engine", "InputCore", "EnhancedInput"]);

		PrivateDependencyModuleNames.AddRange([
			"AsyncMessageSystem",
			"PhysicsCore",
			"GameplayAbilities",
			"GameplayCameras",
			"GameplayTags",
			"GameplayModularEquipment",
			"CommonEquipmentComponents",
			"CommonEquipmentProjectile",
			"CommonEquipmentUI",
			"MassCore",
			"MassSpawner",
			"GameplayMassProjectile"
		]);
	}
}

#pragma once

#include "CoreTypes.h"

#if WITH_GAMEPLAY_DEBUGGER

#include "Containers/UnrealString.h"
#include "GameplayDebuggerCategory.h"
#include "Templates/SharedPointer.h"

class AActor;
class APlayerController;
class FArchive;

/**
 * Gameplay Debugger category ("MassProjectile") displaying active projectile metrics and lag compensation state.
 */
class FGameplayDebuggerCategory_MassProjectile final : public FGameplayDebuggerCategory
{
public:
	FGameplayDebuggerCategory_MassProjectile();

	[[nodiscard]] static TSharedRef<FGameplayDebuggerCategory> MakeInstance();

	virtual void CollectData(APlayerController* OwnerPC, AActor* DebugActor) override;
	virtual void DrawData(APlayerController* OwnerPC, FGameplayDebuggerCanvasContext& CanvasContext) override;

protected:
	struct FRepData
	{
		int32 ActiveContexts{0};
		int32 LagCompActors{0};
		double SimTimeMs{0.0};
		double GtTimeMs{0.0};
		FString NetModeName;
		FString DebugActorHitboxInfo;

		void Serialize(FArchive& Ar);
	};

	FRepData DataPack;
};

#endif // WITH_GAMEPLAY_DEBUGGER

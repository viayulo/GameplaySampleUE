#pragma once

#include "EquipmentReloadEvents.h"
#include "EquipmentTypes.h"
#include "Kismet/BlueprintFunctionLibrary.h"

#include "EquipmentReloadBlueprintLibrary.generated.h"

#define UE_API GAMEPLAYMODULAREQUIPMENT_API

class UAnimSequenceBase;
class UAnimMontage;
class USkeletalMeshComponent;

UCLASS(MinimalAPI)
class UEquipmentReloadBlueprintLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintPure, Category = "Equipment|Reload")
	[[nodiscard]] static bool ShouldHoldReloadPose(const FEquipmentReloadEventPayload& Payload)
	{
		return Payload.bIsReloading && !Payload.bHistorical && !Payload.bSuppressPlayback
			&& Payload.bWaitingForReloadInteraction && !Payload.bHasReloadTimer;
	}

	UFUNCTION(BlueprintPure, Category = "Equipment|Reload")
	[[nodiscard]] static UE_API bool TryGetReloadEventPayload(const FEquipmentEvent& Event, FEquipmentReloadEventPayload& OutPayload);

	UFUNCTION(BlueprintPure, Category = "Equipment|Reload")
	[[nodiscard]] static UE_API float ComputeReloadStagePlayRate(float AnimLength, float EffectiveStageDuration, float MinDuration = 0.01f, float MaxPlayRate = 10.0f);

	UFUNCTION(BlueprintPure, Category = "Equipment|Reload")
	[[nodiscard]] static UE_API float ComputeAnimSequenceReloadPlayRate(const UAnimSequenceBase* Asset, const FEquipmentReloadEventPayload& Payload,
		float MinDuration = 0.01f, float MaxPlayRate = 10.0f);

	UFUNCTION(BlueprintPure, Category = "Equipment|Reload")
	[[nodiscard]] static UE_API float ComputeMontageSectionReloadPlayRate(const UAnimMontage* Montage, FName SectionName,
		const FEquipmentReloadEventPayload& Payload, float MinDuration = 0.01f, float MaxPlayRate = 10.0f);

	UFUNCTION(BlueprintCallable, Category = "Equipment|Reload")
	[[nodiscard]] static UE_API bool PlayReloadStageAnimationOnMesh(USkeletalMeshComponent* Mesh, UAnimSequenceBase* Asset,
		const FEquipmentReloadEventPayload& Payload, float MinDuration = 0.01f, float MaxPlayRate = 10.0f);
};

#undef UE_API

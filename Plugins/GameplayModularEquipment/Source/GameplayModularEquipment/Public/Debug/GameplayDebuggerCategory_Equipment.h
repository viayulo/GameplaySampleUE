#pragma once

#if WITH_GAMEPLAY_DEBUGGER

#include "EquipmentTypes.h"
#include "GameplayDebuggerCategory.h"
#include "GameplayTagContainer.h"

#define UE_API GAMEPLAYMODULAREQUIPMENT_API

class AActor;
class APlayerController;
class UEquipmentManagerComponent;

/** Options controlling debug data collection and truncation. */
struct FEquipmentDebugOptions
{
	bool bShowComponentDetails{ false };
	int32 SlotFilterIndex{ INDEX_NONE };
	int32 MaxComponentInfoChars{ 512 };
};

/** Debug snapshot for one component on an equipped/slotted instance. */
struct FEquipmentComponentDebugData
{
	int32 ComponentIndex{ INDEX_NONE };
	FString ComponentStructName;
	FString GlobalSystemClassName;
	int32 GlobalSystemPriority{ 0 };
	bool bHasGlobalSystem{ false };
	bool bRequiresGlobalSystem{ true };
	FString RepStateTypeName;
	FString LocalStateTypeName;
	FString ComponentInfo;

	void Serialize(FArchive& Ar);
};

/** Debug snapshot for one configured slot. */
struct FEquipmentSlotDebugData
{
	FGameplayTag SlotTag;
	EEquipmentSlotActivation ActivationState{ EEquipmentSlotActivation::Empty };
	bool bHasInstance{ false };
	bool bReadinessGateOpen{ false };
	EEquipmentReadinessState ReadinessState{ EEquipmentReadinessState::WaitingForInstance };
	FString DefinitionName;
	FString DefinitionPrimaryAssetId;
	FString InstanceName;
	FString ActiveWieldingPoint;
	FString HolsterPoint;
	FString AdditionalOccupiedPoints;
	float TransitionElapsed{ 0.0f };
	float TransitionDuration{ 0.0f };
	bool bReadyForUse{ false };
	FString PrimaryVisualActorName;
	FString SourceObjectName;
	uint16 PredictedRequestId{ 0 };
	TArray<FEquipmentComponentDebugData> Components;

	void Serialize(FArchive& Ar);
};

/** Replicated/collected payload for both Server and Local Gameplay Debugger views. */
struct FEquipmentDebugRepData
{
	bool bHasManager{ false };
	FString MissingManagerActorName;
	TArray<FString> HeaderLines;
	TArray<FEquipmentSlotDebugData> Slots;
	bool bShowComponentDetails{ false };
	int32 SlotFilterIndex{ INDEX_NONE };
	int32 TotalConfiguredSlots{ 0 };

	void Serialize(FArchive& Ar);
};

/**
 * Gameplay Debugger "Equipment" category supporting both Server (replicated) and Local views.
 */
class FGameplayDebuggerCategory_Equipment : public FGameplayDebuggerCategory
{
public:
	UE_API FGameplayDebuggerCategory_Equipment();

	[[nodiscard]] static UE_API TSharedRef<FGameplayDebuggerCategory> MakeInstance();

	UE_API virtual void CollectData(APlayerController* OwnerPC, AActor* DebugActor) override;
	UE_API virtual void DrawData(APlayerController* OwnerPC, FGameplayDebuggerCanvasContext& CanvasContext) override;

	/** Shared data builder used by both Server CollectData and Client Local view (plus unit tests). */
	static UE_API void BuildEquipmentDebugData(
		const UEquipmentManagerComponent* Manager,
		const AActor* DebugActor,
		bool bIsServerView,
		const FEquipmentDebugOptions& Options,
		FEquipmentDebugRepData& OutData);

private:
	void OnToggleComponentDetails();
	void OnToggleLocalView();
	void OnCycleSlotFilter();
	void OnToggleAttachTargets();

	void DrawDebugDataLines(FGameplayDebuggerCanvasContext& CanvasContext, const FEquipmentDebugRepData& Data) const;
	void DrawLocalAttachTargets(FGameplayDebuggerCanvasContext& CanvasContext, const UEquipmentManagerComponent* LocalManager) const;

	FEquipmentDebugRepData DataPack;

	bool bShowComponentDetails{ false };
	bool bShowLocalView{ false };
	int32 SlotFilterIndex{ INDEX_NONE };
	bool bShowAttachTargets{ false };
};

#undef UE_API

#endif // WITH_GAMEPLAY_DEBUGGER

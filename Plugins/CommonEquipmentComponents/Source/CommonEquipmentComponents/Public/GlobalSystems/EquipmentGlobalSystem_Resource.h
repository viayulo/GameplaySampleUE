#pragma once

#include "Containers/Array.h"
#include "EquipmentGlobalSystem.h"
#include "EquipmentResourceTypes.h"
#include "EquipmentTypes.h"
#include "StructUtils/StructView.h"

#include "EquipmentGlobalSystem_Resource.generated.h"

#define UE_API COMMONEQUIPMENTCOMPONENTS_API

struct FComponentLocalState_Resource;
struct FComponentState_Resource;
struct FEquipmentChamberState;
struct FEquipmentComponent_Resource;

USTRUCT(BlueprintType)
struct FEquipmentChamberInfo
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Equipment|Chamber")
	int32 MagazineRounds{};

	UPROPERTY(BlueprintReadOnly, Category = "Equipment|Chamber")
	int32 MagazineCapacity{};

	UPROPERTY(BlueprintReadOnly, Category = "Equipment|Chamber")
	int32 ChamberedRounds{};

	UPROPERTY(BlueprintReadOnly, Category = "Equipment|Chamber")
	int32 ChamberCapacity{};

	/** Zero-based index. INDEX_NONE for shared chambers or an empty weapon. */
	UPROPERTY(BlueprintReadOnly, Category = "Equipment|Chamber")
	int32 NextChamberIndex{ INDEX_NONE };

	/** One flag per position in independent mode. Empty in shared mode. */
	UPROPERTY(BlueprintReadOnly, Category = "Equipment|Chamber")
	TArray<bool> LoadedChambers;
};

/**
 * Stateless global system handling per-item resource pools, zero-tick passive regeneration,
 * external reserve reloading, and auto-removal of depleted consumables.
 */
UCLASS(MinimalAPI, Hidden, NotBlueprintable)
class UEquipmentGlobalSystem_Resource : public UEquipmentGlobalSystem, public IEquipmentResourceHandler, public IEquipmentReloadHandler
{
	GENERATED_BODY()

public:
	/** Includes the owning client's outstanding predicted shots. */
	UFUNCTION(BlueprintPure, Category = "Equipment|Chamber")
	[[nodiscard]] static UE_API bool QueryEquipmentChambers(UEquipmentInstance* Instance, FGameplayTag ResourceIdTag, FEquipmentChamberInfo& OutInfo);

	/** Feed vacant chambers from the magazine without drawing from reserve. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Equipment|Chamber")
	[[nodiscard]] static UE_API bool CycleEquipmentChamber(UEquipmentInstance* Instance, FGameplayTag ResourceIdTag);

	/** Choose a loaded independent barrel or cylinder position for the next shot. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Equipment|Chamber")
	[[nodiscard]] static UE_API bool SelectEquipmentChamber(UEquipmentInstance* Instance, FGameplayTag ResourceIdTag, int32 ChamberIndex);

	[[nodiscard]] UE_API virtual TInstancedStruct<FEquipmentLocalReadModel> PublishLocalReadModel(FConstStructView Config,
		FConstStructView Replicated, FConstStructView Local, double ServerTime) const override;
	[[nodiscard]] virtual const IEquipmentResourceHandler* AsResourceHandler() const override { return this; }
	[[nodiscard]] virtual const IEquipmentReloadHandler* AsReloadHandler() const override { return this; }

#if WITH_GAMEPLAY_DEBUGGER
	[[nodiscard]] UE_API virtual FString DescribeIntegration(const FEquipmentGlobalDebugContext& Context, FConstStructView Config) const override;
#endif
#if WITH_EDITOR
	UE_API virtual void ValidateBinding(const UEquipmentDefinition& Definition, int32 Index, FDataValidationContext& Context) const override;
#endif
	[[nodiscard]] UE_API virtual const UScriptStruct* GetTargetComponentType() const override;

	UE_API virtual void PreparePersistentState(FConstStructView ComponentData, EEquipmentStateScope Scope,
		FStructView StateCopy, double ServerTime) const override;
	UE_API virtual void OnPersistentStateRestored(FConstStructView ComponentData, EEquipmentStateScope Scope,
		FStructView State, double ServerTime) const override;

	UE_API virtual void OnSlotted(const FEquipmentGlobalContext& Context, FConstStructView ComponentData) const override;
	UE_API virtual void OnUnslotted(const FEquipmentGlobalContext& Context, FConstStructView ComponentData) const override;
	UE_API virtual void OnOwnerControllerChanged(const FEquipmentGlobalContext& Context, FConstStructView ComponentData) const override;
	UE_API virtual void OnReplicatedStateChanged(const FEquipmentGlobalContext& Context, FConstStructView ComponentData) const override;

	[[nodiscard]] UE_API virtual bool MatchesResourceComponent(FConstStructView ComponentData, FGameplayTag ResourceIdTag) const override;
	[[nodiscard]] UE_API virtual bool SupportsReloadBinding(FConstStructView ComponentData) const override;
	[[nodiscard]] UE_API virtual bool QueryResourceInfo(
		const FEquipmentGlobalContext& Context,
		FConstStructView ComponentData,
		FEquipmentResourceQuery& OutInfo) const override;
	[[nodiscard]] UE_API virtual bool CanConsumeResource(
		const FEquipmentGlobalContext& Context,
		FConstStructView ComponentData,
		float Amount) const override;
	[[nodiscard]] UE_API virtual bool CommitConsumeResource(
		const FEquipmentGlobalContext& Context,
		FConstStructView ComponentData,
		float Amount,
		int32* OutPredictionId = nullptr) const override;
	UE_API virtual void ResolveResourceOperation(
		const FEquipmentGlobalContext& Context,
		FConstStructView ComponentData,
		FEquipmentResourceOperation Operation) const override;
	[[nodiscard]] UE_API virtual bool RejectPredictedConsumeResource(
		const FEquipmentGlobalContext& Context,
		FConstStructView ComponentData,
		int32 PredictionId) const override;
	[[nodiscard]] UE_API virtual bool BeginReload(const FEquipmentGlobalContext& Context, FConstStructView Data, FEquipmentReloadRequest Request, FEquipmentReloadStepResult& OutStep) const override;
	[[nodiscard]] UE_API virtual bool QueryReloadStep(const FEquipmentGlobalContext& Context, FConstStructView Data, FEquipmentReloadStepResult& Out) const override;
	[[nodiscard]] UE_API virtual bool ProcessReloadSignal(const FEquipmentGlobalContext& Context, FConstStructView Data, const FEquipmentReloadEntryKey& Key,
		const FEquipmentReloadSignal& Signal, FEquipmentReloadStepResult& Out) const override;
	UE_API virtual bool InterruptReload(const FEquipmentGlobalContext& Context, FConstStructView Data, const FEquipmentReloadHandle& Handle) const override;
	UE_API virtual bool RejectReloadRequest(const FEquipmentGlobalContext& Context, FConstStructView Data, FEquipmentReloadRequest Request) const override;
	UE_API virtual bool ReleaseReloadPrediction(const FEquipmentGlobalContext& Context, FConstStructView Data, FEquipmentReloadRequest Request, bool bRejected) const override;
	UE_API virtual bool ResetReloadProgress(const FEquipmentGlobalContext& Context, FConstStructView Data) const override;
	UE_API virtual bool SyncReloadVisualState(const FEquipmentGlobalContext& Context, FConstStructView Data, AActor* Target) const override;
	[[nodiscard]] UE_API virtual bool IsTriggerBlockedByReload(const FEquipmentGlobalContext& Context, FConstStructView Data) const override;
	UE_API virtual void OnReloadHistoryChanged(const FEquipmentGlobalContext& Context, FConstStructView Data, bool bFinal) const override;
	UE_API virtual void OnEquipped(const FEquipmentGlobalContext& Context, FConstStructView Data) const override;
	UE_API virtual void OnEquipBegin(const FEquipmentGlobalContext& Context, FConstStructView Data) const override;

	/** Evaluates current amount and overheat state from timestamp-anchored state without ticking. */
	static UE_API void EvaluateLazyRegen(
		const FEquipmentComponent_Resource& Comp,
		const FComponentState_Resource& RepState,
		double Now,
		float& OutAmount,
		bool& OutOverheated);

	/** Evaluates effective amount and overheat state including unconfirmed, non-expired client predictions. */
	static UE_API void EvaluateEffectiveResource(
		const FEquipmentComponent_Resource& Comp,
		const FComponentState_Resource& RepState,
		const FComponentLocalState_Resource* LocalState,
		double Now,
		float& OutAmount,
		bool& OutOverheated,
		bool* OutHasPendingPrediction = nullptr,
		FEquipmentChamberState* OutChambers = nullptr);

private:
	static constexpr double PredictionTimeoutSeconds{ 0.5 };

	[[nodiscard]] static bool UpdateChamber(UEquipmentInstance* Instance, FGameplayTag ResourceIdTag, int32 ChamberIndex);
	/** A reload plan requests the projected chambers and the currently reachable transfer limit. */
	[[nodiscard]] bool QueryPool(const FEquipmentGlobalContext& Context, FConstStructView ComponentData,
		FEquipmentResourceQuery& OutInfo, FEquipmentChamberState* OutReloadChambers) const;

	static void PublishConsumption(const FEquipmentGlobalContext& Context, UObject* Provider,
		float OldAmount, float NewAmount, bool bWasOverheated, bool bNewOverheated);
	static void PruneExpiredPredictions(FComponentLocalState_Resource& LocalState, const FComponentState_Resource& RepState, double Now);
	static void NotifyResourceChangedSafe(
		UEquipmentInstance& Instance,
		int32 ComponentIndex,
		FComponentLocalState_Resource* LocalState);
	[[nodiscard]] static double GetServerNow(const FEquipmentGlobalContext& Context);
};

#undef UE_API

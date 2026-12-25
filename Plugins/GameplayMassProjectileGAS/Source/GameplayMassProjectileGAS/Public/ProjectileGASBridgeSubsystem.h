#pragma once

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "Delegates/Delegate.h"
#include "Delegates/DelegateCombinations.h"
#include "Delegates/IDelegateInstance.h"
#include "GameplayEffectTypes.h"
#include "GameplayTagContainer.h"
#include "Mass/EntityHandle.h"
#include "Math/Vector.h"
#include "ProjectileTypes.h"
#include "Subsystems/WorldSubsystem.h"
#include "UObject/ObjectKey.h"
#include "UObject/WeakObjectPtr.h"
#include "ProjectileGASBridgeSubsystem.generated.h"

class AActor;
class AProjectileAreaEffect;
class FSubsystemCollectionBase;
class UGameplayEffect;
class UObject;
class UProjectileWorldSubsystem;
struct FMassEntityManager;
struct FProjectileGASEffectConfigSharedFragment;
struct FProjectileGASPayload;

DECLARE_DELEGATE_RetVal_TwoParams(bool, FProjectileGASServerPayloadBuilder, const FProjectileLaunchRequest&, FProjectileGASPayload&);

DECLARE_MULTICAST_DELEGATE_ThreeParams(
	FOnProjectileGASCueExecutedNative,
	AActor* /*TargetActor*/,
	FGameplayTag /*CueTag*/,
	const FGameplayCueParameters& /*Params*/);

/**
 * World subsystem bridging GameplayMassProjectile impact and detonation batches to Unreal GAS.
 * Clones specs and contexts per target, populates SetByCaller metadata, applies via TargetASC->ApplyGameplayEffectSpecToSelf,
 * and routes optional extra GameplayCues through ExecuteGameplayCue_NonReplicated.
 */
UCLASS()
class GAMEPLAYMASSPROJECTILEGAS_API UProjectileGASBridgeSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	/** Bind on the server. Return true to supply authoritative specs for a validated client launch. */
	FProjectileGASServerPayloadBuilder ServerPayloadBuilder;

	//~USubsystem interface
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	//~End of USubsystem interface

	/** Registers an optional world-level UObject implementing IProjectileTargetFilter. */
	UFUNCTION(BlueprintCallable, Category="Projectile|GAS")
	void SetTargetFilter(UObject* InTargetFilter);

	/** Returns the registered world-level target filter UObject, if still valid. */
	[[nodiscard]] UObject* GetTargetFilter() const { return TargetFilter.Get(); }

	/** Validates that a damage GameplayEffect carries no GameplayCues (§8 cue policy). */
	[[nodiscard]] static bool ValidateDamageEffectCues(const UGameplayEffect* EffectDef, FString& OutError);

	/** Notification fired right before invoking UGameplayCueManager::ExecuteGameplayCue_NonReplicated. */
	FOnProjectileGASCueExecutedNative OnNonReplicatedCueExecutedNative;

	/** Test helper returning total non-executed cue count since last reset. */
	[[nodiscard]] int32 GetExecutedCueCountForTests() const { return ExecutedCueCountForTests; }
	void ResetExecutedCueStatsForTests();

private:
	friend class UProjectileAreaGASComponent;
	void HandleAreaCreated(AProjectileAreaEffect& Area, FMassEntityHandle Entity);

	struct FExecutedGASCueRecord
	{
		uint32 NetworkId{0};
		uint32 PredictionId{0};
		FMassEntityHandle Entity{};
		bool bIsDetonation{false};
		FObjectKey TargetActorKey;
		FGameplayTag CueTag;
		FVector Location{FVector::ZeroVector};
		double WorldTimeSeconds{0.0};
	};

	void BuildServerPayload(const FProjectileLaunchRequest& Request, FInstancedStruct& OutPayload);
	void HandleImpactsBatch(TConstArrayView<FProjectileImpactEvent> Events);
	void HandleDetonationsBatch(TConstArrayView<FProjectileDetonationEvent> Events);

	[[nodiscard]] bool PassesTargetFilters(AActor* InstigatorActor, AActor* TargetActor, UObject* SourceObj,
		bool bSourceAlreadyChecked = false) const;

	[[nodiscard]] const FProjectileGASPayload* ResolvePayload(const FInstancedStruct* CustomPayload) const;
	[[nodiscard]] const FProjectileGASEffectConfigSharedFragment* ResolveEffectConfig(
		const FMassEntityManager* EntityManager,
		FMassEntityHandle Entity) const;

	[[nodiscard]] bool ShouldSuppressCue(
		const FProjectileHandle& Handle,
		bool bIsDetonation,
		AActor* TargetActor,
		const FGameplayTag& CueTag,
		const FVector& Location,
		float DedupeDistanceCm) const;

	void RecordExecutedCue(
		const FProjectileHandle& Handle,
		bool bIsDetonation,
		AActor* TargetActor,
		const FGameplayTag& CueTag,
		const FVector& Location,
		double WorldTimeSeconds);

	void ExecuteNonReplicatedCues(
		const UProjectileWorldSubsystem& ProjectileSubsystem,
		const FProjectileHandle& Handle,
		bool bIsDetonation,
		bool bAuthoritative,
		AActor* TargetActor,
		AActor* InstigatorActor,
		UObject* SourceObj,
		const FHitResult& Hit,
		const FGameplayTagContainer& CueTags,
		float DedupeDistanceCm);

	TWeakObjectPtr<UProjectileWorldSubsystem> CachedProjectileSubsystem;
	TWeakObjectPtr<UObject> TargetFilter;
	FDelegateHandle ImpactsBatchHandle;
	FDelegateHandle DetonationsBatchHandle;

	TArray<FExecutedGASCueRecord> ExecutedCueHistory;
	int32 ExecutedCueCountForTests{0};
};

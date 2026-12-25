#pragma once

#include "Abilities/GameplayAbility_Equipment.h"
#include "Abilities/GameplayAbility_EquipmentTrigger.h"
#include "Abilities/GameplayAbility_EquipmentReload.h"
#include "AttributeSet.h"
#include "GameplayEffect.h"
#include "AbilitySystemComponent.h"
#include "AbilitySystemInterface.h"
#include "Containers/Array.h"
#include "EquipmentDefinition.h"
#include "EquipmentManagerComponent.h"
#include "EquipmentResourceTypes.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameplayAbility_EquipmentTriggerProjectile.h"
#include "GameFramework/PlayerState.h"
#include "GameplayAbilitySpec.h"
#include "GameplayAbilitySpecHandle.h"
#include "GameplayTagContainer.h"
#include "NativeGameplayTags.h"
#include "Templates/SubclassOf.h"
#include "Trigger/TriggerMode_SemiAuto.h"
#include "UObject/ObjectPtr.h"

#include "EquipmentNetworkTestTypes.generated.h"

class AProjectileBeam;
class UEquipmentInstance;

namespace EquipmentNetworkTests
{
	extern const FNativeGameplayTag& Slot;
	extern const FNativeGameplayTag& Magazine;
	bool HasBalance(const UEquipmentInstance* Item, float Amount, int32 PaidShots, FEquipmentResourceOperation Receipt = {});
	bool Reconciled(const UEquipmentInstance* Item);
}

/** Each controller brings its own finite reserve when it takes the pawn. */
UCLASS()
class AEquipmentNetworkTestPlayerState : public APlayerState, public IEquipmentResourceProviderInterface
{
	GENERATED_BODY()

public:
	UPROPERTY(Replicated)
	float Reserve{ 5.0f };

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual float GetResourceAmount_Implementation(FGameplayTag ResourceTag) const override;
	virtual float TryConsumeResource_Implementation(FGameplayTag ResourceTag, float Amount) override;
};

UCLASS()
class AEquipmentProjectileTestController : public APlayerController
{
	GENERATED_BODY()

public:
	AEquipmentProjectileTestController();
};

UCLASS()
class UEquipmentProjectileTestAttributes : public UAttributeSet
{
	GENERATED_BODY()

public:
	UPROPERTY()
	FGameplayAttributeData Damage{ 0.f };

	GAMEPLAYATTRIBUTE_PROPERTY_GETTER(UEquipmentProjectileTestAttributes, Damage)
};

UCLASS()
class UEquipmentProjectileTestEffect : public UGameplayEffect
{
	GENERATED_BODY()

public:
	UEquipmentProjectileTestEffect();
};

/** A persistent effect lets both peers inspect the serialized context after impact. */
UCLASS()
class UEquipmentNetworkSourceEffect : public UGameplayEffect
{
	GENERATED_BODY()
public:
	UEquipmentNetworkSourceEffect() { DurationPolicy = EGameplayEffectDurationType::Infinite; }
};

UCLASS()
class UEquipmentNetworkCleanupAbility : public UGameplayAbility_Equipment
{
	GENERATED_BODY()
public:
	UEquipmentNetworkCleanupAbility() { NetExecutionPolicy = EGameplayAbilityNetExecutionPolicy::ServerOnly; }
	virtual void ActivateAbility(FGameplayAbilitySpecHandle, const FGameplayAbilityActorInfo*,
		FGameplayAbilityActivationInfo, const FGameplayEventData*) override {}
	void Finish() { EndAbility(GetCurrentAbilitySpecHandle(), GetCurrentActorInfo(), GetCurrentActivationInfo(), false, false); }
};

UCLASS()
class UEquipmentNetworkProjectileFire : public UGameplayAbility_EquipmentTriggerProjectile
{
	GENERATED_BODY()

public:
	UEquipmentNetworkProjectileFire();
};

UCLASS()
class UEquipmentNetworkBeamFire : public UGameplayAbility_EquipmentTriggerBeam
{
	GENERATED_BODY()

public:
	UEquipmentNetworkBeamFire();
	void UseBeam(TSubclassOf<AProjectileBeam> Class) { BeamClass = Class; }
};

UCLASS()
class AEquipmentNetworkTestGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	AEquipmentNetworkTestGameMode();
};

UCLASS()
class UEquipmentNetworkTestDefinition : public UEquipmentDefinition
{
	GENERATED_BODY()

public:
	virtual FPrimaryAssetId GetPrimaryAssetId() const override;
	void Configure();
	void UseInteractionReload();
	[[nodiscard]] bool RegisterForTest();
};

UCLASS()
class UEquipmentNetworkTestManager : public UEquipmentManagerComponent
{
	GENERATED_BODY()

public:
	virtual void BeginPlay() override;
};

/** Observe the request before a net driver can drop it for lack of an owning connection. */
UCLASS()
class UEquipmentNetworkTestASC : public UAbilitySystemComponent
{
	GENERATED_BODY()

public:
	virtual void ReplicateEndOrCancelAbility(FGameplayAbilitySpecHandle Handle, FGameplayAbilityActivationInfo ActivationInfo,
		UGameplayAbility* Ability, bool bWasCanceled) override;

	int32 CancelRequests{};
};

UCLASS()
class AEquipmentNetworkTestPawn : public APawn, public IAbilitySystemInterface
{
	GENERATED_BODY()

public:
	AEquipmentNetworkTestPawn();
	virtual void BeginPlay() override;
	virtual void NotifyControllerChanged() override;
	virtual UAbilitySystemComponent* GetAbilitySystemComponent() const override;

	UPROPERTY()
	TObjectPtr<UEquipmentNetworkTestManager> Manager;

	UPROPERTY()
	TObjectPtr<UEquipmentNetworkTestASC> Abilities;

	// Deliberately local so only the server knows when a predicted activation must fail.
	bool bRefuseFire{ false };
	int32 RefusedActivations{ 0 };
};

UCLASS()
class UEquipmentNetworkTestFire : public UGameplayAbility_EquipmentTrigger
{
	GENERATED_BODY()

public:
	UEquipmentNetworkTestFire();

	virtual bool CanActivateAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayTagContainer* SourceTags, const FGameplayTagContainer* TargetTags,
		FGameplayTagContainer* OptionalRelevantTags) const override;
};

/** The same definition runs on both peers. Only the local ASC supplies permission. */
USTRUCT(meta = (Hidden))
struct FEquipmentNetworkTaggedTrigger : public FTriggerMode_SemiAuto
{
	GENERATED_BODY()

	FGameplayTag RequiredOwnerTag;
	float ExpectedRate{ 1.0f };

	virtual FEquipmentTriggerEvent OnPress(const FEquipmentTriggerContext& Context) const override
	{
		if (!Context.GetOwnerTags().HasTagExact(RequiredOwnerTag) || Context.TriggerRateMultiplier != ExpectedRate)
		{
			return FEquipmentTriggerEvent::MakeBlocked();
		}
		return Super::OnPress(Context);
	}
};

UCLASS()
class UEquipmentNetworkRootFire : public UEquipmentNetworkTestFire
{
	GENERATED_BODY()

public:
	UEquipmentNetworkRootFire() { HostPolicy = EEquipmentAbilityHostPolicy::RootWeapon; }
};

UCLASS()
class UEquipmentNetworkTestReload : public UGameplayAbility_EquipmentReload
{
	GENERATED_BODY()

public:
	UEquipmentNetworkTestReload();
};

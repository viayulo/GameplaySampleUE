#pragma once

#include "ActiveGameplayEffectHandle.h"
#include "Components/ActorComponent.h"
#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Engine/EngineTypes.h"
#include "GameplayEffectTypes.h"
#include "GameplayTagContainer.h"
#include "ProjectileAreaEffect.h"
#include "UObject/WeakObjectPtr.h"
#include "ProjectileAreaGASComponent.generated.h"

class UAbilitySystemComponent;
class UProjectileGASBridgeSubsystem;

/** Server-only effect ownership. No references to an expired Mass entity or launch context. */
UCLASS(Transient)
class UProjectileAreaGASComponent final : public UActorComponent
{
	GENERATED_BODY()

public:
	void Scan(const TArray<FProjectileAreaContact>& Contacts, bool bPulse);
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

	UPROPERTY()
	FGameplayEffectSpecHandle Enter;

	UPROPERTY()
	FGameplayEffectSpecHandle Pulse;

	UPROPERTY()
	FGameplayEffectSpecHandle Exit;

	FGameplayTag MagnitudeTag;
	TWeakObjectPtr<UProjectileGASBridgeSubsystem> Bridge;

private:
	struct FMember
	{
		FProjectileAreaContact Contact;
		FActiveGameplayEffectHandle EnterHandle;
	};

	FActiveGameplayEffectHandle Apply(UAbilitySystemComponent& ASC, const FGameplayEffectSpecHandle& Spec,
		const FProjectileAreaContact& Contact, bool bScalePulse = false);
	void Leave(UAbilitySystemComponent& ASC, const FMember& Member, bool bApplyExit);

	TMap<TWeakObjectPtr<UAbilitySystemComponent>, FMember> Members;
	bool bEnded{};
};

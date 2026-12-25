#pragma once

#include "AbilitySystemComponent.h"
#include "AbilitySystemInterface.h"
#include "AttributeSet.h"
#include "Containers/Array.h"
#include "CoreTypes.h"
#include "Engine/HitResult.h"
#include "GameFramework/Actor.h"
#include "GameplayEffect.h"
#include "GameplayEffectTypes.h"
#include "GameplayTagContainer.h"
#include "ProjectileInterfaces.h"
#include "UObject/NameTypes.h"
#include "UObject/Object.h"
#include "UObject/ObjectPtr.h"
#include "UObject/WeakObjectPtr.h"
#include "ProjectileGASTestHelpers.generated.h"

class UAbilitySystemComponent;
class USphereComponent;
struct FGameplayEffectModCallbackData;

USTRUCT()
struct FProjectileGASRecordedEffect
{
	GENERATED_BODY()

	FGameplayEffectContextHandle Context;
	FHitResult HitResult{};
	FName BoneName{NAME_None};
	FVector Origin{FVector::ZeroVector};
	bool bHasOrigin{false};
	bool bHasCapturedTag{false};
	TWeakObjectPtr<AActor> Instigator;
	TWeakObjectPtr<UObject> SourceObject;
	float Distance{0.0f};
	float SpeedRatio{0.0f};
	float PenetrationCount{0.0f};
	float BounceCount{0.0f};
	float ExplosionDistanceRatio{0.0f};
	float SprayStrength{};
	float AreaStrength{};
};

UCLASS()
class UProjectileGASTestAttributeSet : public UAttributeSet
{
	GENERATED_BODY()

public:
	UProjectileGASTestAttributeSet();

	UPROPERTY()
	FGameplayAttributeData Health;
	ATTRIBUTE_ACCESSORS_BASIC(UProjectileGASTestAttributeSet, Health)

	virtual void PostGameplayEffectExecute(const FGameplayEffectModCallbackData& Data) override;

	FGameplayTag ExpectedSourceTag;
	TArray<FProjectileGASRecordedEffect> RecordedEffects;
};

UCLASS()
class UProjectileGASTestDamageGE : public UGameplayEffect
{
	GENERATED_BODY()

public:
	UProjectileGASTestDamageGE();
};

UCLASS()
class UProjectileGASTestAreaGE : public UGameplayEffect
{
	GENERATED_BODY()

public:
	UProjectileGASTestAreaGE();
};

UCLASS()
class UProjectileGASTestHealGE : public UGameplayEffect
{
	GENERATED_BODY()

public:
	UProjectileGASTestHealGE();
};

UCLASS()
class UProjectileGASTestInvalidCueGE : public UGameplayEffect
{
	GENERATED_BODY()

public:
	UProjectileGASTestInvalidCueGE();
};

UCLASS()
class AProjectileGASTestActor : public AActor, public IAbilitySystemInterface
{
	GENERATED_BODY()

public:
	AProjectileGASTestActor();

	virtual UAbilitySystemComponent* GetAbilitySystemComponent() const override;

	UPROPERTY()
	TObjectPtr<USphereComponent> CollisionSphere{nullptr};

	UPROPERTY()
	TObjectPtr<UAbilitySystemComponent> OwnedASC{nullptr};

	UPROPERTY()
	TObjectPtr<UProjectileGASTestAttributeSet> AttributeSet{nullptr};

	UPROPERTY()
	TObjectPtr<UAbilitySystemComponent> ExternalASCOverride{nullptr};
};

UCLASS()
class UProjectileGASTestTargetFilter : public UObject, public IProjectileTargetFilter
{
	GENERATED_BODY()

public:
	UPROPERTY()
	TObjectPtr<AActor> BlockedActor{nullptr};

	virtual bool ShouldAffectTarget_Implementation(AActor* Instigator, AActor* TargetActor, UObject* SourceObject) const override;
};

#include "EquipmentNetworkTestTypes.h"
#include "EquipmentReloadCoordinatorComponent.h"

#include "AbilitySystemComponent.h"
#include "Abilities/GameplayAbilityTypes.h"
#include "AssetRegistry/AssetBundleData.h"
#include "Components/EquipmentComponent_AbilitySet.h"
#include "Components/EquipmentComponent_HUD.h"
#include "Components/EquipmentComponent_Resource.h"
#include "Components/SceneComponent.h"
#include "Engine/AssetManager.h"
#include "Engine/AssetManagerTypes.h"
#include "EquipmentGameplayTags.h"
#include "EquipmentReloadInteraction.h"
#include "EquipmentComponent_Projectile.h"
#include "MassEntityConfigAsset.h"
#include "ProjectileCoreTrait.h"
#include "ProjectileNetComponent.h"
#include "EquipmentAttachmentTypes.h"
#include "EquipmentInstance.h"
#include "EquipmentSlotTypes.h"
#include "GameplayAbilitySpec.h"
#include "HUD/EquipmentReticleWidget.h"
#include "Math/UnrealMathUtility.h"
#include "NativeGameplayTags.h"
#include "Net/UnrealNetwork.h"
#include "StructUtils/InstancedStruct.h"
#include "Trigger/EquipmentComponent_TriggerMode.h"
#include "Trigger/TriggerMode_Safety.h"
#include "Trigger/TriggerMode_SemiAuto.h"
#include "UObject/PrimaryAssetId.h"
#include "UObject/SoftObjectPath.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(EquipmentNetworkTestTypes)

namespace EquipmentNetworkTests
{
	// Editor modules cannot register native tags. Reuse distinct runtime tags as fixture keys.
	const FNativeGameplayTag& Slot{ EquipmentTags::RemoveReason_ReturnedToInventory };
	const FNativeGameplayTag& Hand{ EquipmentTags::RemoveReason_OwnerDestroyed };
	const FNativeGameplayTag& Fire{ EquipmentTags::Action_CycleTriggerMode };
	const FNativeGameplayTag& Magazine{ EquipmentTags::RemoveReason_Replaced };

	bool HasBalance(const UEquipmentInstance* Item, float Amount, int32 PaidShots, FEquipmentResourceOperation Receipt)
	{
		if (!Item)
		{
			return false;
		}
		const auto* Ammo{ Item->FindStateForComponent<FEquipmentComponent_Resource, FComponentState_Resource>() };
		return Ammo && Ammo->bInitialized && Ammo->AnchorAmount == Amount && Ammo->ConsumeSequence == PaidShots
			&& (!Receipt.IsAttempt() || Ammo->HasResolved(Receipt)) && Item->GetShotState().Sequence == PaidShots;
	}

	bool Reconciled(const UEquipmentInstance* Item)
	{
		if (!Item)
		{
			return false;
		}
		const auto* Ammo{ Item->FindStateForComponent<FEquipmentComponent_Resource, FComponentLocalState_Resource>() };
		return Item->GetShotPrediction().Pending.IsEmpty() && Ammo && !Ammo->HasPendingPredictions();
	}
}

AEquipmentProjectileTestController::AEquipmentProjectileTestController()
{
	CreateDefaultSubobject<UProjectileNetComponent>(TEXT("ProjectileNet"));
}

UEquipmentProjectileTestEffect::UEquipmentProjectileTestEffect()
{
	DurationPolicy = EGameplayEffectDurationType::Instant;
	auto& Modifier{ Modifiers.AddDefaulted_GetRef() };
	Modifier.Attribute = UEquipmentProjectileTestAttributes::GetDamageAttribute();
	Modifier.ModifierOp = EGameplayModOp::Additive;
	FSetByCallerFloat Damage;
	Damage.DataTag = EquipmentTags::Stat_Projectile_Damage;
	Modifier.ModifierMagnitude = FGameplayEffectModifierMagnitude(Damage);
}

UEquipmentNetworkProjectileFire::UEquipmentNetworkProjectileFire()
{
	TriggerResourceIdTag = EquipmentNetworkTests::Magazine;
	TriggerLockResourceIdTag = EquipmentNetworkTests::Magazine;
	bChargeEquipment = true;
}

UEquipmentNetworkBeamFire::UEquipmentNetworkBeamFire()
{
	TriggerResourceIdTag = EquipmentNetworkTests::Magazine;
	TriggerLockResourceIdTag = EquipmentNetworkTests::Magazine;
	bChargeEquipment = true;
	TriggerAmount = 0.5f;
}

AEquipmentNetworkTestGameMode::AEquipmentNetworkTestGameMode()
{
	PlayerControllerClass = AEquipmentProjectileTestController::StaticClass();
	PlayerStateClass = AEquipmentNetworkTestPlayerState::StaticClass();
}

void AEquipmentNetworkTestPlayerState::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AEquipmentNetworkTestPlayerState, Reserve);
}

float AEquipmentNetworkTestPlayerState::GetResourceAmount_Implementation(FGameplayTag ResourceTag) const
{
	return ResourceTag == EquipmentTags::Action_Reload ? Reserve : 0.0f;
}

float AEquipmentNetworkTestPlayerState::TryConsumeResource_Implementation(FGameplayTag ResourceTag, float Amount)
{
	const float Taken{ FMath::Clamp(Amount, 0.0f, GetResourceAmount_Implementation(ResourceTag)) };
	Reserve -= Taken;
	return Taken;
}

FPrimaryAssetId UEquipmentNetworkTestDefinition::GetPrimaryAssetId() const
{
	// A private dynamic type lets teardown remove only this test's catalog entry.
	return FPrimaryAssetId{ TEXT("EquipmentNetworkTest"), GetFName() };
}

bool UEquipmentNetworkTestDefinition::RegisterForTest()
{
	UAssetManager& Assets{ UAssetManager::Get() };
	const FPrimaryAssetId Id{ GetPrimaryAssetId() };
	FPrimaryAssetTypeInfo Existing;
	// Only the root claims the private type. Its parts share that registration until teardown.
	if (PartRole == EEquipmentPartRole::RootOrStandalone && Assets.GetPrimaryAssetTypeInfo(Id.PrimaryAssetType, Existing))
	{
		return false;
	}
	// An empty bundle removes a dynamic asset in UE 5.9.
	const FSoftObjectPath Path{ this };
	FAssetBundleData Bundle;
	Bundle.AddBundleAsset(TEXT("Weapon"), Path.GetAssetPath());
	return Assets.AddDynamicAsset(Id, Path, Bundle);
}

void UEquipmentNetworkTestDefinition::Configure()
{
	using namespace EquipmentNetworkTests;
	AllowedSlotTags.AddTag(Slot);
	WieldingRule.PreferredWieldingPoint = Hand;

	AttachmentSlots.AddDefaulted_GetRef().SlotTag = EquipmentTags::AttachSlot_Underbarrel;
	auto& Trigger{ Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_TriggerMode>() };
	Trigger.SupportedModes.AddDefaulted_GetRef().InitializeAs<FTriggerMode_SemiAuto>().MaxRPM = 1200.0f;
	Trigger.SupportedModes.AddDefaulted_GetRef().InitializeAs<FTriggerMode_Safety>();

	auto& Ammo{ Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_Resource>() };
	Ammo.ResourceIdTag = Magazine;
	Ammo.InitialAmount = 2.0f;
	Ammo.MaxCapacity = 4.0f;
	Ammo.ReloadStages[0].CommitMode = EEquipmentReloadStageCommitMode::SingleUnit;
	Ammo.ReloadStages[0].bLoopUntilFull = true;
	Ammo.ReloadStages[0].Duration = 0.8f;
	Ammo.ReserveResourceTag = EquipmentTags::Action_Reload;

	auto& Projectile{ Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_Projectile>() };
	Projectile.Config = NewObject<UMassEntityConfigAsset>(GetTransientPackage());
	Projectile.ObstructionPolicy = EEquipmentProjectileObstructionPolicy::BlockTrigger;
	Projectile.PelletCount = 8;
	Projectile.PelletSpreadHalfAngleDeg = 2.f;
	auto* Core{ NewObject<UProjectileCoreTrait>(Projectile.Config) };
	Core->NetConfig.bRequireExternalAuthorization = true;
	Core->NetConfig.MaxPelletsPerShot = 64;
	Core->CoreConfig.TraceRadius = 2.f;
	Core->CoreConfig.TraceChannel = ECC_Camera;
	Projectile.Config->GetMutableConfig().AddTrait(*Core);

	auto& Effects{ Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_ProjectileGAS>() };
	Effects.ImpactEffectOverride = UEquipmentProjectileTestEffect::StaticClass();
	Effects.DetonationEffectOverride = UEquipmentProjectileTestEffect::StaticClass();
	Effects.DamageSetByCallerTag = EquipmentTags::Stat_Projectile_Damage;
	Effects.BaseDamageMagnitude = 10.f;

	auto& Abilities{ Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_AbilitySet>() };
	Abilities.Abilities.Add({ UEquipmentNetworkTestFire::StaticClass(), 1, Fire });
	Abilities.Abilities.Add({ UEquipmentNetworkProjectileFire::StaticClass(), 1, {} });
	Abilities.Abilities.Add({ UEquipmentNetworkBeamFire::StaticClass(), 1, {} });
	Abilities.Abilities.Add({ UEquipmentNetworkTestReload::StaticClass(), 1, EquipmentTags::Action_Reload });

	auto& HUD{ Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_HUD>() };
	HUD.ResourceIdTag = Magazine;
	HUD.ReticleWidgetClass = UEquipmentReticleWidget::StaticClass();
	auto& Inputs{ Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_ReloadInput>() };
	auto& Insert{ Inputs.Bindings.AddDefaulted_GetRef() };
	Insert.EquipmentActionTag = Insert.InteractionTag = EquipmentTags::Interaction_Reload_InsertShell;
	Insert.ResourceIdTag = Magazine;
	Insert.bPhysical = true;
}

void UEquipmentNetworkTestDefinition::UseInteractionReload()
{
	auto& Ammo{ Components[FindComponentIndex<FEquipmentComponent_Resource>()].GetMutable<FEquipmentComponent_Resource>() };
	auto& First{ Ammo.ReloadStages[0] };
	First.CompletionMode = EEquipmentReloadStageCompletionMode::Interaction;
	First.InteractionTag = EquipmentTags::Interaction_Reload_InsertShell;
	First.Duration = 0;
	First.bLoopUntilFull = false;
	auto Hybrid{ First };
	Hybrid.StageTag = EquipmentTags::Action_Reload;
	Hybrid.CompletionMode = EEquipmentReloadStageCompletionMode::TimedAndInteraction;
	Hybrid.Duration = 1.5f;
	Ammo.ReloadStages.Add(Hybrid);
}

void UEquipmentNetworkTestManager::BeginPlay()
{
	// Only authority creates the FastArray entries. Clients have the same configuration.
	SlotConfigs = { { EquipmentNetworkTests::Slot, {} } };
	Super::BeginPlay();
}

void UEquipmentNetworkTestASC::ReplicateEndOrCancelAbility(FGameplayAbilitySpecHandle Handle,
	FGameplayAbilityActivationInfo ActivationInfo, UGameplayAbility* Ability, bool bWasCanceled)
{
	if (bWasCanceled)
	{
		++CancelRequests;
	}
	Super::ReplicateEndOrCancelAbility(Handle, ActivationInfo, Ability, bWasCanceled);
}

AEquipmentNetworkTestPawn::AEquipmentNetworkTestPawn()
{
	bReplicates = true;
	bAlwaysRelevant = true;
	bReplicateUsingRegisteredSubObjectList = true;
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
	Manager = CreateDefaultSubobject<UEquipmentNetworkTestManager>(TEXT("Equipment"));
	CreateDefaultSubobject<UEquipmentReloadCoordinatorComponent>(TEXT("ReloadCoordinator"));
	Abilities = CreateDefaultSubobject<UEquipmentNetworkTestASC>(TEXT("Abilities"));
	Abilities->SetIsReplicated(true);
}

void AEquipmentNetworkTestPawn::BeginPlay()
{
	Abilities->InitAbilityActorInfo(this, this);
	Super::BeginPlay();
}

void AEquipmentNetworkTestPawn::NotifyControllerChanged()
{
	Abilities->RefreshAbilityActorInfo();
	Super::NotifyControllerChanged();
}

UAbilitySystemComponent* AEquipmentNetworkTestPawn::GetAbilitySystemComponent() const
{
	return Abilities;
}

UEquipmentNetworkTestFire::UEquipmentNetworkTestFire()
{
	TriggerResourceIdTag = EquipmentNetworkTests::Magazine;
	TriggerLockResourceIdTag = EquipmentNetworkTests::Magazine;
	bChargeEquipment = true;
}

bool UEquipmentNetworkTestFire::CanActivateAbility(FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo, const FGameplayTagContainer* SourceTags,
	const FGameplayTagContainer* TargetTags, FGameplayTagContainer* OptionalRelevantTags) const
{
	if (AEquipmentNetworkTestPawn* Pawn{ Cast<AEquipmentNetworkTestPawn>(ActorInfo->AvatarActor.Get()) };
		Pawn && Pawn->bRefuseFire)
	{
		++Pawn->RefusedActivations;
		return false;
	}
	return Super::CanActivateAbility(Handle, ActorInfo, SourceTags, TargetTags, OptionalRelevantTags);
}

UEquipmentNetworkTestReload::UEquipmentNetworkTestReload()
{
	ReloadResourceIdTag = EquipmentNetworkTests::Magazine;
	bAllowTriggerToInterruptReload = true;
}

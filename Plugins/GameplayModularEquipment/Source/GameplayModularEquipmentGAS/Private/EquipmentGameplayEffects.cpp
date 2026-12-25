#include "EquipmentGameplayEffects.h"

#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "EquipmentInstance.h"
#include "EquipmentManagerComponent.h"
#include "GameFramework/Pawn.h"
#include "GameplayEffect.h"
#include "GameplayEffectTypes.h"
#include "Templates/UnrealTemplate.h"

namespace UE::Equipment::GAS::Private
{
	[[nodiscard]] static UAbilitySystemComponent* ResolveAuthorityASC(const UEquipmentInstance* Item)
	{
		if (!Item || !Item->HasAuthority()) return nullptr;
		const auto* Manager{ Item->GetOwningManager() };
		if (!Manager || !Manager->IsInstanceAttachedToLiveSlot(Item)) return nullptr;
		auto* Pawn{ Item->GetOwnerPawn() };
		auto* Target{ Pawn ? UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Pawn) : nullptr };
		return Target && Target->IsOwnerActorAuthoritative() ? Target : nullptr;
	}
}

FEquipmentGameplayEffects::FEquipmentGameplayEffects(UEquipmentInstance& Source, UAbilitySystemComponent& Target)
	: Item{ &Source }, ASC{ &Target }
{
}

FEquipmentGameplayEffects::~FEquipmentGameplayEffects()
{
	End();
}

TSharedPtr<FEquipmentGameplayEffects> FEquipmentGameplayEffects::Begin(UEquipmentInstance& Source)
{
	auto* Target{ UE::Equipment::GAS::Private::ResolveAuthorityASC(&Source) };
	if (!Target) return {};
	TSharedPtr<FEquipmentGameplayEffects> Scope{ MakeShareable(new FEquipmentGameplayEffects(Source, *Target)) };
	Scope->UnslotHandle = Source.OnUnslottedNative.AddSP(Scope.ToSharedRef(), &FEquipmentGameplayEffects::End);
	return Scope;
}

bool FEquipmentGameplayEffects::CanApply() const
{
	const auto* Expected{ ASC.Get() };
	return Expected && UE::Equipment::GAS::Private::ResolveAuthorityASC(Item.Get()) == Expected && ASC.Get() == Expected;
}

bool FEquipmentGameplayEffects::MakeCue(const FGameplayTag Tag, const float Raw, const float Normalized,
	FGameplayCueParameters& Out) const
{
	if (!Tag.IsValid() || !CanApply()) return false;
	auto* Source{ Item.Get() };
	ASC->InitDefaultGameplayCueParameters(Out);
	Out.Instigator = Source->GetOwnerPawn();
	Out.EffectCauser = Source->GetPrimaryVisualActor();
	Out.SourceObject = Source->GetRootInstance();
	Out.RawMagnitude = Raw;
	Out.NormalizedMagnitude = Normalized;
	return CanApply();
}

bool FEquipmentGameplayEffects::ExecuteCue(const FGameplayTag Tag, const float RawMagnitude, const float NormalizedMagnitude)
{
	const auto KeepAlive{ AsShared() };
	FGameplayCueParameters Params;
	if (!MakeCue(Tag, RawMagnitude, NormalizedMagnitude, Params)) return false;
	ASC->ExecuteGameplayCue(Tag, Params);
	return true;
}

bool FEquipmentGameplayEffects::StartLoop(const FGameplayTag Tag, const float RawMagnitude, const float NormalizedMagnitude)
{
	const auto KeepAlive{ AsShared() };
	FGameplayCueParameters Params;
	if (!MakeCue(Tag, RawMagnitude, NormalizedMagnitude, Params) || ASC->IsGameplayCueActive(Tag)) return false;
	const auto Target{ ASC };
	Target->AddGameplayCue(Tag, Params);
	// A callback can remove the item before GAS returns to the action.
	if (!CanApply())
	{
		if (Target.IsValid()) Target->RemoveGameplayCue(Tag);
		return false;
	}
	Loops.Add(Tag);
	return true;
}

bool FEquipmentGameplayEffects::ApplyEffect(const TSubclassOf<UGameplayEffect> Effect, const float Level,
	const FGameplayTagContainer& GrantedTags, const bool bRemoveOnEnd)
{
	const auto KeepAlive{ AsShared() };
	if (!Effect || !CanApply() ||
		(bRemoveOnEnd && Effect.GetDefaultObject()->GetStackingType() != EGameplayEffectStackingType::None)) return false;
	const auto Target{ ASC };
	auto* Source{ Item.Get() };
	auto Context{ Target->MakeEffectContext() };
	Context.AddInstigator(Source->GetOwnerPawn(), Source->GetPrimaryVisualActor());
	Context.AddSourceObject(Source->GetRootInstance());
	if (!CanApply()) return false;
	const auto Spec{ Target->MakeOutgoingSpec(Effect, Level, Context) };
	if (!Spec.IsValid() || !CanApply()) return false;
	Spec.Data->DynamicGrantedTags.AppendTags(GrantedTags);
	const auto Handle{ Target->ApplyGameplayEffectSpecToSelf(*Spec.Data) };
	if (bRemoveOnEnd && Handle.IsValid())
	{
		if (!CanApply())
		{
			if (Target.IsValid()) Target->RemoveActiveGameplayEffect(Handle);
			return false;
		}
		Effects.Add(Handle);
	}
	return Handle.WasSuccessfullyApplied();
}

void FEquipmentGameplayEffects::End()
{
	if (auto* Source{ Item.Get() }) Source->OnUnslottedNative.Remove(UnslotHandle);
	Item.Reset();
	const auto Target{ ASC };
	ASC.Reset();
	// Invalidate the binding before any removal can call back into this scope.
	auto GrantedEffects{ MoveTemp(Effects) };
	auto ActiveLoops{ MoveTemp(Loops) };
	for (const auto Handle : GrantedEffects)
	{
		if (Target.IsValid()) Target->RemoveActiveGameplayEffect(Handle);
	}
	for (const auto Tag : ActiveLoops)
	{
		if (Target.IsValid()) Target->RemoveGameplayCue(Tag);
	}
}

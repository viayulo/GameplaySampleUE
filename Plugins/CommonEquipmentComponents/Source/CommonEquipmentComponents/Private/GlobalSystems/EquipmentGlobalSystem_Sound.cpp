#include "GlobalSystems/EquipmentGlobalSystem_Sound.h"

#include "Components/EquipmentComponent_Sound.h"
#include "Engine/World.h"
#include "EquipmentDefinition.h"
#include "EquipmentInstance.h"
#include "EquipmentManagerComponent.h"
#include "GameFramework/Pawn.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundBase.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(EquipmentGlobalSystem_Sound)

const UScriptStruct* UEquipmentGlobalSystem_Sound::GetTargetComponentType() const
{
	return FEquipmentComponent_Sound::StaticStruct();
}

void UEquipmentGlobalSystem_Sound::ContributeDefaultSignals(FConstStructView Config, int32 Index,
	const FEquipmentLocalEvent& Event, TArray<FEquipmentLocalSignal>& Signals) const
{
	const auto* Data{ Config.GetPtr<FEquipmentComponent_Sound>() };
	if (!Data || !Data->Entries.Contains(Event.StageTag)) { return; }
	auto& Request{ Signals.AddDefaulted_GetRef() };
	Request.Target.ComponentIndex = Index;
	Request.SignalTag = EquipmentTags::Signal_Sound;
	Request.Payload.InitializeAs<FEquipmentSoundSignalPayload>();
}

void UEquipmentGlobalSystem_Sound::DeliverSignal(UEquipmentInstance& Item, const FEquipmentLocalEvent& Event,
	const FEquipmentLocalSignal& Signal) const
{
	if (Signal.SignalTag != EquipmentTags::Signal_Sound || !Item.GetDefinition()) { return; }
	const auto* Data{ Item.GetDefinition()->GetComponentAt(Signal.Target.ComponentIndex).GetPtr<FEquipmentComponent_Sound>() };
	const auto* World{ Item.GetWorld() };
	if (!Data || !World) { return; }

	const auto* Entry{ Data->Entries.Find(Event.StageTag) };
	if (!Entry) { return; }
	const auto* Request{ Signal.Payload.GetPtr<FEquipmentSoundSignalPayload>() };
	const FName VariantId{ Request ? Request->VariantId : Event.VariantId };
	USoundBase* Sound{ Entry->Sound.Get() };
	if (const auto* Variant{ VariantId.IsNone() ? nullptr : Entry->Variants.Find(VariantId) }; Variant && *Variant)
	{
		Sound = Variant->Get();
	}
	if (!Sound) { return; }

	if (Entry->bSpatial)
	{
		// Spatial requests play only on confirmation, including on the predicting owner.
		if (!Event.bFromAuthority)
		{
			auto* Manager{ Item.GetOwningManager() };
			const auto* Pawn{ Item.GetOwnerPawn() };
			if (Item.HasAuthority() && Manager && (Event.bHasOrigin || Pawn))
			{
				Manager->MulticastStageFeedback(Item.GetRootInstance(), Item.GetInstanceSerialId(), Signal.Target.ComponentIndex,
					Event.StageTag, Signal.SignalTag, VariantId, Event.bHasOrigin ? Event.Origin : Pawn->GetActorLocation(), Event.EventId);
			}
		}
		else if (World->GetNetMode() != NM_DedicatedServer)
		{
			UGameplayStatics::PlaySoundAtLocation(&Item, Sound, Event.Origin);
		}
	}
	else if (!Event.bFromAuthority && Item.IsLocallyControlled() && World->GetNetMode() != NM_DedicatedServer)
	{
		UGameplayStatics::PlaySound2D(&Item, Sound);
	}
}

#include "GlobalSystems/EquipmentGlobalSystem_Recoil.h"

#include "Camera/PlayerCameraManager.h"
#include "Components/EquipmentComponent_Recoil.h"
#include "Containers/UnrealString.h"
#include "Debug/EquipmentDebugTypes.h"
#include "EquipmentAttachmentTypes.h"
#include "EquipmentDefinition.h"
#include "EquipmentGlobalContext.h"
#include "EquipmentInstance.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GlobalSystems/EquipmentShotComponentBinding.h"
#include "Recoil/EquipmentRecoilCameraModifier.h"
#include "Recoil/EquipmentRecoilProfile.h"
#include "UObject/Object.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/WeakObjectPtrTemplates.h"

#if WITH_EDITOR
#include "Internationalization/Text.h"
#include "Misc/DataValidation.h"
#include "Trigger/EquipmentComponent_TriggerMode.h"
#endif

#include UE_INLINE_GENERATED_CPP_BY_NAME(EquipmentGlobalSystem_Recoil)

void UEquipmentGlobalSystem_Recoil::ClearCamera(FComponentLocalState_Recoil& State)
{
	if (auto* Root{ State.Root.Get() })
	{
		Root->OnAttachmentTreeChanged.Remove(State.TreeHandle);
	}
	State.Root.Reset();
	State.TreeHandle.Reset();
	if (UEquipmentRecoilCameraModifier* const Modifier{ State.Modifier.Get() })
	{
		Modifier->Detach();
	}
	State.Modifier.Reset();
}

void UEquipmentGlobalSystem_Recoil::OnShotExecuted(UEquipmentInstance& Host, const double Now) const
{
	APawn* const Pawn{ Host.GetOwnerPawn() };
	APlayerController* const Player{ Pawn ? Pawn->GetController<APlayerController>() : nullptr };
	if (!Player || !Player->GetLocalPlayer() || Player->GetPawn() != Pawn || !Player->IsLocalPlayerController())
	{
		return;
	}

	APlayerCameraManager* const Camera{ Player->PlayerCameraManager };
	if (!IsValid(Camera) || Camera->GetViewTarget() != Pawn)
	{
		return;
	}

	const UE::Equipment::TShotComponentBinding<FEquipmentComponent_Recoil> Binding{ Host };
	if (!Binding.Tuning)
	{
		return;
	}
	auto& Owner{ *Binding.StateOwner };
	const int32 Index{ Binding.StateIndex };
	const auto Context{ BindForUpdate(Owner, Index, FEquipmentComponent_Recoil::StaticStruct()) };
	auto* State{ Context.GetLocalState<FComponentLocalState_Recoil>() };
	if (!State || !State->bEquipped)
	{
		return;
	}

	UEquipmentRecoilCameraModifier* Modifier{ State->Modifier.Get() };
	if (!Modifier || Modifier->GetOuter() != Camera)
	{
		ClearCamera(*State);
		Modifier = Cast<UEquipmentRecoilCameraModifier>(Camera->AddNewCameraModifier(UEquipmentRecoilCameraModifier::StaticClass()));
		if (!Modifier)
		{
			return;
		}
		State->Modifier = Modifier;
		State->Root = Host.GetRootInstance();
		// A higher-priority part can replace tuning without unslotting the old state owner.
		const TWeakObjectPtr<UEquipmentInstance> Source{ Binding.TuningSource };
		State->TreeHandle = State->Root->OnAttachmentTreeChanged.AddWeakLambda(&Owner, [&Owner, Index, Source]()
		{
			const UE::Equipment::TShotComponentBinding<FEquipmentComponent_Recoil> Current{ Owner };
			if (Current.StateOwner != &Owner || Current.TuningSource != Source.Get())
			{
				const auto Bound{ BindForUpdate(Owner, Index, FEquipmentComponent_Recoil::StaticStruct()) };
				if (auto* Local{ Bound.GetLocalState<FComponentLocalState_Recoil>() })
				{
					ClearCamera(*Local);
				}
			}
		});
	}

	const auto* Profile{ Binding.Tuning->Profile ? Binding.Tuning->Profile.Get() : GetDefault<UEquipmentRecoilProfile>() };
	Modifier->AddShot(*Pawn, *Profile, Now, &Host);
}

void UEquipmentGlobalSystem_Recoil::Deactivate(const FEquipmentGlobalContext& Context)
{
	if (FComponentLocalState_Recoil* const State{ Context.GetLocalState<FComponentLocalState_Recoil>() })
	{
		State->bEquipped = false;
		ClearCamera(*State);
	}
}

const UScriptStruct* UEquipmentGlobalSystem_Recoil::GetTargetComponentType() const
{
	return FEquipmentComponent_Recoil::StaticStruct();
}

void UEquipmentGlobalSystem_Recoil::OnEquipBegin(const FEquipmentGlobalContext& Context, FConstStructView ComponentData) const
{
	if (auto* State{ Context.GetLocalState<FComponentLocalState_Recoil>() })
	{
		State->bEquipped = true;
	}
}

void UEquipmentGlobalSystem_Recoil::OnUnequipBegin(const FEquipmentGlobalContext& Context, FConstStructView ComponentData) const
{
	Deactivate(Context);
}

void UEquipmentGlobalSystem_Recoil::OnUnslotted(const FEquipmentGlobalContext& Context, FConstStructView ComponentData) const
{
	Deactivate(Context);
}

void UEquipmentGlobalSystem_Recoil::OnOwnerControllerChanged(const FEquipmentGlobalContext& Context, FConstStructView ComponentData) const
{
	if (FComponentLocalState_Recoil* const State{ Context.GetLocalState<FComponentLocalState_Recoil>() })
	{
		ClearCamera(*State);
	}
}

#if WITH_EDITOR
void UEquipmentGlobalSystem_Recoil::ValidateBinding(const UEquipmentDefinition& Owner, const int32 Index, FDataValidationContext& Context) const
{
	if (Owner.PartRole != EEquipmentPartRole::HostModifier && !Owner.FindComponent<FEquipmentComponent_TriggerMode>())
	{
		Context.AddWarning(NSLOCTEXT("CommonEquipmentComponents", "RecoilMissingTrigger", "Equipment Recoil needs a Trigger Mode or a custom firing driver that calls NotifyShotFired."));
	}
}
#endif

#if WITH_GAMEPLAY_DEBUGGER
FString UEquipmentGlobalSystem_Recoil::DescribeIntegration(const FEquipmentGlobalDebugContext& Context, FConstStructView Config) const
{
	const auto& Profile{ Config.Get<FEquipmentComponent_Recoil>().Profile };
	const auto* State{ Context.GetLocalState<FComponentLocalState_Recoil>() };
	const bool bActive{ State && State->Modifier.IsValid() && !State->Modifier->IsDisabled() };
	return FString::Printf(TEXT("Profile: %s  Camera: %s"), Profile ? *Profile->GetName() : TEXT("Default rifle"),
		bActive ? TEXT("Active") : TEXT("Idle"));
}
#endif

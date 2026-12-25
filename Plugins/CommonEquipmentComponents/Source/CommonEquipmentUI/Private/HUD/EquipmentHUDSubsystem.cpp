#include "HUD/EquipmentHUDSubsystem.h"

#include "Blueprint/UserWidget.h"
#include "Components/EquipmentComponent_HUD.h"
#include "Engine/AssetManager.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "EquipmentInstance.h"
#include "EquipmentManagerComponent.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "UObject/UObjectGlobals.h"
#include "ViewModels/EquipmentHUDViewModel.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(EquipmentHUDSubsystem)

struct FEquipmentHUDMount
{
	TWeakObjectPtr<UEquipmentHUDSubsystem> PlayerHUD;
	TWeakObjectPtr<UEquipmentInstance> Source;
	TWeakObjectPtr<UEquipmentHUDViewModel> ViewModel;
	uint64 Reticle{};
	uint64 ResourceBar{};
};

bool FEquipmentHUDRegistration::MatchesSource(const UEquipmentInstance* Source) const
{
	return Source && SourceInstance.Get() == Source;
}

UEquipmentHUDViewModel* UEquipmentHUDSubsystem::FindViewModel(const UEquipmentInstance* Root) const
{
	if (Root)
	{
		for (const auto& Binding : ActiveMounts)
		{
			if (Binding->Source.Get() == Root) return Binding->ViewModel.Get();
		}
	}
	return nullptr;
}

void UEquipmentHUDSubsystem::Mount(UEquipmentInstance& Root, const FEquipmentComponent_HUD& Settings, FComponentLocalState_HUD& State)
{
	if (Root.GetParentInstance()) return;
	auto* PlayerHUD{ GetForPawn(Root.GetOwnerPawn()) };
	if (!PlayerHUD || (Settings.ReticleWidgetClass.IsNull() && Settings.ResourceBarWidgetClass.IsNull()))
	{
		Unmount(State);
		return;
	}
	if (const auto Existing{ State.Mount.Pin() }; Existing && Existing->PlayerHUD.Get() == PlayerHUD)
	{
		PlayerHUD->NotifyDualWieldStateChanged(Root.GetOwningManager());
		return;
	}
	Unmount(State);
	if (PlayerHUD->FindViewModel(&Root)) return;
	auto* Class{ Settings.ViewModelClass.Get() };
	if (!Class || !Class->IsChildOf(UEquipmentHUDViewModel::StaticClass()) || Class->HasAnyClassFlags(CLASS_Abstract))
	{
		Class = UEquipmentHUDViewModel::StaticClass();
	}
	auto* VM{ NewObject<UEquipmentHUDViewModel>(PlayerHUD, Class) };
	const TSharedPtr<FEquipmentHUDMount> Binding{ MakeShared<FEquipmentHUDMount>() };
	Binding->PlayerHUD = PlayerHUD;
	Binding->Source = &Root;
	Binding->ViewModel = VM;
	PlayerHUD->ActiveMounts.Add(Binding);
	State.Mount = Binding;
	VM->InitializeForEquipment(&Root, Settings.ResourceIdTag);

	// A synchronous widget callback can unmount or replace this root before registration returns.
	const auto Register = [&](const EEquipmentHUDWidgetRole Role, const TSoftClassPtr<UUserWidget>& Widget)
	{
		if (Widget.IsNull() || !PlayerHUD->ActiveMounts.Contains(Binding)) return uint64{};
		const auto Id{ PlayerHUD->RegisterEquipmentWidget(Role, Widget, VM, &Root, Settings.SortOrder) };
		if (!PlayerHUD->ActiveMounts.Contains(Binding)) PlayerHUD->UnregisterEquipmentWidget(Id);
		return Id;
	};
	Binding->Reticle = Register(EEquipmentHUDWidgetRole::Reticle, Settings.ReticleWidgetClass);
	Binding->ResourceBar = Register(EEquipmentHUDWidgetRole::ResourceBar, Settings.ResourceBarWidgetClass);
	PlayerHUD->NotifyDualWieldStateChanged(Root.GetOwningManager());
}

void UEquipmentHUDSubsystem::Unmount(FComponentLocalState_HUD& State)
{
	const auto Binding{ State.Mount.Pin() };
	State.Mount.Reset();
	if (!Binding) return;
	auto* PlayerHUD{ Binding->PlayerHUD.Get() };
	if (PlayerHUD)
	{
		PlayerHUD->ActiveMounts.Remove(Binding);
		PlayerHUD->UnregisterEquipmentWidget(Binding->Reticle);
		PlayerHUD->UnregisterEquipmentWidget(Binding->ResourceBar);
	}
	if (auto* VM{ Binding->ViewModel.Get() }) VM->Deinitialize();
	if (PlayerHUD && Binding->Source.IsValid()) PlayerHUD->NotifyDualWieldStateChanged(Binding->Source->GetOwningManager());
}

void UEquipmentHUDSubsystem::Deinitialize()
{
	ActiveMounts.Reset();
	TSet<UEquipmentHUDViewModel*> ViewModelsToDeinit;
	for (FEquipmentHUDRegistration& Reg : ActiveRegistrations)
	{
		if (Reg.LoadHandle.IsValid())
		{
			Reg.LoadHandle->CancelHandle();
			Reg.LoadHandle.Reset();
		}
		if (UEquipmentHUDViewModel* VM = Reg.ViewModel.Get())
		{
			ViewModelsToDeinit.Add(VM);
		}
	}

	ActiveRegistrations.Reset();

	for (UEquipmentHUDViewModel* VM : ViewModelsToDeinit)
	{
		VM->Deinitialize();
	}

	Super::Deinitialize();
}

UEquipmentHUDSubsystem* UEquipmentHUDSubsystem::GetForPawn(const APawn* Pawn)
{
	if (!Pawn || !Pawn->IsLocallyControlled())
	{
		return nullptr;
	}

	const UWorld* World = Pawn->GetWorld();
	if (World && World->IsNetMode(NM_DedicatedServer))
	{
		return nullptr;
	}

	const APlayerController* PC = Cast<APlayerController>(Pawn->GetController());
	const ULocalPlayer* LocalPlayer = PC ? PC->GetLocalPlayer() : nullptr;
	return LocalPlayer ? LocalPlayer->GetSubsystem<UEquipmentHUDSubsystem>() : nullptr;
}

uint64 UEquipmentHUDSubsystem::RegisterEquipmentWidget(
	const EEquipmentHUDWidgetRole Role,
	const TSoftClassPtr<UUserWidget>& WidgetClass,
	UEquipmentHUDViewModel* ViewModel,
	UEquipmentInstance* SourceInstance,
	const int32 SortOrder)
{
	if (WidgetClass.IsNull() || !ViewModel)
	{
		return 0;
	}

	FEquipmentHUDRegistration& Entry = ActiveRegistrations.AddDefaulted_GetRef();
	Entry.RegistrationId = NextRegistrationId++;
	if (NextRegistrationId == 0)
	{
		NextRegistrationId = 1;
	}
	Entry.Role = Role;
	Entry.WidgetClass = WidgetClass;
	Entry.ViewModel = ViewModel;
	Entry.SortOrder = SortOrder;
	Entry.SourceInstance = SourceInstance;

	const uint64 RegId = Entry.RegistrationId;

	if (UClass* AlreadyLoaded = WidgetClass.Get())
	{
		Entry.LoadedWidgetClass = AlreadyLoaded;
		OnRoleRegistrationsChanged.Broadcast(Role);
		return RegId;
	}

	TWeakObjectPtr<UEquipmentHUDSubsystem> WeakThis(this);
	Entry.LoadHandle = UAssetManager::GetStreamableManager().RequestAsyncLoad(
		WidgetClass.ToSoftObjectPath(),
		FStreamableDelegate::CreateLambda([WeakThis, RegId]()
		{
			if (UEquipmentHUDSubsystem* Self = WeakThis.Get())
			{
				Self->HandleWidgetClassLoaded(RegId);
			}
		}));

	return RegId;
}

void UEquipmentHUDSubsystem::UnregisterEquipmentWidget(const uint64 RegistrationId)
{
	if (RegistrationId == 0)
	{
		return;
	}

	for (int32 Idx = 0; Idx < ActiveRegistrations.Num(); ++Idx)
	{
		if (ActiveRegistrations[Idx].RegistrationId == RegistrationId)
		{
			const EEquipmentHUDWidgetRole RemovedRole = ActiveRegistrations[Idx].Role;
			if (ActiveRegistrations[Idx].LoadHandle.IsValid())
			{
				ActiveRegistrations[Idx].LoadHandle->CancelHandle();
				ActiveRegistrations[Idx].LoadHandle.Reset();
			}
			ActiveRegistrations.RemoveAt(Idx);
			OnRoleRegistrationsChanged.Broadcast(RemovedRole);
			return;
		}
	}
}

void UEquipmentHUDSubsystem::NotifyDualWieldStateChanged(const UEquipmentManagerComponent* Manager)
{
	TSet<UEquipmentHUDViewModel*> UniqueViewModels;
	for (const FEquipmentHUDRegistration& Reg : ActiveRegistrations)
	{
		UEquipmentHUDViewModel* VM = Reg.ViewModel.Get();
		const UEquipmentInstance* Inst = Reg.SourceInstance.Get();
		if (VM && (!Manager || (Inst && Inst->GetOwningManager() == Manager)))
		{
			UniqueViewModels.Add(VM);
		}
	}

	for (UEquipmentHUDViewModel* VM : UniqueViewModels)
	{
		VM->RefreshDualWieldState();
	}
}

void UEquipmentHUDSubsystem::GetLoadedRegistrationsForRole(
	const EEquipmentHUDWidgetRole Role,
	TArray<FEquipmentHUDRegistration>& OutRegistrations) const
{
	OutRegistrations.Reset();

	for (const FEquipmentHUDRegistration& Reg : ActiveRegistrations)
	{
		if (Reg.Role == Role && Reg.LoadedWidgetClass != nullptr)
		{
			OutRegistrations.Add(Reg);
		}
	}

	OutRegistrations.Sort([](const FEquipmentHUDRegistration& A, const FEquipmentHUDRegistration& B)
	{
		if (A.SortOrder != B.SortOrder)
		{
			return A.SortOrder < B.SortOrder;
		}
		return A.RegistrationId < B.RegistrationId;
	});
}

void UEquipmentHUDSubsystem::HandleWidgetClassLoaded(const uint64 RegistrationId)
{
	for (FEquipmentHUDRegistration& Reg : ActiveRegistrations)
	{
		if (Reg.RegistrationId == RegistrationId)
		{
			Reg.LoadHandle.Reset();
			Reg.LoadedWidgetClass = Reg.WidgetClass.Get();
			if (Reg.LoadedWidgetClass)
			{
				OnRoleRegistrationsChanged.Broadcast(Reg.Role);
			}
			return;
		}
	}
}

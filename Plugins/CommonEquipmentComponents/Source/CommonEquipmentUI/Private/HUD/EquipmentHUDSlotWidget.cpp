#include "HUD/EquipmentHUDSlotWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/PanelSlot.h"
#include "Components/PanelWidget.h"
#include "Components/SlateWrapperTypes.h"
#include "Engine/LocalPlayer.h"
#include "GameFramework/PlayerController.h"
#include "HUD/EquipmentHUDSubsystem.h"
#include "HUD/EquipmentReticleWidget.h"
#include "MVVMSubsystem.h"
#include "Templates/Casts.h"
#include "Types/SlateEnums.h"
#include "UObject/Class.h"
#include "View/MVVMView.h"
#include "ViewModels/EquipmentHUDViewModel.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(EquipmentHUDSlotWidget)

void UEquipmentHUDSlotWidget::GetMountedWidgets(TArray<UUserWidget*>& OutWidgets) const
{
	OutWidgets.Reset(MountedEntries.Num());
	for (const FEquipmentHUDMountedEntry& Entry : MountedEntries)
	{
		if (UUserWidget* Widget = Entry.Widget.Get())
		{
			OutWidgets.Add(Widget);
		}
	}
}

TSharedRef<SWidget> UEquipmentHUDSlotWidget::RebuildWidget()
{
	if (WidgetTree && !WidgetTree->RootWidget)
	{
		WidgetTree->RootWidget = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass(), TEXT("RootOverlay"));
	}
	return Super::RebuildWidget();
}

void UEquipmentHUDSlotWidget::NativeConstruct()
{
	Super::NativeConstruct();

	if (const ULocalPlayer* LP = GetOwningLocalPlayer())
	{
		if (UEquipmentHUDSubsystem* Subsystem = LP->GetSubsystem<UEquipmentHUDSubsystem>())
		{
			BoundSubsystem = Subsystem;
			if (!RoleChangedHandle.IsValid())
			{
				RoleChangedHandle = Subsystem->OnRoleRegistrationsChanged.AddUObject(
					this,
					&UEquipmentHUDSlotWidget::HandleRoleRegistrationsChanged);
			}
		}
	}

	RebuildMountedWidgets();
}

void UEquipmentHUDSlotWidget::NativeDestruct()
{
	if (UEquipmentHUDSubsystem* Subsystem = BoundSubsystem.Get())
	{
		if (RoleChangedHandle.IsValid())
		{
			Subsystem->OnRoleRegistrationsChanged.Remove(RoleChangedHandle);
		}
	}
	RoleChangedHandle.Reset();
	BoundSubsystem.Reset();

	UnmountAllWidgets();
	Super::NativeDestruct();
}

void UEquipmentHUDSlotWidget::NativeTick(const FGeometry& MyGeometry, const float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);

	for (const FEquipmentHUDMountedEntry& Entry : MountedEntries)
	{
		if (UEquipmentHUDViewModel* VM = Entry.ViewModel.Get())
		{
			if (WidgetRole == EEquipmentHUDWidgetRole::Reticle)
			{
				VM->RefreshReticle();
			}
			if (VM->NeedsContinuousRefresh())
			{
				VM->RefreshDynamicFields();
			}
		}
	}
	RefreshReticleVisibility();
}

void UEquipmentHUDSlotWidget::RefreshReticleVisibility()
{
	if (WidgetRole != EEquipmentHUDWidgetRole::Reticle) return;

	bool bShowIdle{ true };
	for (auto& Entry : MountedEntries)
	{
		auto* Widget{ Entry.Widget.Get() };
		const auto* VM{ Entry.ViewModel.Get() };
		if (!Widget || !VM) continue;

		const bool bShowEquipment{ VM->ShouldShowEquipmentReticle(IdleReticleWidget != nullptr) };
		if (bShowEquipment) bShowIdle = false;
		bool bShowWidget{ bShowEquipment };
		if (auto* Reticle{ Cast<UEquipmentReticleWidget>(Widget) })
		{
			const bool bReload{ VM->ShouldShowReloadReticle() };
			if (bReload) bShowIdle = false;
			Reticle->SetAimMarksVisible(bShowEquipment);
			bShowWidget = bShowEquipment || bReload || VM->GetReticleFeedback().HitMarkerOpacity > 0.f;
		}

		// Reattaching a surviving widget can reset its visibility in NativeConstruct.
		if (!bShowWidget)
		{
			const auto CurrentVisibility{ Widget->GetVisibility() };
			if (CurrentVisibility == ESlateVisibility::Collapsed) continue;
			Entry.VisibilityBeforeHiding = CurrentVisibility;
			Widget->SetVisibility(ESlateVisibility::Collapsed);
		}
		else if (Entry.VisibilityBeforeHiding.IsSet())
		{
			const auto PreviousVisibility{ Entry.VisibilityBeforeHiding.GetValue() };
			Entry.VisibilityBeforeHiding.Reset();
			Widget->SetVisibility(PreviousVisibility);
		}
	}

	if (IdleReticleWidget)
	{
		const auto IdleVisibility{ bShowIdle ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed };
		if (IdleReticleWidget->GetVisibility() != IdleVisibility) IdleReticleWidget->SetVisibility(IdleVisibility);
	}
}

void UEquipmentHUDSlotWidget::OnEquipmentWidgetMounted_Implementation(
	UUserWidget* MountedWidget,
	UEquipmentHUDViewModel* ViewModel)
{
}

void UEquipmentHUDSlotWidget::OnEquipmentWidgetUnmounted_Implementation(UUserWidget* UnmountedWidget)
{
}

void UEquipmentHUDSlotWidget::HandleRoleRegistrationsChanged(const EEquipmentHUDWidgetRole ChangedRole)
{
	if (ChangedRole == WidgetRole)
	{
		RebuildMountedWidgets();
	}
}

void UEquipmentHUDSlotWidget::RebuildMountedWidgets()
{
	UEquipmentHUDSubsystem* Subsystem = BoundSubsystem.Get();
	UPanelWidget* Container = ResolveSlotContainer();
	if (!Subsystem || !Container)
	{
		UnmountAllWidgets();
		return;
	}

	TArray<FEquipmentHUDRegistration> Desired;
	Subsystem->GetLoadedRegistrationsForRole(WidgetRole, Desired);
	if (bSingleActiveWidget && Desired.Num() > 1)
	{
		Desired.SetNum(1);
	}

	TMap<uint64, FEquipmentHUDMountedEntry> ExistingById;
	ExistingById.Reserve(MountedEntries.Num());
	for (FEquipmentHUDMountedEntry& Entry : MountedEntries)
	{
		ExistingById.Add(Entry.RegistrationId, MoveTemp(Entry));
	}
	MountedEntries.Reset();

	TSet<uint64> DesiredIds;
	DesiredIds.Reserve(Desired.Num());
	for (const FEquipmentHUDRegistration& Reg : Desired)
	{
		DesiredIds.Add(Reg.RegistrationId);
	}

	// Unmount entries no longer present
	for (const TPair<uint64, FEquipmentHUDMountedEntry>& Pair : ExistingById)
	{
		if (!DesiredIds.Contains(Pair.Key))
		{
			if (UUserWidget* OldWidget = Pair.Value.Widget.Get())
			{
				OnEquipmentWidgetUnmounted(OldWidget);
				OldWidget->RemoveFromParent();
			}
		}
	}

	// Keep the HUD's idle widget in place across equipment changes.
	for (int32 Index{ Container->GetChildrenCount() - 1 }; Index >= 0; --Index)
	{
		if (Container->GetChildAt(Index) != IdleReticleWidget) Container->RemoveChildAt(Index);
	}

	const auto AddWidget = [this, Container](UUserWidget* Widget)
	{
		UPanelSlot* const AddedSlot{ Container->AddChild(Widget) };
		if (Widget == IdleReticleWidget || Widget->IsA<UEquipmentReticleWidget>())
		{
			if (UOverlaySlot* Overlay{ Cast<UOverlaySlot>(AddedSlot) })
			{
				Overlay->SetHorizontalAlignment(HAlign_Fill);
				Overlay->SetVerticalAlignment(VAlign_Fill);
			}
		}
	};

	APlayerController* OwningPC = GetOwningPlayer();
	if (WidgetRole == EEquipmentHUDWidgetRole::Reticle && !IdleReticleWidget && IdleReticleWidgetClass
		&& Container->CanHaveMultipleChildren() && !IdleReticleWidgetClass->IsChildOf(StaticClass()))
	{
		IdleReticleWidget = CreateWidget<UUserWidget>(OwningPC, IdleReticleWidgetClass);
		if (IdleReticleWidget) AddWidget(IdleReticleWidget);
	}

	for (const FEquipmentHUDRegistration& Reg : Desired)
	{
		FEquipmentHUDMountedEntry* Surviving = ExistingById.Find(Reg.RegistrationId);
		if (Surviving && Surviving->Widget)
		{
			AddWidget(Surviving->Widget);
			MountedEntries.Add(MoveTemp(*Surviving));
			continue;
		}

		UClass* WidgetUClass = Reg.LoadedWidgetClass.Get();
		if (!WidgetUClass || !WidgetUClass->IsChildOf(UUserWidget::StaticClass()))
		{
			continue;
		}

		UUserWidget* NewWidget = CreateWidget<UUserWidget>(OwningPC, WidgetUClass);
		if (!NewWidget)
		{
			continue;
		}

		if (Reg.ViewModel)
		{
			if (UMVVMView* View = UMVVMSubsystem::GetViewFromUserWidget(NewWidget))
			{
				View->SetViewModelByClass(Reg.ViewModel);
			}
		}

		if (UEquipmentReticleWidget* Reticle{ Cast<UEquipmentReticleWidget>(NewWidget) })
		{
			Reticle->SetEquipmentViewModel(Reg.ViewModel);
		}
		AddWidget(NewWidget);

		FEquipmentHUDMountedEntry NewEntry;
		NewEntry.RegistrationId = Reg.RegistrationId;
		NewEntry.Widget = NewWidget;
		NewEntry.ViewModel = Reg.ViewModel;
		MountedEntries.Add(MoveTemp(NewEntry));

		OnEquipmentWidgetMounted(NewWidget, Reg.ViewModel);
	}
	RefreshReticleVisibility();
}

void UEquipmentHUDSlotWidget::UnmountAllWidgets()
{
	for (FEquipmentHUDMountedEntry& Entry : MountedEntries)
	{
		if (UUserWidget* OldWidget = Entry.Widget.Get())
		{
			OnEquipmentWidgetUnmounted(OldWidget);
			OldWidget->RemoveFromParent();
		}
	}
	MountedEntries.Reset();
	if (IdleReticleWidget)
	{
		IdleReticleWidget->RemoveFromParent();
		IdleReticleWidget = nullptr;
	}
}

UPanelWidget* UEquipmentHUDSlotWidget::ResolveSlotContainer() const
{
	if (SlotContainer)
	{
		return SlotContainer.Get();
	}
	return Cast<UPanelWidget>(GetRootWidget());
}

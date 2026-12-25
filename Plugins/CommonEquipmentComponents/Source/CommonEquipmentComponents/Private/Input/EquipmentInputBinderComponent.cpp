#include "Input/EquipmentInputBinderComponent.h"

#include "Engine/LocalPlayer.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "EquipmentInputTypes.h"
#include "EquipmentManagerComponent.h"
#include "EquipmentTypes.h"
#include "GameFramework/Controller.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Input/EquipmentInputConfig.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "InputTriggers.h"
#include "Templates/UnrealTemplate.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(EquipmentInputBinderComponent)

UEquipmentInputBinderComponent::UEquipmentInputBinderComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

void UEquipmentInputBinderComponent::BeginPlay()
{
	Super::BeginPlay();

	if (APawn* Pawn = Cast<APawn>(GetOwner()))
	{
		Pawn->ReceiveControllerChangedDelegate.AddDynamic(
			this, &UEquipmentInputBinderComponent::HandlePawnControllerChanged);

		if (Pawn->IsLocallyControlled() && Pawn->GetController())
		{
			AddMappingContextForController(Pawn->GetController());
			if (UEnhancedInputComponent* EIC = Cast<UEnhancedInputComponent>(Pawn->InputComponent))
			{
				BindInputActions(EIC);
			}
		}
	}
}

void UEquipmentInputBinderComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (APawn* Pawn = Cast<APawn>(GetOwner()))
	{
		Pawn->ReceiveControllerChangedDelegate.RemoveDynamic(
			this, &UEquipmentInputBinderComponent::HandlePawnControllerChanged);
	}

	if (const AController* LastController = MappedController.Get())
	{
		RemoveMappingContextForController(LastController);
	}
	UnbindInputActions();

	Super::EndPlay(EndPlayReason);
}

void UEquipmentInputBinderComponent::HandlePawnControllerChanged(
	APawn* Pawn,
	AController* OldController,
	AController* NewController)
{
	if (OldController == NewController)
	{
		return;
	}
	if (OldController)
	{
		RemoveMappingContextForController(OldController);
	}

	if (!ClearBindings())
	{
		return;
	}
	if (NewController && Pawn && Pawn->IsLocallyControlled())
	{
		AddMappingContextForController(NewController);
		if (UEnhancedInputComponent* EIC{ Cast<UEnhancedInputComponent>(Pawn->InputComponent) })
		{
			BindInputActions(EIC);
		}
	}
}

void UEquipmentInputBinderComponent::BindInputActions(UEnhancedInputComponent* EnhancedInputComponent)
{
	if (!ClearBindings())
	{
		return;
	}

	const APawn* Pawn = Cast<APawn>(GetOwner());
	if (!Pawn || !Pawn->IsLocallyControlled() || !EnhancedInputComponent || !InputConfig)
	{
		return;
	}

	BoundInputComponent = EnhancedInputComponent;
	for (const FEquipmentInputActionMapping& Mapping : InputConfig->InputActions)
	{
		if (!Mapping.InputAction || !Mapping.InputTag.IsValid())
		{
			continue;
		}

		const int32 Index{ BoundActions.Add({ Mapping.InputTag, {}, 0 }) };
		const auto Bind{ [&](const ETriggerEvent Trigger, const EEquipmentInputEvent Event)
		{
			BoundHandles.Add(EnhancedInputComponent->BindAction(
				Mapping.InputAction.Get(), Trigger, this, &UEquipmentInputBinderComponent::HandleAction,
				BindingRevision, Index, Event).GetHandle());
		} };
		if (Mapping.bReacquireWhileHeld)
		{
			Bind(ETriggerEvent::Triggered, EEquipmentInputEvent::Held);
		}
		else
		{
			Bind(ETriggerEvent::Started, EEquipmentInputEvent::Pressed);
		}
		Bind(ETriggerEvent::Completed, EEquipmentInputEvent::Released);
		Bind(ETriggerEvent::Canceled, EEquipmentInputEvent::Canceled);
	}
}

void UEquipmentInputBinderComponent::UnbindInputActions()
{
	ClearBindings();
}

bool UEquipmentInputBinderComponent::ClearBindings()
{
	const uint32 Revision{ ++BindingRevision };
	const auto PreviousActions{ MoveTemp(BoundActions) };
	if (UEnhancedInputComponent* EIC = BoundInputComponent.Get())
	{
		for (const uint32 Handle : BoundHandles)
		{
			EIC->RemoveBindingByHandle(Handle);
		}
	}
	BoundHandles.Reset();
	BoundInputComponent.Reset();
	for (const FBoundAction& Action : PreviousActions)
	{
		Action.Finish(EEquipmentInputEvent::Canceled);
	}
	// A cancellation listener may have installed a newer configuration.
	return Revision == BindingRevision;
}

void UEquipmentInputBinderComponent::SetInputConfig(const UEquipmentInputConfig* NewConfig)
{
	if (InputConfig == NewConfig)
	{
		return;
	}

	const AController* CurrentController = MappedController.Get();
	UEnhancedInputComponent* CurrentEIC = BoundInputComponent.Get();

	if (CurrentController)
	{
		RemoveMappingContextForController(CurrentController);
	}
	if (!ClearBindings())
	{
		return;
	}

	InputConfig = NewConfig;

	if (const APawn* Pawn = Cast<APawn>(GetOwner()); Pawn && Pawn->IsLocallyControlled())
	{
		if (Pawn->GetController())
		{
			AddMappingContextForController(Pawn->GetController());
		}
		if (!CurrentEIC)
		{
			CurrentEIC = Cast<UEnhancedInputComponent>(Pawn->InputComponent);
		}
		if (CurrentEIC)
		{
			BindInputActions(CurrentEIC);
		}
	}
}

void UEquipmentInputBinderComponent::FBoundAction::Finish(const EEquipmentInputEvent Event) const
{
	if (UEquipmentManagerComponent* Target{ Manager.Get() })
	{
		const auto* Route{ Target->GetActiveInputRoutes().Find(InputTag) };
		if (Route && Route->PressId == PressId)
		{
			Target->HandleRawInput(InputTag, Event);
		}
	}
}

void UEquipmentInputBinderComponent::HandleAction(const uint32 Revision, const int32 Index, const EEquipmentInputEvent Event)
{
	// Enhanced Input may have cloned delegates for this frame before a rebind.
	if (Revision != BindingRevision || !BoundActions.IsValidIndex(Index))
	{
		return;
	}
	FBoundAction Action{ BoundActions[Index] };
	if (Event == EEquipmentInputEvent::Released || Event == EEquipmentInputEvent::Canceled)
	{
		BoundActions[Index].Manager.Reset();
		BoundActions[Index].PressId = 0;
		Action.Finish(Event);
		return;
	}

	auto* Manager{ Action.Manager.Get() };
	if (!Manager && GetOwner())
	{
		Manager = GetOwner()->FindComponentByClass<UEquipmentManagerComponent>();
	}
	if (!Manager)
	{
		return;
	}
	// The manager sends Held to an existing route. Only acquire a new press if the tag is free.
	Action.Manager = Manager;
	Action.PressId = Event == EEquipmentInputEvent::Held
		? Manager->TryBeginInputPress(Action.InputTag, {})
		: Manager->BeginInputPress(Action.InputTag);
	if (!Action.PressId) { return; }
	if (Revision != BindingRevision)
	{
		// A global system unbound us synchronously during Pressed.
		Action.Finish(EEquipmentInputEvent::Canceled);
		return;
	}
	const auto* Route{ Manager->GetActiveInputRoutes().Find(Action.InputTag) };
	if (Route && Route->PressId == Action.PressId)
	{
		BoundActions[Index] = Action;
	}
}

void UEquipmentInputBinderComponent::AddMappingContextForController(const AController* Controller)
{
	if (bMappingContextAdded || !InputConfig || !InputConfig->MappingContext)
	{
		return;
	}

	if (UEnhancedInputLocalPlayerSubsystem* Subsystem = ResolveSubsystem(Controller))
	{
		Subsystem->AddMappingContext(InputConfig->MappingContext.Get(), InputConfig->MappingPriority);
		bMappingContextAdded = true;
		MappedController = Controller;
	}
}

void UEquipmentInputBinderComponent::RemoveMappingContextForController(const AController* Controller)
{
	if (!bMappingContextAdded)
	{
		return;
	}

	if (UEnhancedInputLocalPlayerSubsystem* Subsystem = ResolveSubsystem(Controller))
	{
		if (InputConfig && InputConfig->MappingContext)
		{
			Subsystem->RemoveMappingContext(InputConfig->MappingContext.Get());
		}
	}
	bMappingContextAdded = false;
	MappedController.Reset();
}

UEnhancedInputLocalPlayerSubsystem* UEquipmentInputBinderComponent::ResolveSubsystem(const AController* Controller)
{
	if (const APlayerController* PC = Cast<APlayerController>(Controller))
	{
		if (const ULocalPlayer* LP = PC->GetLocalPlayer())
		{
			return LP->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>();
		}
	}
	return nullptr;
}

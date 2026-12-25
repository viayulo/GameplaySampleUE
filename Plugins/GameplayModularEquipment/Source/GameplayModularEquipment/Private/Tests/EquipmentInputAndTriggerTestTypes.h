#pragma once

#include "EquipmentComponent.h"
#include "EquipmentGlobalSystem.h"
#include "EquipmentGlobalContext.h"
#include "EquipmentGameplayTags.h"
#include "EquipmentManagerComponent.h"
#include "EquipmentTypes.h"

#include "EquipmentInputAndTriggerTestTypes.generated.h"

namespace UE::Equipment::Tests
{
	struct FRecordedInputAction
	{
		FName GlobalSystemName;
		TObjectPtr<UEquipmentInstance> Instance{ nullptr };
		FGameplayTag ActionTag;
		EEquipmentInputEvent Event{ EEquipmentInputEvent::Pressed };
		bool bObserved{ false };
	};

	inline TArray<FRecordedInputAction> GRecordedInputs;
} // namespace UE::Equipment::Tests

USTRUCT(meta = (Hidden))
struct FTestInputComponent_LocalOnly : public FEquipmentComponent
{
	GENERATED_BODY()

	UPROPERTY()
	FGameplayTagContainer HandledActionTags;
};

USTRUCT(meta = (Hidden))
struct FTestInputComponent_ServerOnly : public FEquipmentComponent
{
	GENERATED_BODY()

	UPROPERTY()
	FGameplayTagContainer HandledActionTags;
};

USTRUCT(meta = (Hidden))
struct FTestInputComponent_Both : public FEquipmentComponent
{
	GENERATED_BODY()

	UPROPERTY()
	FGameplayTagContainer HandledActionTags;

	UPROPERTY()
	FGameplayTag CancelOnPress;

	UPROPERTY()
	bool bRemoveOnPress{ false };
};

USTRUCT(meta = (Hidden))
struct FTestInputObserver_LocalOnly : public FEquipmentComponent
{
	GENERATED_BODY()

	UPROPERTY()
	FGameplayTagContainer ObservedActionTags;

	UPROPERTY()
	FGameplayTag CancelOnPress;
};

USTRUCT(meta = (Hidden))
struct FTestInputObserver_ServerOnly : public FEquipmentComponent
{
	GENERATED_BODY()

	UPROPERTY()
	FGameplayTagContainer ObservedActionTags;
};

USTRUCT(meta = (Hidden))
struct FTestInputObserver_Both : public FEquipmentComponent
{
	GENERATED_BODY()

	UPROPERTY()
	FGameplayTagContainer ObservedActionTags;
};

UCLASS(Hidden, NotBlueprintable)
class UTestInputGlobalSystem_LocalOnly : public UEquipmentGlobalSystem
{
	GENERATED_BODY()

public:
	virtual const UScriptStruct* GetTargetComponentType() const override
	{
		return FTestInputComponent_LocalOnly::StaticStruct();
	}

	virtual EEquipmentActionInputRole GetActionInputRole(
		const FEquipmentGlobalContext& Context,
		FConstStructView ComponentData,
		FGameplayTag ActionTag, int32& OutInputPriority) const override
	{
		const FTestInputComponent_LocalOnly* Comp{ ComponentData.GetPtr<FTestInputComponent_LocalOnly>() };
		if (!Comp || !ActionTag.IsValid())
		{
			return EEquipmentActionInputRole::None;
		}
		if (!Comp->HandledActionTags.IsEmpty() && !Comp->HandledActionTags.HasTagExact(ActionTag))
		{
			return EEquipmentActionInputRole::None;
		}
		return EEquipmentActionInputRole::Consumer;
	}

	virtual EEquipmentInputNetPolicy GetInputNetPolicy(FConstStructView ComponentData, FGameplayTag ActionTag) const override
	{
		return EEquipmentInputNetPolicy::LocalOnly;
	}

	virtual void OnActionInput(
		const FEquipmentGlobalContext& Context,
		FConstStructView ComponentData,
		FGameplayTag ActionTag,
		EEquipmentInputEvent InputEvent) const override
	{
		UE::Equipment::Tests::GRecordedInputs.Add({ TEXT("LocalOnly"), &Context.Instance, ActionTag, InputEvent, false });
	}
};

UCLASS(Hidden, NotBlueprintable)
class UTestInputGlobalSystem_ServerOnly : public UEquipmentGlobalSystem
{
	GENERATED_BODY()

public:
	virtual const UScriptStruct* GetTargetComponentType() const override
	{
		return FTestInputComponent_ServerOnly::StaticStruct();
	}

	virtual EEquipmentActionInputRole GetActionInputRole(
		const FEquipmentGlobalContext& Context,
		FConstStructView ComponentData,
		FGameplayTag ActionTag, int32& OutInputPriority) const override
	{
		const FTestInputComponent_ServerOnly* Comp{ ComponentData.GetPtr<FTestInputComponent_ServerOnly>() };
		if (!Comp || !ActionTag.IsValid())
		{
			return EEquipmentActionInputRole::None;
		}
		if (!Comp->HandledActionTags.IsEmpty() && !Comp->HandledActionTags.HasTagExact(ActionTag))
		{
			return EEquipmentActionInputRole::None;
		}
		return EEquipmentActionInputRole::Consumer;
	}

	virtual EEquipmentInputNetPolicy GetInputNetPolicy(FConstStructView ComponentData, FGameplayTag ActionTag) const override
	{
		return EEquipmentInputNetPolicy::ServerOnly;
	}

	virtual void OnActionInput(
		const FEquipmentGlobalContext& Context,
		FConstStructView ComponentData,
		FGameplayTag ActionTag,
		EEquipmentInputEvent InputEvent) const override
	{
		UE::Equipment::Tests::GRecordedInputs.Add({ TEXT("ServerOnly"), &Context.Instance, ActionTag, InputEvent, false });
	}
};

UCLASS(Hidden, NotBlueprintable)
class UTestInputGlobalSystem_Both : public UEquipmentGlobalSystem
{
	GENERATED_BODY()

public:
	virtual const UScriptStruct* GetTargetComponentType() const override
	{
		return FTestInputComponent_Both::StaticStruct();
	}

	virtual EEquipmentActionInputRole GetActionInputRole(
		const FEquipmentGlobalContext& Context,
		FConstStructView ComponentData,
		FGameplayTag ActionTag, int32& OutInputPriority) const override
	{
		const FTestInputComponent_Both* Comp{ ComponentData.GetPtr<FTestInputComponent_Both>() };
		if (!Comp || !ActionTag.IsValid())
		{
			return EEquipmentActionInputRole::None;
		}
		if (!Comp->HandledActionTags.IsEmpty() && !Comp->HandledActionTags.HasTagExact(ActionTag))
		{
			return EEquipmentActionInputRole::None;
		}
		return EEquipmentActionInputRole::Consumer;
	}

	virtual EEquipmentInputNetPolicy GetInputNetPolicy(FConstStructView ComponentData, FGameplayTag ActionTag) const override
	{
		return EEquipmentInputNetPolicy::Both;
	}

	virtual void OnActionInput(
		const FEquipmentGlobalContext& Context,
		FConstStructView ComponentData,
		FGameplayTag ActionTag,
		EEquipmentInputEvent InputEvent) const override
	{
		UE::Equipment::Tests::GRecordedInputs.Add({ TEXT("Both"), &Context.Instance, ActionTag, InputEvent, false });
		const auto& Data{ ComponentData.Get<FTestInputComponent_Both>() };
		if (InputEvent == EEquipmentInputEvent::Pressed && Context.Manager && Data.bRemoveOnPress)
		{
			Context.Manager->RemoveEquipment(Context.SlotTag, EquipmentTags::RemoveReason_Dropped);
			return;
		}
		if (InputEvent == EEquipmentInputEvent::Pressed && Context.Manager && Data.CancelOnPress.IsValid())
		{
			Context.Manager->HandleRawInput(Data.CancelOnPress, EEquipmentInputEvent::Canceled);
		}
	}
};

UCLASS(Hidden, NotBlueprintable)
class UTestInputObserverGlobalSystem_LocalOnly : public UEquipmentGlobalSystem
{
	GENERATED_BODY()

public:
	virtual const UScriptStruct* GetTargetComponentType() const override
	{
		return FTestInputObserver_LocalOnly::StaticStruct();
	}

	virtual EEquipmentActionInputRole GetActionInputRole(
		const FEquipmentGlobalContext& Context,
		FConstStructView ComponentData,
		FGameplayTag ActionTag, int32& OutInputPriority) const override
	{
		const FTestInputObserver_LocalOnly* Comp{ ComponentData.GetPtr<FTestInputObserver_LocalOnly>() };
		if (!Comp || !ActionTag.IsValid())
		{
			return EEquipmentActionInputRole::None;
		}
		if (!Comp->ObservedActionTags.IsEmpty() && !Comp->ObservedActionTags.HasTagExact(ActionTag))
		{
			return EEquipmentActionInputRole::None;
		}
		return EEquipmentActionInputRole::Observer;
	}

	virtual EEquipmentInputNetPolicy GetInputNetPolicy(FConstStructView ComponentData, FGameplayTag ActionTag) const override
	{
		return EEquipmentInputNetPolicy::LocalOnly;
	}

	virtual void OnActionObserved(
		const FEquipmentGlobalContext& Context,
		FConstStructView ComponentData,
		FGameplayTag ActionTag,
		EEquipmentInputEvent InputEvent) const override
	{
		UE::Equipment::Tests::GRecordedInputs.Add({ TEXT("Observer_LocalOnly"), &Context.Instance, ActionTag, InputEvent, true });
		const auto& Data{ ComponentData.Get<FTestInputObserver_LocalOnly>() };
		if (InputEvent == EEquipmentInputEvent::Pressed && Context.Manager && Data.CancelOnPress.IsValid())
		{
			Context.Manager->HandleRawInput(Data.CancelOnPress, EEquipmentInputEvent::Canceled);
		}
	}
};

UCLASS(Hidden, NotBlueprintable)
class UTestInputObserverGlobalSystem_ServerOnly : public UEquipmentGlobalSystem
{
	GENERATED_BODY()

public:
	virtual const UScriptStruct* GetTargetComponentType() const override
	{
		return FTestInputObserver_ServerOnly::StaticStruct();
	}

	virtual EEquipmentActionInputRole GetActionInputRole(
		const FEquipmentGlobalContext& Context,
		FConstStructView ComponentData,
		FGameplayTag ActionTag, int32& OutInputPriority) const override
	{
		const FTestInputObserver_ServerOnly* Comp{ ComponentData.GetPtr<FTestInputObserver_ServerOnly>() };
		if (!Comp || !ActionTag.IsValid())
		{
			return EEquipmentActionInputRole::None;
		}
		if (!Comp->ObservedActionTags.IsEmpty() && !Comp->ObservedActionTags.HasTagExact(ActionTag))
		{
			return EEquipmentActionInputRole::None;
		}
		return EEquipmentActionInputRole::Observer;
	}

	virtual EEquipmentInputNetPolicy GetInputNetPolicy(FConstStructView ComponentData, FGameplayTag ActionTag) const override
	{
		return EEquipmentInputNetPolicy::ServerOnly;
	}

	virtual void OnActionObserved(
		const FEquipmentGlobalContext& Context,
		FConstStructView ComponentData,
		FGameplayTag ActionTag,
		EEquipmentInputEvent InputEvent) const override
	{
		UE::Equipment::Tests::GRecordedInputs.Add({ TEXT("Observer_ServerOnly"), &Context.Instance, ActionTag, InputEvent, true });
	}
};

UCLASS(Hidden, NotBlueprintable)
class UTestInputObserverGlobalSystem_Both : public UEquipmentGlobalSystem
{
	GENERATED_BODY()

public:
	virtual const UScriptStruct* GetTargetComponentType() const override
	{
		return FTestInputObserver_Both::StaticStruct();
	}

	virtual EEquipmentActionInputRole GetActionInputRole(
		const FEquipmentGlobalContext& Context,
		FConstStructView ComponentData,
		FGameplayTag ActionTag, int32& OutInputPriority) const override
	{
		const FTestInputObserver_Both* Comp{ ComponentData.GetPtr<FTestInputObserver_Both>() };
		if (!Comp || !ActionTag.IsValid())
		{
			return EEquipmentActionInputRole::None;
		}
		if (!Comp->ObservedActionTags.IsEmpty() && !Comp->ObservedActionTags.HasTagExact(ActionTag))
		{
			return EEquipmentActionInputRole::None;
		}
		return EEquipmentActionInputRole::Observer;
	}

	virtual EEquipmentInputNetPolicy GetInputNetPolicy(FConstStructView ComponentData, FGameplayTag ActionTag) const override
	{
		return EEquipmentInputNetPolicy::Both;
	}

	virtual void OnActionObserved(
		const FEquipmentGlobalContext& Context,
		FConstStructView ComponentData,
		FGameplayTag ActionTag,
		EEquipmentInputEvent InputEvent) const override
	{
		UE::Equipment::Tests::GRecordedInputs.Add({ TEXT("Observer_Both"), &Context.Instance, ActionTag, InputEvent, true });
	}
};

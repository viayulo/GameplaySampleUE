#pragma once

#include "EquipmentComponent.h"
#include "EquipmentGlobalSystem.h"
#include "EquipmentGlobalContext.h"
#include "EquipmentShot.h"
#include "EquipmentInstance.h"
#include "EquipmentShotSolver.h"
#include "StructUtils/StructView.h"
#include "Templates/Function.h"

#include "EquipmentCoreTestTypes.generated.h"

namespace UE::Equipment::Tests
{
	inline bool GEnableTieTestGlobalSystems{ false };

	struct FRecordedLifecycleHook
	{
		FName HookName;
		int32 ComponentIndex{ INDEX_NONE };
		EEquipmentTransitionFlags Flags{ EEquipmentTransitionFlags::None };
		FGameplayTag ActivePoint;
		FGameplayTag RemoveReason;
	};

	inline TArray<FRecordedLifecycleHook> GRecordedHooks;
}

USTRUCT(meta = (Hidden))
struct FTestEquipmentRepState : public FEquipmentComponentState
{
	GENERATED_BODY()

	UPROPERTY()
	int32 Counter{ 0 };
};

USTRUCT(meta = (Hidden))
struct FTestEquipmentLocalState : public FEquipmentComponentState
{
	GENERATED_BODY()

	UPROPERTY()
	int32 LocalCounter{ 0 };
};

USTRUCT(meta = (Hidden))
struct FTestEquipmentComponent_Base : public FEquipmentComponent
{
	GENERATED_BODY()

	EQUIPMENT_COMPONENT_STATES(FTestEquipmentRepState, FTestEquipmentLocalState)

	UPROPERTY()
	int32 ConfigValue{ 1 };
};

USTRUCT(meta = (Hidden))
struct FTestEquipmentComponent_Derived : public FTestEquipmentComponent_Base
{
	GENERATED_BODY()

	UPROPERTY()
	int32 DerivedValue{ 2 };
};

USTRUCT(meta = (Hidden))
struct FTestEquipmentComponent_NoState : public FEquipmentComponent
{
	GENERATED_BODY()

	virtual bool RequiresGlobalSystem() const override { return false; }
};

USTRUCT(meta = (Hidden))
struct FTestEquipmentComponent_Tie : public FEquipmentComponent
{
	GENERATED_BODY()
	EQUIPMENT_SINGLETON_COMPONENT(FTestEquipmentComponent_Tie)
};

USTRUCT(meta = (Hidden))
struct FTestEquipmentComponent_Unregistered : public FEquipmentComponent
{
	GENERATED_BODY()
};

USTRUCT(meta = (Hidden))
struct FTestEquipmentComponent_LifecycleA : public FEquipmentComponent
{
	GENERATED_BODY()

	TFunction<void()> OnSlotted;
	TFunction<void()> OnUnslotted;
	TFunction<void()> OnUnequipBegin;
};

USTRUCT(meta = (Hidden))
struct FTestEquipmentComponent_LifecycleB : public FEquipmentComponent
{
	GENERATED_BODY()
};

USTRUCT(meta = (Hidden))
struct FTestEquipmentComponent_LongDebug : public FEquipmentComponent
{
	GENERATED_BODY()

	virtual bool RequiresGlobalSystem() const override { return false; }

#if WITH_GAMEPLAY_DEBUGGER
	virtual FString GetGameplayDebuggerInfo(const FEquipmentComponentDebugContext& Context) const override
	{
		return FString::ChrN(600, TEXT('X'));
	}
#endif
};

UCLASS(Hidden, NotBlueprintable)
class UTestEquipmentTraceProvider : public UEquipmentGlobalSystem, public IEquipmentTraceParamProvider
{
	GENERATED_BODY()

public:
	virtual bool ShouldAutoRegister() const override { return false; }
	virtual int32 GetPriority() const override { return 200; }
	virtual const UScriptStruct* GetTargetComponentType() const override { return FTestEquipmentComponent_Base::StaticStruct(); }
	virtual const IEquipmentTraceParamProvider* AsTraceParamProvider() const override { return this; }
	virtual bool QueryProjectileTraceParams(FConstStructView Config, FEquipmentProjectileTraceParams& Out) const override
	{
		Out.ProbeRadiusCm = static_cast<float>(Config.Get<FTestEquipmentComponent_Base>().ConfigValue);
		return Out.ProbeRadiusCm > 0.0f;
	}
};

UCLASS(Hidden, NotBlueprintable)
class UTestEquipmentGlobalSystem_Base : public UEquipmentGlobalSystem
{
	GENERATED_BODY()

public:
	virtual const UScriptStruct* GetTargetComponentType() const override
	{
		return FTestEquipmentComponent_Base::StaticStruct();
	}

	virtual int32 GetPriority() const override
	{
		return 0;
	}

	virtual void OnEquipmentEvent(
		const FEquipmentGlobalContext& Context,
		FConstStructView ComponentData,
		const FEquipmentEvent& Event) const override
	{
		if (FTestEquipmentLocalState* Local = Context.GetLocalState<FTestEquipmentLocalState>())
		{
			++Local->LocalCounter;
		}
	}
};

UCLASS(Hidden, NotBlueprintable)
class UTestEquipmentGlobalSystem_HighPrio : public UEquipmentGlobalSystem
{
	GENERATED_BODY()

public:
	virtual const UScriptStruct* GetTargetComponentType() const override
	{
		return FTestEquipmentComponent_Base::StaticStruct();
	}

	virtual int32 GetPriority() const override
	{
		return 10;
	}

	virtual void OnEquipmentEvent(
		const FEquipmentGlobalContext& Context,
		FConstStructView ComponentData,
		const FEquipmentEvent& Event) const override
	{
		if (FTestEquipmentLocalState* Local = Context.GetLocalState<FTestEquipmentLocalState>())
		{
			Local->LocalCounter += 10;
			if (Event.EventTag.GetTagName() == FName(TEXT("Test.Equipment.TriggerReentrant")))
			{
				FEquipmentEvent NestedEvent;
				NestedEvent.EventTag = FGameplayTag::EmptyTag;
				Context.RequestFollowUpEvent(NestedEvent);
			}
		}
	}
};

UCLASS(Hidden, NotBlueprintable)
class UTestEquipmentGlobalSystem_TieA : public UEquipmentGlobalSystem
{
	GENERATED_BODY()

public:
	virtual const UScriptStruct* GetTargetComponentType() const override
	{
		return UE::Equipment::Tests::GEnableTieTestGlobalSystems ? FTestEquipmentComponent_Tie::StaticStruct() : nullptr;
	}

	virtual int32 GetPriority() const override
	{
		return 5;
	}
};

UCLASS(Hidden, NotBlueprintable)
class UTestEquipmentGlobalSystem_TieB : public UEquipmentGlobalSystem
{
	GENERATED_BODY()

public:
	virtual const UScriptStruct* GetTargetComponentType() const override
	{
		return UE::Equipment::Tests::GEnableTieTestGlobalSystems ? FTestEquipmentComponent_Tie::StaticStruct() : nullptr;
	}

	virtual int32 GetPriority() const override
	{
		return 5;
	}
};

UCLASS(Hidden, NotBlueprintable)
class UTestEquipmentGlobalSystem_Manual : public UEquipmentGlobalSystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldAutoRegister() const override { return false; }
	virtual int32 GetPriority() const override { return 100; }
	virtual const UScriptStruct* GetTargetComponentType() const override
	{
		return FTestEquipmentComponent_LifecycleA::StaticStruct();
	}
};

UCLASS(Hidden, NotBlueprintable)
class UTestEquipmentGlobalSystem_LifecycleA : public UEquipmentGlobalSystem
{
	GENERATED_BODY()

public:
	virtual const UScriptStruct* GetTargetComponentType() const override
	{
		return FTestEquipmentComponent_LifecycleA::StaticStruct();
	}

	virtual void OnParentAttachmentChanged(const FEquipmentGlobalContext& Context, FConstStructView) const override
	{
		UE::Equipment::Tests::GRecordedHooks.Add({ TEXT("OnParentAttachmentChanged"), Context.ComponentIndex, Context.Flags, Context.ActiveWieldingPoint, Context.RemoveReason });
	}
	virtual void OnExecutionPartitionChanged(const FEquipmentGlobalContext& Context, FConstStructView) const override
	{
		UE::Equipment::Tests::GRecordedHooks.Add({ TEXT("OnExecutionPartitionChanged"), Context.ComponentIndex, Context.Flags, Context.ActiveWieldingPoint, Context.RemoveReason });
	}
	virtual void OnSlotted(const FEquipmentGlobalContext& Context, FConstStructView ComponentData) const override
	{
		UE::Equipment::Tests::GRecordedHooks.Add({ TEXT("OnSlotted"), Context.ComponentIndex, Context.Flags, Context.ActiveWieldingPoint, Context.RemoveReason });
		if (const auto& Hook{ ComponentData.Get<FTestEquipmentComponent_LifecycleA>().OnSlotted })
		{
			Hook();
		}
	}
	virtual void OnUnslotted(const FEquipmentGlobalContext& Context, FConstStructView ComponentData) const override
	{
		UE::Equipment::Tests::GRecordedHooks.Add({ TEXT("OnUnslotted"), Context.ComponentIndex, Context.Flags, Context.ActiveWieldingPoint, Context.RemoveReason });
		if (const auto& Hook{ ComponentData.Get<FTestEquipmentComponent_LifecycleA>().OnUnslotted })
		{
			Hook();
		}
	}
	virtual void OnEquipBegin(const FEquipmentGlobalContext& Context, FConstStructView ComponentData) const override
	{
		UE::Equipment::Tests::GRecordedHooks.Add({ TEXT("OnEquipBegin"), Context.ComponentIndex, Context.Flags, Context.ActiveWieldingPoint, Context.RemoveReason });
	}
	virtual void OnEquipped(const FEquipmentGlobalContext& Context, FConstStructView ComponentData) const override
	{
		UE::Equipment::Tests::GRecordedHooks.Add({ TEXT("OnEquipped"), Context.ComponentIndex, Context.Flags, Context.ActiveWieldingPoint, Context.RemoveReason });
	}
	virtual void OnUnequipBegin(const FEquipmentGlobalContext& Context, FConstStructView ComponentData) const override
	{
		UE::Equipment::Tests::GRecordedHooks.Add({ TEXT("OnUnequipBegin"), Context.ComponentIndex, Context.Flags, Context.ActiveWieldingPoint, Context.RemoveReason });
		if (const auto& Hook{ ComponentData.Get<FTestEquipmentComponent_LifecycleA>().OnUnequipBegin })
		{
			Hook();
		}
	}
	virtual void OnUnequipped(const FEquipmentGlobalContext& Context, FConstStructView ComponentData) const override
	{
		UE::Equipment::Tests::GRecordedHooks.Add({ TEXT("OnUnequipped"), Context.ComponentIndex, Context.Flags, Context.ActiveWieldingPoint, Context.RemoveReason });
	}
};

UCLASS(Hidden, NotBlueprintable)
class UTestEquipmentGlobalSystem_LifecycleB : public UEquipmentGlobalSystem
{
	GENERATED_BODY()

public:
	virtual const UScriptStruct* GetTargetComponentType() const override
	{
		return FTestEquipmentComponent_LifecycleB::StaticStruct();
	}

	virtual void OnSlotted(const FEquipmentGlobalContext& Context, FConstStructView ComponentData) const override
	{
		UE::Equipment::Tests::GRecordedHooks.Add({ TEXT("OnSlotted"), Context.ComponentIndex, Context.Flags, Context.ActiveWieldingPoint, Context.RemoveReason });
	}
	virtual void OnUnslotted(const FEquipmentGlobalContext& Context, FConstStructView ComponentData) const override
	{
		UE::Equipment::Tests::GRecordedHooks.Add({ TEXT("OnUnslotted"), Context.ComponentIndex, Context.Flags, Context.ActiveWieldingPoint, Context.RemoveReason });
	}
	virtual void OnEquipBegin(const FEquipmentGlobalContext& Context, FConstStructView ComponentData) const override
	{
		UE::Equipment::Tests::GRecordedHooks.Add({ TEXT("OnEquipBegin"), Context.ComponentIndex, Context.Flags, Context.ActiveWieldingPoint, Context.RemoveReason });
	}
	virtual void OnEquipped(const FEquipmentGlobalContext& Context, FConstStructView ComponentData) const override
	{
		UE::Equipment::Tests::GRecordedHooks.Add({ TEXT("OnEquipped"), Context.ComponentIndex, Context.Flags, Context.ActiveWieldingPoint, Context.RemoveReason });
	}
	virtual void OnUnequipBegin(const FEquipmentGlobalContext& Context, FConstStructView ComponentData) const override
	{
		UE::Equipment::Tests::GRecordedHooks.Add({ TEXT("OnUnequipBegin"), Context.ComponentIndex, Context.Flags, Context.ActiveWieldingPoint, Context.RemoveReason });
	}
	virtual void OnUnequipped(const FEquipmentGlobalContext& Context, FConstStructView ComponentData) const override
	{
		UE::Equipment::Tests::GRecordedHooks.Add({ TEXT("OnUnequipped"), Context.ComponentIndex, Context.Flags, Context.ActiveWieldingPoint, Context.RemoveReason });
	}
};

UCLASS()
class UTestScopedShotSolver : public UEquipmentShotSolver
{
	GENERATED_BODY()
public:
	virtual bool ShouldAutoRegister() const override { return false; }
	virtual int32 GetPriority() const override { return 1000; }
	virtual void ResolveShot(const UEquipmentInstance&, const FEquipmentShotSettings&, FEquipmentShotSolution& Out) const override
	{
		Out.bValid = true;
		Out.SpreadAngle = 3.f;
	}
};

UCLASS()
class UTestOtherShotSolver : public UTestScopedShotSolver
{
	GENERATED_BODY()
public:
	virtual int32 GetPriority() const override { return 1001; }
	virtual void ResolveShot(const UEquipmentInstance&, const FEquipmentShotSettings&, FEquipmentShotSolution& Out) const override
	{
		Out.bValid = true;
		Out.SpreadAngle = 7.f;
	}
};

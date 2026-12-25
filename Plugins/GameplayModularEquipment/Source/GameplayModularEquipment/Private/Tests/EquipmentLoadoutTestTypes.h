#pragma once

#include "EquipmentComponent.h"
#include "EquipmentGlobalSystem.h"
#include "EquipmentLoadoutProvider.h"
#include "EquipmentLoadoutTypes.h"
#include "EquipmentTransferHandler.h"
#include "GameFramework/SaveGame.h"
#include "Templates/Function.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/WeakObjectPtrTemplates.h"

#include "EquipmentLoadoutTestTypes.generated.h"

USTRUCT(meta = (Hidden))
struct FTestPersistentRepState : public FEquipmentComponentState
{
	GENERATED_BODY()

	UPROPERTY(SaveGame)
	int32 Ammo{ 0 };
};

USTRUCT(meta = (Hidden))
struct FTestPersistentLocalState : public FEquipmentComponentState
{
	GENERATED_BODY()

	UPROPERTY(SaveGame)
	float Wear{ 0.0f };
};

USTRUCT(meta = (Hidden))
struct FTestEquipmentComponent_Persistent : public FEquipmentComponent
{
	GENERATED_BODY()

	virtual bool RequiresGlobalSystem() const override { return false; }

	EQUIPMENT_COMPONENT_STATES(FTestPersistentRepState, FTestPersistentLocalState)

	virtual EEquipmentStatePersistence GetStatePersistence() const override
	{
		return EEquipmentStatePersistence::Both;
	}
};

USTRUCT(meta = (Hidden))
struct FTestEquipmentComponent_PersistentAlt : public FEquipmentComponent
{
	GENERATED_BODY()

	virtual bool RequiresGlobalSystem() const override { return false; }

	EQUIPMENT_COMPONENT_STATES(FTestPersistentRepState, FTestPersistentLocalState)

	virtual EEquipmentStatePersistence GetStatePersistence() const override
	{
		return EEquipmentStatePersistence::Both;
	}
};

USTRUCT(meta = (Hidden))
struct FTestEquipmentComponent_NonPersistent : public FEquipmentComponent
{
	GENERATED_BODY()

	virtual bool RequiresGlobalSystem() const override { return false; }

	EQUIPMENT_COMPONENT_STATES(FTestPersistentRepState, FTestPersistentLocalState)

	virtual EEquipmentStatePersistence GetStatePersistence() const override
	{
		return EEquipmentStatePersistence::None;
	}
};

UCLASS(Hidden, NotBlueprintable)
class UTestEquipmentLoadoutProvider : public UEquipmentLoadoutProvider
{
	GENERATED_BODY()

public:
	EEquipmentLoadoutResult ResultToReturn{ EEquipmentLoadoutResult::NotAvailable };
	FEquipmentLoadoutSnapshot SnapshotToReturn;
	bool bDeferCallback{ false };
	int32 RequestCount{ 0 };

	virtual void RequestLoadout(UEquipmentManagerComponent& Manager, FOnEquipmentLoadoutResolved Callback) override
	{
		++RequestCount;
		if (bDeferCallback)
		{
			DeferredCallback = MoveTemp(Callback);
			return;
		}
		Callback.ExecuteIfBound(ResultToReturn, SnapshotToReturn);
	}

	void CompleteDeferred(const EEquipmentLoadoutResult Result, const FEquipmentLoadoutSnapshot& Snapshot)
	{
		FOnEquipmentLoadoutResolved Cb = MoveTemp(DeferredCallback);
		DeferredCallback.Unbind();
		Cb.ExecuteIfBound(Result, Snapshot);
	}

private:
	FOnEquipmentLoadoutResolved DeferredCallback;
};

/** Drive the Blueprint request and completion path without requiring a Blueprint asset. */
UCLASS(Hidden, NotBlueprintable)
class UTestBlueprintLoadoutProvider : public UEquipmentLoadoutProvider
{
	GENERATED_BODY()

public:
	UPROPERTY()
	int32 ConfigValue{ 0 };

	TWeakObjectPtr<UTestBlueprintLoadoutProvider> LastRequest;

	virtual void RequestLoadout(UEquipmentManagerComponent& Manager, FOnEquipmentLoadoutResolved Callback) override
	{
		LastRequest = static_cast<UTestBlueprintLoadoutProvider*>(CreateBlueprintRequest(Manager, MoveTemp(Callback)));
	}

	void Complete(const EEquipmentLoadoutResult Result)
	{
		FinishLoadoutRequest(Result, FEquipmentLoadoutSnapshot{});
	}
};

UCLASS(Hidden, NotBlueprintable)
class UTestEquipmentTransferHandler : public UEquipmentTransferHandler
{
	GENERATED_BODY()

public:
	bool bAllowAdd{ true };
	bool bAllowRemove{ true };
	TFunction<void()> OnCanRemove;

	int32 AddedCallCount{ 0 };
	int32 RemovedCallCount{ 0 };
	FGameplayTag LastRemovedReason;
	FEquipmentSnapshotEntry LastRemovedSnapshot;

	virtual bool CanAddEquipment_Implementation(UEquipmentManagerComponent* Manager, const FEquipmentAddParams& Params) const override
	{
		return bAllowAdd;
	}

	virtual bool CanRemoveEquipment_Implementation(UEquipmentManagerComponent* Manager, FGameplayTag SlotTag, FGameplayTag Reason, AActor* Instigator) const override
	{
		if (OnCanRemove)
		{
			OnCanRemove();
		}
		return bAllowRemove;
	}

	virtual void OnEquipmentAdded_Implementation(UEquipmentManagerComponent* Manager, UEquipmentInstance* Instance, FGameplayTag SlotTag, AActor* Instigator) override
	{
		++AddedCallCount;
	}

	virtual void OnEquipmentRemoved_Implementation(const FEquipmentSnapshotEntry& Snapshot, FGameplayTag Reason, AActor* Instigator) override
	{
		++RemovedCallCount;
		LastRemovedReason = Reason;
		LastRemovedSnapshot = Snapshot;
	}
};

UCLASS(Hidden, NotBlueprintable)
class UTestEquipmentSaveGameObject : public USaveGame, public IEquipmentLoadoutSaveGameInterface
{
	GENERATED_BODY()

public:
	UPROPERTY(SaveGame)
	TMap<FName, FEquipmentLoadoutSnapshot> StoredLoadouts;

	virtual bool GetEquipmentLoadout_Implementation(const FName LoadoutKey, FEquipmentLoadoutSnapshot& OutSnapshot) const override
	{
		if (const FEquipmentLoadoutSnapshot* Found = StoredLoadouts.Find(LoadoutKey))
		{
			OutSnapshot = *Found;
			return true;
		}
		return false;
	}

	virtual void SetEquipmentLoadout_Implementation(const FName LoadoutKey, const FEquipmentLoadoutSnapshot& Snapshot) override
	{
		StoredLoadouts.Add(LoadoutKey, Snapshot);
	}
};

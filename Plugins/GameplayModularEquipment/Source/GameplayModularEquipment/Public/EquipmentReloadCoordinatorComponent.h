#pragma once

#include "Components/ActorComponent.h"
#include "Containers/Array.h"
#include "EquipmentReloadHistory.h"
#include "EquipmentReloadInteraction.h"
#include "EquipmentResourceTypes.h"
#include "Templates/SharedPointer.h"
#include "TimerManager.h"
#include "UObject/WeakObjectPtrTemplates.h"

#include "EquipmentReloadCoordinatorComponent.generated.h"

#define UE_API GAMEPLAYMODULAREQUIPMENT_API

class UEquipmentInstance;
class UEquipmentManagerComponent;
struct FEquipmentReloadDriver;

/** Optional Pawn sibling for reload interaction, driver lifetime and replicated transition feedback. */
UCLASS(MinimalAPI, ClassGroup = (Equipment), meta = (BlueprintSpawnableComponent))
class UEquipmentReloadCoordinatorComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UE_API UEquipmentReloadCoordinatorComponent();
	[[nodiscard]] UE_API static UEquipmentReloadCoordinatorComponent* Find(const UEquipmentManagerComponent* Manager);
	UE_API void Connect(UEquipmentManagerComponent* Manager);

	UFUNCTION(BlueprintCallable, Category = "Equipment|Reload", meta = (ReturnDisplayName = "Submitted"))
	UE_API bool RequestReloadInteraction(UEquipmentInstance* Source, FGameplayTag ResourceId,
		const FEquipmentReloadEntryKey& ExpectedEntry, FGameplayTag ActionTag);

	UE_API bool RequestPhysicalReload(UEquipmentInstance* Source, const FEquipmentReloadEntryKey& Entry, FGameplayTag Action, int64 Id);
	UE_API bool RequestAIReload(UEquipmentInstance* Source, const FEquipmentReloadEntryKey& Entry, FGameplayTag Action);
	[[nodiscard]] UE_API bool StartNativeReload(UEquipmentInstance* Source, FGameplayTag Pool, bool bRootHost = false, bool bAllowStowed = false);
	/** Returns the exact run even when binding the driver completes it synchronously. */
	[[nodiscard]] UE_API bool StartNativeReload(UEquipmentInstance* Source, FGameplayTag Pool, bool bRootHost, bool bAllowStowed, FEquipmentReloadHandle& OutHandle);
	UE_API void SetReloadControl(EEquipmentReloadControl Control);
	[[nodiscard]] EEquipmentReloadControl GetReloadControl() const { return ReloadControl; }
	UE_API void SetPhysicalReloadSource(UEquipmentReloadPhysicalSource* Adapter);
	UE_API void RevalidateReloads();
	[[nodiscard]] UE_API bool HasReloadBinding(const UEquipmentInstance& Host, int32 ComponentIndex, int32 SourceSerial, FGameplayTag Action, bool bPhysical = false) const;
	UE_API void DescribeReloadInput(const UEquipmentInstance& Host, FEquipmentResourceQuery& Info, bool bWindowOpen) const;
	[[nodiscard("Keep the driver ID for binding and release.")]]
	UE_API uint64 RegisterReloadDriver(UEquipmentInstance& Source, UEquipmentInstance& Host, FGameplayTag Pool,
		bool bAllowStowed, FEquipmentReloadDriverHooks Hooks);
	[[nodiscard]] UE_API bool BindReloadDriver(uint64 Id, const FEquipmentReloadStepResult& Step);
	UE_API void ReleaseReloadDriver(uint64 Id);
	UE_API void WakeReloadDriver(uint64 Id, FEquipmentReloadEntryKey Key);
	UE_API void CorrectReloadDriver(uint64 Id, const FEquipmentReloadStepResult& Step);
	UE_API void ForgetReloadEntry(const FEquipmentReloadEntryKey& Entry);
	FOnEquipmentReloadReceipt OnReloadReceipt;
	FSimpleMulticastDelegate OnReloadInputChanged;
	UE_API void NotifyReloadInterrupted(const UEquipmentInstance& Host, int32 Index, const FEquipmentReloadHandle& Handle);
#if WITH_DEV_AUTOMATION_TESTS
	UE_API FEquipmentReloadReceipt TestReloadRequest(const FEquipmentReloadInteractionRequest& Request);
#endif

	FEquipmentReloadRequest AllocateReloadRequest(int32 SourceSerial);
	void AppendReloadTransition(int32 HostSerial, int32 ComponentIndex, const FEquipmentReloadTransitionRecord& Record);
	[[nodiscard]] const FEquipmentReloadHistoryItem* FindReloadHistory(int32 HostSerial, int32 ComponentIndex) const;
	void NotifyReloadHistory(int32 HostSerial, int32 ComponentIndex);

	/** Defer a resource snapshot for a bounded interval while its separately replicated history catches up. */
	[[nodiscard]] UE_API bool AwaitHistory(UEquipmentInstance& Host, int32 ComponentIndex);
	UE_API void CancelHistoryWait(const UEquipmentInstance& Host, int32 ComponentIndex);

	UE_API void ResetControllerState();
	void ClearReloadDrivers();
	void InvalidateReloadSource(UEquipmentInstance& Source, bool bStow);
	void RetireHost(UEquipmentInstance& Host);

#if WITH_DEV_AUTOMATION_TESTS
	[[nodiscard]] FEquipmentReloadHistory& GetHistoryForTest() { return ReloadHistory; }
	[[nodiscard]] int32 GetPendingJoinCountForTest() const { return PendingJoins.Num(); }
	UE_API void PumpPendingJoinsForTest();
#endif

protected:
	UE_API virtual void BeginPlay() override;
	UE_API virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	UE_API virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

private:
	TWeakObjectPtr<UEquipmentManagerComponent> BoundManager;
	bool bShuttingDown{};
	[[nodiscard]] bool IsInstanceAttachedToLiveSlot(const UEquipmentInstance* Item) const;
	[[nodiscard]] UObject* ResolveResourceProvider() const;
	[[nodiscard]] double GetServerWorldTimeSeconds() const;

	UPROPERTY(Replicated)
	FEquipmentReloadHistory ReloadHistory;

	int32 NextAuthorityReloadId{};
	struct FPendingJoin
	{
		TWeakObjectPtr<UEquipmentInstance> Host;
		int32 Serial{};
		int32 ComponentIndex{ INDEX_NONE };
		double Deadline{};
	};
	TArray<FPendingJoin> PendingJoins;
	FTimerHandle HistoryTimer;
	[[nodiscard]] double JoinClock() const;
	void PumpPendingJoins();
	void SchedulePendingJoins();

	friend struct FEquipmentReloadDriver;

	UPROPERTY(ReplicatedUsing = OnRep_ReloadControl)
	EEquipmentReloadControl ReloadControl{ EEquipmentReloadControl::Logical };

	UFUNCTION()
	void OnRep_ReloadControl();

	UFUNCTION(Server, Reliable)
	UE_API void Server_ReloadInteraction(const FEquipmentReloadInteractionRequest& Request);

	UFUNCTION(Client, Reliable)
	UE_API void Client_ReloadReceipt(const FEquipmentReloadReceipt& Receipt);

	TWeakObjectPtr<UEquipmentReloadPhysicalSource> ReloadAdapter;
	[[nodiscard]] TSharedPtr<FEquipmentReloadDriver> FindReloadDriver(uint64 Id) const;
	TArray<TSharedPtr<FEquipmentReloadDriver>> ReloadDrivers;
	uint64 NextReloadDriver{};
	uint64 ControllerGeneration{};
	int64 NextReloadAttempt{};
	int64 LastReloadAttempt{};
	double ReloadRateStart{};
	int32 ReloadRateCount{};
	TArray<FEquipmentReloadReceipt> ReloadReceipts;
	UPROPERTY(Transient)
	TArray<FEquipmentReloadInteractionRequest> PendingReloadActions;

	[[nodiscard]] bool SubmitReloadRequest(UEquipmentInstance* Source, FGameplayTag Pool, const FEquipmentReloadEntryKey& Key,
		FGameplayTag Action, int64 PhysicalId, bool bAI);
	FEquipmentReloadReceipt ReceiveReloadRequest(const FEquipmentReloadInteractionRequest& Request, bool bAI, bool bLocalAuthority = false);
	void ApplyReloadReceipt(const FEquipmentReloadReceipt& Receipt);
};

#undef UE_API

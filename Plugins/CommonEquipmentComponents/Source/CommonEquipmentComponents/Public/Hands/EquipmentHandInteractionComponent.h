#pragma once

#include "Components/ActorComponent.h"
#include "Components/EquipmentComponent_HandInteraction.h"
#include "Containers/Array.h"
#include "TimerManager.h"
#include "UObject/WeakObjectPtrTemplates.h"

#include "EquipmentHandInteractionComponent.generated.h"

#define UE_API COMMONEQUIPMENTCOMPONENTS_API

class AController;
class APawn;
class UAnimInstance;
class UEquipmentHandInteractionComponent;
class UEquipmentInstance;

UENUM(BlueprintType)
enum class EEquipmentHands : uint8
{
	None = 0,
	Left = 1,
	Right = 2,
	Both = 3
};

UENUM(BlueprintType)
enum class EEquipmentHandReservationStatus : uint8
{
	Invalid,
	Pending,
	Granted
};

USTRUCT(BlueprintType)
struct FEquipmentHandRequest
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hands")
	EEquipmentHands Hands{ EEquipmentHands::Left };

	/** Only a strictly higher priority can revoke a conflicting reservation. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hands")
	int32 Priority{};

	/** If disabled the requested hands must already be free of equipment. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hands")
	bool bAllowGripTransition{ true };

	/** Allow support-only and hands-free modes. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hands")
	bool bAllowCarry{ true };
};

/** Opaque authority-local identity. Query the granting component for current status. */
USTRUCT(BlueprintType)
struct FEquipmentHandReservationHandle
{
	GENERATED_BODY()

private:
	friend class UEquipmentHandInteractionComponent;

	UPROPERTY(Transient)
	TWeakObjectPtr<UEquipmentHandInteractionComponent> Owner;

	UPROPERTY(Transient)
	uint64 Id{};
};

USTRUCT(BlueprintType)
struct FEquipmentHoldingState
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Hands")
	FName Mode;

	UPROPERTY(BlueprintReadOnly, Category = "Hands")
	EEquipmentHand ControlHand{ EEquipmentHand::Right };

	UPROPERTY(BlueprintReadOnly, Category = "Hands")
	EEquipmentHandRole LeftHand{ EEquipmentHandRole::Free };

	UPROPERTY(BlueprintReadOnly, Category = "Hands")
	EEquipmentHandRole RightHand{ EEquipmentHandRole::Free };

	UPROPERTY(BlueprintReadOnly, Category = "Hands")
	FEquipmentHoldingCapabilities Capabilities;

	UPROPERTY(BlueprintReadOnly, Category = "Hands")
	bool bTransitioning{};

	/** The active definitions cannot share the available hands. Actions are inhibited. */
	UPROPERTY(BlueprintReadOnly, Category = "Hands")
	bool bConflict{};
};

USTRUCT()
struct FEquipmentHandBinding
{
	GENERATED_BODY()

	UPROPERTY()
	int32 Serial{};

	UPROPERTY()
	int32 ModeIndex{ INDEX_NONE };

	UPROPERTY()
	EEquipmentHand Control{ EEquipmentHand::Right };

	UPROPERTY()
	double TransitionEnd{};
};

/** Replicate resolved choices together. Item serials survive out-of-order slot and pawn updates. */
USTRUCT()
struct FEquipmentHandPlan
{
	GENERATED_BODY()

	UPROPERTY()
	EEquipmentHand PreferredControl{ EEquipmentHand::Right };

	UPROPERTY()
	EEquipmentHands Reserved{ EEquipmentHands::None };

	UPROPERTY()
	TArray<FEquipmentHandBinding> Bindings;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnEquipmentHandsChanged);

/** Optional sibling of the Equipment Manager. Add one to the pawn before equipping managed items. */
UCLASS(MinimalAPI, BlueprintType, ClassGroup = (Equipment), meta = (BlueprintSpawnableComponent))
class UEquipmentHandInteractionComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UE_API UEquipmentHandInteractionComponent();

	/** Re-read holding state and any outstanding handles after this event. */
	UPROPERTY(BlueprintAssignable, Category = "Equipment|Hands")
	FOnEquipmentHandsChanged OnHandsChanged;

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Equipment|Hands")
	[[nodiscard("Retain the handle and release it on completion or cancellation.")]]
	UE_API FEquipmentHandReservationHandle RequestHands(const FEquipmentHandRequest& Request);

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Equipment|Hands")
	UE_API bool ReleaseHands(FEquipmentHandReservationHandle Handle);

	UFUNCTION(BlueprintPure, Category = "Equipment|Hands")
	[[nodiscard]] UE_API EEquipmentHandReservationStatus GetReservationStatus(FEquipmentHandReservationHandle Handle) const;

	/** Changes the physical stance. Rejected while a managed item is reloading. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Equipment|Hands")
	[[nodiscard]] UE_API bool SetControlHand(EEquipmentHand Hand);

	UFUNCTION(BlueprintPure, Category = "Equipment|Hands")
	[[nodiscard]] EEquipmentHand GetControlHand() const { return Plan.PreferredControl; }

	UFUNCTION(BlueprintPure, Category = "Equipment|Hands")
	[[nodiscard]] EEquipmentHands GetReservedHands() const { return Plan.Reserved; }

	/** Reads the managed equipment root for any item in its attachment tree. */
	UFUNCTION(BlueprintPure, Category = "Equipment|Hands")
	[[nodiscard]] static UE_API bool GetHoldingState(const UEquipmentInstance* Item, FEquipmentHoldingState& OutState);

	[[nodiscard]] static UE_API UEquipmentHandInteractionComponent* Find(const UEquipmentInstance& Item);
	[[nodiscard]] static UE_API const FEquipmentHoldingPose* FindHoldingPose(const UEquipmentInstance& Item);

protected:
	UE_API virtual void BeginPlay() override;
	UE_API virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	UE_API virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

private:
	friend class UEquipmentGlobalSystem_HandInteraction;
	friend class FEquipmentHandsSpec;

	struct FReservation
	{
		uint64 Id{};
		FEquipmentHandRequest Request;
		bool bGranted{};
	};

	struct FParticipant
	{
		TWeakObjectPtr<UEquipmentInstance> Item;
		TWeakObjectPtr<UAnimInstance> Graph;
		TWeakObjectPtr<UAnimMontage> Montage;
		int32 Playback{ INDEX_NONE };
		double PresentedEnd{};
		int32 PresentedMode{ INDEX_NONE };
		EEquipmentHand PresentedControl{ EEquipmentHand::Right };
	};

	UPROPERTY(ReplicatedUsing = OnRep_Plan)
	FEquipmentHandPlan Plan;

	TArray<FParticipant> Participants;
	TArray<FReservation> Reservations;
	uint64 LastId{};
	uint64 PresentationRevision{};
	FTimerHandle TransitionTimer;
	bool bShuttingDown{};

	void SetParticipating(UEquipmentInstance& Item, bool bActive);
	[[nodiscard]] bool CanChange() const;
	[[nodiscard]] bool HasActiveReload() const;
	[[nodiscard]] const FEquipmentHandBinding* Binding(const UEquipmentInstance& Item) const;
	[[nodiscard]] bool TryPlan(const TArray<FReservation>& Requests, EEquipmentHand Control, FEquipmentHandPlan& Out) const;
	void Commit(FEquipmentHandPlan&& Next);
	void Rebuild();
	void CompleteTransitions();
	void RefreshPresentation();
	static void StopPresentation(FParticipant& Participant);
	void CheckTrigger(const UEquipmentInstance& Root, bool& bBlocked) const;

	UFUNCTION()
	void OnRep_Plan();

	UFUNCTION()
	void ControllerChanged(APawn* Pawn, AController* OldController, AController* NewController);
};

#undef UE_API

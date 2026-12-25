#pragma once

#include "EquipmentReloadInteraction.h"
#include "Math/Transform.h"
#include "TimerManager.h"

#include "EquipmentReloadTracking.generated.h"

#define UE_API GAMEPLAYMODULAREQUIPMENTXR_API

class UEquipmentManagerComponent;

UENUM(BlueprintType)
enum class EEquipmentReloadMotion : uint8 { Insert, Seat, Eject, PullReturn, Close };

/** +X points into the port. Distances in centimetres, angle in degrees. */
USTRUCT(BlueprintType)
struct FEquipmentReloadAnchor
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Reload", meta = (Categories = "Equipment.Interaction.Reload"))
	FGameplayTag Action;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Reload", meta = (Categories = "Equipment.ReloadObject"))
	FGameplayTag ObjectType;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Reload")
	EEquipmentReloadMotion Motion{ EEquipmentReloadMotion::Insert };

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Reload")
	FTransform Local;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Reload", meta = (Categories = "Equipment.Part"))
	FGameplayTag WeaponType;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Reload")
	float Radius{ 4 };

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Reload")
	float Angle{ 30 };

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Reload")
	float Travel{ 6 };

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Reload")
	float Release{ 2 };

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Reload")
	float Hysteresis{ 1 };

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Reload")
	float Reach{ 100 };
};

USTRUCT()
struct FEquipmentReloadPose
{
	GENERATED_BODY()

	UPROPERTY()
	int64 Token{};

	UPROPERTY()
	double ServerTime{};

	UPROPERTY()
	FGameplayTag Hand;

	UPROPERTY()
	FVector Position{};

	UPROPERTY()
	FQuat Orientation{ FQuat::Identity };
};

/** Recognition state shared by tracked hands, controllers and headless input. */
struct UE_API FEquipmentReloadStroke
{
	double LastSample{ -1 };
	FVector LastPosition{};
	bool bArmed{};
	bool bPulled{};
	bool bComplete{};
	bool bSeated{};
	[[nodiscard]] bool Observe(const FEquipmentReloadAnchor& Anchor, const FEquipmentReloadPose& Sample, const FTransform& Weapon,
		const FVector& Shoulder, double Now);
};

DECLARE_MULTICAST_DELEGATE_TwoParams(FEquipmentReloadContact, int64, FGameplayTag);
DECLARE_MULTICAST_DELEGATE_ThreeParams(FEquipmentReloadPropResult, int64, bool, bool);

/** One authority-issued grip at a time per adapter. Grip and weapon transforms come from the game's authority integration. */
UCLASS(MinimalAPI, ClassGroup = Equipment, meta = (BlueprintSpawnableComponent))
class UEquipmentReloadTracking : public UEquipmentReloadPhysicalSource
{
	GENERATED_BODY()

public:
	UE_API UEquipmentReloadTracking();
	UE_API virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	UPROPERTY(EditDefaultsOnly, Category = "Reload", meta = (Categories = "Equipment.WieldingPoint"))
	FGameplayTag OffHandPoint;

	UPROPERTY(EditDefaultsOnly, Category = "Reload", meta = (Categories = "Equipment.WieldingPoint"))
	FGameplayTag DominantPoint;

	UPROPERTY(EditDefaultsOnly, Category = "Reload")
	TArray<FEquipmentReloadAnchor> Anchors;

	UE_API void Connect(UEquipmentManagerComponent* InManager);
	UE_API void SetTracked(bool bAvailable);
	[[nodiscard("Keep the grip token for Drop. Zero means the grip failed.")]]
	UE_API int64 Grip(UEquipmentInstance& Source, const FEquipmentReloadEntryKey& Entry, FGameplayTag Action,
		FGameplayTag Hand, FGameplayTag ObjectType, UObject* Object, const FTransform& Weapon);
	UE_API void UpdateWeapon(const FTransform& Transform);
	UE_API void Drop(int64 Token);
	UE_API void SubmitPose(const FEquipmentReloadPose& Sample);
	[[nodiscard]] UE_API virtual bool Supports(const UEquipmentInstance& Source, FGameplayTag Action) const override;
	[[nodiscard]] UE_API virtual bool Reserve(const FEquipmentReloadEntryKey& Entry, FGameplayTag Action, int64 Id) override;
	[[nodiscard]] UE_API virtual bool StillValid(const FEquipmentReloadEntryKey& Entry, int64 Id) const override;
	UE_API virtual void Retire(const FEquipmentReloadEntryKey& Entry) override;
	UE_API virtual void Release(const FEquipmentReloadEntryKey& Entry, int64 Id, bool bAccepted, bool bTransferred) override;

	// Owner-side integrations bind contact and haptic feedback. Prop ownership stays on authority.
	FEquipmentReloadContact OnContact;
	FEquipmentReloadContact OnConfirmedTransfer;
	FEquipmentReloadPropResult OnPropResult;
	[[nodiscard]] int64 GetActiveToken() const { return ActiveToken; }

private:
	UFUNCTION(Server, Unreliable)
	void Server_Pose(const FEquipmentReloadPose& Sample);
	UFUNCTION(Client, Reliable)
	void Client_Token(int64 Id, FGameplayTag Action);
	UFUNCTION(Client, Reliable)
	void Client_Result(int64 Id, FGameplayTag Action, bool bPaid);
	void Expire();
	void ReadPose(const FEquipmentReloadPose& Sample);
	[[nodiscard]] const FEquipmentReloadAnchor* Resolve(const UEquipmentInstance& Source, FGameplayTag Action) const;
	TWeakObjectPtr<UEquipmentManagerComponent> Manager;
	TWeakObjectPtr<UEquipmentInstance> Grant;
	TWeakObjectPtr<UObject> Prop;
	TSet<TWeakObjectPtr<UObject>> Consumed;
	struct FOpenWell
	{
		TWeakObjectPtr<UEquipmentInstance> Host;
		int32 Pool{};
	};
	TArray<FOpenWell> OpenWells;
	FEquipmentReloadEntryKey Key;
	FEquipmentReloadAnchor Target;
	FTransform WeaponTransform;
	FGameplayTag LoadingHand;
	FEquipmentReloadStroke Stroke;
	FEquipmentReloadStroke LocalPreview;
	FTimerHandle Timeout;
	int64 ActiveToken{};
	int64 NextToken{};
	int64 LastFeedback{};
	double SentAt{ -1 };
	double LastReceived{ -1 };
	bool bTracked{};
	bool bReserved{};
	bool bHolding{};
};

#undef UE_API

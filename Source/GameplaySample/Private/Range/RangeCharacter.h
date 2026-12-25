#pragma once

#include "Abilities/GameplayAbility.h"
#include "Abilities/GameplayAbilityTypes.h"
#include "AbilitySystemInterface.h"
#include "Camera/PlayerCameraManager.h"
#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "EquipmentActorInterface.h"
#include "EquipmentSlotTypes.h"
#include "GameFramework/Character.h"
#include "GameFramework/PlayerController.h"
#include "GameplayAbilitySpec.h"
#include "GameplayAbilitySpecHandle.h"
#include "GameplayTagContainer.h"
#include "HUD/EquipmentReticleProvider.h"
#include "Math/Vector.h"
#include "RangeTeam.h"
#include "Templates/UniquePtr.h"
#include "UObject/ObjectMacros.h"
#include "UObject/ObjectPtr.h"
#include "UObject/WeakObjectPtrTemplates.h"

#include "RangeCharacter.generated.h"

class ARangeEquipmentWall;
class ARangeTarget;
class FLifetimeProperty;
class UAbilitySystemComponent;
class UEquipmentInputBinderComponent;
class UEquipmentInstance;
class UEquipmentManagerComponent;
class UGameplayCameraComponent;
class UInputAction;
class UInputComponent;
class UStaticMeshComponent;
struct FHitResult;
struct FInputActionValue;
struct FProjectileImpactEvent;

/** Horizontal FOV at 16:9 and unobstructed distance behind the shoulder. */
USTRUCT()
struct FRangeCameraView
{
	GENERATED_BODY()

	UPROPERTY(EditDefaultsOnly, Category = "Camera", meta = (ClampMin = "30", ClampMax = "110", Units = "deg"))
	float FieldOfView{ 72.f };

	UPROPERTY(EditDefaultsOnly, Category = "Camera", meta = (ClampMin = "100", Units = "cm"))
	float ArmLength{ 230.f };
};

UCLASS()
class ARangeController : public APlayerController
{
	GENERATED_BODY()

public:
	ARangeController();
	virtual void SetViewTarget(AActor* NewViewTarget, FViewTargetTransitionParams TransitionParams = {}) override;
};

/** The owning player predicts sprint. Its activation tag drives the speed limit on both peers. */
UCLASS()
class URangeSprintAbility : public UGameplayAbility
{
	GENERATED_BODY()

public:
	URangeSprintAbility();

protected:
	virtual void ActivateAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData) override;
};

/** The equipment plugin owns spawning, switching, stowing and muzzle resolution. */
UCLASS()
class ARangeWeapon : public AActor, public IEquipmentActorInterface
{
	GENERATED_BODY()

public:
	ARangeWeapon();

private:
	UPROPERTY(VisibleAnywhere, Category = "Range")
	TObjectPtr<UStaticMeshComponent> Body;
};

UCLASS()
class ARangeCharacter : public ACharacter, public IAbilitySystemInterface, public IEquipmentReticleProvider
{
	GENERATED_BODY()

public:
	ARangeCharacter();
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	[[nodiscard]] virtual UAbilitySystemComponent* GetAbilitySystemComponent() const override;
	virtual void PostInitializeComponents() override;
	virtual void SetPlayerDefaults() override;
	virtual void NotifyControllerChanged() override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void SetupPlayerInputComponent(UInputComponent* PlayerInputComponent) override;
	virtual void Tick(float DeltaSeconds) override;
	[[nodiscard]] virtual FEquipmentReticleFeedback GetEquipmentReticleFeedback_Implementation(
		const FEquipmentShotSolution& Shot, EEquipmentReticleDotMode DotMode) const override;
	[[nodiscard]] virtual TUniquePtr<FEquipmentHitSubscription> ListenForEquipmentHits(
		FGameplayTag Channel, FOnEquipmentHitConfirmed Callback) const override;

	/** Read the equipped instance once, including its actual magazine and current trigger mode. */
	UFUNCTION(BlueprintCallable, BlueprintPure = false, Category = "Range")
	void ReadRangeState(FString& Weapon, FString& Mode, int32& Rounds, int32& Capacity, bool& bReloading,
		float& ReloadProgress, int32& Shots, int32& Plates, bool& bConfirmedHit) const;

private:
	void ConfigureInput();
	void Move(const FInputActionValue& Value);
	void Look(const FInputActionValue& Value);
	void Aim(bool bActive);
	void SprintOrSwap(bool bHeld);
	void SetShoulder(bool bLeft);
	void UpdateSprint(double ForwardSpeed);
	void UpdateMovementSpeed();
	void UpdateRangeCamera(float DeltaSeconds);
	void SelectSlot(FGameplayTag Slot);
	void UseEquipmentWall();

	UFUNCTION(Server, Reliable)
	void ServerUseEquipmentWall(int32 Bay, UEquipmentInstance* ExpectedWeapon);

	void HandleShot(UEquipmentInstance& Instance);
	void HandleImpact(const FProjectileImpactEvent& Impact);
	void HandleStrike(const FHitResult& Hit, bool bArea);

	UFUNCTION(Client, Reliable)
	void ClientConfirmRepair(ARangeTarget* Target);

	/** Only the shooter receives the server's hit confirmation and updated score. */
	UFUNCTION(Client, Reliable)
	void ClientConfirmHit(ARangeTarget* KnockedPlate, int32 ConfirmedPlates, bool bCritical);

	[[nodiscard]] UEquipmentInstance* ActiveWeapon() const;

	UPROPERTY(EditDefaultsOnly, Category = "Range")
	ERangeTeam Team{ ERangeTeam::Operators };

	UPROPERTY(VisibleAnywhere, Category = "Range")
	TObjectPtr<UEquipmentManagerComponent> Equipment;

	FEquipmentAttachTargetHandle HandHandle;
	FEquipmentAttachTargetHandle BackHandle;

	UPROPERTY(VisibleAnywhere, Category = "Range")
	TObjectPtr<UAbilitySystemComponent> Abilities;

	UPROPERTY(VisibleAnywhere, Category = "Range")
	TObjectPtr<UEquipmentInputBinderComponent> InputBinder;

	UPROPERTY(VisibleAnywhere, Category = "Range")
	TObjectPtr<UGameplayCameraComponent> GameplayCamera;

	/** Base framing at rest and during ordinary movement. */
	UPROPERTY(EditDefaultsOnly, Category = "Range|Camera")
	FRangeCameraView ReadyView{};

	/** Active only while sprinting. Match the ready arm length to keep the camera at a fixed distance. */
	UPROPERTY(EditDefaultsOnly, Category = "Range|Camera")
	FRangeCameraView RunningView{ 78.f, 230.f };

	/** Overrides the movement view while the equipped weapon's Aim ability is active. */
	UPROPERTY(EditDefaultsOnly, Category = "Range|Camera")
	FRangeCameraView AimingView{ 54.f, 160.f };

	/** How far the aiming view drops toward the weapon, along the camera's local up axis. */
	UPROPERTY(EditDefaultsOnly, Category = "Range|Camera", meta = (ClampMin = "0", ClampMax = "40", Units = "cm"))
	float AimDrop{ 20.f };

	/** Right shoulder offset for all views. The left side adds 10 cm to clear the stowed weapon. */
	UPROPERTY(EditDefaultsOnly, Category = "Range|Camera", meta = (ClampMin = "35", ClampMax = "75", Units = "cm"))
	float ShoulderOffset{ 35.f };

	UPROPERTY(VisibleAnywhere, Category = "Range")
	TObjectPtr<UStaticMeshComponent> Torso;

	UPROPERTY(VisibleAnywhere, Category = "Range")
	TObjectPtr<UStaticMeshComponent> Arms;

	UPROPERTY(VisibleAnywhere, Category = "Range")
	TObjectPtr<UStaticMeshComponent> LeftLeg;

	UPROPERTY(VisibleAnywhere, Category = "Range")
	TObjectPtr<UStaticMeshComponent> RightLeg;

	// The binder holds the mapping context and its actions for the lifetime of this pawn.
	UPROPERTY(Transient)
	TObjectPtr<UInputAction> MoveAction;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> LookAction;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> ShoulderAction;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> JumpAction;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> PrimaryAction;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> SecondaryAction;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> WallAction;

	TWeakObjectPtr<ARangeEquipmentWall> EquipmentWall;

	UPROPERTY(Replicated)
	int32 ShotsFired{};

	int32 PlatesHit{};
	float HitTimeLeft{};
	float Kick{};
	float AimProgress{ 1.f };
	float AimStartWeight{};
	float AimWeight{};
	float SprintProgress{};
	float ShoulderProgress{};
	double CurrentShoulderOffset{};
	double ShoulderFocusDistance{};
	double AimFocusDistance{};
	float Stride{};
	float StepWeight{};
	bool bAiming{};
	bool bSprintHeld{};
	bool bSprintRequested{};
	bool bLeftShoulder{};
};

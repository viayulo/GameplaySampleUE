#include "RangeCharacter.h"

#include "AbilitySystemComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "CollisionQueryParams.h"
#include "Components/CapsuleComponent.h"
#include "Components/EquipmentComponent_Metadata.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Core/CameraAsset.h"
#include "Core/CameraEvaluationContext.h"
#include "Core/CameraNodeEvaluator.h"
#include "Core/CameraObjectInterfaceParameterDefinition.h"
#include "Core/CameraVariableTable.h"
#include "Core/CameraVariableTableFwd.h"
#include "Engine/EngineTypes.h"
#include "Engine/HitResult.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "EnhancedActionKeyMapping.h"
#include "EnhancedInputComponent.h"
#include "EquipmentComponent_Projectile.h"
#include "EquipmentDefinition.h"
#include "EquipmentGameplayTags.h"
#include "EquipmentInstance.h"
#include "EquipmentLoadoutTypes.h"
#include "EquipmentManagerComponent.h"
#include "EquipmentReloadCoordinatorComponent.h"
#include "EquipmentResourceTypes.h"
#include "EquipmentShot.h"
#include "EquipmentSlotTypes.h"
#include "EquipmentTypes.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/Controller.h"
#include "GameFramework/GameplayCameraComponent.h"
#include "GameplayAbilitySpec.h"
#include "HUD/EquipmentReticleStyle.h"
#include "Input/EquipmentInputBinderComponent.h"
#include "Input/EquipmentInputConfig.h"
#include "InputAction.h"
#include "InputActionValue.h"
#include "InputCoreTypes.h"
#include "InputMappingContext.h"
#include "InputModifiers.h"
#include "InputTriggers.h"
#include "Mass/EntityHandle.h"
#include "Math/Quat.h"
#include "Math/Rotator.h"
#include "Math/Transform.h"
#include "Math/UnrealMathUtility.h"
#include "Math/Vector.h"
#include "Math/Vector2D.h"
#include "NativeGameplayTags.h"
#include "Net/UnrealNetwork.h"
#include "ProjectileAreaEffect.h"
#include "ProjectileNetComponent.h"
#include "ProjectileTypes.h"
#include "ProjectileWorldSubsystem.h"
#include "RangeEquipmentWall.h"
#include "RangeHitMessage.h"
#include "RangeTarget.h"
#include "Templates/Casts.h"
#include "Templates/UnrealTemplate.h"
#include "Trigger/EquipmentComponent_TriggerMode.h"
#include "Trigger/EquipmentTriggerMode.h"
#include "UObject/NameTypes.h"
#include "UObject/UObjectGlobals.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(RangeCharacter)

namespace
{
	UE_DEFINE_GAMEPLAY_TAG_STATIC(PrimarySlot, "Equipment.Slot.Primary");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(SecondarySlot, "Equipment.Slot.Secondary");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Hand, "Equipment.WieldingPoint.Hand");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Back, "Equipment.HolsterPoint.Back");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Magazine, "Equipment.Resource.Magazine");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(FireInput, "Input.Equipment.Fire");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(AimInput, "Input.Equipment.Aim");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(ReloadInput, "Input.Equipment.Reload");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(ModeInput, "Input.Equipment.Mode");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(FireAction, "EquipmentAction.Fire");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(AimActionTag, "EquipmentAction.Aim");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Aiming, "State.Aiming");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Sprinting, "State.Range.Sprinting");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(HealingSpray, "Range.Weapon.HealingSpray");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Continuous, "Range.Weapon.Continuous");

	[[nodiscard]] bool IsScattergun(const UEquipmentInstance* Item)
	{
		const auto* Definition{ Item ? Item->GetDefinition() : nullptr };
		const auto* Round{ Definition ? Definition->FindComponent<FEquipmentComponent_Projectile>() : nullptr };
		return Round && Round->PelletCount > 1;
	}

	[[nodiscard]] bool HasWeaponTag(const UEquipmentInstance* Item, FGameplayTag Tag)
	{
		const auto* Definition{ Item ? Item->GetDefinition() : nullptr };
		const auto* Meta{ Definition ? Definition->FindComponent<FEquipmentComponent_Metadata>() : nullptr };
		return Meta && Meta->MetadataTags.HasTagExact(Tag);
	}

	constexpr float RunSpeed{ 480.f };
	constexpr float SprintSpeed{ 680.f };
	constexpr float AimSpeed{ 230.f };
	constexpr float MouseSensitivity{ .85f };
	constexpr float AimInTime{ .30f };
	constexpr float AimOutTime{ .40f };
	constexpr float ShoulderSwapTime{ .30f };
	constexpr float HitDuration{ .22f };
	const FName BoomOffsetParameter{ TEXT("BoomOffset") };
	const FName FieldOfViewParameter{ TEXT("FieldOfView") };

	// Advance in seconds, then ease the pose. Reversing mid-transition retraces the same path.
	[[nodiscard]] float BlendView(float& Progress, float Target, float DeltaSeconds, float Duration)
	{
		Progress = FMath::FInterpConstantTo(Progress, Target, DeltaSeconds, 1.f / Duration);
		return FMath::SmoothStep(0.f, 1.f, Progress);
	}

	void ConfigurePart(UStaticMeshComponent& Part, USceneComponent* Parent, const FVector& Location)
	{
		Part.SetupAttachment(Parent);
		Part.SetRelativeLocation(Location);
		Part.SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Part.SetCanEverAffectNavigation(false);
	}
}

ARangeController::ARangeController()
{
	CreateDefaultSubobject<UProjectileNetComponent>(TEXT("ProjectileNet"));
}

void ARangeController::SetViewTarget(AActor* NewViewTarget, FViewTargetTransitionParams TransitionParams)
{
	// Pawn teardown can unpossess after Iris has stopped replicating the controller.
	// Assigning the remote player's view back to this controller would send a late ClientSetViewTarget.
	const UWorld* World{ GetWorld() };
	if (NewViewTarget == this && World && World->bIsTearingDown && HasAuthority() && !IsLocalPlayerController())
	{
		return;
	}
	Super::SetViewTarget(NewViewTarget, TransitionParams);
}

URangeSprintAbility::URangeSprintAbility()
{
	InstancingPolicy = EGameplayAbilityInstancingPolicy::InstancedPerActor;
	NetExecutionPolicy = EGameplayAbilityNetExecutionPolicy::LocalPredicted;
	ActivationOwnedTags.AddTag(Sprinting);
}

void URangeSprintAbility::ActivateAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData)
{
	if (!CommitAbility(Handle, ActorInfo, ActivationInfo))
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
	}
}

ARangeWeapon::ARangeWeapon()
{
	Body = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Body"));
	SetRootComponent(Body);
	Body->SetMobility(EComponentMobility::Movable);
	Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Body->SetCanEverAffectNavigation(false);
	bReplicates = true;
}

ARangeCharacter::ARangeCharacter()
{
	PrimaryActorTick.bCanEverTick = true;
	bReplicateUsingRegisteredSubObjectList = true;
	bUseControllerRotationYaw = true;
	GetCapsuleComponent()->InitCapsuleSize(38.f, 92.f);
	GetCharacterMovement()->MaxWalkSpeed = RunSpeed;
	GetCharacterMovement()->BrakingDecelerationWalking = 2100.f;
	GetCharacterMovement()->AirControl = .35f;

	Equipment = CreateDefaultSubobject<UEquipmentManagerComponent>(TEXT("Equipment"));
	CreateDefaultSubobject<UEquipmentReloadCoordinatorComponent>(TEXT("ReloadCoordinator"));
	Abilities = CreateDefaultSubobject<UAbilitySystemComponent>(TEXT("Abilities"));
	Abilities->SetIsReplicated(true);
	InputBinder = CreateDefaultSubobject<UEquipmentInputBinderComponent>(TEXT("EquipmentInput"));

	GameplayCamera = CreateDefaultSubobject<UGameplayCameraComponent>(TEXT("GameplayCamera"));
	GameplayCamera->SetupAttachment(GetRootComponent());
	GameplayCamera->SetRelativeLocation(FVector{ 0, 0, 75 });
	GameplayCamera->SetAutoActivate(false);
	GameplayCamera->DefaultPlayer = EAutoReceiveInput::Disabled;

	Torso = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Torso"));
	Arms = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Arms"));
	LeftLeg = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("LeftLeg"));
	RightLeg = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("RightLeg"));
	ConfigurePart(*Torso, GetRootComponent(), FVector::ZeroVector);
	ConfigurePart(*Arms, Torso, FVector{ 0, 0, 47 });
	ConfigurePart(*LeftLeg, GetRootComponent(), FVector{ 0, -13, -4 });
	ConfigurePart(*RightLeg, GetRootComponent(), FVector{ 0, 13, -4 });
}

UAbilitySystemComponent* ARangeCharacter::GetAbilitySystemComponent() const
{
	return Abilities;
}

void ARangeCharacter::PostInitializeComponents()
{
	Super::PostInitializeComponents();
	if (GetWorld()->IsGameWorld())
	{
		CurrentShoulderOffset = ShoulderOffset;
		ConfigureInput();
	}
}

void ARangeCharacter::SetPlayerDefaults()
{
	Super::SetPlayerDefaults();
	if (auto* Player{ GetController<APlayerController>() })
	{
		// Preserve the original sightline at 10 m as the shoulder offset changes.
		FRotator View{ Player->GetControlRotation() };
		View.Yaw += FMath::RadiansToDegrees(FMath::Atan2(73. - ShoulderOffset, 1000.));
		Player->SetControlRotation(View);
		Player->ClientSetRotation(View);
	}
}

void ARangeCharacter::NotifyControllerChanged()
{
	Abilities->InitAbilityActorInfo(this, this);
	Super::NotifyControllerChanged();

	// Each local player evaluates their own camera. Simulated proxies need no camera system.
	if (auto* Player{ GetController<APlayerController>() }; Player && Player->IsLocalPlayerController())
	{
		GameplayCamera->ActivateCameraForPlayerController(Player, false);
		UpdateRangeCamera(0.f);
	}
	else if (GameplayCamera->IsActive())
	{
		GameplayCamera->Deactivate();
	}
}

void ARangeCharacter::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME_CONDITION(ARangeCharacter, ShotsFired, COND_OwnerOnly);
}

void ARangeCharacter::BeginPlay()
{
	Abilities->InitAbilityActorInfo(this, this);
	Abilities->RegisterGameplayTagEvent(Sprinting).AddWeakLambda(this,
		[this](FGameplayTag, int32) { UpdateMovementSpeed(); });
	Abilities->RegisterGameplayTagEvent(Aiming).AddWeakLambda(this,
		[this](FGameplayTag, int32 Count) { Aim(Count > 0); });
	if (HasAuthority())
	{
		Abilities->GiveAbility(FGameplayAbilitySpec{ URangeSprintAbility::StaticClass() });
	}

	// The manager can apply a resident loadout synchronously in component BeginPlay.
	HandHandle = Equipment->RegisterAttachTarget(Hand, { Arms, NAME_None, FTransform{ FVector{ 29, 20, 5 } } });
	BackHandle = Equipment->RegisterAttachTarget(Back, { Torso, NAME_None, FTransform{ FRotator{ 48, -90, 0 }, FVector{ -24, 1, 21 } } });
	Super::BeginPlay();
	if (TActorIterator<ARangeEquipmentWall> Wall{ GetWorld() }; Wall)
	{
		EquipmentWall = *Wall;
	}
	if (auto* Projectiles{ GetWorld()->GetSubsystem<UProjectileWorldSubsystem>() })
	{
		Projectiles->OnAnyProjectileImpactNative.AddUObject(this, &ThisClass::HandleImpact);
		if (HasAuthority())
		{
			// A persistent area can outlive both its projectile and the weapon's slot assignment.
			Projectiles->OnProjectileAreaCreated.AddWeakLambda(this, [this](AProjectileAreaEffect& Area, FMassEntityHandle)
			{
				if (Area.GetAreaSource().Instigator.Get() != this) return;
				Area.OnAreaScan.AddWeakLambda(this, [this](const TArray<FProjectileAreaContact>& Contacts, bool bPulse)
				{
					if (!bPulse) return;
					for (const auto& Contact : Contacts) HandleStrike(Contact.Hit, true);
				});
			});
		}
	}
}

void ARangeCharacter::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	Abilities->RegisterGameplayTagEvent(Sprinting).RemoveAll(this);
	Abilities->RegisterGameplayTagEvent(Aiming).RemoveAll(this);
	if (auto* Projectiles{ GetWorld()->GetSubsystem<UProjectileWorldSubsystem>() })
	{
		Projectiles->OnAnyProjectileImpactNative.RemoveAll(this);
		Projectiles->OnProjectileAreaCreated.RemoveAll(this);
	}
	if (IsLocallyControlled() && EquipmentWall.IsValid()) EquipmentWall->ShowSelection(INDEX_NONE, nullptr);
	Equipment->UnregisterAttachTarget(HandHandle);
	Equipment->UnregisterAttachTarget(BackHandle);
	Super::EndPlay(EndPlayReason);
}

void ARangeCharacter::ConfigureInput()
{
	// A single pawn-local context avoids changing the input stack for other maps.
	auto* Config{ NewObject<UEquipmentInputConfig>(this) };
	auto* Context{ NewObject<UInputMappingContext>(Config) };
	Config->MappingContext = Context;

	const auto Button{ [Context](FKey Key)
	{
		auto* Action{ NewObject<UInputAction>(Context) };
		Context->MapKey(Action, Key);
		return Action;
	} };
	Config->InputActions.Add({ Button(EKeys::LeftMouseButton), FireInput });
	Config->InputActions.Add({ Button(EKeys::RightMouseButton), AimInput, /*bReacquireWhileHeld=*/true });
	Config->InputActions.Add({ Button(EKeys::R), ReloadInput });
	Config->InputActions.Add({ Button(EKeys::B), ModeInput });
	ShoulderAction = Button(EKeys::LeftShift);
	JumpAction = Button(EKeys::SpaceBar);
	PrimaryAction = Button(EKeys::One);
	SecondaryAction = Button(EKeys::Two);
	WallAction = Button(EKeys::F);

	MoveAction = NewObject<UInputAction>(Context);
	MoveAction->ValueType = EInputActionValueType::Axis2D;
	MoveAction->AccumulationBehavior = EInputActionAccumulationBehavior::Cumulative;
	const auto Axis{ [Context](UInputAction* Action, FKey Key, bool bVertical, bool bNegative)
	{
		auto& Mapping{ Context->MapKey(Action, Key) };
		if (bNegative) { Mapping.Modifiers.Add(NewObject<UInputModifierNegate>(Context)); }
		if (bVertical) { Mapping.Modifiers.Add(NewObject<UInputModifierSwizzleAxis>(Context)); }
	} };
	Axis(MoveAction, EKeys::D, false, false);
	Axis(MoveAction, EKeys::A, false, true);
	Axis(MoveAction, EKeys::W, true, false);
	Axis(MoveAction, EKeys::S, true, true);
	LookAction = NewObject<UInputAction>(Context);
	LookAction->ValueType = EInputActionValueType::Axis2D;
	// Keep screen-space sensitivity consistent through both the movement and aim blends.
	LookAction->Modifiers.Add(NewObject<UInputModifierFOVScaling>(LookAction));
	Axis(LookAction, EKeys::MouseX, false, false);
	// This project retains the engine's negative legacy controller pitch scale.
	Axis(LookAction, EKeys::MouseY, true, true);
	InputBinder->SetInputConfig(Config);
}

void ARangeCharacter::SetupPlayerInputComponent(UInputComponent* PlayerInputComponent)
{
	Super::SetupPlayerInputComponent(PlayerInputComponent);
	auto* Input{ CastChecked<UEnhancedInputComponent>(PlayerInputComponent) };
	InputBinder->BindInputActions(Input);
	Input->BindAction(MoveAction, ETriggerEvent::Triggered, this, &ThisClass::Move);
	Input->BindAction(LookAction, ETriggerEvent::Triggered, this, &ThisClass::Look);
	Input->BindAction(ShoulderAction, ETriggerEvent::Started, this, &ThisClass::SprintOrSwap, true);
	Input->BindAction(ShoulderAction, ETriggerEvent::Completed, this, &ThisClass::SprintOrSwap, false);
	Input->BindAction(ShoulderAction, ETriggerEvent::Canceled, this, &ThisClass::SprintOrSwap, false);
	Input->BindAction(JumpAction, ETriggerEvent::Started, this, &ACharacter::Jump);
	Input->BindAction(JumpAction, ETriggerEvent::Completed, this, &ACharacter::StopJumping);
	Input->BindAction(PrimaryAction, ETriggerEvent::Started, this, &ThisClass::SelectSlot, PrimarySlot.GetTag());
	Input->BindAction(SecondaryAction, ETriggerEvent::Started, this, &ThisClass::SelectSlot, SecondarySlot.GetTag());
	Input->BindAction(WallAction, ETriggerEvent::Started, this, &ThisClass::UseEquipmentWall);
}

void ARangeCharacter::Move(const FInputActionValue& Value)
{
	const FVector2D Axis{ Value.Get<FVector2D>() };
	AddMovementInput(GetActorForwardVector(), Axis.Y);
	AddMovementInput(GetActorRightVector(), Axis.X);
}

void ARangeCharacter::Look(const FInputActionValue& Value)
{
	const FVector2D Axis{ Value.Get<FVector2D>() };
	AddControllerYawInput(Axis.X * MouseSensitivity);
	AddControllerPitchInput(Axis.Y * MouseSensitivity);
}

void ARangeCharacter::Aim(bool bActive)
{
	if (bAiming == bActive) { return; }
	bAiming = bActive;
	UpdateMovementSpeed();
	if (IsLocallyControlled())
	{
		AimStartWeight = AimWeight;
		AimProgress = 0.f;
		// Even on the right, the change in height needs a fresh depth under the reticle.
		SetShoulder(false);
	}
}

void ARangeCharacter::UpdateMovementSpeed()
{
	const float FreeSpeed{ Abilities->HasMatchingGameplayTag(Sprinting) ? SprintSpeed : RunSpeed };
	GetCharacterMovement()->MaxWalkSpeed = bAiming ? AimSpeed : FreeSpeed;
}

void ARangeCharacter::UpdateSprint(double ForwardSpeed)
{
	const bool bWantsSprint{ bSprintHeld && !bAiming && GetCharacterMovement()->IsMovingOnGround()
		&& ForwardSpeed > 0. && FVector::DotProduct(GetLastMovementInputVector(), GetActorForwardVector()) > .5 };
	if (bWantsSprint == bSprintRequested) { return; }

	// Wait for the grant on initial possession. Send only one activation request per input edge.
	const auto* Spec{ Abilities->FindAbilitySpecFromClass(URangeSprintAbility::StaticClass()) };
	if (!Spec) { return; }
	bSprintRequested = bWantsSprint;
	if (bWantsSprint)
	{
		(void)Abilities->TryActivateAbility(Spec->Handle);
	}
	else if (Spec->IsActive())
	{
		Abilities->CancelAbilityHandle(Spec->Handle);
	}
}

void ARangeCharacter::SprintOrSwap(bool bHeld)
{
	// A press that swaps shoulders stays consumed until Shift is released, even if aim ends first.
	bSprintHeld = bHeld && !bAiming;
	if (bHeld && bAiming) { SetShoulder(!bLeftShoulder); }
}

void ARangeCharacter::SetShoulder(bool bLeft)
{
	bLeftShoulder = bLeft;
	ShoulderFocusDistance = 0.;
	AimFocusDistance = 0.;
	if (!GetController()) { return; }

	// Sample once per transition. Subsequent mouse input and recoil remain additive.
	FVector Eye;
	FRotator View;
	GetController()->GetPlayerViewPoint(Eye, View);
	FHitResult Hit;
	const FCollisionQueryParams Query{ SCENE_QUERY_STAT(RangeShoulder), false, this };
	if (GetWorld()->LineTraceSingleByChannel(Hit, Eye, Eye + View.Vector() * 10000., ECC_Visibility, Query))
	{
		// Yaw acts in the horizontal plane. Pitch uses the distance in the boom's vertical plane.
		const FVector Focus{ Hit.ImpactPoint - GameplayCamera->GetComponentLocation() };
		constexpr double MinDistance{ 500. };
		ShoulderFocusDistance = FMath::Max(MinDistance, Focus.Size2D());
		const double PitchRadiusSquared{ Focus.SizeSquared() - FMath::Square(CurrentShoulderOffset) };
		AimFocusDistance = FMath::Sqrt(FMath::Max(FMath::Square(MinDistance), PitchRadiusSquared));
	}
}

void ARangeCharacter::UpdateRangeCamera(float DeltaSeconds)
{
	const auto Context{ GameplayCamera->GetEvaluationContext() };
	if (!Context || !Context->GetCameraAsset()) { return; }

	// Move in quickly and settle, then pull back more evenly. Reversals start at the current pose.
	const float PreviousAimWeight{ AimWeight };
	AimProgress = FMath::Min(1.f, AimProgress + DeltaSeconds / (bAiming ? AimInTime : AimOutTime));
	AimWeight = FMath::InterpEaseOut(AimStartWeight, bAiming ? 1.f : 0.f, AimProgress, bAiming ? 4.f : 1.25f);
	const float SprintWeight{ BlendView(SprintProgress, Abilities->HasMatchingGameplayTag(Sprinting) ? 1.f : 0.f, DeltaSeconds, .16f) };
	const float LeftWeight{ BlendView(ShoulderProgress, bLeftShoulder ? 1.f : 0.f, DeltaSeconds, bAiming ? ShoulderSwapTime : AimOutTime) };

	const float Distance{ FMath::Lerp(ReadyView.ArmLength, RunningView.ArmLength, SprintWeight) };
	const float Fov{ FMath::Lerp(ReadyView.FieldOfView, RunningView.FieldOfView, SprintWeight) };
	// Slide horizontally, allowing extra clearance for the stowed barrel on the left.
	const double Side{ FMath::Lerp(ShoulderOffset, -ShoulderOffset - 10.f, LeftWeight) };
	const double Drop{ AimDrop * AimWeight };
	if (auto* Player{ GetController<APlayerController>() }; Player && ShoulderFocusDistance > 0.
		&& (Side != CurrentShoulderOffset || AimWeight != PreviousAimWeight))
	{
		FRotator View{ Player->GetControlRotation() };
		View.Yaw += FMath::RadiansToDegrees(FMath::Asin(CurrentShoulderOffset / ShoulderFocusDistance)
			- FMath::Asin(Side / ShoulderFocusDistance));
		View.Pitch += FMath::RadiansToDegrees(FMath::Asin(Drop / AimFocusDistance)
			- FMath::Asin(AimDrop * PreviousAimWeight / AimFocusDistance));
		if (auto* Camera{ Player->PlayerCameraManager.Get() })
		{
			Camera->LimitViewPitch(View, Camera->ViewPitchMin, Camera->ViewPitchMax);
		}
		Player->SetControlRotation(View);
	}
	CurrentShoulderOffset = Side;

	// Feed this player's rig without modifying the shared camera asset or its defaults.
	auto& Variables{ Context->GetInitialResult().VariableTable };
	for (const auto& Parameter : Context->GetCameraAsset()->GetParameterDefinitions())
	{
		if (Parameter.ParameterName == BoomOffsetParameter && Parameter.VariableType == ECameraVariableType::Vector3d)
		{
			Variables.SetValue<FVector>(Parameter.VariableID, FVector{ -FMath::Lerp(Distance, AimingView.ArmLength, AimWeight), Side, -Drop });
		}
		else if (Parameter.ParameterName == FieldOfViewParameter && Parameter.VariableType == ECameraVariableType::Float)
		{
			Variables.SetValue<float>(Parameter.VariableID, FMath::Lerp(Fov, AimingView.FieldOfView, AimWeight));
		}
	}
}

void ARangeCharacter::SelectSlot(FGameplayTag Slot)
{
	Equipment->RequestSwapToSlot(Slot, Hand);
}

UEquipmentInstance* ARangeCharacter::ActiveWeapon() const
{
	for (const auto& Slot : Equipment->GetSlotConfigs())
	{
		FEquipmentSlotStateSnapshot State;
		if (Equipment->GetEffectiveSlotState(Slot.SlotTag, State) && State.ActivationState == EEquipmentSlotActivation::Equipped)
		{
			return State.Instance.Get();
		}
	}
	return nullptr;
}

void ARangeCharacter::UseEquipmentWall()
{
	auto* Current{ ActiveWeapon() };
	const auto* Wall{ EquipmentWall.Get() };
	if (!Wall || !Current) return;
	const int32 Bay{ Wall->FindBay(*this) };
	if (Wall->GetReplacement(*this, Bay, *Current))
	{
		ServerUseEquipmentWall(Bay, Current);
	}
}

void ARangeCharacter::ServerUseEquipmentWall_Implementation(int32 Bay, UEquipmentInstance* ExpectedWeapon)
{
	const auto* Wall{ EquipmentWall.Get() };
	if (!Wall || !ExpectedWeapon || ExpectedWeapon != ActiveWeapon()) return;
	const auto* Replacement{ Wall->GetReplacement(*this, Bay, *ExpectedWeapon) };
	const auto* Original{ ExpectedWeapon->GetDefinition() };
	if (!Replacement || !Original) return;

	FEquipmentAddParams Params;
	Params.SlotTag = ExpectedWeapon->GetSlotTag();
	Params.Definition = Replacement;
	Params.bEquipImmediately = true;
	Params.PreferredWieldingPoint = Hand;
	Params.Instigator = this;
	if (!Equipment->RemoveEquipmentIf(Params.SlotTag, ExpectedWeapon, EquipmentTags::RemoveReason_Replaced,
		[this, ExpectedWeapon]() { return ActiveWeapon() == ExpectedWeapon; }, &Params.InitialState, this)) return;

	// A transfer policy can still reject an add. Restore the outgoing magazine and trigger mode in that case.
	if (!Equipment->AddEquipment(Params) && !Equipment->GetSlotInstance(Params.SlotTag))
	{
		Params.Definition = Original;
		Params.bHasInitialState = true;
		Equipment->AddEquipment(Params);
	}
}

void ARangeCharacter::HandleShot(UEquipmentInstance& Instance)
{
	// A pulse may be confirmed before local prediction. Count accepted shots exactly once.
	if (HasAuthority()) ++ShotsFired;
	Kick = HasWeaponTag(&Instance, Continuous) ? 0.f : IsScattergun(&Instance) ? 1.f : .55f;
}

FEquipmentReticleFeedback ARangeCharacter::GetEquipmentReticleFeedback_Implementation(
	const FEquipmentShotSolution& Shot, const EEquipmentReticleDotMode DotMode) const
{
	FEquipmentReticleFeedback Feedback;
	Feedback.bAiming = bAiming;
	if (!Shot.bValid || DotMode == EEquipmentReticleDotMode::Hidden) return Feedback;

	// Spread can put the next round off center. Identify what is actually under a fixed dot.
	FHitResult CenterHit;
	const FHitResult* Hit{ &Shot.Hit };
	if (DotMode == EEquipmentReticleDotMode::FixedCenter && GetController())
	{
		FVector Eye;
		FRotator View;
		GetController()->GetPlayerViewPoint(Eye, View);
		const FCollisionQueryParams Query{ SCENE_QUERY_STAT(RangeReticle), false, this };
		GetWorld()->LineTraceSingleByChannel(CenterHit, Eye, Eye + View.Vector() * 10000., Shot.EffectiveTraceChannel, Query);
		Hit = &CenterHit;
	}
	if (!Hit->IsValidBlockingHit()) return Feedback;

	const auto Classify = [this](ERangeTeam Other)
	{
		return Other == Team ? EEquipmentReticleTarget::Friendly : EEquipmentReticleTarget::Hostile;
	};
	if (const auto* Plate{ Cast<ARangeTarget>(Hit->GetActor()) }; Plate && Plate->CanStrike(Hit->GetComponent()))
	{
		Feedback.Target = Classify(Plate->GetTeam());
	}
	else if (const auto* Operator{ Cast<ARangeCharacter>(Hit->GetActor()) }; Operator && Operator != this)
	{
		Feedback.Target = Classify(Operator->Team);
	}
	return Feedback;
}

TUniquePtr<FEquipmentHitSubscription> ARangeCharacter::ListenForEquipmentHits(
	const FGameplayTag Channel, FOnEquipmentHitConfirmed Callback) const
{
	return FRangeHitMessage::Listen(*this, Channel, MoveTemp(Callback));
}

void ARangeCharacter::HandleImpact(const FProjectileImpactEvent& Impact)
{
	if (Impact.Instigator.Get() != this) return;
	const auto Type{ Impact.ImpactType };
	if (Type != EProjectileImpactType::TerminalHit && Type != EProjectileImpactType::BeamPulse
		&& Type != EProjectileImpactType::WaterPulse && Type != EProjectileImpactType::SprayPulse)
	{
		return;
	}

	const auto* Source{ Cast<UEquipmentInstance>(Impact.SourceObject.Get()) };
	if (auto* Board{ Cast<ARangePatternBoard>(Impact.Hit.GetActor()) }; Board && Type == EProjectileImpactType::TerminalHit)
	{
		// A weapon swap can finish while the shot is still in flight.
		Board->RecordImpact(Impact.Hit, IsScattergun(Source));
		return;
	}
	if (!HasAuthority() || !Impact.bAuthoritative) return;
	if (Type == EProjectileImpactType::SprayPulse && HasWeaponTag(Source, HealingSpray))
	{
		auto* Plate{ Cast<ARangeTarget>(Impact.Hit.GetActor()) };
		if (Plate && Plate->Restore()) ClientConfirmRepair(Plate);
		return;
	}
	HandleStrike(Impact.Hit, Type == EProjectileImpactType::SprayPulse);
}

void ARangeCharacter::HandleStrike(const FHitResult& Hit, bool bArea)
{
	bool bCritical{};
	auto* Target{ Cast<ARangeTarget>(Hit.GetActor()) };
	if (Target && (bArea ? Target->IsRaised() : Target->CanStrike(Hit.GetComponent())))
	{
		bCritical = !bArea && Target->IsBullseye(Hit.ImpactPoint);
		Target->KnockDown();
		++PlatesHit;
	}
	else
	{
		const auto* Other{ Cast<ARangeCharacter>(Hit.GetActor()) };
		// Multiple pellets hitting one operator in the same frame need only one notification.
		if (!Other || Other == this || HitTimeLeft == HitDuration) return;
	}
	HitTimeLeft = HitDuration;
	ClientConfirmHit(Target, PlatesHit, bCritical);
}

void ARangeCharacter::ClientConfirmRepair_Implementation(ARangeTarget* Target)
{
	if (!HasAuthority() && Target) (void)Target->Restore();
}

void ARangeCharacter::ClientConfirmHit_Implementation(ARangeTarget* KnockedPlate, int32 ConfirmedPlates, bool bCritical)
{
	// The range uses level-placed plates with local animation.
	if (!HasAuthority() && KnockedPlate) KnockedPlate->KnockDown();
	PlatesHit = ConfirmedPlates;
	HitTimeLeft = HitDuration;
	FRangeHitMessage::Publish(*this, bCritical);
}

void ARangeCharacter::ReadRangeState(FString& Weapon, FString& Mode, int32& Rounds, int32& Capacity, bool& bReloading,
	float& ReloadProgress, int32& Shots, int32& Plates, bool& bConfirmedHit) const
{
	Shots = ShotsFired;
	Plates = PlatesHit;
	bConfirmedHit = HitTimeLeft > 0.f;
	Weapon = TEXT("SWITCHING");
	Mode.Reset();
	FEquipmentResourceQuery Ammo;
	if (const auto* Item{ ActiveWeapon() }; Item && Item->GetDefinition())
	{
		// An unavailable magazine uses the default empty HUD values.
		(void)Item->QueryResourceInfo(Magazine, Ammo);
		if (const auto* Meta{ Item->GetDefinition()->FindComponent<FEquipmentComponent_Metadata>() })
		{
			Weapon = Meta->DisplayName.ToString();
		}
		const int32 Index{ Item->FindComponentIndexByType(FEquipmentComponent_TriggerMode::StaticStruct()) };
		if (const auto* Trigger{ Equipment->GetEffectiveTriggerMode(Item, Index) })
		{
			Mode = Trigger->GetDisplayName().ToString();
		}
	}
	Rounds = FMath::RoundToInt(Ammo.CurrentAmount);
	Capacity = FMath::RoundToInt(Ammo.MaxCapacity);
	bReloading = Ammo.bIsReloading;
	ReloadProgress = Ammo.ReloadStageProgress;
}

void ARangeCharacter::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	HitTimeLeft = FMath::Max(0.f, HitTimeLeft - DeltaSeconds);
	const FVector LocalVelocity{ GetActorQuat().UnrotateVector(GetVelocity()) };
	// A wall transfer changes a single instance without reapplying the loadout. Observe both
	// the authority and the owning client's predicted shots as soon as that instance equips.
	auto* Current{ ActiveWeapon() };
	if (Current && !Current->OnShotFiredNative.IsBoundToObject(this))
	{
		Current->OnShotFiredNative.AddUObject(this, &ThisClass::HandleShot);
	}
	if (IsLocallyControlled())
	{
		if (auto* Wall{ EquipmentWall.Get() }) Wall->ShowSelection(Wall->FindBay(*this), Current);
		UpdateSprint(LocalVelocity.X);
		UpdateRangeCamera(DeltaSeconds);
	}

	// Drive the shoulder mount from the same aim pitch used for camera convergence.
	Kick = FMath::FInterpTo(Kick, 0.f, DeltaSeconds, 14.f);
	const double Pitch{ FMath::Clamp(GetBaseAimRotation().GetNormalized().Pitch, -65., 65.) };
	Arms->SetRelativeRotation(FRotator{ Pitch + Kick * 4., 0, 0 });
	Arms->SetRelativeLocation(FVector{ -Kick * 5.f, 0, 47 });

	const double Speed{ LocalVelocity.Size2D() };
	StepWeight = FMath::FInterpTo(StepWeight, FMath::Min(1.f, static_cast<float>(Speed / AimSpeed)), DeltaSeconds, 12.f);
	Stride = FMath::Fmod(Stride + static_cast<float>(Speed) * DeltaSeconds * .035f, UE_TWO_PI);
	const double Step{ FMath::Sin(Stride) * StepWeight / FMath::Max(1., Speed) };
	const FRotator Swing{ Step * LocalVelocity.X * 25., 0., Step * LocalVelocity.Y * 18. };
	LeftLeg->SetRelativeRotation(Swing);
	RightLeg->SetRelativeRotation(Swing * -1.);
	Torso->SetRelativeLocation(FVector{ 0, 0, -2. * StepWeight * FMath::Abs(FMath::Sin(Stride)) });
}

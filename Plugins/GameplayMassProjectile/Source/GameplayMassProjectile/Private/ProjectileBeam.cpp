#include "ProjectileBeam.h"

#include "CollisionQueryParams.h"
#include "CollisionShape.h"
#include "Components/SceneComponent.h"
#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/ContainerAllocationPolicies.h"
#include "Engine/EngineBaseTypes.h"
#include "Engine/EngineTypes.h"
#include "Engine/World.h"
#include "GameFramework/DamageType.h"
#include "GameFramework/Pawn.h"
#include "Kismet/GameplayStatics.h"
#include "MassEntityConfigAsset.h"
#include "Math/Quat.h"
#include "Math/Rotator.h"
#include "Math/Transform.h"
#include "Math/UnrealMathUtility.h"
#include "Net/UnrealNetwork.h"
#include "ProjectileBeamVisual.h"
#include "ProjectileCoreTrait.h"
#include "ProjectileFragments.h"
#include "ProjectileLauncherComponent.h"
#include "ProjectileWorldSubsystem.h"
#include "StructUtils/InstancedStruct.h"
#include "Templates/Casts.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/Class.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/WeakObjectPtr.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ProjectileBeam)

AProjectileBeam::AProjectileBeam()
{
	bReplicates = true;
	SetReplicatingMovement(false);
	SetNetUpdateFrequency(30.f);
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("BeamRoot")));
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;
	PrimaryActorTick.TickGroup = TG_PostPhysics;
}

void AProjectileBeam::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AProjectileBeam, Segment);
}

bool AProjectileBeam::IsValidConfig(const UMassEntityConfigAsset* Config, TSubclassOf<AProjectileBeam> BeamClass)
{
	const auto* Trait{ IsValid(Config) ? Cast<UProjectileCoreTrait>(Config->FindTrait(UProjectileCoreTrait::StaticClass())) : nullptr };
	const auto* Class{ BeamClass ? BeamClass.Get() : StaticClass() };
	if (!Trait || Class->HasAnyClassFlags(CLASS_Abstract)) return false;
	const auto& Settings{ Trait->CoreConfig };
	return FMath::IsFinite(Settings.MaxRange) && Settings.MaxRange > 0.f
		&& FMath::IsFinite(Settings.TraceRadius) && Settings.TraceRadius >= 0.f && Settings.TraceChannel < ECC_MAX
		&& Class->GetDefaultObject<AProjectileBeam>()->SupportsConfig(*Config, *Trait);
}

AProjectileBeam* AProjectileBeam::Create(const FProjectileLaunchRequest& Request, TSubclassOf<AProjectileBeam> BeamClass,
	float PulseInterval, FProjectileBeamAim Aim)
{
	auto* Shooter{ Request.Instigator.Get() };
	auto* World{ Shooter ? Shooter->GetWorld() : nullptr };
	auto* Projectiles{ World ? World->GetSubsystem<UProjectileWorldSubsystem>() : nullptr };
	if (!Projectiles || !Projectiles->IsAuthoritativeWorld() || !Shooter->HasAuthority() || Shooter->IsActorBeingDestroyed()
		|| !IsValidConfig(Request.Config, BeamClass) || !Aim.IsBound() || Request.Origin.ContainsNaN()
		|| Request.Direction.ContainsNaN() || Request.Direction.IsNearlyZero()
		|| !FMath::IsFinite(PulseInterval) || (PulseInterval != 0.f && PulseInterval < 0.01f)) return nullptr;

	UClass* Class{ BeamClass ? BeamClass.Get() : StaticClass() };
	const FTransform Transform{ Request.Origin };
	auto* Pawn{ Cast<APawn>(Shooter) };
	auto* Beam{ World->SpawnActorDeferred<AProjectileBeam>(Class, Transform, Shooter, Pawn ? Pawn : Shooter->GetInstigator(),
		ESpawnActorCollisionHandlingMethod::AlwaysSpawn) };
	if (!Beam) return nullptr;
	Beam->Source = Request;
	Beam->bEmitting = true;
	Beam->Core = CastChecked<UProjectileCoreTrait>(Request.Config->FindTrait(UProjectileCoreTrait::StaticClass()));
	Beam->ResolveAim = MoveTemp(Aim);
	Beam->Interval = PulseInterval;
	Beam->NextPulseTime = World->GetTimeSeconds() + Beam->Interval;
	Beam->FinishSpawning(Transform);
	if (!IsValid(Beam) || Beam->IsActorBeingDestroyed()) return nullptr;
	Beam->SetActorTickEnabled(true);
	return Beam;
}

void AProjectileBeam::StopBeam()
{
	if (HasAuthority() && !IsActorBeingDestroyed())
	{
		bEmitting = false;
		ResolveAim.Unbind();
		if (HasPendingFlow()) return;
		SetActorTickEnabled(false);
		Destroy();
	}
}

void AProjectileBeam::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!HasAuthority() || IsActorBeingDestroyed()) return;
	if (!Source.Instigator.IsValid() || Source.SourceObject.IsStale() || Source.Launcher.IsStale())
	{
		Destroy();
		return;
	}
	if (!bEmitting) return;

	FVector Origin{};
	FVector Direction{};
	if (!ResolveAim.IsBound() || !ResolveAim.Execute(Origin, Direction) || !UpdateAim(Origin, Direction))
	{
		StopBeam();
		return;
	}

	// Equipment explicitly pulses on each committed trigger. Autonomous launchers use game time.
	if (Interval <= 0.0) return;
	const double Now{ GetWorld()->GetTimeSeconds() };
	if (Now + UE_KINDA_SMALL_NUMBER < NextPulseTime) return;
	const double Due{ 1.0 + FMath::FloorToDouble((Now + UE_KINDA_SMALL_NUMBER - NextPulseTime) / Interval) };
	NextPulseTime += Due * Interval;
	// Bound work after a hitch and discard missed intervals, including time spent off target.
	const int32 Count{ static_cast<int32>(FMath::Min(Due, 4.0)) };
	auto* Projectiles{ GetWorld()->GetSubsystem<UProjectileWorldSubsystem>() };
	for (int32 Index{}; Projectiles && Index < Count && IsValid(this) && Source.Instigator.IsValid(); ++Index)
	{
		// The previous pulse may have destroyed a blocker or stopped the beam.
		if (!CanEmitPulse() || (Index > 0 && !UpdateAim(Origin, Direction)) || !EmitPulse(*Projectiles, Source.CustomPayload)) break;
	}
}

bool AProjectileBeam::FirePulse(const FVector& Origin, const FVector& Direction, const FInstancedStruct& Payload)
{
	auto* World{ GetWorld() };
	auto* Projectiles{ World ? World->GetSubsystem<UProjectileWorldSubsystem>() : nullptr };
	if (!Projectiles || !Projectiles->IsAuthoritativeWorld() || !HasAuthority() || !Source.Instigator.IsValid()
		|| !CanEmitPulse() || !UpdateAim(Origin, Direction)) return false;
	return EmitPulse(*Projectiles, Payload);
}

FCollisionQueryParams AProjectileBeam::MakeTraceQuery() const
{
	FCollisionQueryParams Query{ SCENE_QUERY_STAT(ProjectileBeam), false, this };
	Query.bReturnPhysicalMaterial = true;
	for (const auto& Ignored : Source.ActorsToIgnore)
	{
		if (auto* Actor{ Ignored.Get() }) Query.AddIgnoredActor(Actor);
	}

	return Query;
}

bool AProjectileBeam::TracePath(FHitResult& Hit, const FVector& Start, const FVector& End, const FCollisionQueryParams& Query) const
{
	const auto& Settings{ Core->CoreConfig };
	auto* World{ GetWorld() };
	return Settings.TraceRadius > 0.f
		? World->SweepSingleByChannel(Hit, Start, End, FQuat::Identity, Settings.TraceChannel,
			FCollisionShape::MakeSphere(Settings.TraceRadius), Query)
		: World->LineTraceSingleByChannel(Hit, Start, End, Settings.TraceChannel, Query);
}

bool AProjectileBeam::UpdateAim(const FVector& Origin, const FVector& Direction)
{
	if (IsActorBeingDestroyed() || !Core || Origin.ContainsNaN() || Direction.ContainsNaN() || Direction.IsNearlyZero()) return false;
	const FVector End{ Origin + Direction.GetSafeNormal() * Core->CoreConfig.MaxRange };
	Contact = {};
	const bool bHit{ TracePath(Contact, Origin, End, MakeTraceQuery()) };
	const FVector Target{ bHit ? FVector{ Contact.ImpactPoint } : End };
	if (Segment.Start != Origin || Segment.End != Target || Segment.bBlockingHit != bHit)
	{
		Segment.Start = Origin;
		Segment.End = Target;
		Segment.bBlockingHit = bHit;
		SetActorLocation(Origin);
		OnRep_Segment();
	}
	return !IsActorBeingDestroyed();
}

bool AProjectileBeam::EmitPulse(UProjectileWorldSubsystem& Projectiles, const FInstancedStruct& Payload)
{
	if (!Contact.bBlockingHit || Contact.bStartPenetrating) return true;
	FProjectileImpactEvent Event;
	Event.ImpactType = EProjectileImpactType::BeamPulse;
	Event.Hit = Contact;
	Event.DistanceTraveled = Contact.Distance;
	DispatchContact(Projectiles, Event, Payload);
	return true;
}

void AProjectileBeam::DispatchContact(UProjectileWorldSubsystem& Projectiles, FProjectileImpactEvent& Event,
	const FInstancedStruct& Payload)
{
	DispatchContacts(Projectiles, MakeArrayView(&Event, 1), Payload);
}

void AProjectileBeam::DispatchContacts(UProjectileWorldSubsystem& Projectiles, TArrayView<FProjectileImpactEvent> Events,
	const FInstancedStruct& Payload)
{
	if (Events.IsEmpty() || !Projectiles.IsAuthoritativeWorld()) return;
	TArray<TWeakObjectPtr<UProjectileLauncherComponent>, TInlineAllocator<8>> Launchers;
	Launchers.Init(Source.Launcher, Events.Num());
	for (auto& Event : Events)
	{
		Event.Beam = this;
		Event.BeamConfig = Source.Config;
		Event.Instigator = Source.Instigator;
		Event.SourceObject = Source.SourceObject;
		Event.NetworkSourceObject = Source.NetworkSourceObject;
		Event.CustomPayload = Payload.IsValid() ? &Payload : nullptr;
		const float Damage{ PointDamagePerPulse * Event.SprayStrength };
		if (Damage > 0.f && IsValid(Event.Hit.GetActor()))
		{
			UGameplayStatics::ApplyPointDamage(Event.Hit.GetActor(), Damage,
				(Event.Hit.TraceEnd - Event.Hit.TraceStart).GetSafeNormal(), Event.Hit, GetInstigatorController(),
				Source.Instigator.Get(), UDamageType::StaticClass());
		}
	}
	Projectiles.DispatchImpacts(Events, Launchers);
}

void AProjectileBeam::OnRep_Segment()
{
	const auto* Projectiles{ GetWorld()->GetSubsystem<UProjectileWorldSubsystem>() };
	if (!Projectiles || Projectiles->IsFXDisabledForWorld()) return;
	if (!HasAuthority()) SetActorLocation(Segment.Start);

	if (BeamWidth > 0.f)
	{
		const FVector Axis{ Segment.End - Segment.Start };
		if (!Visual)
		{
			Visual = NewObject<UProjectileBeamVisual>(this);
			Visual->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Visual->SetCanEverAffectNavigation(false);
			Visual->Color = BeamColor;
			Visual->Width = BeamWidth;
			Visual->RegisterComponent();
		}
		Visual->SetVisibility(!Axis.IsNearlyZero());
		Visual->SetWorldTransform(FTransform{ Axis.Rotation(), Segment.Start, FVector{ Axis.Size(), 1.0, 1.0 } });
	}
	BeamUpdated(Segment);
}

#include "ProjectileAreaEffect.h"

#include "CollisionQueryParams.h"
#include "CollisionShape.h"
#include "Components/PrimitiveComponent.h"
#include "Components/SceneComponent.h"
#include "Engine/EngineBaseTypes.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"
#include "GameFramework/DamageType.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/Pawn.h"
#include "Kismet/GameplayStatics.h"
#include "Math/BoxSphereBounds.h"
#include "Math/Quat.h"
#include "Math/Transform.h"
#include "Math/UnrealMathUtility.h"
#include "Net/UnrealNetwork.h"
#include "ProjectileAreaVisual.h"
#include "ProjectileInterfaces.h"
#include "ProjectileWorldSubsystem.h"
#include "Templates/Casts.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/Class.h"
#include "UObject/UObjectGlobals.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ProjectileAreaEffect)

namespace
{
	[[nodiscard]] bool AreaAllows(UObject* Filter, AActor* Shooter, AActor* Target, UObject* Source)
	{
		return !Filter || !Filter->Implements<UProjectileTargetFilter>()
			|| IProjectileTargetFilter::Execute_ShouldAffectTarget(Filter, Shooter, Target, Source);
	}

	[[nodiscard]] double AreaDistance(const FVector& Delta, const FVector& Extent, EProjectileAreaShape Shape)
	{
		if (Shape == EProjectileAreaShape::Sphere) return Delta.Size() / Extent.X;
		if (Shape == EProjectileAreaShape::Cylinder) return Delta.Size2D() / Extent.X;
		return (Delta / Extent).GetAbsMax();
	}
}

AProjectileAreaEffect::AProjectileAreaEffect()
{
	bReplicates = true;
	SetReplicatingMovement(false);
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("AreaRoot")));
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PostPhysics;
}

AProjectileAreaEffect* AProjectileAreaEffect::Create(UWorld& World, const FProjectileLaunchRequest& Request,
	const FProjectileAreaConfigSharedFragment& Config, FMassEntityHandle Entity)
{
	auto* Projectiles{ World.GetSubsystem<UProjectileWorldSubsystem>() };
	UClass* Class{ Config.AreaClass ? Config.AreaClass.Get() : StaticClass() };
	if (!Projectiles || !Projectiles->IsAuthoritativeWorld() || Request.Origin.ContainsNaN()
		|| !Config.Settings.IsValid() || Class->HasAnyClassFlags(CLASS_Abstract)) return nullptr;
	const FTransform Transform{ Request.Origin + FVector::UpVector * Config.Settings.HeightOffset };
	auto* Area{ World.SpawnActorDeferred<AProjectileAreaEffect>(Class, Transform, nullptr, Cast<APawn>(Request.Instigator.Get()),
		ESpawnActorCollisionHandlingMethod::AlwaysSpawn) };
	if (!Area) return nullptr;
	Area->Source = Request;
	Area->Settings = Config.Settings;
	Area->StartsAt = World.GetTimeSeconds() + Config.Settings.ActivationDelay;
	Area->NextPulse = Area->StartsAt;
	Area->FinishSpawning(Transform);
	if (!IsValid(Area) || Area->IsActorBeingDestroyed()) return nullptr;
	Projectiles->OnProjectileAreaCreated.Broadcast(*Area, Entity);
	return IsValid(Area) ? Area : nullptr;
}

void AProjectileAreaEffect::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AProjectileAreaEffect, Settings);
	DOREPLIFETIME(AProjectileAreaEffect, StartsAt);
}

void AProjectileAreaEffect::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (bStopping || StartsAt < 0.0 || IsActorBeingDestroyed()) return;
	auto* World{ GetWorld() };
	const auto* State{ World->GetGameState() };
	const double Now{ !HasAuthority() && State ? State->GetServerWorldTimeSeconds() : World->GetTimeSeconds() };
	const double Age{ Now - StartsAt };
	if (Age < 0.0) return;
	if (Age >= Settings.Duration)
	{
		if (HasAuthority()) StopArea();
		return;
	}

	bActive = true;
	const float Fraction{ static_cast<float>(Age / Settings.Duration) };
	const double Scale{ FMath::Lerp(1.0, static_cast<double>(Settings.EndScale), Age / Settings.Duration) };
	const double Radius{ Settings.Radius * Scale };
	Extent = FVector{ Radius, Settings.Shape == EProjectileAreaShape::Box ? Settings.BoxHalfWidth * Scale : Radius,
		Settings.Shape == EProjectileAreaShape::Sphere ? Radius : Settings.HalfHeight };

	if (HasAuthority() && (Now >= NextScan || Now + UE_KINDA_SMALL_NUMBER >= NextPulse))
	{
		// Sample occupancy between damage pulses. A hitch never charges new arrivals for missed pulses.
		const bool bPulse{ Now + UE_KINDA_SMALL_NUMBER >= NextPulse };
		if (bPulse)
		{
			const double Due{ FMath::FloorToDouble((Now + UE_KINDA_SMALL_NUMBER - NextPulse) / Settings.PulseInterval) + 1.0 };
			NextPulse += Due * Settings.PulseInterval;
		}
		NextScan = Now + 0.1;
		Scan(bPulse);
		if (bStopping || IsActorBeingDestroyed()) return;
	}

	const auto* Projectiles{ World->GetSubsystem<UProjectileWorldSubsystem>() };
	if (!Projectiles || Projectiles->IsFXDisabledForWorld()) return;
	const FVector Center{ GetActorLocation() };
	if (Settings.bNativeVisual)
	{
		if (!Visual)
		{
			Visual = NewObject<UProjectileAreaVisual>(this);
			Visual->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Visual->SetCanEverAffectNavigation(false);
			Visual->Shape = Settings.Shape;
			Visual->Color = Settings.Color;
			Visual->RegisterComponent();
		}
		Visual->SetWorldTransform(FTransform{ FQuat::Identity, Center, Extent });
	}
	UpdateAreaEffects(Center, Extent, Fraction);
	AreaUpdated(Center, Extent, Fraction);
}

void AProjectileAreaEffect::Scan(bool bPulse)
{
	auto* World{ GetWorld() };
	const FVector Origin{ GetActorLocation() };
	auto* Shooter{ Source.Instigator.Get() };
	auto* Filter{ Source.SourceObject.Get() };
	FCollisionQueryParams Query{ SCENE_QUERY_STAT(ProjectileArea), false, this };
	if (Shooter && !Settings.bAffectInstigator) Query.AddIgnoredActor(Shooter);
	for (const auto& Ignored : Source.ActorsToIgnore)
	{
		if (auto* Actor{ Ignored.Get() }; Actor && Actor != Shooter) Query.AddIgnoredActor(Actor);
	}

	const auto Shape{ Settings.Shape == EProjectileAreaShape::Sphere
		? FCollisionShape::MakeSphere(static_cast<float>(Extent.X)) : FCollisionShape::MakeBox(Extent) };
	TArray<FOverlapResult> Overlaps;
	World->OverlapMultiByChannel(Overlaps, Origin, FQuat::Identity, Settings.TraceChannel, Shape, Query);
	TMap<TWeakObjectPtr<AActor>, FProjectileAreaContact> Current;
	for (const auto& Overlap : Overlaps)
	{
		auto* Actor{ Overlap.GetActor() };
		auto* Component{ Overlap.GetComponent() };
		if (!IsValid(Actor) || !IsValid(Component)) continue;
		// Project onto the upright axis to reject the corners of the cylinder's bounding box.
		FVector Reference{ Origin };
		if (Settings.Shape == EProjectileAreaShape::Cylinder)
		{
			Reference.Z = FMath::Clamp(Component->GetBounds().Origin.Z, Origin.Z - Extent.Z, Origin.Z + Extent.Z);
		}
		FVector Point{ Reference };
		const float Closest{ Component->GetClosestPointOnCollision(Reference, Point) };
		if (Closest < 0.f) Point = Component->GetBounds().Origin;
		else if (Closest == 0.f) Point = Reference;
		const double Ratio{ AreaDistance(Point - Origin, Extent, Settings.Shape) };
		if (Settings.Shape == EProjectileAreaShape::Cylinder && Ratio > 1.0) continue;
		const float Distance{ static_cast<float>(FVector::Dist(Point, Origin)) };
		auto* Previous{ Current.Find(Actor) };
		if (Previous && Previous->Hit.Distance <= Distance) continue;
		FHitResult Hit{ Actor, Component, Point, (Origin - Point).GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector) };
		Hit.TraceStart = Origin;
		Hit.TraceEnd = Point;
		Hit.Distance = Distance;
		if (Settings.bRequireLineOfSight && Distance > UE_KINDA_SMALL_NUMBER)
		{
			FHitResult Obstruction;
			if (World->LineTraceSingleByChannel(Obstruction, Origin, Point, Settings.TraceChannel, Query))
			{
				if (Obstruction.GetActor() != Actor) continue;
				Hit = Obstruction;
			}
		}
		auto& Contact{ Current.FindOrAdd(Actor) };
		Contact.Hit = Hit;
		Contact.Strength = FMath::Lerp(1.f, Settings.EdgeStrength, static_cast<float>(FMath::Clamp(Ratio, 0.0, 1.0)));
	}

	TArray<FProjectileAreaContact> Contacts;
	for (auto It{ Current.CreateIterator() }; It; ++It)
	{
		auto* Actor{ It.Key().Get() };
		if (!Actor || !AreaAllows(Filter, Shooter, Actor, Filter) || (Filter != Shooter && !AreaAllows(Shooter, Shooter, Actor, Filter)))
		{
			It.RemoveCurrent();
			continue;
		}
		Contacts.Add(It.Value());
	}
	if (bStopping) return;
	Contacts.Sort([](const FProjectileAreaContact& A, const FProjectileAreaContact& B) { return A.Hit.Distance < B.Hit.Distance; });
	auto Previous{ MoveTemp(Occupants) };
	Occupants = MoveTemp(Current);
	for (const auto& Pair : Previous)
	{
		if (!Occupants.Contains(Pair.Key)) OnAreaContact.Broadcast(EProjectileAreaPhase::Exit, Pair.Value);
		if (bStopping) return;
	}
	for (const auto& Contact : Contacts)
	{
		auto* Actor{ Contact.Hit.GetActor() };
		if (!IsValid(Actor)) continue;
		if (!Previous.Contains(Actor)) OnAreaContact.Broadcast(EProjectileAreaPhase::Enter, Contact);
		if (bStopping) return;
		if (!bPulse) continue;
		const float Damage{ Settings.DamagePerPulse * Contact.Strength };
		if (Damage > 0.f && IsValid(Actor))
		{
			UGameplayStatics::ApplyDamage(Actor, Damage, GetInstigatorController(), this, UDamageType::StaticClass());
		}
		if (bStopping) return;
		OnAreaContact.Broadcast(EProjectileAreaPhase::Pulse, Contact);
		if (bStopping) return;
	}
	OnAreaScan.Broadcast(Contacts, bPulse);
}

void AProjectileAreaEffect::LeaveAll()
{
	if (bStopping) return;
	bStopping = true;
	bActive = false;
	for (const auto& Pair : Occupants) OnAreaContact.Broadcast(EProjectileAreaPhase::Exit, Pair.Value);
	Occupants.Reset();
}

void AProjectileAreaEffect::StopArea()
{
	if (!HasAuthority() || bStopping || IsActorBeingDestroyed()) return;
	LeaveAll();
	Destroy();
}

void AProjectileAreaEffect::EndPlay(const EEndPlayReason::Type Reason)
{
	if (HasAuthority()) LeaveAll();
	Super::EndPlay(Reason);
}

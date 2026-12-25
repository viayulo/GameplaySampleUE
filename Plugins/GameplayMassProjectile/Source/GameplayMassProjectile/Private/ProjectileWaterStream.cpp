#include "ProjectileWaterStream.h"

#include "CollisionQueryParams.h"
#include "Components/PrimitiveComponent.h"
#include "Engine/EngineTypes.h"
#include "Engine/HitResult.h"
#include "Engine/World.h"
#include "MassEntityConfigAsset.h"
#include "Math/Color.h"
#include "Math/UnrealMathUtility.h"
#include "Net/UnrealNetwork.h"
#include "ProjectileBallisticsTrait.h"
#include "ProjectileCoreTrait.h"
#include "ProjectileFragments.h"
#include "ProjectileTypes.h"
#include "ProjectileWaterVisual.h"
#include "ProjectileWorldSubsystem.h"
#include "Templates/Casts.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/UObjectGlobals.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ProjectileWaterStream)

namespace
{
	constexpr double SamplePeriod{ 1.0 / 24.0 };
	constexpr int32 MaxPathPoints{ 24 };
	constexpr int32 MaxSamples{ 256 };

	[[nodiscard]] const UProjectileBallisticsTrait* GetWaterBallistics(const UMassEntityConfigAsset& Config)
	{
		return Cast<UProjectileBallisticsTrait>(Config.FindTrait(UProjectileBallisticsTrait::StaticClass()));
	}
}

AProjectileWaterStream::AProjectileWaterStream()
{
	BeamWidth = 4.f;
	BeamColor = FLinearColor{ 0.025f, 0.52f, 0.96f, 0.82f };
}

void AProjectileWaterStream::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AProjectileWaterStream, Path);
}

bool AProjectileWaterStream::SupportsConfig(const UMassEntityConfigAsset& Config, const UProjectileCoreTrait& Trait) const
{
	const auto& Settings{ Trait.CoreConfig };
	if (!(Pressure > 0.f && Pressure <= 1.f) || !FMath::IsFinite(Settings.InitialSpeed) || Settings.InitialSpeed <= 0.f
		|| !FMath::IsFinite(Settings.MaxLifetime) || Settings.MaxLifetime <= 0.f) return false;
	const auto* Ballistics{ GetWaterBallistics(Config) };
	return !Ballistics || (FMath::IsFinite(Ballistics->BallisticsConfig.GravityScale)
		&& FMath::IsFinite(Ballistics->BallisticsConfig.DragCoefficient) && Ballistics->BallisticsConfig.DragCoefficient >= 0.f);
}

bool AProjectileWaterStream::SetWaterPressure(float NewPressure)
{
	if (!HasAuthority() || !IsEmitting() || !(NewPressure >= 0.f && NewPressure <= 1.f)) return false;
	Pressure = NewPressure;
	if (Pressure == 0.f) StopBeam();
	return true;
}

FProjectileBeamSegment AProjectileWaterStream::GetBeamSegment() const
{
	FProjectileBeamSegment Result;
	if (!Path.Points.IsEmpty())
	{
		Result.Start = Path.Points[0];
		Result.End = Path.Points.Last();
	}
	Result.bBlockingHit = Path.bHasSplash;
	return Result;
}

bool AProjectileWaterStream::CanEmitPulse() const
{
	return IsEmitting() && !bAdvancing && Samples.Num() < MaxSamples;
}

bool AProjectileWaterStream::HasPendingFlow() const
{
	return !Samples.IsEmpty() || Path.bHasSplash;
}

void AProjectileWaterStream::AddSample(double Birth, const FVector& Position, const FVector& Velocity, const FInstancedStruct* Payment)
{
	auto& Sample{ Samples.AddDefaulted_GetRef() };
	Sample.Birth = Birth;
	Sample.Position = Position;
	Sample.Velocity = Velocity;
	Sample.LaunchSpeed = static_cast<float>(Velocity.Size());
	Sample.Pressure = Pressure;
	Sample.bPaid = Payment != nullptr;
	if (Payment) Sample.Payload = *Payment;
}

bool AProjectileWaterStream::UpdateAim(const FVector& Origin, const FVector& Direction)
{
	if (!Core || IsActorBeingDestroyed() || Origin.ContainsNaN() || Direction.ContainsNaN() || Direction.IsNearlyZero()) return false;
	const double Now{ GetWorld()->GetTimeSeconds() };
	if (LastAimTime < 0.0)
	{
		FullSpeed = Source.SpeedOverride > 0.f ? Source.SpeedOverride : Core->CoreConfig.InitialSpeed;
		if (!FMath::IsFinite(FullSpeed)) return false;
		if (const auto* Trait{ GetWaterBallistics(*Source.Config) })
		{
			GravityScale = Trait->BallisticsConfig.GravityScale;
			Drag = Trait->BallisticsConfig.DragCoefficient;
		}
		NextSampleTime = Now + SamplePeriod;
	}

	const FVector NewVelocity{ Direction.GetSafeNormal() * (FullSpeed * FMath::Sqrt(Pressure)) };
	// Interpolate nozzle poses only at emission. Never steer water that has already left the gun.
	if (Now > LastAimTime && LastAimTime >= 0.0)
	{
		if (Now - NextSampleTime > 0.25) NextSampleTime = Now;
		while (NextSampleTime <= Now)
		{
			const double Alpha{ (NextSampleTime - LastAimTime) / (Now - LastAimTime) };
			// Leave room for paid pulses even with long flight lifetimes.
			if (Samples.Num() < MaxSamples / 2)
			{
				AddSample(NextSampleTime, FMath::Lerp(Muzzle, Origin, Alpha), FMath::Lerp(ExitVelocity, NewVelocity, Alpha), nullptr);
			}
			NextSampleTime += SamplePeriod;
		}
	}
	Muzzle = Origin;
	ExitVelocity = NewVelocity;
	LastAimTime = Now;
	SetActorLocation(Origin);
	return true;
}

bool AProjectileWaterStream::EmitPulse(UProjectileWorldSubsystem& Projectiles, const FInstancedStruct& Payload)
{
	if (!CanEmitPulse() || !Projectiles.IsAuthoritativeWorld()) return false;
	AddSample(LastAimTime, Muzzle, ExitVelocity, &Payload);
	return true;
}

void AProjectileWaterStream::Advance(FProjectileWaterSample& Sample, double Now, double Gravity,
	const FCollisionQueryParams& Query, FHitResult& Hit)
{
	const auto& Settings{ Core->CoreConfig };
	const double Age{ FMath::Min(Now - Sample.Birth, static_cast<double>(Settings.MaxLifetime)) };
	const double Elapsed{ Age - Sample.Age };
	if (Elapsed <= 0.0) return;
	const int32 Steps{ static_cast<int32>(FMath::Clamp(FMath::CeilToInt(Elapsed * 60.0), 1, 32)) };
	const double Dt{ Elapsed / Steps };
	for (int32 Step{}; Step < Steps; ++Step)
	{
		const FVector Previous{ Sample.Velocity };
		Sample.Velocity.Z += Gravity * Dt;
		// Integrate quadratic drag without reversing velocity during a hitch.
		if (Drag > 0.0) Sample.Velocity /= 1.0 + Drag * Sample.Velocity.Size() * Dt;
		const FVector Delta{ (Previous + Sample.Velocity) * (0.5 * Dt) };
		const double Length{ Delta.Size() };
		if (Length <= UE_SMALL_NUMBER) continue;
		const double Remaining{ Settings.MaxRange - Sample.Distance };
		const double Fraction{ FMath::Min(Remaining / Length, 1.0) };
		const FVector End{ Sample.Position + Delta * Fraction };
		if (TracePath(Hit, Sample.Position, End, Query))
		{
			Sample.Position = Hit.ImpactPoint;
			Sample.Distance += Hit.Distance;
			Sample.Velocity = FMath::Lerp(Previous, Sample.Velocity, Hit.Time * Fraction);
			Sample.bFinished = true;
			return;
		}
		Sample.Position = End;
		Sample.Distance += Length * Fraction;
		if (Length >= Remaining)
		{
			Sample.bFinished = true;
			return;
		}
	}
	Sample.Age = Age;
	Sample.bFinished = Age >= Settings.MaxLifetime;
}

void AProjectileWaterStream::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!HasAuthority() || !IsValid(this) || IsActorBeingDestroyed()) return;
	auto* World{ GetWorld() };
	auto* Projectiles{ World->GetSubsystem<UProjectileWorldSubsystem>() };
	if (!Projectiles || !Projectiles->IsAuthoritativeWorld()) return;

	const double Now{ World->GetTimeSeconds() };
	const double Gravity{ World->GetGravityZ() * GravityScale };
	const auto Query{ MakeTraceQuery() };
	{
		// Keep the samples and their GC-visible payloads stable through reentrant impact callbacks.
		TGuardValue<bool> Guard{ bAdvancing, true };
		for (auto& Sample : Samples)
		{
			FHitResult Hit;
			Advance(Sample, Now, Gravity, Query, Hit);
			if (!Hit.bBlockingHit || Hit.bStartPenetrating) continue;
			Path.SplashPosition = Hit.ImpactPoint;
			Path.SplashNormal = Hit.ImpactNormal;
			SplashUntil = Now + 0.09;
			if (!Sample.bPaid) continue;

			FProjectileImpactEvent Event;
			Event.ImpactType = EProjectileImpactType::WaterPulse;
			Event.Hit = Hit;
			Event.ImpactVelocity = Sample.Velocity;
			Event.DistanceTraveled = static_cast<float>(Sample.Distance);
			Event.SpeedRatio = static_cast<float>(Sample.Velocity.Size() / Sample.LaunchSpeed);
			Event.WaterPressure = Sample.Pressure;
			auto* Body{ Hit.GetComponent() };
			if (ImpactImpulse > 0.f && Body && Body->IsSimulatingPhysics(Hit.BoneName))
			{
				const FVector Impulse{ Sample.Velocity.GetSafeNormal() * (ImpactImpulse * Sample.Pressure * Event.SpeedRatio) };
				Body->AddImpulseAtLocation(Impulse, Hit.ImpactPoint, Hit.BoneName);
			}
			DispatchContact(*Projectiles, Event, Sample.Payload);
			if (!IsValid(this) || IsActorBeingDestroyed() || !Source.Instigator.IsValid()) return;
		}
	}
	PublishPath(Now);
	Samples.RemoveAll([](const FProjectileWaterSample& Sample) { return Sample.bFinished; });
	if (!IsEmitting() && !HasPendingFlow()) Destroy();
}

void AProjectileWaterStream::PublishPath(double Now)
{
	Path.Pressure = IsEmitting() ? Pressure : 0.f;
	Path.bHasSplash = Now <= SplashUntil;
	Path.BreakBeforeMask = 0;
	Path.Points.Reset(MaxPathPoints);
	if (IsEmitting()) Path.Points.Add(Muzzle);
	const int32 Budget{ MaxPathPoints - Path.Points.Num() };
	const int32 Count{ FMath::Min(Samples.Num(), Budget) };
	double PreviousBirth{ Now };
	for (int32 Index{}; Index < Count; ++Index)
	{
		const int32 Offset{ Count == 1 ? 0 : Index * (Samples.Num() - 1) / (Count - 1) };
		const auto& Sample{ Samples[Samples.Num() - 1 - Offset] };
		if (!Path.Points.IsEmpty())
		{
			const double Gap{ FVector::Distance(Path.Points.Last(), Sample.Position) };
			if (Gap < 0.1) continue;
			// Do not draw a chord between two widely separated jets after a sudden change in aim.
			const double FlightSpacing{ (PreviousBirth - Sample.Birth) * Sample.Velocity.Size() };
			if (Gap > 2.5 * FlightSpacing + 25.0) Path.BreakBeforeMask |= 1 << Path.Points.Num();
		}
		Path.Points.Add(Sample.Position);
		PreviousBirth = Sample.Birth;
	}
	if (Path.bHasSplash && !Path.Points.IsEmpty() && Path.Points.Num() < MaxPathPoints
		&& FVector::Distance(Path.Points.Last(), Path.SplashPosition) < FullSpeed * SamplePeriod * 1.5)
	{
		Path.Points.Add(Path.SplashPosition);
	}
	OnRep_Path();
}

void AProjectileWaterStream::OnRep_Path()
{
	const auto* Projectiles{ GetWorld()->GetSubsystem<UProjectileWorldSubsystem>() };
	if (!Projectiles || Projectiles->IsFXDisabledForWorld()) return;
	if (!HasAuthority() && !Path.Points.IsEmpty()) SetActorLocation(Path.Points[0]);
	if (BeamWidth > 0.f)
	{
		if (!WaterVisual)
		{
			WaterVisual = NewObject<UProjectileWaterVisual>(this);
			WaterVisual->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			WaterVisual->SetCanEverAffectNavigation(false);
			WaterVisual->Color = BeamColor;
			WaterVisual->Width = BeamWidth;
			WaterVisual->RegisterComponent();
		}
		WaterVisual->UpdatePath(Path);
	}
	UpdateWaterEffects(Path);
	WaterStreamUpdated(Path);
}

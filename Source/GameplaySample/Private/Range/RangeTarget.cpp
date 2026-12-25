#include "RangeTarget.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/HitResult.h"
#include "Engine/World.h"
#include "Materials/MaterialInterface.h"
#include "Math/Rotator.h"
#include "Math/Transform.h"
#include "Math/UnrealMathUtility.h"
#include "TimerManager.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(RangeTarget)

namespace
{
	constexpr float ResetDelay{ 1.6f };
}

ARangeTarget::ARangeTarget()
{
	PrimaryActorTick.bCanEverTick = true;
	Stand = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Stand"));
	SetRootComponent(Stand);
	Stand->SetMobility(EComponentMobility::Movable);
	Plate = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Plate"));
	Plate->SetupAttachment(Stand);
	Plate->SetRelativeLocation(FVector{ 0, 0, 90 });
	Plate->SetMobility(EComponentMobility::Movable);
}

void ARangeTarget::BeginPlay()
{
	Super::BeginPlay();
	Center = GetActorLocation();
	SetActorTickEnabled(Travel > 0.f);
}

bool ARangeTarget::CanStrike(const UPrimitiveComponent* HitComponent) const
{
	return HitComponent == Plate && IsRaised();
}

bool ARangeTarget::Restore()
{
	if (IsRaised()) return false;
	DownTime = 0.f;
	Plate->SetRelativeRotation(FRotator::ZeroRotator);
	Plate->SetMaterial(0, nullptr);
	SetActorTickEnabled(Travel > 0.f);
	return true;
}

bool ARangeTarget::IsBullseye(const FVector& ImpactPoint) const
{
	// The plate pivot is at the hinge. Measure from the face center regardless of mesh thickness.
	const FVector Delta{ ImpactPoint - Plate->GetBounds().Origin };
	const FVector Radial{ FVector::VectorPlaneProject(Delta, Plate->GetForwardVector()) };
	return CriticalRadius > 0.f && Radial.SizeSquared() <= FMath::Square(CriticalRadius);
}

void ARangeTarget::KnockDown()
{
	DownTime = ResetDelay;
	Plate->SetMaterial(0, HitMaterial);
	SetActorTickEnabled(true);
}

void ARangeTarget::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (Travel > 0.f)
	{
		const double Cycle{ GetWorld()->GetTimeSeconds() / FMath::Max(Period, 1.f) + Phase };
		SetActorLocation(Center + GetActorRightVector() * (Travel * FMath::Sin(UE_DOUBLE_TWO_PI * Cycle)));
	}
	if (DownTime <= 0.f)
	{
		return;
	}

	DownTime = FMath::Max(0.f, DownTime - DeltaSeconds);
	const float Drop{ FMath::SmoothStep(0.f, .22f, ResetDelay - DownTime) };
	const float Rise{ FMath::SmoothStep(0.f, .36f, DownTime) };
	Plate->SetRelativeRotation(FRotator{ -82.f * Drop * Rise, 0, 0 });
	if (DownTime == 0.f)
	{
		Plate->SetMaterial(0, nullptr);
		SetActorTickEnabled(Travel > 0.f);
	}
}

ARangePatternBoard::ARangePatternBoard()
{
	Board = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Board"));
	SetRootComponent(Board);
	Board->SetMobility(EComponentMobility::Static);

	CarbineMarks = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("CarbineMarks"));
	ScattergunMarks = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("ScattergunMarks"));
	for (auto* Marks : { CarbineMarks.Get(), ScattergunMarks.Get() })
	{
		Marks->SetupAttachment(Board);
		Marks->SetMobility(EComponentMobility::Movable);
		Marks->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Marks->SetCastShadow(false);
		Marks->SetCanEverAffectNavigation(false);
	}
}

void ARangePatternBoard::RecordImpact(const FHitResult& Hit, bool bScattergun)
{
	auto* Marks{ bScattergun ? ScattergunMarks.Get() : CarbineMarks.Get() };
	if (Marks->GetInstanceCount() >= 90)
	{
		Marks->ClearInstances();
	}

	// Flatten the tracer mesh onto the surface. Markers never participate in traces.
	const FVector Normal{ Hit.ImpactNormal };
	const FTransform Spot{ Normal.Rotation(), Hit.ImpactPoint + Normal, FVector{ .04, 2.5, 2.5 } };
	Marks->AddInstance(Spot, true);
	GetWorldTimerManager().SetTimer(ClearTimer, this, &ThisClass::ClearMarks, 5.f);
}

void ARangePatternBoard::ClearMarks()
{
	CarbineMarks->ClearInstances();
	ScattergunMarks->ClearInstances();
}

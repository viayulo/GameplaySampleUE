#pragma once

#include "Engine/TimerHandle.h"
#include "GameFramework/Actor.h"
#include "Math/Vector.h"
#include "RangeTeam.h"
#include "UObject/ObjectPtr.h"

#include "RangeTarget.generated.h"

class UInstancedStaticMeshComponent;
class UMaterialInterface;
class UPrimitiveComponent;
class UStaticMeshComponent;
struct FHitResult;

/** Direct shots must hit the plate. Area contacts affect the whole target. Each knockdown scores once. */
UCLASS()
class ARangeTarget : public AActor
{
	GENERATED_BODY()

public:
	ARangeTarget();
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	[[nodiscard]] ERangeTeam GetTeam() const { return Team; }
	[[nodiscard]] bool IsRaised() const { return DownTime <= 0.f; }
	[[nodiscard]] bool Restore();
	[[nodiscard]] bool CanStrike(const UPrimitiveComponent* HitComponent) const;
	[[nodiscard]] bool IsBullseye(const FVector& ImpactPoint) const;
	void KnockDown();

private:
	UPROPERTY(EditAnywhere, Category = "Range")
	ERangeTeam Team{ ERangeTeam::Targets };

	/** Critical zone measured in the plate face plane. Zero disables critical hits. */
	UPROPERTY(EditAnywhere, Category = "Range", meta = (ClampMin = "0", Units = "cm"))
	float CriticalRadius{ 15.f };

	UPROPERTY(VisibleAnywhere, Category = "Range")
	TObjectPtr<UStaticMeshComponent> Stand;

	UPROPERTY(VisibleAnywhere, Category = "Range")
	TObjectPtr<UStaticMeshComponent> Plate;

	UPROPERTY(EditAnywhere, Category = "Range")
	TObjectPtr<UMaterialInterface> HitMaterial;

	/** Distance from the placed center to either end of the rail. Zero gives a fixed target. */
	UPROPERTY(EditAnywhere, Category = "Range", meta = (ClampMin = "0", Units = "cm"))
	float Travel{};

	UPROPERTY(EditAnywhere, Category = "Range", meta = (ClampMin = "1", Units = "s"))
	float Period{ 5.f };

	UPROPERTY(EditAnywhere, Category = "Range", meta = (ClampMin = "0", ClampMax = "1"))
	float Phase{};

	FVector Center{};
	float DownTime{};
};

/** Records real projectile contact points so the two shot patterns can be compared. */
UCLASS()
class ARangePatternBoard : public AActor
{
	GENERATED_BODY()

public:
	ARangePatternBoard();
	void RecordImpact(const FHitResult& Hit, bool bScattergun);

private:
	void ClearMarks();

	UPROPERTY(VisibleAnywhere, Category = "Range")
	TObjectPtr<UStaticMeshComponent> Board;

	UPROPERTY(VisibleAnywhere, Category = "Range")
	TObjectPtr<UInstancedStaticMeshComponent> CarbineMarks;

	UPROPERTY(VisibleAnywhere, Category = "Range")
	TObjectPtr<UInstancedStaticMeshComponent> ScattergunMarks;

	FTimerHandle ClearTimer;
};

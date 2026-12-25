#pragma once

#include "Containers/Array.h"
#include "CoreTypes.h"
#include "EquipmentDefinition.h"
#include "EquipmentManagerComponent.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Pawn.h"
#include "UObject/ObjectPtr.h"
#include "UObject/PrimaryAssetId.h"

#include "EquipmentIrisScaleBenchmark.generated.h"

class UNetConnection;

// Editor-only module. The fixture is created exclusively by RunEquipmentIrisScale.ps1.
UCLASS()
class UEquipmentIrisScaleDefinition final : public UEquipmentDefinition
{
	GENERATED_BODY()

public:
	virtual FPrimaryAssetId GetPrimaryAssetId() const override;
};

UCLASS()
class UEquipmentIrisScaleManager final : public UEquipmentManagerComponent
{
	GENERATED_BODY()

public:
	virtual void BeginPlay() override;
};

UCLASS()
class AEquipmentIrisScalePawn final : public APawn
{
	GENERATED_BODY()

public:
	AEquipmentIrisScalePawn();

	UPROPERTY()
	TObjectPtr<UEquipmentIrisScaleManager> Equipment;

	// Local only. A new serial proves each observer received the hot replacement.
	int32 OriginalMuzzle[2]{};
};

UENUM()
enum class EEquipmentIrisScalePhase : uint8
{
	Warmup,
	Populating,
	Hidden,
	Entry,
	Settling,
	Idle,
	Active,
	Verify,
	Closing
};

/** Owned by the observer. The benchmark pawns themselves remain unpossessed simulated proxies. */
UCLASS()
class AEquipmentIrisScaleProbe final : public AActor
{
	GENERATED_BODY()

public:
	AEquipmentIrisScaleProbe();
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

private:
	using EPhase = EEquipmentIrisScalePhase;

	UPROPERTY()
	TObjectPtr<UEquipmentIrisScaleDefinition> Weapon;

	UPROPERTY()
	TArray<TObjectPtr<UEquipmentIrisScaleDefinition>> Parts;

	UPROPERTY()
	TArray<TObjectPtr<AEquipmentIrisScalePawn>> Pawns;

	UFUNCTION(Client, Reliable)
	void ClientInspect(EEquipmentIrisScalePhase Requested);

	UFUNCTION(Server, Reliable)
	void ServerAcknowledge(EEquipmentIrisScalePhase Observed);

	UFUNCTION(Client, Reliable)
	void ClientFinish();

	bool CreateDefinitions();
	bool Populate();
	bool Reveal();
	bool Exercise(int32 Frame);
	bool Matches(AEquipmentIrisScalePawn& Pawn, bool bFinal) const;
	void Inspect();
	void Advance(UNetConnection& Connection);
	void Measure(EPhase Next, UNetConnection& Connection);
	void BeforeFlush(float DeltaSeconds);
	void AfterFlush();
	bool Report(const TCHAR* Window, const UNetConnection& Connection);

	EPhase Phase{ EPhase::Warmup };
	int32 Count{};
	bool bBare{};
	bool bAcknowledged{};
	double PhaseStart{};
	double LastProgress{};
	int64 BaselineBytes{};
	int64 PeakDeltaBytes{};

	TArray<int64> FlushNs;
	double FlushStart{};
	int32 InitialBytes{};
	int32 InitialPackets{};
	uint32 InitialTracked{};
	uint32 InitialSaturated{};
};

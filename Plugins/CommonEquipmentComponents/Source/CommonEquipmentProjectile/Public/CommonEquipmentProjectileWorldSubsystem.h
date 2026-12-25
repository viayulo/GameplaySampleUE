#pragma once

#include "Containers/Array.h"
#include "EquipmentResourceTypes.h"
#include "EquipmentShot.h"
#include "ProjectileInterfaces.h"
#include "ProjectileTypes.h"
#include "Subsystems/WorldSubsystem.h"
#include "UObject/WeakObjectPtrTemplates.h"

#include "CommonEquipmentProjectileWorldSubsystem.generated.h"

#define UE_API COMMONEQUIPMENTPROJECTILE_API

class UEquipmentInstance;
class AController;
struct FEquipmentComponent_Projectile;

enum class EAuthorizedShotState : uint8
{
	PendingClientLaunch,
	ConsumedByClientRpc,
	SpawnedByServerFallback
};

// Keep the template, payload and all GC references alive across delayed transport and unequip.
USTRUCT()
struct FAuthorizedShotRecord
{
	GENERATED_BODY()

	UPROPERTY()
	FProjectileLaunchRequest Request;

	TWeakObjectPtr<AController> Controller;
	FVector SafeAnchor{};
	float Radius{};
	ECollisionChannel Channel{ ECC_Visibility };
	float SpreadDeg{};
	float OriginTolerance{};
	float AimTolerance{};
	double CreatedServerTime{};
	uint16 ExpectedConfigIndex{};
	uint8 ExpectedPelletCount{};
	uint32 ConsumedFirstPredictionId{};
	uint32 ConsumedFirstNetworkId{};
	EAuthorizedShotState State{ EAuthorizedShotState::PendingClientLaunch };
};

UCLASS(MinimalAPI)
class UCommonEquipmentProjectileWorldSubsystem final : public UTickableWorldSubsystem, public IProjectileServerLaunchAuthorizer
{
	GENERATED_BODY()

public:
	UE_API virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	UE_API virtual void Deinitialize() override;
	UE_API virtual void Tick(float DeltaTime) override;
	[[nodiscard]] UE_API virtual TStatId GetStatId() const override;
	UE_API void ObserveHost(UEquipmentInstance& Host);
	[[nodiscard]] UE_API bool CanRegisterShot(AActor* Shooter, const FProjectileLaunchToken& Token, const FEquipmentComponent_Projectile& Component) const;
	[[nodiscard("Only a successful registration adds a new server authorization record.")]]
	UE_API bool RegisterShot(const FProjectileLaunchRequest& Request, const FEquipmentShotSolution& Shot,
		const FEquipmentComponent_Projectile& Component);
	UE_API void AttemptsResolved(UEquipmentInstance& Host, FEquipmentResourceOperation Through);
	UE_API virtual EProjectileServerAuthDecision AuthorizeServerLaunch(UProjectileNetComponent& Source, AActor* Shooter,
		const FProjectileNetLaunch& Launch, FProjectileAuthoritativeLaunchParams& Out, FString& Reason) override;
	UE_API virtual void CommitServerLaunch(UProjectileNetComponent& Source, AActor* Shooter,
		const FProjectileNetLaunch& Launch, uint32 FirstNetworkId) override;
	[[nodiscard]] UE_API const FAuthorizedShotRecord* FindRecord(AActor* Shooter, const FProjectileLaunchToken& Key) const;

private:
	struct FSettlement
	{
		TWeakObjectPtr<AActor> Shooter;
		TWeakObjectPtr<AController> Controller;
		FProjectileLaunchToken Key;
		double CreatedServerTime{};
		uint16 ClosedMaxAttempt{};
	};
	UPROPERTY()
	TArray<FAuthorizedShotRecord> AuthorizedRecords;
	TArray<FSettlement> FailedAttempts;
	TArray<FSettlement> ClosedActivations;

	void ResolveDeferred(AActor* Shooter, const FProjectileLaunchToken& Token);
	bool SpawnFallback(FAuthorizedShotRecord& Record);
};

#undef UE_API

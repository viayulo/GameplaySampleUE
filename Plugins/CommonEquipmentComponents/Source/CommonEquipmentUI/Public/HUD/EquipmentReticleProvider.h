#pragma once

#include "CoreTypes.h"
#include "Delegates/Delegate.h"
#include "EquipmentShot.h"
#include "GameplayTagContainer.h"
#include "HUD/EquipmentReticleStyle.h"
#include "Templates/UniquePtr.h"
#include "UObject/Interface.h"
#include "UObject/ObjectMacros.h"

#include "EquipmentReticleProvider.generated.h"

#define UE_API COMMONEQUIPMENTUI_API

UENUM(BlueprintType)
enum class EEquipmentReticleTarget : uint8
{
	None,
	Hostile,
	Friendly
};

/** Optional presentation data. The game decides what counts as a target or a confirmed hit. */
USTRUCT(BlueprintType)
struct FEquipmentReticleFeedback
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Reticle")
	bool bAiming{};

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Reticle")
	EEquipmentReticleTarget Target{ EEquipmentReticleTarget::None };

	/** Zero hides the marker. A shot preview alone never confirms a hit. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Reticle", meta = (ClampMin = "0", ClampMax = "1"))
	float HitMarkerOpacity{};

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Reticle")
	bool bCriticalHit{};

	[[nodiscard]] bool operator==(const FEquipmentReticleFeedback&) const = default;
};

DECLARE_DELEGATE_OneParam(FOnEquipmentHitConfirmed, bool /* bCritical */);

/** The project releases its message listener when the view drops this subscription. */
struct [[nodiscard]] FEquipmentHitSubscription
{
	virtual ~FEquipmentHitSubscription() = default;
};

UINTERFACE(MinimalAPI, BlueprintType)
class UEquipmentReticleProvider : public UInterface
{
	GENERATED_BODY()
};

/** Implement on the owning pawn to supply optional feedback to a mounted reticle. */
class IEquipmentReticleProvider
{
	GENERATED_BODY()

public:
	/** Called on the local player. Shot can be invalid even while aiming. */
	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category = "Equipment|UI|Reticle")
	[[nodiscard]] UE_API FEquipmentReticleFeedback GetEquipmentReticleFeedback(
		const FEquipmentShotSolution& Shot, EEquipmentReticleDotMode DotMode) const;
	[[nodiscard]] virtual FEquipmentReticleFeedback GetEquipmentReticleFeedback_Implementation(
		const FEquipmentShotSolution& Shot, EEquipmentReticleDotMode DotMode) const { return {}; }

	/** Optional native adapter. Deliver only this player's hits on the game thread. */
	[[nodiscard]] virtual TUniquePtr<FEquipmentHitSubscription> ListenForEquipmentHits(
		FGameplayTag Channel, FOnEquipmentHitConfirmed Callback) const { return nullptr; }
};

#undef UE_API

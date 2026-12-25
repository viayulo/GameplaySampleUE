#pragma once

#include "Camera/CameraModifier.h"
#include "CoreTypes.h"
#include "Math/Rotator.h"
#include "Recoil/EquipmentRecoilMotion.h"
#include "UObject/ObjectMacros.h"
#include "UObject/WeakObjectPtrTemplates.h"

#include "EquipmentRecoilCameraModifier.generated.h"

class APawn;
class UEquipmentRecoilProfile;

/** Installed lazily on the firing pawn's own camera manager. No second offset in ModifyCamera. */
UCLASS(Transient, NotBlueprintable)
class UEquipmentRecoilCameraModifier final : public UCameraModifier
{
	GENERATED_BODY()

public:
	void AddShot(APawn& Pawn, const UEquipmentRecoilProfile& Profile, double Now, const class UEquipmentInstance* Item = nullptr);
	void Detach();
	virtual bool ProcessViewRotation(AActor* ViewTarget, float DeltaTime, FRotator& OutViewRotation, FRotator& OutDeltaRot) override;

private:
	TWeakObjectPtr<APawn> SourcePawn;
	TWeakObjectPtr<const UEquipmentRecoilProfile> Tuning;
	UE::Equipment::Recoil::FAxisMotion Pitch;
	UE::Equipment::Recoil::FAxisMotion Yaw;
	double LastShotTime{ -1.0 };
	int32 NextShotIndex{ 0 };
};

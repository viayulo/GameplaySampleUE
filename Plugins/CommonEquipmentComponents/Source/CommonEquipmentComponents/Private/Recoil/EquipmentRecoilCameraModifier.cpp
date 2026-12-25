#include "Recoil/EquipmentRecoilCameraModifier.h"

#include "EquipmentInstance.h"
#include "EquipmentGameplayTags.h"
#include "Camera/PlayerCameraManager.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Math/UnrealMathUtility.h"
#include "Recoil/EquipmentRecoilProfile.h"
#include "UObject/Object.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(EquipmentRecoilCameraModifier)

void UEquipmentRecoilCameraModifier::AddShot(APawn& Pawn, const UEquipmentRecoilProfile& Profile, const double Now, const UEquipmentInstance* Item)
{
	if (LastShotTime < 0.0 || Now < LastShotTime || Now - LastShotTime >= Profile.PatternResetDelay)
	{
		NextShotIndex = 0;
	}
	SourcePawn = &Pawn;
	Tuning = &Profile;
	LastShotTime = Now;

	const auto QueueKick = [&](UE::Equipment::Recoil::FAxisMotion& Motion, const FEquipmentRecoilAxis& Axis, const FEquipmentRecoilRecovery& Recovery)
	{
		const FEquipmentRecoilAxis::FShotKick Kick{ Axis.GetShotKick(NextShotIndex) };
		const float Sample{ Kick.VariationDegrees > 0.0f ? FMath::FRandRange(-1.0f, 1.0f) : 0.0f };
		const float Angle{ Kick.GetAngle(Sample) };
		const FGameplayTag Tag{ &Motion == &Pitch ? EquipmentTags::Stat_Recoil_Vertical : EquipmentTags::Stat_Recoil_Horizontal };
		Motion.Kick(Item ? Item->EvaluateStat(Tag, Angle) : Angle, Axis, Recovery, NextShotIndex);
	};
	QueueKick(Pitch, Profile.Pitch, Profile.GetVerticalRecovery());
	QueueKick(Yaw, Profile.Yaw, Profile.GetHorizontalRecovery());
	++NextShotIndex;
	EnableModifier();
}

bool UEquipmentRecoilCameraModifier::ProcessViewRotation(
	AActor* ViewTarget, const float DeltaTime, FRotator& OutViewRotation, FRotator& OutDeltaRot)
{
	const UEquipmentRecoilProfile* const Profile{ Tuning.Get() };
	const APawn* const Pawn{ SourcePawn.Get() };
	const APlayerController* const Player{ CameraOwner ? CameraOwner->GetOwningPlayerController() : nullptr };
	if (!Profile || !Pawn || !Player || !Player->GetLocalPlayer() || Player->GetPawn() != Pawn || ViewTarget != Pawn)
	{
		Pitch = {};
		Yaw = {};
		LastShotTime = -1.0;
		DisableModifier(true);
		return false;
	}

	OutViewRotation.Pitch += Pitch.Advance(Profile->Pitch, Profile->GetVerticalRecovery(), DeltaTime, static_cast<float>(OutDeltaRot.Pitch),
		OutViewRotation.Pitch, CameraOwner->ViewPitchMin, CameraOwner->ViewPitchMax);
	OutViewRotation.Yaw += Yaw.Advance(Profile->Yaw, Profile->GetHorizontalRecovery(), DeltaTime, static_cast<float>(OutDeltaRot.Yaw),
		OutViewRotation.Yaw, CameraOwner->ViewYawMin, CameraOwner->ViewYawMax, Profile->bEnableHorizontalCounterInput);

	if (!Pitch.IsActive() && !Yaw.IsActive())
	{
		DisableModifier(true);
	}
	return false;
}

void UEquipmentRecoilCameraModifier::Detach()
{
	DisableModifier(true);
	if (IsValid(CameraOwner.Get()))
	{
		CameraOwner->RemoveCameraModifier(this);
		AddedToCamera(nullptr);
	}
}

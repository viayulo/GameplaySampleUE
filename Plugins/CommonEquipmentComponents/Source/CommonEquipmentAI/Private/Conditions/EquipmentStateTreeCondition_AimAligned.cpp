#include "Conditions/EquipmentStateTreeCondition_AimAligned.h"

#include "EquipmentStateTreeHelpers.h"
#include "GameFramework/Pawn.h"
#include "Math/Rotator.h"
#include "Math/UnrealMathUtility.h"
#include "StateTreeExecutionContext.h"
#include "StateTreeLinker.h"

bool FEquipmentStateTreeCondition_AimAligned::Link(FStateTreeLinker& Linker)
{
	Linker.LinkExternalData(PawnHandle);
	return Linker.GetStatus() == EStateTreeLinkerStatus::Succeeded;
}

bool FEquipmentStateTreeCondition_AimAligned::TestCondition(FStateTreeExecutionContext& Context) const
{
	const auto& Data{ Context.GetInstanceData(*this) };
	const APawn& Pawn{ Context.GetExternalData(PawnHandle) };
	FVector Point;
	if (!UE::Equipment::AI::ResolveAim(Data, Point)) { return Data.bInvert; }
	FVector Target{ Point - Pawn.GetPawnViewLocation() };
	FVector Aim{ Pawn.GetBaseAimRotation().Vector() };
	if (Data.bIgnorePitch) { Target.Z = Aim.Z = 0.; }
	const double Limit{ FMath::Cos(FMath::DegreesToRadians(static_cast<double>(FMath::Clamp(Data.MaxAngleDegrees, 0.f, 180.f)))) };
	const bool bAligned{ Target.Normalize() && Aim.Normalize() && FVector::DotProduct(Target, Aim) >= Limit - UE_DOUBLE_SMALL_NUMBER };
	return bAligned != Data.bInvert;
}

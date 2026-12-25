#include "RangeCameraCollisionNode.h"

#include "CollisionQueryParams.h"
#include "CollisionShape.h"
#include "Components/SceneComponent.h"
#include "Core/CameraEvaluationContext.h"
#include "Core/CameraNodeEvaluator.h"
#include "Core/CameraNodeEvaluatorBuilder.h"
#include "Core/CameraPose.h"
#include "Engine/EngineTypes.h"
#include "Engine/HitResult.h"
#include "Engine/World.h"
#include "Math/Quat.h"
#include "Math/Rotator.h"
#include "Math/UnrealMathUtility.h"
#include "Math/Vector.h"
#include "Serialization/Archive.h"
#include "Templates/Casts.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(RangeCameraCollisionNode)

namespace UE::Cameras
{
	class FRangeCameraCollisionEvaluator final : public FCameraNodeEvaluator
	{
		UE_DECLARE_CAMERA_NODE_EVALUATOR(, FRangeCameraCollisionEvaluator)

	protected:
		virtual void OnInitialize(const FCameraNodeEvaluatorInitializeParams& Params, FCameraNodeEvaluationResult& OutResult) override
		{
			SetNodeEvaluatorFlags(ECameraNodeEvaluatorFlags::NeedsSerialize);
		}

		virtual void OnSerialize(const FCameraNodeEvaluatorSerializeParams& Params, FArchive& Ar) override
		{
			Ar << Extension;
		}

		virtual void OnRun(const FCameraNodeEvaluationParams& Params, FCameraNodeEvaluationResult& OutResult) override;

	private:
		float Extension{ 1.f };
	};

	UE_DEFINE_CAMERA_NODE_EVALUATOR(FRangeCameraCollisionEvaluator)

	void FRangeCameraCollisionEvaluator::OnRun(const FCameraNodeEvaluationParams& Params, FCameraNodeEvaluationResult& OutResult)
	{
		if (!Params.EvaluationContext) { return; }
		const auto* Component{ Cast<USceneComponent>(Params.EvaluationContext->GetOwner()) };
		if (!Component || !Component->GetWorld()) { return; }

		const auto* Node{ GetCameraNodeAs<URangeCameraCollisionNode>() };
		const FVector Pivot{ Params.EvaluationContext->GetInitialResult().CameraPose.GetLocation() };
		const FVector Desired{ OutResult.CameraPose.GetLocation() };
		const FVector Forward{ OutResult.CameraPose.GetRotation().Vector() };
		const FVector Arm{ Forward * FVector::DotProduct(Pivot - Desired, Forward) };
		FVector Shoulder{ Desired + Arm };

		const FCollisionQueryParams Query{ SCENE_QUERY_STAT(RangeCamera), false, Component->GetOwner() };
		FCollisionResponseParams Responses{};
		Responses.CollisionResponse.SetResponse(ECC_Pawn, ECR_Ignore);
		const FCollisionShape Probe{ FCollisionShape::MakeSphere(Node->ProbeRadius) };
		FHitResult Hit;
		if (Component->GetWorld()->SweepSingleByChannel(Hit, Pivot, Shoulder, FQuat::Identity, ECC_Camera, Probe, Query, Responses))
		{
			Shoulder = Hit.bStartPenetrating ? Pivot : Hit.Location;
		}

		// Retract immediately. Only recovery from a wall is smoothed, never player movement.
		float Reach{ Params.bIsFirstFrame || Node->RecoveryTime <= 0.f
			? 1.f : FMath::Min(1.f, Extension + Params.DeltaTime / Node->RecoveryTime) };
		if (Component->GetWorld()->SweepSingleByChannel(Hit, Shoulder, Shoulder - Reach * Arm,
			FQuat::Identity, ECC_Camera, Probe, Query, Responses))
		{
			Reach *= Hit.Time;
		}
		OutResult.CameraPose.SetLocation(Shoulder - Reach * Arm);
		if (!Params.IsStatelessEvaluation()) { Extension = Reach; }
	}
}

FCameraNodeEvaluatorPtr URangeCameraCollisionNode::OnBuildEvaluator(FCameraNodeEvaluatorBuilder& Builder) const
{
	return Builder.BuildEvaluator<UE::Cameras::FRangeCameraCollisionEvaluator>();
}

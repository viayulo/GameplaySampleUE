#pragma once

#include "Core/CameraNode.h"
#include "UObject/ObjectMacros.h"

#include "RangeCameraCollisionNode.generated.h"

/** Resolve the shoulder and the rearward reach separately to keep the operator clear of the reticle. */
UCLASS(meta = (CameraNodeCategories = "Collision"))
class URangeCameraCollisionNode : public UCameraNode
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, Category = "Collision", meta = (ClampMin = "1", Units = "cm"))
	float ProbeRadius{ 12.f };

	/** Time to extend from the shoulder to full distance after an obstruction clears. */
	UPROPERTY(EditAnywhere, Category = "Collision", meta = (ClampMin = "0", Units = "s"))
	float RecoveryTime{ .18f };

protected:
	[[nodiscard]] virtual FCameraNodeEvaluatorPtr OnBuildEvaluator(FCameraNodeEvaluatorBuilder& Builder) const override;
};

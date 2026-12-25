#pragma once

#include "Components/PrimitiveComponent.h"
#include "Containers/Array.h"
#include "Math/BoxSphereBounds.h"
#include "Math/Color.h"
#include "Math/Transform.h"
#include "Math/Vector.h"
#include "ProjectileSprayVisual.generated.h"

class FPrimitiveSceneProxy;

/** One animated plume per spray. The server provides the clipped endpoints. */
UCLASS(Transient)
class UProjectileSprayVisual final : public UPrimitiveComponent
{
	GENERATED_BODY()

public:
	FLinearColor Color{ FLinearColor::White };
	float Width{ 1.f };

	void UpdateCone(const FVector& Start, const TArray<FVector>& Ends);
	[[nodiscard]] virtual FPrimitiveSceneProxy* CreateSceneProxy() override;
	[[nodiscard]] virtual FBoxSphereBounds CalcBounds(const FTransform& LocalToWorld) const override;
	virtual void SendRenderDynamicData_Concurrent() override;

private:
	FVector Origin{ FVector::ZeroVector };
	TArray<FVector> Tips;
};

#pragma once

#include "Components/PrimitiveComponent.h"
#include "Math/BoxSphereBounds.h"
#include "Math/Color.h"
#include "Math/Transform.h"
#include "ProjectileBeamVisual.generated.h"

class FPrimitiveSceneProxy;

/** A unit segment along local X. Moving the beam only updates the primitive transform. */
UCLASS(Transient)
class UProjectileBeamVisual final : public UPrimitiveComponent
{
	GENERATED_BODY()

public:
	FLinearColor Color{ FLinearColor::Red };
	float Width{ 1.f };

	[[nodiscard]] virtual FPrimitiveSceneProxy* CreateSceneProxy() override;
	[[nodiscard]] virtual FBoxSphereBounds CalcBounds(const FTransform& LocalToWorld) const override;
};

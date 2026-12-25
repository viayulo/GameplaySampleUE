#pragma once

#include "Components/PrimitiveComponent.h"
#include "Math/BoxSphereBounds.h"
#include "Math/Color.h"
#include "Math/Transform.h"
#include "ProjectileAreaEffectTrait.h"
#include "ProjectileAreaVisual.generated.h"

class FPrimitiveSceneProxy;

/** Local unit volume scaled to the authoritative footprint. */
UCLASS(Transient)
class UProjectileAreaVisual final : public UPrimitiveComponent
{
	GENERATED_BODY()

public:
	EProjectileAreaShape Shape{};
	FLinearColor Color{ FLinearColor::White };

	[[nodiscard]] virtual FPrimitiveSceneProxy* CreateSceneProxy() override;
	[[nodiscard]] virtual FBoxSphereBounds CalcBounds(const FTransform& LocalToWorld) const override;
};

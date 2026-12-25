#pragma once

#include "Components/PrimitiveComponent.h"
#include "Math/BoxSphereBounds.h"
#include "Math/Color.h"
#include "Math/Transform.h"
#include "ProjectileWaterStream.h"
#include "ProjectileWaterVisual.generated.h"

class FPrimitiveSceneProxy;

/** Single dynamic primitive for the liquid core, glints and splash droplets. */
UCLASS(Transient)
class UProjectileWaterVisual final : public UPrimitiveComponent
{
	GENERATED_BODY()

public:
	FLinearColor Color{ FLinearColor::White };
	float Width{ 1.f };

	void UpdatePath(const FProjectileWaterPath& NewPath);
	[[nodiscard]] virtual FPrimitiveSceneProxy* CreateSceneProxy() override;
	[[nodiscard]] virtual FBoxSphereBounds CalcBounds(const FTransform& LocalToWorld) const override;
	virtual void SendRenderDynamicData_Concurrent() override;

private:
	FProjectileWaterPath Path;
};

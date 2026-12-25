#include "ProjectileBeamVisual.h"

#include "Containers/Array.h"
#include "Engine/EngineTypes.h"
#include "Math/Box.h"
#include "Math/Matrix.h"
#include "Math/Vector.h"
#include "MeshElementCollector.h"
#include "PrimitiveDrawInterface.h"
#include "PrimitiveSceneProxy.h"
#include "PrimitiveViewRelevance.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ProjectileBeamVisual)

namespace
{
	class FProjectileBeamProxy final : public FPrimitiveSceneProxy
	{
	public:
		explicit FProjectileBeamProxy(const UProjectileBeamVisual& Component)
			: FPrimitiveSceneProxy{ &Component }, Color{ Component.Color }, Width{ Component.Width }
		{
		}

		[[nodiscard]] virtual SIZE_T GetTypeHash() const override
		{
			static uint8 Type;
			return reinterpret_cast<SIZE_T>(&Type);
		}

		[[nodiscard]] virtual uint32 GetMemoryFootprint() const override { return sizeof(*this) + GetAllocatedSize(); }

		[[nodiscard]] virtual FPrimitiveViewRelevance GetViewRelevance(const FSceneView* View) const override
		{
			FPrimitiveViewRelevance Result;
			Result.bDrawRelevance = IsShown(View);
			Result.bDynamicRelevance = true;
			Result.bNormalTranslucency = true;
			return Result;
		}

		virtual void GetDynamicMeshElements(const TArray<const FSceneView*>& Views, const FSceneViewFamily& ViewFamily,
			uint32 VisibilityMap, FMeshElementCollector& Collector) const override
		{
			const FVector Start{ GetLocalToWorld().GetOrigin() };
			const FVector End{ Start + GetLocalToWorld().GetScaledAxis(EAxis::X) };
			for (int32 Index{}; Index < Views.Num(); ++Index)
			{
				if ((VisibilityMap & (1u << Index)) == 0) continue;
				auto* Draw{ Collector.GetPDI(Index) };
				Draw->DrawTranslucentLine(Start, End, Color.CopyWithNewOpacity(0.16f), SDPG_World, Width * 2.5f);
				Draw->DrawTranslucentLine(Start, End, Color, SDPG_World, Width);
				Draw->DrawTranslucentLine(Start, End, FLinearColor::White.CopyWithNewOpacity(0.85f), SDPG_World, Width * 0.35f);
			}
		}

	private:
		FLinearColor Color;
		float Width;
	};
}

FPrimitiveSceneProxy* UProjectileBeamVisual::CreateSceneProxy()
{
	return new FProjectileBeamProxy{ *this };
}

FBoxSphereBounds UProjectileBeamVisual::CalcBounds(const FTransform& LocalToWorld) const
{
	FBox BoundsBox{ ForceInit };
	BoundsBox += LocalToWorld.GetLocation();
	BoundsBox += LocalToWorld.TransformPosition(FVector::ForwardVector);
	return FBoxSphereBounds{ BoundsBox.ExpandBy(Width * 1.5) };
}

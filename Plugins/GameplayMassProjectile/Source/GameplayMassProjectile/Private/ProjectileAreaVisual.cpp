#include "ProjectileAreaVisual.h"

#include "Containers/Array.h"
#include "CoreTypes.h"
#include "Engine/EngineTypes.h"
#include "GameTime.h"
#include "Math/Box.h"
#include "Math/Matrix.h"
#include "Math/UnrealMathUtility.h"
#include "Math/Vector.h"
#include "MeshElementCollector.h"
#include "PrimitiveDrawInterface.h"
#include "PrimitiveSceneProxy.h"
#include "PrimitiveViewRelevance.h"
#include "SceneView.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ProjectileAreaVisual)

namespace
{
	class FProjectileAreaProxy final : public FPrimitiveSceneProxy
	{
	public:
		explicit FProjectileAreaProxy(const UProjectileAreaVisual& Component)
			: FPrimitiveSceneProxy{ &Component }, Shape{ Component.Shape }, Color{ Component.Color }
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
			const double Time{ ViewFamily.Time.GetWorldTimeSeconds() };
			const auto Center{ GetLocalToWorld().GetOrigin() };
			const auto Extent{ GetLocalToWorld().GetScaleVector() };
			const bool bCloud{ Shape == EProjectileAreaShape::Sphere };
			const float Size{ static_cast<float>(FMath::Min(Extent.X, Extent.Y)) };
			for (int32 View{}; View < Views.Num(); ++View)
			{
				if ((VisibilityMap & (1u << View)) == 0) continue;
				auto& Draw{ *Collector.GetPDI(View) };
				// Low-discrepancy positions keep the coverage stable as the area expands.
				for (int32 Index{}; Index < 128; ++Index)
				{
					const double Seed{ Index * 0.61803399 };
					const double Phase{ FMath::Frac(Seed + Time * (bCloud ? 0.29 : 1.65)) };
					const double Angle{ Index * 2.39996323 + (bCloud ? Time * 0.19 : 0.0) };
					const double Radius{ FMath::Sqrt((Index + 0.5) / 128.0) };
					const double X{ Shape == EProjectileAreaShape::Box ? FMath::Frac(Seed) * 2.0 - 1.0 : Radius * FMath::Cos(Angle) };
					const double Y{ Shape == EProjectileAreaShape::Box ? FMath::Frac(Index * 0.41421356) * 2.0 - 1.0 : Radius * FMath::Sin(Angle) };
					const FVector Base{ Center + FVector{ X * Extent.X, Y * Extent.Y, 0.0 } };
					if (bCloud)
					{
						const double Height{ FMath::Sqrt(1.0 - Radius * Radius) * Extent.Z };
						const FVector Offset{ 0.0, 0.0, Height * FMath::Sin(UE_TWO_PI * Phase) * 0.74 };
						const FVector Drift{ Extent.X * 0.09 * FMath::Sin(Angle), Extent.Y * 0.09 * FMath::Cos(Angle), Height * 0.12 };
						Draw.DrawTranslucentLine(Base + Offset - Drift, Base + Offset + Drift,
							Color.CopyWithNewOpacity(Color.A * 0.19f), SDPG_World, Size * 0.44f);
						continue;
					}
					const FVector Tip{ Base + FVector{ FMath::Sin(Time * 5.0 + Index) * 0.03 * Size, 0.0, Phase * Extent.Z } };
					const float Alpha{ Color.A * static_cast<float>(1.0 - Phase) };
					Draw.DrawTranslucentLine(Base, Tip, Color.CopyWithNewOpacity(Alpha * 0.6f), SDPG_World, Size * 0.29f);
					Draw.DrawTranslucentLine(Base, (Base + Tip) * 0.5, (Color + FLinearColor::White * 0.34f).CopyWithNewOpacity(Alpha),
						SDPG_World, Size * 0.1f);
				}
			}
		}

	private:
		EProjectileAreaShape Shape;
		FLinearColor Color;
	};
}

FPrimitiveSceneProxy* UProjectileAreaVisual::CreateSceneProxy()
{
	return new FProjectileAreaProxy{ *this };
}

FBoxSphereBounds UProjectileAreaVisual::CalcBounds(const FTransform& LocalToWorld) const
{
	const FVector Center{ LocalToWorld.GetLocation() };
	const FVector Extent{ LocalToWorld.GetScale3D() };
	return FBoxSphereBounds{ FBox{ Center - Extent, Center + Extent }.ExpandBy(Extent.GetMax() * 0.3) };
}

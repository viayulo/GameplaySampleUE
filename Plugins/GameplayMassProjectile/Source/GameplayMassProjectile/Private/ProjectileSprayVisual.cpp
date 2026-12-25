#include "ProjectileSprayVisual.h"

#include "CoreTypes.h"
#include "Engine/EngineTypes.h"
#include "GameTime.h"
#include "Math/Box.h"
#include "Math/UnrealMathUtility.h"
#include "MeshElementCollector.h"
#include "PrimitiveDrawInterface.h"
#include "PrimitiveSceneProxy.h"
#include "PrimitiveViewRelevance.h"
#include "RenderingThread.h"
#include "SceneView.h"
#include "Templates/UnrealTemplate.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ProjectileSprayVisual)

namespace
{
	class FProjectileSprayProxy final : public FPrimitiveSceneProxy
	{
	public:
		FProjectileSprayProxy(const UProjectileSprayVisual& Component, const FVector& Start, const TArray<FVector>& Ends)
			: FPrimitiveSceneProxy{ &Component }, Origin{ Start }, Tips{ Ends }, Color{ Component.Color }, Width{ Component.Width }
		{
		}

		[[nodiscard]] virtual SIZE_T GetTypeHash() const override
		{
			static uint8 Type;
			return reinterpret_cast<SIZE_T>(&Type);
		}

		[[nodiscard]] virtual uint32 GetMemoryFootprint() const override
		{
			return static_cast<uint32>(sizeof(*this) + GetAllocatedSize() + Tips.GetAllocatedSize());
		}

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
			for (int32 View{}; View < Views.Num(); ++View)
			{
				if ((VisibilityMap & (1u << View)) == 0) continue;
				auto& Draw{ *Collector.GetPDI(View) };
				for (int32 Index{}; Index < Tips.Num(); ++Index)
				{
					const FVector Ray{ Tips[Index] - Origin };
					const double Length{ Ray.Size() };
					if (Length < 0.1) continue;

					// Phase offsets distribute moving wisps along each clipped ray. No particle actors or per-frame spawns.
					const double Seed{ Index * 0.61803399 };
					const double Speed{ 1100.0 + 360.0 * FMath::Frac(Seed) };
					const float Brightness{ Index == 0 ? 1.f : (Index <= 6 ? 0.67f : 0.42f) };
					const double Extent{ FMath::Min(0.28, Length / 100.0) };
					Draw.DrawTranslucentLine(Origin, Origin + Ray * Extent, Color.CopyWithNewOpacity(0.35f * Brightness),
						SDPG_World, Width * 1.4f);
					for (int32 Wisp{}; Wisp < 5; ++Wisp)
					{
						const double Phase{ FMath::Frac(Time * Speed / Length + Seed + Wisp * 0.2) };
						const double Tail{ FMath::Max(0.0, Phase - 0.185) };
						const double Pulse{ FMath::Sin(Time * 12.0 + Phase * 5.0 + Index * 2.4) };
						const float Size{ Width * static_cast<float>(1.0 + Phase * (3.6 + Pulse)) };
						const float Alpha{ Color.A * Brightness * static_cast<float>(1.0 - Phase * Phase) };
						const FVector Head{ Origin + Ray * Phase };
						const FVector Base{ Origin + Ray * Tail };
						const auto CoreColor{ Color + FLinearColor::White * (0.7f * static_cast<float>(1.0 - Phase)) };
						Draw.DrawTranslucentLine(Base, Head, Color.CopyWithNewOpacity(Alpha * 0.34f), SDPG_World, Size * 1.75f);
						Draw.DrawTranslucentLine(Base, Head, Color.CopyWithNewOpacity(Alpha), SDPG_World, Size * 0.8f);
						Draw.DrawTranslucentLine(Origin + Ray * (Tail * 0.25 + Phase * 0.75), Head,
							CoreColor.CopyWithNewOpacity(Alpha), SDPG_World, Size * 0.28f);
					}
				}
			}
		}

		FVector Origin;
		TArray<FVector> Tips;

	private:
		FLinearColor Color;
		float Width;
	};
}

void UProjectileSprayVisual::UpdateCone(const FVector& Start, const TArray<FVector>& Ends)
{
	Origin = Start;
	Tips = Ends;
	UpdateBounds();
	MarkRenderTransformDirty();
	MarkRenderDynamicDataDirty();
}

FPrimitiveSceneProxy* UProjectileSprayVisual::CreateSceneProxy()
{
	return new FProjectileSprayProxy{ *this, Origin, Tips };
}

void UProjectileSprayVisual::SendRenderDynamicData_Concurrent()
{
	Super::SendRenderDynamicData_Concurrent();
	if (auto* Proxy{ static_cast<FProjectileSprayProxy*>(GetSceneProxy()) })
	{
		ENQUEUE_RENDER_COMMAND(UpdateSprayCone)([Proxy, Start = Origin, Ends = Tips](FRHICommandListImmediate&) mutable
		{
			Proxy->Origin = Start;
			Proxy->Tips = MoveTemp(Ends);
		});
	}
}

FBoxSphereBounds UProjectileSprayVisual::CalcBounds(const FTransform& LocalToWorld) const
{
	FBox Box{ ForceInit };
	Box += Origin;
	for (const FVector& Point : Tips) Box += Point;
	return FBoxSphereBounds{ Box.ExpandBy(Width * 6.0) };
}

#include "ProjectileWaterVisual.h"

#include "Containers/Array.h"
#include "Engine/EngineTypes.h"
#include "GameTime.h"
#include "Math/Box.h"
#include "Math/UnrealMathUtility.h"
#include "Math/Vector.h"
#include "MeshElementCollector.h"
#include "PrimitiveDrawInterface.h"
#include "PrimitiveSceneProxy.h"
#include "PrimitiveViewRelevance.h"
#include "RenderingThread.h"
#include "SceneView.h"
#include "Templates/UnrealTemplate.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ProjectileWaterVisual)

namespace
{
	class FProjectileWaterProxy final : public FPrimitiveSceneProxy
	{
	public:
		FProjectileWaterProxy(const UProjectileWaterVisual& Component, const FProjectileWaterPath& Initial)
			: FPrimitiveSceneProxy{ &Component }, Path{ Initial }, Color{ Component.Color }, Width{ Component.Width }
		{
		}

		[[nodiscard]] virtual SIZE_T GetTypeHash() const override
		{
			static uint8 Type;
			return reinterpret_cast<SIZE_T>(&Type);
		}

		[[nodiscard]] virtual uint32 GetMemoryFootprint() const override
		{
			return static_cast<uint32>(sizeof(*this) + GetAllocatedSize() + Path.Points.GetAllocatedSize());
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
				double Along{};
				for (int32 Index{ 1 }; Index < Path.Points.Num(); ++Index)
				{
					const FVector Start{ Path.Points[Index - 1] };
					const FVector End{ Path.Points[Index] };
					const double Length{ FVector::Dist(Start, End) };
					if ((Path.BreakBeforeMask & (1 << Index)) || Length < 0.01) continue;
					const float Size{ Width * (1.f + 0.3f * Index / Path.Points.Num()) };
					Draw.DrawTranslucentLine(Start, End, Color.CopyWithNewOpacity(0.22f), SDPG_World, Size * 1.65f);
					Draw.DrawTranslucentLine(Start, End, Color, SDPG_World, Size);
					const float Light{ 0.52f + 0.28f * static_cast<float>(FMath::Sin(Along * 0.08 - Time * 16.0)) };
					Draw.DrawTranslucentLine(Start, End, FLinearColor{ 0.72f, 0.97f, 1.f, Light }, SDPG_World, Size * 0.46f);
					Along += Length;
				}
				if (Path.Points.Num() == 1) Draw.DrawPoint(Path.Points[0], Color, 3.f, SDPG_World);
				if (Path.bHasSplash) DrawSplash(Draw, Time);
			}
		}

		FProjectileWaterPath Path;

	private:
		void DrawSplash(FPrimitiveDrawInterface& Draw, double Time) const
		{
			FVector Tangent, Bitangent;
			const FVector Normal{ Path.SplashNormal.GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector) };
			Normal.FindBestAxisVectors(Tangent, Bitangent);
			for (int32 Index{}; Index < 18; ++Index)
			{
				const double Angle{ Index * 2.39996323 };
				const double Phase{ FMath::Frac(Time * 5.0 + Index * 0.61803399) };
				const FVector Radial{ Tangent * FMath::Cos(Angle) + Bitangent * FMath::Sin(Angle) };
				const FVector Velocity{ Radial * (16.0 + Index % 5 * 4.0) + Normal * (12.0 + Index % 3 * 5.0) };
				const FVector Tip{ Path.SplashPosition + Normal + Velocity * Phase - FVector::UpVector * (19.6 * Phase * Phase) };
				const float Fade{ static_cast<float>(1.0 - Phase) };
				Draw.DrawTranslucentLine(Tip - Velocity * 0.12, Tip, FLinearColor{ 0.62f, 0.92f, 1.f, Fade },
					SDPG_World, Width * (0.12f + 0.26f * Fade));
			}
		}

		FLinearColor Color;
		float Width;
	};
}

void UProjectileWaterVisual::UpdatePath(const FProjectileWaterPath& NewPath)
{
	Path = NewPath;
	UpdateBounds();
	MarkRenderTransformDirty();
	MarkRenderDynamicDataDirty();
}

FPrimitiveSceneProxy* UProjectileWaterVisual::CreateSceneProxy()
{
	return new FProjectileWaterProxy{ *this, Path };
}

void UProjectileWaterVisual::SendRenderDynamicData_Concurrent()
{
	Super::SendRenderDynamicData_Concurrent();
	if (auto* Proxy{ static_cast<FProjectileWaterProxy*>(GetSceneProxy()) })
	{
		ENQUEUE_RENDER_COMMAND(UpdateWaterStream)([Proxy, Snapshot = Path](FRHICommandListImmediate&) mutable
		{
			Proxy->Path = MoveTemp(Snapshot);
		});
	}
}

FBoxSphereBounds UProjectileWaterVisual::CalcBounds(const FTransform& LocalToWorld) const
{
	FBox Box{ ForceInit };
	for (const FVector& Point : Path.Points) Box += Point;
	if (Path.bHasSplash) Box += Path.SplashPosition;
	if (!Box.IsValid) Box += LocalToWorld.GetLocation();
	return FBoxSphereBounds{ Box.ExpandBy(Width * 2.0 + 60.0) };
}

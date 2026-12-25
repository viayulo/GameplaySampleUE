#pragma once

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "Math/Color.h"
#include "Math/Vector2D.h"

class FSlateWindowElementList;
struct FGeometry;

namespace UE::Equipment::Editor::TargetDraw
{
	inline constexpr float MaxPixelsPerMeter{ 2600.0f };

	struct FViewTransform
	{
		FVector2f CanvasSize{ FVector2f::ZeroVector };
		FVector2D CameraCenterMeters{ FVector2D::ZeroVector };
		float PixelsPerMeter{ 360.0f };

		[[nodiscard]] FVector2f MetersToScreen(const FVector2D& OffsetMeters) const
		{
			return FVector2f{
				CanvasSize.X * 0.5f + static_cast<float>(OffsetMeters.X - CameraCenterMeters.X) * PixelsPerMeter,
				CanvasSize.Y * 0.5f - static_cast<float>(OffsetMeters.Y - CameraCenterMeters.Y) * PixelsPerMeter
			};
		}
	};

	[[nodiscard]] FLinearColor GetShotColor(float Fraction);

	void DrawPolyline(FSlateWindowElementList& OutDrawElements, int32 LayerId, const FGeometry& Geometry,
		TArray<FVector2f> Points, const FLinearColor& Color, float Thickness);

	void DrawCircleOutline(FSlateWindowElementList& OutDrawElements, int32 LayerId, const FGeometry& Geometry,
		const FVector2f& Center, float RadiusX, float RadiusY, int32 Segments, const FLinearColor& Color, float Thickness);

	void DrawDashedCircleOutline(FSlateWindowElementList& OutDrawElements, int32 LayerId, const FGeometry& Geometry,
		const FVector2f& Center, float Radius, int32 Segments, const FLinearColor& Color, float Thickness, float DashLengthPx);

	void DrawFilledCircle(FSlateWindowElementList& OutDrawElements, int32 LayerId, const FGeometry& Geometry,
		const FVector2f& Center, float Radius, const FLinearColor& Color);

	void DrawCanvasBackground(FSlateWindowElementList& OutDrawElements, int32& InOutLayerId, const FGeometry& Geometry);

	void DrawMetricGrid(FSlateWindowElementList& OutDrawElements, int32& InOutLayerId, const FGeometry& Geometry,
		const FViewTransform& View);

	void DrawHumanoidSilhouette(FSlateWindowElementList& OutDrawElements, int32& InOutLayerId, const FGeometry& Geometry,
		const FViewTransform& View);

	void DrawTargetRings(FSlateWindowElementList& OutDrawElements, int32& InOutLayerId, const FGeometry& Geometry,
		const FViewTransform& View, float RingOpacityScale = 1.0f);

	void DrawCrossReticle(FSlateWindowElementList& OutDrawElements, int32& InOutLayerId, const FGeometry& Geometry,
		const FVector2f& Center, float GapPx, float ArmLengthPx, float ArmThicknessPx);

	void DrawHudCard(FSlateWindowElementList& OutDrawElements, int32& InOutLayerId, const FGeometry& Geometry,
		TConstArrayView<FString> Lines, TConstArrayView<FLinearColor> LineColors, float CardWidth);

	void DrawNavigationHint(FSlateWindowElementList& OutDrawElements, int32& InOutLayerId, const FGeometry& Geometry,
		const FVector2f& CanvasSize);
}

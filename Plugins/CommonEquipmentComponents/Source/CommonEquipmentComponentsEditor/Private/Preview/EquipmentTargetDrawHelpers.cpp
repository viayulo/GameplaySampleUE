#include "Preview/EquipmentTargetDrawHelpers.h"

#include "Brushes/SlateRoundedBoxBrush.h"
#include "Fonts/SlateFontInfo.h"
#include "Layout/Geometry.h"
#include "Math/UnrealMathUtility.h"
#include "Rendering/DrawElementTypes.h"
#include "Rendering/RenderingCommon.h"
#include "Rendering/SlateLayoutTransform.h"
#include "Styling/AppStyle.h"
#include "Styling/CoreStyle.h"

namespace UE::Equipment::Editor::TargetDraw
{
	FLinearColor GetShotColor(const float Fraction)
	{
		const float Alpha{ FMath::Clamp(Fraction, 0.0f, 1.0f) };
		const FLinearColor Early{ 0.22f, 0.74f, 0.97f, 1.0f };
		const FLinearColor Late{ 0.98f, 0.45f, 0.09f, 1.0f };
		return FMath::Lerp(Early, Late, Alpha);
	}

	void DrawPolyline(
		FSlateWindowElementList& OutDrawElements,
		const int32 LayerId,
		const FGeometry& Geometry,
		TArray<FVector2f> Points,
		const FLinearColor& Color,
		const float Thickness)
	{
		if (Points.Num() >= 2)
		{
			FSlateDrawElement::MakeLines(
				OutDrawElements, LayerId, Geometry.ToPaintGeometry(), MoveTemp(Points),
				ESlateDrawEffect::None, Color, true, Thickness);
		}
	}

	void DrawCircleOutline(
		FSlateWindowElementList& OutDrawElements,
		const int32 LayerId,
		const FGeometry& Geometry,
		const FVector2f& Center,
		const float RadiusX,
		const float RadiusY,
		const int32 Segments,
		const FLinearColor& Color,
		const float Thickness)
	{
		TArray<FVector2f> Points;
		Points.Reserve(Segments + 1);
		for (int32 Index{ 0 }; Index <= Segments; ++Index)
		{
			const float Angle{ (static_cast<float>(Index) / static_cast<float>(Segments)) * UE_TWO_PI };
			Points.Emplace(Center.X + FMath::Cos(Angle) * RadiusX, Center.Y + FMath::Sin(Angle) * RadiusY);
		}
		DrawPolyline(OutDrawElements, LayerId, Geometry, MoveTemp(Points), Color, Thickness);
	}

	void DrawDashedCircleOutline(
		FSlateWindowElementList& OutDrawElements,
		const int32 LayerId,
		const FGeometry& Geometry,
		const FVector2f& Center,
		const float Radius,
		const int32 Segments,
		const FLinearColor& Color,
		const float Thickness,
		const float DashLengthPx)
	{
		TArray<FVector2f> Points;
		Points.Reserve(Segments + 1);
		for (int32 Index{ 0 }; Index <= Segments; ++Index)
		{
			const float Angle{ (static_cast<float>(Index) / static_cast<float>(Segments)) * UE_TWO_PI };
			Points.Emplace(Center.X + FMath::Cos(Angle) * Radius, Center.Y + FMath::Sin(Angle) * Radius);
		}
		FSlateDrawElement::MakeDashedLines(
			OutDrawElements, LayerId, Geometry.ToPaintGeometry(), MoveTemp(Points),
			ESlateDrawEffect::None, Color, Thickness, DashLengthPx, 0.0f);
	}

	void DrawFilledCircle(
		FSlateWindowElementList& OutDrawElements,
		const int32 LayerId,
		const FGeometry& Geometry,
		const FVector2f& Center,
		const float Radius,
		const FLinearColor& Color)
	{
		static const FSlateRoundedBoxBrush CircleBrush{ FLinearColor::White };
		const FVector2f Diameter{ Radius * 2.0f, Radius * 2.0f };
		FSlateDrawElement::MakeBox(
			OutDrawElements, LayerId,
			Geometry.ToPaintGeometry(Diameter, FSlateLayoutTransform(Center - FVector2f{ Radius, Radius })),
			&CircleBrush, ESlateDrawEffect::NoPixelSnapping, Color);
	}

	void DrawCanvasBackground(FSlateWindowElementList& OutDrawElements, int32& InOutLayerId, const FGeometry& Geometry)
	{
		const FSlateBrush* const WhiteBrush{ FAppStyle::GetBrush(TEXT("WhiteBrush")) };
		FSlateDrawElement::MakeBox(
			OutDrawElements, InOutLayerId++, Geometry.ToPaintGeometry(),
			WhiteBrush, ESlateDrawEffect::None, FLinearColor{ 0.045f, 0.052f, 0.065f, 1.0f });
	}

	void DrawMetricGrid(
		FSlateWindowElementList& OutDrawElements,
		int32& InOutLayerId,
		const FGeometry& Geometry,
		const FViewTransform& View)
	{
		const FSlateFontInfo SmallFont{ FCoreStyle::GetDefaultFontStyle("Regular", 8) };
		double StepMeters{ 0.10 };
		while (StepMeters * static_cast<double>(View.PixelsPerMeter) < 24.0)
		{
			StepMeters *= 2.0;
		}
		while (StepMeters * static_cast<double>(View.PixelsPerMeter) > 120.0)
		{
			StepMeters *= 0.5;
		}
		const double MajorStep{ StepMeters * 5.0 };

		const double HalfW{ static_cast<double>(View.CanvasSize.X * 0.5f) / static_cast<double>(View.PixelsPerMeter) };
		const double HalfH{ static_cast<double>(View.CanvasSize.Y * 0.5f) / static_cast<double>(View.PixelsPerMeter) };
		const double LeftM{ View.CameraCenterMeters.X - HalfW };
		const double RightM{ View.CameraCenterMeters.X + HalfW };
		const double BottomM{ View.CameraCenterMeters.Y - HalfH };
		const double TopM{ View.CameraCenterMeters.Y + HalfH };

		const int32 GridLayer{ InOutLayerId++ };
		const int32 GridLabelLayer{ InOutLayerId++ };

		for (double X{ FMath::FloorToDouble(LeftM / StepMeters) * StepMeters }; X <= RightM; X += StepMeters)
		{
			const float ScreenX{ View.MetersToScreen(FVector2D{ X, 0.0 }).X };
			const bool bIsAxis{ FMath::Abs(X) < 1e-4 };
			const bool bIsMajor{ FMath::Abs(X / MajorStep - FMath::RoundToDouble(X / MajorStep)) < 1e-3 };
			const FLinearColor LineColor{ bIsAxis
				? FLinearColor{ 0.42f, 0.48f, 0.58f, 0.55f }
				: (bIsMajor ? FLinearColor{ 0.25f, 0.30f, 0.38f, 0.48f } : FLinearColor{ 0.20f, 0.24f, 0.31f, 0.22f }) };
			DrawPolyline(OutDrawElements, GridLayer, Geometry,
				{ FVector2f{ ScreenX, 0.0f }, FVector2f{ ScreenX, View.CanvasSize.Y } }, LineColor, bIsAxis ? 1.25f : 1.0f);

			if (bIsMajor && !bIsAxis)
			{
				const FString Label{ FString::Printf(TEXT("%+dcm"), FMath::RoundToInt32(X * 100.0)) };
				FSlateDrawElement::MakeText(
					OutDrawElements, GridLabelLayer,
					Geometry.ToPaintGeometry(FVector2f{ 60.0f, 14.0f }, FSlateLayoutTransform(FVector2f{ ScreenX + 3.0f, View.CanvasSize.Y - 15.0f })),
					Label, SmallFont, ESlateDrawEffect::None, FLinearColor{ 0.52f, 0.58f, 0.68f, 0.78f });
			}
		}

		for (double Y{ FMath::FloorToDouble(BottomM / StepMeters) * StepMeters }; Y <= TopM; Y += StepMeters)
		{
			const float ScreenY{ View.MetersToScreen(FVector2D{ 0.0, Y }).Y };
			const bool bIsAxis{ FMath::Abs(Y) < 1e-4 };
			const bool bIsMajor{ FMath::Abs(Y / MajorStep - FMath::RoundToDouble(Y / MajorStep)) < 1e-3 };
			const FLinearColor LineColor{ bIsAxis
				? FLinearColor{ 0.42f, 0.48f, 0.58f, 0.55f }
				: (bIsMajor ? FLinearColor{ 0.25f, 0.30f, 0.38f, 0.48f } : FLinearColor{ 0.20f, 0.24f, 0.31f, 0.22f }) };
			DrawPolyline(OutDrawElements, GridLayer, Geometry,
				{ FVector2f{ 0.0f, ScreenY }, FVector2f{ View.CanvasSize.X, ScreenY } }, LineColor, bIsAxis ? 1.25f : 1.0f);

			if (bIsMajor && !bIsAxis)
			{
				const FString Label{ FString::Printf(TEXT("%+dcm"), FMath::RoundToInt32(Y * 100.0)) };
				FSlateDrawElement::MakeText(
					OutDrawElements, GridLabelLayer,
					Geometry.ToPaintGeometry(FVector2f{ 60.0f, 14.0f }, FSlateLayoutTransform(FVector2f{ 6.0f, ScreenY - 13.0f })),
					Label, SmallFont, ESlateDrawEffect::None, FLinearColor{ 0.52f, 0.58f, 0.68f, 0.78f });
			}
		}
	}

	void DrawHumanoidSilhouette(
		FSlateWindowElementList& OutDrawElements,
		int32& InOutLayerId,
		const FGeometry& Geometry,
		const FViewTransform& View)
	{
		const int32 FillLayer{ InOutLayerId++ };
		const int32 LineLayer{ InOutLayerId++ };
		const FLinearColor FillTint{ 0.72f, 0.78f, 0.88f, 0.07f };
		const FLinearColor OutlineTint{ 0.65f, 0.72f, 0.82f, 0.34f };

		const FVector2f TorsoTopLeft{ View.MetersToScreen(FVector2D{ -0.25, 0.24 }) };
		const FVector2f TorsoBottomRight{ View.MetersToScreen(FVector2D{ 0.25, -0.50 }) };
		static const FSlateRoundedBoxBrush TorsoFillBrush{ FLinearColor::White, 16.0f };
		FSlateDrawElement::MakeBox(
			OutDrawElements, FillLayer,
			Geometry.ToPaintGeometry(TorsoBottomRight - TorsoTopLeft, FSlateLayoutTransform(TorsoTopLeft)),
			&TorsoFillBrush, ESlateDrawEffect::None, FillTint);

		TArray<FVector2f> TorsoOutline;
		TorsoOutline.Reserve(9);
		const FVector2D TorsoMeters[]
		{
			{ -0.24, -0.50 }, { -0.26, 0.14 }, { -0.20, 0.23 }, { -0.08, 0.27 },
			{ 0.08, 0.27 }, { 0.20, 0.23 }, { 0.26, 0.14 }, { 0.24, -0.50 }, { -0.24, -0.50 }
		};
		for (const FVector2D& Pt : TorsoMeters)
		{
			TorsoOutline.Add(View.MetersToScreen(Pt));
		}
		DrawPolyline(OutDrawElements, LineLayer, Geometry, MoveTemp(TorsoOutline), OutlineTint, 1.5f);

		const FVector2f HeadCenter{ View.MetersToScreen(FVector2D{ 0.0, 0.41 }) };
		const float HeadRx{ 0.085f * View.PixelsPerMeter };
		const float HeadRy{ 0.11f * View.PixelsPerMeter };
		static const FSlateRoundedBoxBrush HeadFillBrush{ FLinearColor::White };
		FSlateDrawElement::MakeBox(
			OutDrawElements, FillLayer,
			Geometry.ToPaintGeometry(FVector2f{ HeadRx * 2.0f, HeadRy * 2.0f },
				FSlateLayoutTransform(HeadCenter - FVector2f{ HeadRx, HeadRy })),
			&HeadFillBrush, ESlateDrawEffect::NoPixelSnapping, FillTint);
		DrawCircleOutline(OutDrawElements, LineLayer, Geometry, HeadCenter, HeadRx, HeadRy, 28, OutlineTint, 1.5f);

		TArray<FVector2f> ChestZone
		{
			View.MetersToScreen(FVector2D{ -0.075, 0.14 }),
			View.MetersToScreen(FVector2D{ 0.075, 0.14 }),
			View.MetersToScreen(FVector2D{ 0.075, -0.14 }),
			View.MetersToScreen(FVector2D{ -0.075, -0.14 }),
			View.MetersToScreen(FVector2D{ -0.075, 0.14 })
		};
		FSlateDrawElement::MakeDashedLines(
			OutDrawElements, LineLayer, Geometry.ToPaintGeometry(), MoveTemp(ChestZone),
			ESlateDrawEffect::None, FLinearColor{ 0.65f, 0.72f, 0.82f, 0.26f }, 1.1f, 5.0f, 0.0f);
	}

	void DrawTargetRings(
		FSlateWindowElementList& OutDrawElements,
		int32& InOutLayerId,
		const FGeometry& Geometry,
		const FViewTransform& View,
		const float RingOpacityScale)
	{
		const FSlateFontInfo SmallFont{ FCoreStyle::GetDefaultFontStyle("Regular", 8) };
		const int32 RingLayer{ InOutLayerId++ };
		const FVector2f Origin{ View.MetersToScreen(FVector2D::ZeroVector) };
		const float RingsMeters[]{ 0.05f, 0.10f, 0.20f, 0.35f, 0.50f };

		for (const float RadiusM : RingsMeters)
		{
			const float RadiusPx{ RadiusM * View.PixelsPerMeter };
			const bool bBullseye{ RadiusM <= 0.055f };
			const FLinearColor RingColor{ bBullseye
				? FLinearColor{ 0.92f, 0.28f, 0.28f, 0.68f * RingOpacityScale }
				: FLinearColor{ 0.52f, 0.58f, 0.68f, 0.36f * RingOpacityScale } };
			DrawCircleOutline(OutDrawElements, RingLayer, Geometry, Origin, RadiusPx, RadiusPx, 48, RingColor, bBullseye ? 1.5f : 1.0f);

			if (RadiusPx > 26.0f && RadiusPx < FMath::Max(View.CanvasSize.X, View.CanvasSize.Y))
			{
				const FString Label{ FString::Printf(TEXT("%dcm"), FMath::RoundToInt(RadiusM * 100.0f)) };
				FSlateDrawElement::MakeText(
					OutDrawElements, RingLayer,
					Geometry.ToPaintGeometry(FVector2f{ 44.0f, 14.0f },
						FSlateLayoutTransform(FVector2f{ Origin.X + RadiusPx + 4.0f, Origin.Y - 6.0f })),
					Label, SmallFont, ESlateDrawEffect::None, FLinearColor{ 0.56f, 0.62f, 0.72f, 0.72f * RingOpacityScale });
			}
		}

		const FLinearColor OriginColor{ 0.95f, 0.32f, 0.32f, 0.85f };
		DrawPolyline(OutDrawElements, RingLayer, Geometry,
			{ FVector2f{ Origin.X - 6.0f, Origin.Y }, FVector2f{ Origin.X + 6.0f, Origin.Y } }, OriginColor, 1.3f);
		DrawPolyline(OutDrawElements, RingLayer, Geometry,
			{ FVector2f{ Origin.X, Origin.Y - 6.0f }, FVector2f{ Origin.X, Origin.Y + 6.0f } }, OriginColor, 1.3f);
	}

	void DrawCrossReticle(
		FSlateWindowElementList& OutDrawElements,
		int32& InOutLayerId,
		const FGeometry& Geometry,
		const FVector2f& Center,
		const float GapPx,
		const float ArmLengthPx,
		const float ArmThicknessPx)
	{
		const int32 ShadowLayer{ InOutLayerId++ };
		const int32 MainLayer{ InOutLayerId++ };
		const FLinearColor ShadowColor{ 0.0f, 0.0f, 0.0f, 0.80f };
		const FLinearColor ReticleColor{ 0.18f, 0.92f, 0.50f, 0.98f };

		const FVector2f Directions[]{ { 1.0f, 0.0f }, { -1.0f, 0.0f }, { 0.0f, 1.0f }, { 0.0f, -1.0f } };
		for (const FVector2f& Dir : Directions)
		{
			const FVector2f Start{ Center + Dir * GapPx };
			const FVector2f End{ Center + Dir * (GapPx + ArmLengthPx) };
			DrawPolyline(OutDrawElements, ShadowLayer, Geometry, { Start, End }, ShadowColor, ArmThicknessPx + 2.0f);
			DrawPolyline(OutDrawElements, MainLayer, Geometry, { Start, End }, ReticleColor, ArmThicknessPx);
		}
		DrawFilledCircle(OutDrawElements, ShadowLayer, Geometry, Center, 3.2f, ShadowColor);
		DrawFilledCircle(OutDrawElements, MainLayer, Geometry, Center, 2.2f, ReticleColor);
	}

	void DrawHudCard(
		FSlateWindowElementList& OutDrawElements,
		int32& InOutLayerId,
		const FGeometry& Geometry,
		const TConstArrayView<FString> Lines,
		const TConstArrayView<FLinearColor> LineColors,
		const float CardWidth)
	{
		if (Lines.IsEmpty())
		{
			return;
		}
		const int32 BgLayer{ InOutLayerId++ };
		const int32 TextLayer{ InOutLayerId++ };
		const FSlateFontInfo MonoFont{ FCoreStyle::GetDefaultFontStyle("Mono", 8) };
		const FSlateFontInfo MonoBoldFont{ FCoreStyle::GetDefaultFontStyle("Mono", 9) };
		static const FSlateRoundedBoxBrush HudCardBrush{ FLinearColor::White, 5.0f };

		const FVector2f CardPos{ 10.0f, 10.0f };
		const FVector2f CardSize{ CardWidth, 12.0f + static_cast<float>(Lines.Num()) * 15.5f };
		FSlateDrawElement::MakeBox(
			OutDrawElements, BgLayer,
			Geometry.ToPaintGeometry(CardSize, FSlateLayoutTransform(CardPos)),
			&HudCardBrush, ESlateDrawEffect::None, FLinearColor{ 0.08f, 0.095f, 0.12f, 0.88f });

		for (int32 Index{ 0 }; Index < Lines.Num(); ++Index)
		{
			const FLinearColor Tint{ LineColors.IsValidIndex(Index)
				? LineColors[Index]
				: FLinearColor{ 0.86f, 0.89f, 0.95f, 0.95f } };
			FSlateDrawElement::MakeText(
				OutDrawElements, TextLayer,
				Geometry.ToPaintGeometry(FVector2f{ CardSize.X - 16.0f, 15.0f },
					FSlateLayoutTransform(FVector2f{ CardPos.X + 8.0f, CardPos.Y + 6.0f + static_cast<float>(Index) * 15.5f })),
				Lines[Index], Index == 0 ? MonoBoldFont : MonoFont, ESlateDrawEffect::None, Tint);
		}
	}

	void DrawNavigationHint(
		FSlateWindowElementList& OutDrawElements,
		int32& InOutLayerId,
		const FGeometry& Geometry,
		const FVector2f& CanvasSize)
	{
		if (CanvasSize.X < 360.0f)
		{
			return;
		}
		const FSlateFontInfo SmallFont{ FCoreStyle::GetDefaultFontStyle("Regular", 8) };
		const FString HintText{ TEXT("Wheel: Zoom   Drag: Pan   Double-Click: Fit Target") };
		FSlateDrawElement::MakeText(
			OutDrawElements, InOutLayerId++,
			Geometry.ToPaintGeometry(FVector2f{ 270.0f, 14.0f },
				FSlateLayoutTransform(FVector2f{ CanvasSize.X - 278.0f, CanvasSize.Y - 18.0f })),
			HintText, SmallFont, ESlateDrawEffect::None, FLinearColor{ 0.56f, 0.62f, 0.72f, 0.78f });
	}
}

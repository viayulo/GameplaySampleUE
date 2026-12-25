#include "Spread/SEquipmentSpreadTargetCanvas.h"

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Fonts/SlateFontInfo.h"
#include "Input/Events.h"
#include "InputCoreTypes.h"
#include "Layout/Geometry.h"
#include "Layout/SlateRect.h"
#include "Math/Color.h"
#include "Math/UnrealMathUtility.h"
#include "Preview/EquipmentTargetDrawHelpers.h"
#include "Rendering/DrawElementTypes.h"
#include "Rendering/RenderingCommon.h"
#include "Rendering/SlateLayoutTransform.h"
#include "Styling/CoreStyle.h"
#include "Styling/WidgetStyle.h"
#include "Types/PaintArgs.h"

namespace
{
	using UE::Equipment::Editor::TargetDraw::MaxPixelsPerMeter;

	[[nodiscard]] const TCHAR* GetPhaseLabel(const bool bStaticView, const EEquipmentSpreadPreviewPhase Phase)
	{
		if (bStaticView)
		{
			return TEXT("STATIC PATTERN");
		}
		switch (Phase)
		{
		case EEquipmentSpreadPreviewPhase::Idle:
			return TEXT("IDLE");
		case EEquipmentSpreadPreviewPhase::Firing:
			return TEXT("FIRING");
		case EEquipmentSpreadPreviewPhase::RecoveryDelay:
			return TEXT("RECOVERY DELAY");
		case EEquipmentSpreadPreviewPhase::Recovering:
			return TEXT("RECOVERING");
		case EEquipmentSpreadPreviewPhase::Settled:
			return TEXT("SETTLED");
		}
		return TEXT("IDLE");
	}
}

void SEquipmentSpreadTargetCanvas::Construct(const FArguments& InArgs)
{
	SetClipping(EWidgetClipping::ClipToBounds);
}

void SEquipmentSpreadTargetCanvas::SetSimulationResult(const TSharedRef<const FEquipmentSpreadPreviewResult>& InResult)
{
	SimulationResult = InResult;
	Invalidate(EInvalidateWidgetReason::Paint);
}

void SEquipmentSpreadTargetCanvas::SetPlaybackState(const bool bInStaticPatternView, const float InPlayTimeSeconds)
{
	bStaticPatternView = bInStaticPatternView;
	PlayTimeSeconds = InPlayTimeSeconds;
	Invalidate(EInvalidateWidgetReason::Paint);
}

void SEquipmentSpreadTargetCanvas::SetViewOptions(const FEquipmentSpreadCanvasViewOptions& InOptions)
{
	const bool bRefit{ bConeFitted && ViewOptions.bShowReferenceCones != InOptions.bShowReferenceCones };
	ViewOptions = InOptions;
	if (bRefit)
	{
		FitCone();
		return;
	}
	Invalidate(EInvalidateWidgetReason::Paint);
}

void SEquipmentSpreadTargetCanvas::FitTarget()
{
	const float MinDimension{ FMath::Max(120.0f, FMath::Min(LastCanvasSize.X, LastCanvasSize.Y)) };
	PixelsPerMeter = FMath::Clamp(MinDimension / 1.35f, MinPixelsPerMeter, MaxPixelsPerMeter);
	WheelZoomFloor = MinPixelsPerMeter;
	PanMeters = FVector2D{ 0.0, 0.05 };
	bHasAutoFitted = true;
	bConeFitted = false;
	Invalidate(EInvalidateWidgetReason::Paint);
}

void SEquipmentSpreadTargetCanvas::FitCone()
{
	const FEquipmentSpreadPreviewResult& Result{ SimulationResult.Get() };
	const float VisibleRadius{ ViewOptions.bShowReferenceCones
		? FMath::Max(Result.MaxConeRadiusMeters, Result.PeakConeRadiusMeters)
		: Result.PeakConeRadiusMeters };
	const double FitRadius{ FMath::Max(0.08, static_cast<double>(FMath::Max(VisibleRadius, Result.MaxHitRadiusMeters))) };
	const double DiameterWithMargin{ FitRadius * 2.70 };
	const float SafeMinDimension{ FMath::Min(LastCanvasSize.X, LastCanvasSize.Y) };
	// Large cones at long range may need to zoom out below the default manual zoom floor.
	PixelsPerMeter = FMath::Min(MaxPixelsPerMeter, static_cast<float>(SafeMinDimension / DiameterWithMargin));
	WheelZoomFloor = FMath::Min(PixelsPerMeter, MinPixelsPerMeter);
	PanMeters = FVector2D::ZeroVector;
	bHasAutoFitted = true;
	bConeFitted = true;
	Invalidate(EInvalidateWidgetReason::Paint);
}

void SEquipmentSpreadTargetCanvas::ApplyPendingFit(const FVector2f& CanvasSize) const
{
	if (!bHasAutoFitted && CanvasSize.X > 64.0f && CanvasSize.Y > 64.0f)
	{
		const float MinDimension{ FMath::Min(CanvasSize.X, CanvasSize.Y) };
		PixelsPerMeter = FMath::Clamp(MinDimension / 1.35f, MinPixelsPerMeter, MaxPixelsPerMeter);
		PanMeters = FVector2D{ 0.0, 0.05 };
		bHasAutoFitted = true;
	}
}

int32 SEquipmentSpreadTargetCanvas::OnPaint(
	const FPaintArgs& Args,
	const FGeometry& AllottedGeometry,
	const FSlateRect& MyCullingRect,
	FSlateWindowElementList& OutDrawElements,
	const int32 LayerId,
	const FWidgetStyle& InWidgetStyle,
	const bool bParentEnabled) const
{
	using namespace UE::Equipment::Editor::TargetDraw;

	const FVector2f CanvasSize{ AllottedGeometry.GetLocalSize() };
	if (CanvasSize.X <= 1.0f || CanvasSize.Y <= 1.0f)
	{
		return LayerId;
	}

	LastCanvasSize = CanvasSize;
	ApplyPendingFit(CanvasSize);
	const FEquipmentSpreadPreviewResult& Result{ SimulationResult.Get() };

	int32 Layer{ LayerId };
	const FSlateFontInfo SmallFont{ FCoreStyle::GetDefaultFontStyle("Regular", 8) };
	const FViewTransform View{ CanvasSize, PanMeters, PixelsPerMeter };
	const FVector2f Origin{ View.MetersToScreen(FVector2D::ZeroVector) };

	DrawCanvasBackground(OutDrawElements, Layer, AllottedGeometry);

	if (ViewOptions.bShowGrid)
	{
		DrawMetricGrid(OutDrawElements, Layer, AllottedGeometry, View);
	}
	if (ViewOptions.bShowSilhouette)
	{
		DrawHumanoidSilhouette(OutDrawElements, Layer, AllottedGeometry, View);
	}
	DrawTargetRings(OutDrawElements, Layer, AllottedGeometry, View, 0.75f);

	const FEquipmentSpreadPreviewSample CurrentSample{ bStaticPatternView
		? FEquipmentSpreadPreviewSample{
			Result.TotalDuration, Result.PeakAngleDegrees,
			FMath::Max(0.0f, Result.PeakAngleDegrees - Result.EffectiveBaseAngleDegrees),
			Result.PeakConeRadiusMeters, Result.FinalSample.Phase, Result.Shots.Num() }
		: Result.SampleAtTime(PlayTimeSeconds) };

	// Base and Max reference spread cones
	if (ViewOptions.bShowReferenceCones)
	{
		const int32 RefConeLayer{ Layer++ };
		if (Result.MaxConeRadiusMeters > UE_SMALL_NUMBER)
		{
			const float MaxRadiusPx{ Result.MaxConeRadiusMeters * PixelsPerMeter };
			const FLinearColor MaxColor{ 0.98f, 0.54f, 0.14f, 0.72f };
			DrawDashedCircleOutline(OutDrawElements, RefConeLayer, AllottedGeometry, Origin, MaxRadiusPx, 64, MaxColor, 1.5f, 6.0f);
			if (MaxRadiusPx > 18.0f)
			{
				const FString MaxLabel{ FString::Printf(TEXT("Max %.2f deg"), Result.EffectiveMaxAngleDegrees) };
				FSlateDrawElement::MakeText(
					OutDrawElements, RefConeLayer,
					AllottedGeometry.ToPaintGeometry(FVector2f{ 96.0f, 14.0f },
						FSlateLayoutTransform(FVector2f{ Origin.X - MaxRadiusPx * 0.707f - 10.0f, Origin.Y - MaxRadiusPx * 0.707f - 14.0f })),
					MaxLabel, SmallFont, ESlateDrawEffect::None, MaxColor);
			}
		}

		if (Result.BaseConeRadiusMeters > UE_SMALL_NUMBER)
		{
			const float BaseRadiusPx{ Result.BaseConeRadiusMeters * PixelsPerMeter };
			const FLinearColor BaseColor{ 0.22f, 0.74f, 0.97f, 0.78f };
			DrawDashedCircleOutline(OutDrawElements, RefConeLayer, AllottedGeometry, Origin, BaseRadiusPx, 64, BaseColor, 1.4f, 4.0f);
		}
	}

	// Live / Peak instantaneous spread cone disk + ring
	const float LiveConeRadiusPx{ CurrentSample.ConeRadiusMeters * PixelsPerMeter };
	if (LiveConeRadiusPx > 1.0f)
	{
		const int32 ConeFillLayer{ Layer++ };
		const int32 ConeRingLayer{ Layer++ };
		DrawFilledCircle(OutDrawElements, ConeFillLayer, AllottedGeometry, Origin, LiveConeRadiusPx,
			FLinearColor{ 0.18f, 0.92f, 0.50f, 0.08f });
		DrawCircleOutline(OutDrawElements, ConeRingLayer, AllottedGeometry, Origin, LiveConeRadiusPx, LiveConeRadiusPx,
			64, FLinearColor{ 0.18f, 0.92f, 0.50f, 0.90f }, 2.0f);
	}

	// Sampled bullet impact points
	const int32 ShotHaloLayer{ Layer++ };
	const int32 ShotDotLayer{ Layer++ };
	const int32 ShotLabelLayer{ Layer++ };
	const float ShotDenominator{ static_cast<float>(FMath::Max(1, Result.Shots.Num() - 1)) };
	float LastShotAge{ 1.0f };

	for (const FEquipmentSpreadPreviewShot& Shot : Result.Shots)
	{
		if (!bStaticPatternView && Shot.FireTime > PlayTimeSeconds + UE_KINDA_SMALL_NUMBER)
		{
			break;
		}

		const FVector2f ShotPos{ View.MetersToScreen(Shot.OffsetMeters) };
		const FLinearColor ShotColor{ GetShotColor(static_cast<float>(Shot.ShotIndex) / ShotDenominator) };
		const float Age{ bStaticPatternView ? 10.0f : FMath::Max(0.0f, PlayTimeSeconds - Shot.FireTime) };
		LastShotAge = Age;

		if (!bStaticPatternView && Age < 0.14f)
		{
			const float Alpha{ 1.0f - Age / 0.14f };
			FLinearColor RippleColor{ ShotColor };
			RippleColor.A = Alpha * 0.90f;
			const float RippleRadius{ 5.0f + (1.0f - Alpha) * 14.0f };
			DrawCircleOutline(OutDrawElements, ShotHaloLayer, AllottedGeometry, ShotPos, RippleRadius, RippleRadius, 24, RippleColor, 2.0f);
		}

		DrawFilledCircle(OutDrawElements, ShotDotLayer, AllottedGeometry, ShotPos, 5.2f, FLinearColor{ 0.04f, 0.05f, 0.06f, 0.95f });
		DrawFilledCircle(OutDrawElements, ShotDotLayer, AllottedGeometry, ShotPos, 4.0f, ShotColor);

		if (ViewOptions.bShowShotNumbers)
		{
			const FString ShotText{ FString::FromInt(Shot.ShotIndex + 1) };
			FSlateDrawElement::MakeText(
				OutDrawElements, ShotLabelLayer,
				AllottedGeometry.ToPaintGeometry(FVector2f{ 28.0f, 14.0f },
					FSlateLayoutTransform(FVector2f{ ShotPos.X + 7.0f, ShotPos.Y - 6.0f })),
				ShotText, SmallFont, ESlateDrawEffect::None, FLinearColor{ 0.88f, 0.91f, 0.96f, 0.92f });
		}
	}

	// Dynamic cross reticle centered on aim, expanding with live spread cone radius + shot pulse
	{
		const float Pulse{ (!bStaticPatternView && LastShotAge < 0.06f) ? (1.0f - LastShotAge / 0.06f) : 0.0f };
		const float ReticleGap{ FMath::Max(8.0f, LiveConeRadiusPx) + Pulse * 6.0f };
		DrawCrossReticle(OutDrawElements, Layer, AllottedGeometry, Origin, ReticleGap, 16.0f, 2.2f);
	}

	// Top-left telemetry HUD card
	{
		TArray<FString> Lines;
		TArray<FLinearColor> Colors;
		const FLinearColor AccentColor{ 0.35f, 0.88f, 0.58f, 1.0f };
		const FLinearColor BodyColor{ 0.86f, 0.89f, 0.95f, 0.95f };
		const FLinearColor WarnColor{ 0.98f, 0.36f, 0.32f, 1.0f };

		Lines.Add(FString::Printf(TEXT("Phase : %s"), GetPhaseLabel(bStaticPatternView, CurrentSample.Phase)));
		Colors.Add(AccentColor);

		if (Result.bInvalidBounds)
		{
			Lines.Add(TEXT("WARN  : Base Spread Angle exceeds Max Spread Angle!"));
			Colors.Add(WarnColor);
		}

		Lines.Add(FString::Printf(TEXT("Cone  : %.2f deg (R %.1f cm / Dia %.1f cm @ %.0fm)"),
			CurrentSample.SpreadAngleDegrees,
			CurrentSample.ConeRadiusMeters * 100.0f,
			CurrentSample.ConeRadiusMeters * 200.0f,
			Result.Config.DistanceMeters));
		Colors.Add(BodyColor);

		Lines.Add(FString::Printf(TEXT("Range : Base %.2f deg -> Max %.2f deg (Peak %.2f deg)"),
			Result.EffectiveBaseAngleDegrees, Result.EffectiveMaxAngleDegrees, Result.PeakAngleDegrees));
		Colors.Add(BodyColor);

		Lines.Add(FString::Printf(TEXT("Stance: Moving [%s]   ADS [%s]"),
			Result.Config.bMoving ? TEXT("ON") : TEXT("OFF"),
			Result.Config.bAiming ? TEXT("ON") : TEXT("OFF")));
		Colors.Add(BodyColor);

		Lines.Add(FString::Printf(TEXT("Hits  : Mean R %.1f cm   Max R %.1f cm (%d shots)"),
			Result.MeanHitRadiusMeters * 100.0f, Result.MaxHitRadiusMeters * 100.0f, Result.Shots.Num()));
		Colors.Add(BodyColor);

		if (!Result.HasSettled())
		{
			Lines.Add(TEXT("Settle: Recovery not finished within preview window"));
			Colors.Add(FLinearColor{ 0.96f, 0.72f, 0.24f, 0.95f });
		}

		DrawHudCard(OutDrawElements, Layer, AllottedGeometry, Lines, Colors, 392.0f);
	}

	DrawNavigationHint(OutDrawElements, Layer, AllottedGeometry, CanvasSize);
	return Layer;
}

FVector2D SEquipmentSpreadTargetCanvas::ComputeDesiredSize(float LayoutScaleMultiplier) const
{
	return FVector2D{ 520.0, 420.0 };
}

FReply SEquipmentSpreadTargetCanvas::OnMouseWheel(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	const float Factor{ MouseEvent.GetWheelDelta() > 0.0f ? 1.15f : (1.0f / 1.15f) };
	const float NewPixelsPerMeter{ FMath::Clamp(PixelsPerMeter * Factor, WheelZoomFloor, MaxPixelsPerMeter) };
	if (!FMath::IsNearlyEqual(NewPixelsPerMeter, PixelsPerMeter))
	{
		bConeFitted = false;
		const FVector2f LocalPos{ MyGeometry.AbsoluteToLocal(MouseEvent.GetScreenSpacePosition()) };
		const FVector2f Size{ MyGeometry.GetLocalSize() };
		const FVector2D CursorMetersBefore{
			PanMeters.X + static_cast<double>(LocalPos.X - Size.X * 0.5f) / static_cast<double>(PixelsPerMeter),
			PanMeters.Y - static_cast<double>(LocalPos.Y - Size.Y * 0.5f) / static_cast<double>(PixelsPerMeter)
		};
		PixelsPerMeter = NewPixelsPerMeter;
		const FVector2D CursorMetersAfter{
			PanMeters.X + static_cast<double>(LocalPos.X - Size.X * 0.5f) / static_cast<double>(PixelsPerMeter),
			PanMeters.Y - static_cast<double>(LocalPos.Y - Size.Y * 0.5f) / static_cast<double>(PixelsPerMeter)
		};
		PanMeters += (CursorMetersBefore - CursorMetersAfter);
		Invalidate(EInvalidateWidgetReason::Paint);
	}
	return FReply::Handled();
}

FReply SEquipmentSpreadTargetCanvas::OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	const FKey Button{ MouseEvent.GetEffectingButton() };
	if (Button == EKeys::LeftMouseButton || Button == EKeys::MiddleMouseButton || Button == EKeys::RightMouseButton)
	{
		bIsDragging = true;
		DragStartScreen = MouseEvent.GetScreenSpacePosition();
		DragStartPanMeters = PanMeters;
		return FReply::Handled().CaptureMouse(SharedThis(this));
	}
	return FReply::Unhandled();
}

FReply SEquipmentSpreadTargetCanvas::OnMouseButtonUp(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	if (bIsDragging)
	{
		bIsDragging = false;
		return FReply::Handled().ReleaseMouseCapture();
	}
	return FReply::Unhandled();
}

FReply SEquipmentSpreadTargetCanvas::OnMouseMove(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	if (bIsDragging && HasMouseCapture())
	{
		bConeFitted = false;
		const FVector2D DeltaScreen{ MouseEvent.GetScreenSpacePosition() - DragStartScreen };
		const double Scale{ FMath::Max(static_cast<double>(MyGeometry.GetAccumulatedLayoutTransform().GetScale()), UE_SMALL_NUMBER) };
		const double InvPixelsPerMeter{ 1.0 / (static_cast<double>(PixelsPerMeter) * Scale) };
		PanMeters.X = DragStartPanMeters.X - DeltaScreen.X * InvPixelsPerMeter;
		PanMeters.Y = DragStartPanMeters.Y + DeltaScreen.Y * InvPixelsPerMeter;
		Invalidate(EInvalidateWidgetReason::Paint);
		return FReply::Handled();
	}
	return FReply::Unhandled();
}

FReply SEquipmentSpreadTargetCanvas::OnMouseButtonDoubleClick(const FGeometry& InMyGeometry, const FPointerEvent& InMouseEvent)
{
	FitTarget();
	return FReply::Handled();
}

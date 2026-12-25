#include "Recoil/SEquipmentRecoilTargetCanvas.h"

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
#include "Styling/AppStyle.h"
#include "Styling/CoreStyle.h"
#include "Styling/SlateBrush.h"
#include "Styling/WidgetStyle.h"
#include "Types/PaintArgs.h"

namespace
{
	using UE::Equipment::Editor::TargetDraw::MaxPixelsPerMeter;
	constexpr int32 GridSize{ 128 };
	constexpr int32 GridPadding{ 6 };

	// Two separable passes approximate a Gaussian without smoothing across opposite edges.
	void BlurDensity(const TArray<float>& Source, TArray<float>& Destination, const int32 Stride)
	{
		for (int32 Index{ 4 * Stride }; Index < Source.Num() - 4 * Stride; ++Index)
		{
			float Value{ 70.0f * Source[Index] };
			constexpr float Weights[]{ 56.0f, 28.0f, 8.0f, 1.0f };
			for (int32 Tap{ 1 }; Tap <= 4; ++Tap)
			{
				const int32 Offset{ Tap * Stride };
				Value += Weights[Tap - 1] * (Source[Index - Offset] + Source[Index + Offset]);
			}
			Destination[Index] = Value;
		}
	}

	[[nodiscard]] const TCHAR* GetPhaseLabel(const bool bStaticView, const EEquipmentRecoilPreviewPhase Phase)
	{
		if (bStaticView)
		{
			return TEXT("STATIC PATTERN");
		}
		switch (Phase)
		{
		case EEquipmentRecoilPreviewPhase::Idle:
			return TEXT("IDLE");
		case EEquipmentRecoilPreviewPhase::Firing:
			return TEXT("FIRING");
		case EEquipmentRecoilPreviewPhase::Kick:
			return TEXT("KICK");
		case EEquipmentRecoilPreviewPhase::RecoveryDelay:
			return TEXT("RECOVERY DELAY");
		case EEquipmentRecoilPreviewPhase::Recovering:
			return TEXT("RECOVERING");
		case EEquipmentRecoilPreviewPhase::Settled:
			return TEXT("SETTLED");
		}
		return TEXT("IDLE");
	}
}

void SEquipmentRecoilTargetCanvas::Construct(const FArguments& InArgs)
{
	SetClipping(EWidgetClipping::ClipToBounds);
}

void SEquipmentRecoilTargetCanvas::SetSimulationResult(const TSharedRef<const FEquipmentRecoilPreviewResult>& InResult)
{
	SimulationResult = InResult;
	Invalidate(EInvalidateWidgetReason::Paint);
}

void SEquipmentRecoilTargetCanvas::SetBurstDensity(const TSharedPtr<const FEquipmentRecoilBurstDensity>& InDensity)
{
	BurstDensity = InDensity;
	DensityShotCount = INDEX_NONE;
	UpdateDensityGrid();
	if (bPatternFitted)
	{
		FitPattern();
	}
	Invalidate(EInvalidateWidgetReason::Paint);
}

void SEquipmentRecoilTargetCanvas::UpdateDensityGrid()
{
	const int32 Total{ BurstDensity ? BurstDensity->ImpactsByShot.Num() : 0 };
	const int32 Visible{ bStaticPatternView ? Total : FMath::Min(Total, SimulationResult->CountShotsFiredAtTime(PlayTimeSeconds)) };
	if (DensityShotCount == Visible)
	{
		return;
	}
	DensityShotCount = Visible;
	DensityVertices.Reset();
	DensityIndices.Reset();
	if (!BurstDensity || BurstDensity->NumBursts < 2 || Visible <= BurstDensity->FirstVariableShot)
	{
		return;
	}

	// Use the full burst's scale throughout playback, with room for the blur on every side.
	const FEquipmentRecoilBurstDensity& Density{ *BurstDensity };
	const FVector2D Extent{ Density.MaxAtOneMeter - Density.MinAtOneMeter };
	const double CellSize{ FMath::Max(0.0005, Extent.GetMax() / (GridSize - 1 - 2 * GridPadding)) };
	const FVector2D Origin{ Density.MinAtOneMeter - FVector2D{ GridPadding * CellSize, GridPadding * CellSize } };
	TArray<float> Counts;
	Counts.SetNumZeroed(GridSize * GridSize);
	for (int32 Index{ Density.FirstVariableShot }; Index < Visible; ++Index)
	{
		const TArray<FVector2f>& Impacts{ Density.ImpactsByShot[Index] };
		// A fully recovered or clipped impact has no spread and would overwhelm every other bin.
		if (!Impacts.ContainsByPredicate([&Impacts](const FVector2f& Point) { return !Point.Equals(Impacts[0], 1.e-6f); }))
		{
			continue;
		}
		for (const FVector2f& Point : Impacts)
		{
			const FVector2D Cell{ (FVector2D{ Point } - Origin) / CellSize };
			++Counts[FMath::RoundToInt(Cell.Y) * GridSize + FMath::RoundToInt(Cell.X)];
		}
	}

	TArray<float> Temp;
	Temp.SetNumZeroed(Counts.Num());
	BlurDensity(Counts, Temp, 1);
	BlurDensity(Temp, Counts, GridSize);
	float Peak{ 0.0f };
	for (const float Count : Counts)
	{
		Peak = FMath::Max(Peak, Count);
	}
	if (Peak <= 0.0f)
	{
		return;
	}

	// Cache only quads with a visible corner. Adjacent cells share their vertices.
	TArray<int32> VertexByCell;
	VertexByCell.Init(INDEX_NONE, Counts.Num());
	const auto VertexFor = [&](int32 Cell) -> SlateIndex
	{
		int32& Vertex{ VertexByCell[Cell] };
		if (Vertex == INDEX_NONE)
		{
			const FVector2D Position{ (Cell % GridSize) * CellSize, (Cell / GridSize) * CellSize };
			const uint8 Opacity{ static_cast<uint8>(135.0f * FMath::Sqrt(Counts[Cell] / Peak)) };
			Vertex = DensityVertices.Add({ Origin + Position, Opacity });
		}
		return static_cast<SlateIndex>(Vertex);
	};
	for (int32 I{ GridSize + 1 }; I < Counts.Num(); ++I)
	{
		if (I % GridSize && (Counts[I] + Counts[I - 1] + Counts[I - GridSize] + Counts[I - GridSize - 1]) > 0.0f)
		{
			const SlateIndex A{ VertexFor(I - GridSize - 1) };
			const SlateIndex B{ VertexFor(I - GridSize) };
			const SlateIndex C{ VertexFor(I - 1) };
			const SlateIndex D{ VertexFor(I) };
			DensityIndices.Append({ A, C, B, B, C, D });
		}
	}
}

void SEquipmentRecoilTargetCanvas::SetPlaybackState(const bool bInStaticPatternView, const float InPlayTimeSeconds)
{
	bStaticPatternView = bInStaticPatternView;
	PlayTimeSeconds = InPlayTimeSeconds;
	UpdateDensityGrid();
	Invalidate(EInvalidateWidgetReason::Paint);
}

void SEquipmentRecoilTargetCanvas::SetViewOptions(const FEquipmentRecoilCanvasViewOptions& InOptions)
{
	const bool bRefit{ bPatternFitted && ViewOptions.CameraMode != InOptions.CameraMode };
	ViewOptions = InOptions;
	if (bRefit)
	{
		FitPattern();
		return;
	}
	Invalidate(EInvalidateWidgetReason::Paint);
}

void SEquipmentRecoilTargetCanvas::FitTarget()
{
	const float MinDimension{ FMath::Max(120.0f, FMath::Min(LastCanvasSize.X, LastCanvasSize.Y)) };
	PixelsPerMeter = FMath::Clamp(MinDimension / 1.35f, MinPixelsPerMeter, MaxPixelsPerMeter);
	WheelZoomFloor = MinPixelsPerMeter;
	PanMeters = FVector2D{ 0.0, 0.12 };
	bHasAutoFitted = true;
	bPatternFitted = false;
	Invalidate(EInvalidateWidgetReason::Paint);
}

void SEquipmentRecoilTargetCanvas::FitPattern()
{
	const FEquipmentRecoilPreviewResult& Result{ SimulationResult.Get() };
	if (Result.Shots.IsEmpty() && Result.Samples.IsEmpty())
	{
		FitTarget();
		return;
	}

	FVector2D MinBounds{ FVector2D::ZeroVector };
	FVector2D MaxBounds{ FVector2D::ZeroVector };
	const auto IncludePoint = [&](const FVector2D& Point)
	{
		MinBounds.X = FMath::Min(MinBounds.X, Point.X);
		MinBounds.Y = FMath::Min(MinBounds.Y, Point.Y);
		MaxBounds.X = FMath::Max(MaxBounds.X, Point.X);
		MaxBounds.Y = FMath::Max(MaxBounds.Y, Point.Y);
	};

	for (const FEquipmentRecoilPreviewShot& Shot : Result.Shots)
	{
		IncludePoint(Shot.OffsetMeters);
	}
	if (BurstDensity)
	{
		IncludePoint(BurstDensity->MinAtOneMeter * Result.Config.DistanceMeters);
		IncludePoint(BurstDensity->MaxAtOneMeter * Result.Config.DistanceMeters);
	}
	for (const FEquipmentRecoilPreviewSample& Sample : Result.Samples)
	{
		IncludePoint(Sample.OffsetMeters);
	}

	const FVector2D Extent{ MaxBounds - MinBounds };
	// In FPS mode either extreme can be at the reticle. Allow a full span on each side.
	const double Scale{ ViewOptions.CameraMode == EEquipmentRecoilPreviewCameraMode::ReticleFixedFPS ? 2.0 : 1.0 };
	const double SpanX{ FMath::Max(0.15, Extent.X * Scale * 1.45) };
	const double SpanY{ FMath::Max(0.15, Extent.Y * Scale * 1.45) };
	// Large patterns at long range may need to go below the manual zoom floor.
	PixelsPerMeter = FMath::Min(MaxPixelsPerMeter,
		static_cast<float>(FMath::Min(LastCanvasSize.X / SpanX, LastCanvasSize.Y / SpanY)));
	WheelZoomFloor = FMath::Min(PixelsPerMeter, MinPixelsPerMeter);
	PanMeters = (MinBounds + MaxBounds) * 0.5;
	bHasAutoFitted = true;
	bPatternFitted = true;
	Invalidate(EInvalidateWidgetReason::Paint);
}

void SEquipmentRecoilTargetCanvas::ApplyPendingFit(const FVector2f& CanvasSize) const
{
	if (!bHasAutoFitted && CanvasSize.X > 64.0f && CanvasSize.Y > 64.0f)
	{
		const float MinDimension{ FMath::Min(CanvasSize.X, CanvasSize.Y) };
		PixelsPerMeter = FMath::Clamp(MinDimension / 1.35f, MinPixelsPerMeter, MaxPixelsPerMeter);
		PanMeters = FVector2D{ 0.0, 0.12 };
		bHasAutoFitted = true;
	}
}

int32 SEquipmentRecoilTargetCanvas::OnPaint(
	const FPaintArgs& Args,
	const FGeometry& AllottedGeometry,
	const FSlateRect& MyCullingRect,
	FSlateWindowElementList& OutDrawElements,
	const int32 LayerId,
	const FWidgetStyle& InWidgetStyle,
	const bool bParentEnabled) const
{
	const FVector2f CanvasSize{ AllottedGeometry.GetLocalSize() };
	if (CanvasSize.X <= 1.0f || CanvasSize.Y <= 1.0f)
	{
		return LayerId;
	}

	LastCanvasSize = CanvasSize;
	ApplyPendingFit(CanvasSize);
	const FEquipmentRecoilPreviewResult& Result{ SimulationResult.Get() };

	using namespace UE::Equipment::Editor::TargetDraw;

	int32 Layer{ LayerId };
	const FSlateFontInfo SmallFont{ FCoreStyle::GetDefaultFontStyle("Regular", 8) };
	const FEquipmentRecoilPreviewSample CurrentSample{ bStaticPatternView
		? Result.FinalSample
		: Result.SampleAtTime(PlayTimeSeconds) };

	const FVector2D CameraCenter{ ViewOptions.CameraMode == EEquipmentRecoilPreviewCameraMode::ReticleFixedFPS
		? CurrentSample.OffsetMeters
		: PanMeters };

	const FViewTransform View{ CanvasSize, CameraCenter, PixelsPerMeter };
	DrawCanvasBackground(OutDrawElements, Layer, AllottedGeometry);
	if (ViewOptions.bShowGrid)
	{
		DrawMetricGrid(OutDrawElements, Layer, AllottedGeometry, View);
	}
	if (ViewOptions.bShowSilhouette)
	{
		DrawHumanoidSilhouette(OutDrawElements, Layer, AllottedGeometry, View);
	}
	DrawTargetRings(OutDrawElements, Layer, AllottedGeometry, View);

	// Project the density mesh in the same target space as the visible impacts.
	if (HasVisibleBurstDensity())
	{
		TArray<FSlateVertex> Vertices;
		Vertices.Reserve(DensityVertices.Num());
		for (const FDensityVertex& Vertex : DensityVertices)
		{
			const FVector2f Position{ View.MetersToScreen(Vertex.OffsetAtOneMeter * Result.Config.DistanceMeters) };
			Vertices.Add(FSlateVertex::Make<ESlateVertexRounding::Disabled>(
				AllottedGeometry.GetAccumulatedRenderTransform(), Position, FVector2f{ 0.5f, 0.5f },
				FColor{ 138, 197, 255, Vertex.Opacity }));
		}
		FSlateDrawElement::MakeCustomVerts(OutDrawElements, Layer++, FAppStyle::GetBrush(TEXT("WhiteBrush"))->GetRenderingResource(),
			Vertices, DensityIndices, nullptr, 0, 0);
	}

	// Recoil trajectory path
	if (ViewOptions.bShowTrajectoryPath && Result.Samples.Num() >= 2)
	{
		TArray<FVector2f> PathPoints;
		PathPoints.Reserve(Result.Samples.Num());
		for (const FEquipmentRecoilPreviewSample& Sample : Result.Samples)
		{
			if (!bStaticPatternView && Sample.Time > PlayTimeSeconds + UE_KINDA_SMALL_NUMBER)
			{
				break;
			}
			PathPoints.Add(View.MetersToScreen(Sample.OffsetMeters));
		}
		if (!bStaticPatternView && !PathPoints.IsEmpty())
		{
			PathPoints.Add(View.MetersToScreen(CurrentSample.OffsetMeters));
		}
		DrawPolyline(OutDrawElements, Layer++, AllottedGeometry, MoveTemp(PathPoints),
			FLinearColor{ 0.28f, 0.60f, 0.98f, 0.52f }, 1.6f);
	}

	// Bullet impact points
	const int32 ShotHaloLayer{ Layer++ };
	const int32 ShotDotLayer{ Layer++ };
	const int32 ShotLabelLayer{ Layer++ };
	const float ShotDenominator{ static_cast<float>(FMath::Max(1, Result.Shots.Num() - 1)) };
	float LastShotAge{ 1.0f };

	for (const FEquipmentRecoilPreviewShot& Shot : Result.Shots)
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

		const float DotRadius{ HasVisibleBurstDensity() ? 2.5f : 4.0f };
		DrawFilledCircle(OutDrawElements, ShotDotLayer, AllottedGeometry, ShotPos, DotRadius + 1.2f, FLinearColor{ 0.04f, 0.05f, 0.06f, 0.95f });
		DrawFilledCircle(OutDrawElements, ShotDotLayer, AllottedGeometry, ShotPos, DotRadius, ShotColor);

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

	// Post-recovery settle diamond marker
	if (Result.HasSettled())
	{
		const int32 SettleLayer{ Layer++ };
		const FVector2f SettlePos{ View.MetersToScreen(Result.FinalSample.OffsetMeters) };
		constexpr float DiamondRadius{ 6.5f };
		TArray<FVector2f> Diamond
		{
			FVector2f{ SettlePos.X, SettlePos.Y - DiamondRadius },
			FVector2f{ SettlePos.X + DiamondRadius, SettlePos.Y },
			FVector2f{ SettlePos.X, SettlePos.Y + DiamondRadius },
			FVector2f{ SettlePos.X - DiamondRadius, SettlePos.Y },
			FVector2f{ SettlePos.X, SettlePos.Y - DiamondRadius }
		};
		DrawPolyline(OutDrawElements, SettleLayer, AllottedGeometry, MoveTemp(Diamond),
			FLinearColor{ 0.18f, 0.88f, 0.48f, 0.95f }, 2.0f);
	}

	// Live cross reticle with shot-kick pulse
	const float Pulse{ (!bStaticPatternView && LastShotAge < 0.06f) ? (1.0f - LastShotAge / 0.06f) : 0.0f };
	DrawCrossReticle(OutDrawElements, Layer, AllottedGeometry, View.MetersToScreen(CurrentSample.OffsetMeters),
		8.0f + Pulse * 6.0f, 14.0f, 2.2f);

	// Top-left telemetry HUD card
	{
		const FVector2D GroupMeters{ Result.GetGroupSizeMeters() };
		const FVector2D GroupDeg{ Result.GetGroupSizeDegrees() };

		const FString Lines[]
		{
			FString::Printf(TEXT("Phase : %s"), GetPhaseLabel(bStaticPatternView, CurrentSample.Phase)),
			FString::Printf(TEXT("Aim   : P %+.2f deg   Y %+.2f deg"), CurrentSample.PitchDegrees, CurrentSample.YawDegrees),
			FString::Printf(TEXT("Offset: X %+.1f cm   Y %+.1f cm @ %.0fm"),
				CurrentSample.OffsetMeters.X * 100.0, CurrentSample.OffsetMeters.Y * 100.0, Result.Config.DistanceMeters),
			FString::Printf(TEXT("Group : W %.1f cm (%.2f deg)  H %.1f cm (%.2f deg)"),
				GroupMeters.X * 100.0, GroupDeg.X, GroupMeters.Y * 100.0, GroupDeg.Y),
			Result.HasSettled()
				? FString::Printf(TEXT("Settle: P %+.2f deg   Y %+.2f deg"),
					Result.FinalSample.PitchDegrees, Result.FinalSample.YawDegrees)
				: FString{ TEXT("Settle: Not reached within preview time") }
		};

		const FLinearColor Colors[]{ FLinearColor{ 0.35f, 0.88f, 0.58f, 1.0f } };
		DrawHudCard(OutDrawElements, Layer, AllottedGeometry, Lines, Colors, 350.0f);
	}

	DrawNavigationHint(OutDrawElements, Layer, AllottedGeometry, CanvasSize);
	return Layer;
}

FVector2D SEquipmentRecoilTargetCanvas::ComputeDesiredSize(float LayoutScaleMultiplier) const
{
	return FVector2D{ 520.0, 420.0 };
}

FReply SEquipmentRecoilTargetCanvas::OnMouseWheel(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	const float Factor{ MouseEvent.GetWheelDelta() > 0.0f ? 1.15f : (1.0f / 1.15f) };
	const float NewPixelsPerMeter{ FMath::Clamp(PixelsPerMeter * Factor, WheelZoomFloor, MaxPixelsPerMeter) };
	if (!FMath::IsNearlyEqual(NewPixelsPerMeter, PixelsPerMeter))
	{
		bPatternFitted = false;
		if (ViewOptions.CameraMode == EEquipmentRecoilPreviewCameraMode::TargetFixed)
		{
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
		}
		else
		{
			PixelsPerMeter = NewPixelsPerMeter;
		}
		Invalidate(EInvalidateWidgetReason::Paint);
	}
	return FReply::Handled();
}

FReply SEquipmentRecoilTargetCanvas::OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	const FKey Button{ MouseEvent.GetEffectingButton() };
	if ((Button == EKeys::LeftMouseButton || Button == EKeys::MiddleMouseButton || Button == EKeys::RightMouseButton)
		&& ViewOptions.CameraMode == EEquipmentRecoilPreviewCameraMode::TargetFixed)
	{
		bIsDragging = true;
		DragStartScreen = MouseEvent.GetScreenSpacePosition();
		DragStartPanMeters = PanMeters;
		return FReply::Handled().CaptureMouse(SharedThis(this));
	}
	return FReply::Unhandled();
}

FReply SEquipmentRecoilTargetCanvas::OnMouseButtonUp(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	if (bIsDragging)
	{
		bIsDragging = false;
		return FReply::Handled().ReleaseMouseCapture();
	}
	return FReply::Unhandled();
}

FReply SEquipmentRecoilTargetCanvas::OnMouseMove(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	if (bIsDragging && HasMouseCapture())
	{
		bPatternFitted = false;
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

FReply SEquipmentRecoilTargetCanvas::OnMouseButtonDoubleClick(const FGeometry& InMyGeometry, const FPointerEvent& InMouseEvent)
{
	FitTarget();
	return FReply::Handled();
}

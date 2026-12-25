#include "HUD/EquipmentReticleWidget.h"

#include "Brushes/SlateRoundedBoxBrush.h"
#include "Components/SlateWrapperTypes.h"
#include "HUD/EquipmentReticleLayout.h"
#include "HUD/EquipmentReticleProvider.h"
#include "HUD/EquipmentReticleStyle.h"
#include "Layout/Geometry.h"
#include "Layout/SlateRect.h"
#include "MaterialShaderPrecompileMode.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Math/Color.h"
#include "Math/UnrealMathUtility.h"
#include "Math/Vector2D.h"
#include "Rendering/DrawElementTypes.h"
#include "Rendering/RenderingCommon.h"
#include "Rendering/SlateLayoutTransform.h"
#include "Styling/WidgetStyle.h"
#include "Templates/Casts.h"
#include "UObject/SoftObjectPath.h"
#include "UObject/SoftObjectPtr.h"
#include "ViewModels/EquipmentHUDViewModel.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(EquipmentReticleWidget)

void UEquipmentReticleWidget::SetEquipmentViewModel(UEquipmentHUDViewModel* InViewModel)
{
	EquipmentViewModel = InViewModel;
	// An aim-only reticle can start collapsed and receive no ticks before the first aim.
	RequestReticleMaterial(InViewModel ? InViewModel->GetReticleStyle().Material : nullptr);
}

void UEquipmentReticleWidget::SetAimMarksVisible(const bool bVisible)
{
	if (bShowAimMarks == bVisible) return;
	bShowAimMarks = bVisible;
	// Until the next material update, paint the new state with the native marks.
	MaterialSize = FVector2f::ZeroVector;
}

FVector2D UEquipmentReticleWidget::ResolvePredictedDot(const FVector2D Center, const FVector2D ProjectedPoint, const double HudScale)
{
	return UE::Equipment::Reticle::IsInsideDotDeadZone(FVector2D::DistSquared(Center, ProjectedPoint), HudScale)
		? Center : ProjectedPoint;
}

void UEquipmentReticleWidget::NativeConstruct()
{
	Super::NativeConstruct();
	SetVisibility(ESlateVisibility::HitTestInvisible);
	ForceVolatile(true);
}

void UEquipmentReticleWidget::SetReticleMaterial(UMaterialInterface* Material)
{
	auto* Base{ Material ? Material->GetMaterial() : nullptr };
	const bool bUseMaterial{ Base && Base->IsUIMaterial() };
#if WITH_EDITOR
	// A collapsed widget cannot trigger Slate's on-demand shader compilation before the first aim.
	if (bUseMaterial)
	{
		if (!Base->IsComplete()) Base->CacheShaders(EMaterialShaderPrecompileMode::Background);
		if (Material != Base && !Material->IsComplete()) Material->CacheShaders(EMaterialShaderPrecompileMode::Background);
	}
#endif
	MaterialBrush.SetResourceObject(bUseMaterial ? UMaterialInstanceDynamic::Create(Material, this) : nullptr);
	MaterialSize = FVector2f::ZeroVector;
}

void UEquipmentReticleWidget::RequestReticleMaterial(const TSoftObjectPtr<UMaterialInterface>& Material)
{
	if (Material == RequestedMaterial) return;
	RequestedMaterial = Material;
	SetReticleMaterial(RequestedMaterial.Get());
	if (RequestedMaterial.IsPending())
	{
		RequestedMaterial.LoadAsync(FLoadSoftObjectPathAsyncDelegate::CreateWeakLambda(this,
			[this](const FSoftObjectPath& Path, UObject* Loaded)
			{
				// The player may have changed modules while the material was streaming.
				if (RequestedMaterial.ToSoftObjectPath() == Path) SetReticleMaterial(Cast<UMaterialInterface>(Loaded));
			}));
	}
}

void UEquipmentReticleWidget::NativeTick(const FGeometry& MyGeometry, const float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	const auto Style{ EquipmentViewModel ? EquipmentViewModel->GetReticleStyle() : FEquipmentReticleStyle{} };
	RequestReticleMaterial(Style.Material);
	auto* MID{ Cast<UMaterialInstanceDynamic>(MaterialBrush.GetResourceObject()) };
	const FVector2f Size{ MyGeometry.GetLocalSize() };
	if (!MID || !EquipmentViewModel || Size.X <= 0.f || Size.Y <= 0.f) return;

	const auto Feedback{ EquipmentViewModel->GetReticleFeedback() };
	const bool bShowReload{ EquipmentViewModel->ShouldShowReloadReticle() };
	// Native rings only need the UI material for confirmed hit markers.
	if ((bShowReload || Style.Shape == EEquipmentReticleShape::SplitRing) && Feedback.HitMarkerOpacity <= 0.f)
	{
		MaterialSize = FVector2f::ZeroVector;
		return;
	}
	const float Spread{ EquipmentViewModel->GetNormalizedSpread() };
	const float Pulse{ EquipmentViewModel->GetShotPulse(Style.ShotPulseDuration) };
	const FEquipmentReticleLayout Layout{ Style, Size, Spread, Pulse, FVector2f{ EquipmentViewModel->GetPredictedShotOffset() },
		EquipmentViewModel->HasPredictedShot(), Feedback, EquipmentViewModel->IsMuzzleObstructed(), bShowAimMarks, bShowReload };

	// Cover both the optical center and the projected dot without shading the full viewport.
	const FVector2f Offset{ (Layout.Dot - Layout.Center) / Layout.Scale };
	const FVector2f Window{ 192.f + FMath::Abs(Offset.X), 192.f + FMath::Abs(Offset.Y) };
	MaterialSize = Window * Layout.Scale;
	MaterialPosition = (Layout.Center + Layout.Dot - MaterialSize) * .5f;
	MID->SetVectorParameterValue(TEXT("ReticleWindow"), FLinearColor{ Window.X, Window.Y, Offset.X, Offset.Y });
	MID->SetScalarParameterValue(TEXT("ReticleArms"), Layout.bDrawArms ? 1.f : 0.f);
	MID->SetScalarParameterValue(TEXT("ReticleDot"), static_cast<float>(Layout.DotState));
	MID->SetScalarParameterValue(TEXT("ReticleSpread"), Spread);
	MID->SetScalarParameterValue(TEXT("ReticlePulse"), Pulse);
	MID->SetScalarParameterValue(TEXT("ReticleHit"), Feedback.HitMarkerOpacity);
	MID->SetScalarParameterValue(TEXT("ReticleCritical"), Feedback.bCriticalHit ? 1.f : 0.f);
}

int32 UEquipmentReticleWidget::NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry,
	const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements,
	const int32 LayerId, const FWidgetStyle& InWidgetStyle, const bool bParentEnabled) const
{
	const int32 Layer{ Super::NativePaint(Args, AllottedGeometry, MyCullingRect, OutDrawElements, LayerId, InWidgetStyle, bParentEnabled) + 1 };
	const FVector2f Size{ AllottedGeometry.GetLocalSize() };
	const float PixelScale{ AllottedGeometry.GetAccumulatedLayoutTransform().GetScale() };
	if (Size.X <= 0.f || Size.Y <= 0.f || PixelScale <= 0.f)
	{
		return Layer - 1;
	}
	const FLinearColor WidgetTint{ InWidgetStyle.GetColorAndOpacityTint() };
	const auto Style{ EquipmentViewModel ? EquipmentViewModel->GetReticleStyle() : FEquipmentReticleStyle{} };
	const bool bShowReload{ EquipmentViewModel && EquipmentViewModel->ShouldShowReloadReticle() };
	bool bUseMaterial{ MaterialSize.X > 0.f && MaterialBrush.GetResourceObject() };
#if WITH_EDITOR
	if (bUseMaterial)
	{
		const auto* Material{ RequestedMaterial.Get() };
		const auto* Base{ Material ? Material->GetMaterial() : nullptr };
		bUseMaterial = Base && !Base->IsCompiling() && !Material->IsCompiling();
	}
#endif
	if (bUseMaterial)
	{
		FSlateDrawElement::MakeBox(OutDrawElements, Layer,
			AllottedGeometry.ToPaintGeometry(MaterialSize, FSlateLayoutTransform(MaterialPosition)),
			&MaterialBrush, ESlateDrawEffect::NoPixelSnapping, WidgetTint);
		const bool bMaterialOnly{ Style.Shape == EEquipmentReticleShape::Crosshair && Style.AmmoDisplay == EEquipmentReticleAmmoDisplay::None };
		if (!bShowReload && (!bShowAimMarks || bMaterialOnly))
		{
			return Layer;
		}
	}
	const auto Feedback{ EquipmentViewModel ? EquipmentViewModel->GetReticleFeedback() : FEquipmentReticleFeedback{} };
	const float Spread{ EquipmentViewModel ? EquipmentViewModel->GetNormalizedSpread() : 0.0f };
	const float Pulse{ EquipmentViewModel ? EquipmentViewModel->GetShotPulse(Style.ShotPulseDuration) : 0.0f };
	const FVector2f Offset{ EquipmentViewModel ? FVector2f{ EquipmentViewModel->GetPredictedShotOffset() } : FVector2f::ZeroVector };
	const FEquipmentReticleLayout Layout{ Style, Size, Spread, Pulse, Offset, EquipmentViewModel && EquipmentViewModel->HasPredictedShot(),
		Feedback, EquipmentViewModel && EquipmentViewModel->IsMuzzleObstructed(), bShowAimMarks, bShowReload };
	static const FSlateRoundedBoxBrush Brush{ FLinearColor::White };

	const auto Mark = [&](const FVector2f& Position, const FVector2f& Extent, FLinearColor Color, float Opacity = 1.f, float Angle = 0.f)
	{
		if (Extent.X <= 0.f || Extent.Y <= 0.f || Opacity <= 0.f) return;
		const auto Draw = [&](const int32 Z, const FVector2f& Center, const FVector2f& Dimensions, FLinearColor Ink)
		{
			Ink.A *= Opacity;
			FSlateDrawElement::MakeRotatedBox(OutDrawElements, Z,
				AllottedGeometry.ToPaintGeometry(Dimensions, FSlateLayoutTransform(Center - Dimensions * .5f)),
				&Brush, ESlateDrawEffect::NoPixelSnapping, Angle, {}, FSlateDrawElement::RelativeToElement, Ink * WidgetTint);
		};
		if (Style.ShadowTint.A > 0.f)
		{
			Draw(Layer, Position + FVector2f{ 0.f, Layout.Scale }, Extent + FVector2f{ 2.f, 2.f } * Layout.Scale, Style.ShadowTint);
		}
		Draw(Layer + 1, Position, Extent, Color);
	};

	// Draw the ring and ammo over either rendering path. Spline widths are in screen pixels.
	const float ReferencePixel{ Layout.Scale * PixelScale };
	// Slate batches splines after boxes on a layer. Keep the track below the rotating arrowhead.
	const int32 ArcLayer{ bShowReload ? Layer : Layer + 1 };
	const auto Arc = [&](const UE::Equipment::Reticle::FArc& Curve, float Width, const FLinearColor& Tint)
	{
		if (Width <= 0.f || Tint.A <= 0.f) return;
		FSlateDrawElement::MakeCubicBezierSpline(OutDrawElements, ArcLayer, AllottedGeometry.ToPaintGeometry(),
			Layout.Center + Curve.Start, Layout.Center + Curve.Control1, Layout.Center + Curve.Control2, Layout.Center + Curve.End,
			Width, ESlateDrawEffect::NoPixelSnapping, Tint * WidgetTint);
	};
	const float Outline{ FMath::Max(2.5f, 2.8f * ReferencePixel) };
	if (bShowReload)
	{
		const float Radius{ 33.f * Layout.Scale };
		const float Width{ FMath::Max(2.5f, 4.f * ReferencePixel) };
		const float Progress{ FMath::Clamp(EquipmentViewModel->GetReloadStageProgress(), 0.f, 1.f) };
		for (int32 Quadrant = 0; Quadrant < 4; ++Quadrant)
		{
			const float Start{ -90.f + 90.f * Quadrant };
			Arc({ Radius, Start, 90.f }, Width + Outline, Style.ShadowTint);
			const float Sweep{ UE::Equipment::Reticle::ReloadSweep(Progress, Quadrant) };
			if (Sweep > 0.f) Arc({ Radius, Start, Sweep }, Width, Style.ReloadTint);
		}

		// Tangential arrowhead at the advancing edge. Leave the center free for hit markers.
		const float Angle{ -90.f + 360.f * Progress };
		for (const float Side : { -1.f, 1.f })
		{
			const FVector2f Tip{ Radius + Side * 3.f * Layout.Scale, -1.5f * Layout.Scale };
			Mark(Layout.Center + Tip.GetRotated(Angle), FVector2f{ 12.f, 4.5f } * Layout.Scale,
				Style.ReloadTint, 1.f, FMath::DegreesToRadians(Angle - Side * 45.f));
		}
	}
	if (Layout.bDrawRing && Layout.Gap > 0.f && Style.ArmThickness > 0.f)
	{
		const float Width{ FMath::Max(2.2f, Style.ArmThickness * ReferencePixel) };
		for (int32 Quadrant = 0; Quadrant < 4; ++Quadrant)
		{
			const auto Segment{ UE::Equipment::Reticle::RingSegment(Layout.Gap, Quadrant) };
			Arc(Segment, Width + Outline, Style.ShadowTint);
			Arc(Segment, Width, Layout.DotTint);
		}
	}

	if (Layout.AmmoDisplay != EEquipmentReticleAmmoDisplay::None && Style.AmmoRadius > 0.f
		&& EquipmentViewModel && EquipmentViewModel->HasResource() && EquipmentViewModel->GetMaxResource() > 0.f)
	{
		const float Radius{ Style.AmmoRadius * Layout.Scale };
		const bool bDots{ Layout.AmmoDisplay == EEquipmentReticleAmmoDisplay::BottomDots };
		const float Diameter{ FMath::Max(6.5f * Layout.Scale, 3.5f / PixelScale) };
		const int32 Capacity{ EquipmentViewModel->GetMaxResourceInt() };
		// If the slots would overlap, show the same fill on a continuous arc instead.
		if (bDots && Capacity > 0 && (Capacity - 1) * Diameter <= UE_HALF_PI * Radius)
		{
			const int32 Count{ FMath::Clamp(EquipmentViewModel->GetCurrentResourceInt(), 0, Capacity) };
			for (int32 Index = 0; Index < Count; ++Index)
			{
				Mark(Layout.Center + UE::Equipment::Reticle::AmmoDot(Radius, Index, Capacity), { Diameter, Diameter }, Style.AmmoTint);
			}
		}
		else
		{
			const float EndDegrees{ bDots ? 135.f : 90.f };
			const float Width{ FMath::Max(2.5f, 4.f * ReferencePixel) };
			const float Fraction{ EquipmentViewModel->GetResourcePercent() };
			Arc(UE::Equipment::Reticle::AmmoFill(Radius, 1.f, EndDegrees), Width + Outline, Style.ShadowTint);
			if (Fraction > 0.f)
			{
				Arc(UE::Equipment::Reticle::AmmoFill(Radius, Fraction, EndDegrees), Width, Style.AmmoTint);
			}
		}
	}

	if (bUseMaterial) return Layer + 1;

	const float Length{ Style.ArmLength * Layout.Scale };
	const float Thickness{ Style.ArmThickness * Layout.Scale };
	if (Layout.bDrawArms)
	{
		for (const FVector2f Axis : { FVector2f{ 1, 0 }, FVector2f{ -1, 0 }, FVector2f{ 0, 1 }, FVector2f{ 0, -1 } })
		{
			const FVector2f Extent{ Axis.X == 0.0f ? FVector2f{ Thickness, Length } : FVector2f{ Length, Thickness } };
			Mark(Layout.Center + Axis * (Layout.Gap + 0.5f * Length), Extent, Style.Tint);
			if (Style.bShowInnerIndicators)
			{
				Mark(Layout.Center + Axis * Layout.InnerGap, FVector2f{ Thickness, Thickness }, Style.Tint, .55f);
			}
		}
	}

	if (Layout.bDrawDot)
	{
		const float Diameter{ Style.CenterDotSize * Layout.Scale };
		Mark(Layout.Dot, FVector2f{ Diameter, Diameter }, Layout.DotTint);
	}
	if (Feedback.HitMarkerOpacity > 0.f)
	{
		const float MarkScale{ Layout.Scale * (Feedback.bCriticalHit ? 1.3f : 1.f) };
		const FLinearColor MarkTint{ Feedback.bCriticalHit ? Style.CriticalHitTint : Style.Tint };
		for (const FVector2f Corner : { FVector2f{ 1, 1 }, FVector2f{ -1, 1 }, FVector2f{ 1, -1 }, FVector2f{ -1, -1 } })
		{
			Mark(Layout.Center + Corner * (10.f * MarkScale), { 12.f * MarkScale, Style.ArmThickness * MarkScale },
				MarkTint, Feedback.HitMarkerOpacity, Corner.X * Corner.Y * UE_PI * .25f);
		}
	}
	return Layer + 1;
}

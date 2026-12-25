#pragma once

#include "CoreTypes.h"
#include "Input/Reply.h"
#include "Math/Vector2D.h"
#include "Spread/EquipmentSpreadPreviewSimulation.h"
#include "Templates/SharedPointer.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SLeafWidget.h"

class FPaintArgs;
class FSlateRect;
class FSlateWindowElementList;
class FWidgetStyle;
struct FGeometry;
struct FPointerEvent;

struct FEquipmentSpreadCanvasViewOptions
{
	bool bShowSilhouette{ true };
	bool bShowReferenceCones{ true };
	bool bShowShotNumbers{ true };
	bool bShowGrid{ true };
};

/** 2D shooting-range target, Base/Max/Live spread cones, sampled bullet impacts, and expanding cross reticle canvas. */
class SEquipmentSpreadTargetCanvas final : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SEquipmentSpreadTargetCanvas) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	void SetSimulationResult(const TSharedRef<const FEquipmentSpreadPreviewResult>& InResult);
	void SetPlaybackState(bool bInStaticPatternView, float InPlayTimeSeconds);
	void SetViewOptions(const FEquipmentSpreadCanvasViewOptions& InOptions);

	void FitTarget();
	void FitCone();

	[[nodiscard]] const FEquipmentSpreadCanvasViewOptions& GetViewOptions() const { return ViewOptions; }
	[[nodiscard]] float GetPixelsPerMeter() const { return PixelsPerMeter; }

	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;
	virtual FVector2D ComputeDesiredSize(float LayoutScaleMultiplier) const override;
	virtual FReply OnMouseWheel(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual FReply OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual FReply OnMouseButtonUp(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual FReply OnMouseMove(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual FReply OnMouseButtonDoubleClick(const FGeometry& InMyGeometry, const FPointerEvent& InMouseEvent) override;

private:
	void ApplyPendingFit(const FVector2f& CanvasSize) const;

	TSharedRef<const FEquipmentSpreadPreviewResult> SimulationResult{ MakeShared<FEquipmentSpreadPreviewResult>() };
	FEquipmentSpreadCanvasViewOptions ViewOptions;
	bool bStaticPatternView{ true };
	float PlayTimeSeconds{ 0.0f };

	static constexpr float MinPixelsPerMeter{ 30.0f };
	float WheelZoomFloor{ MinPixelsPerMeter };
	mutable float PixelsPerMeter{ 360.0f };
	mutable FVector2D PanMeters{ 0.0, 0.05 };
	mutable FVector2f LastCanvasSize{ 640.0f, 480.0f };
	mutable bool bHasAutoFitted{ false };
	bool bConeFitted{ false };

	bool bIsDragging{ false };
	FVector2D DragStartScreen{ FVector2D::ZeroVector };
	FVector2D DragStartPanMeters{ FVector2D::ZeroVector };
};

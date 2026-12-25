#pragma once

#include "Containers/Array.h"
#include "CoreTypes.h"
#include "Input/Reply.h"
#include "Math/Vector2D.h"
#include "Recoil/EquipmentRecoilPreviewSimulation.h"
#include "Rendering/RenderingCommon.h"
#include "Templates/SharedPointer.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SLeafWidget.h"

class FPaintArgs;
class FSlateRect;
class FSlateWindowElementList;
class FWidgetStyle;
struct FGeometry;
struct FPointerEvent;

enum class EEquipmentRecoilPreviewCameraMode : uint8
{
	TargetFixed,
	ReticleFixedFPS
};

struct FEquipmentRecoilCanvasViewOptions
{
	EEquipmentRecoilPreviewCameraMode CameraMode{ EEquipmentRecoilPreviewCameraMode::TargetFixed };
	bool bShowSilhouette{ true };
	bool bShowTrajectoryPath{ true };
	bool bShowShotNumbers{ true };
	bool bShowGrid{ true };
};

/** 2D shooting-range target, bullet impact pattern, trajectory and animated cross reticle canvas. */
class SEquipmentRecoilTargetCanvas final : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SEquipmentRecoilTargetCanvas) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	void SetSimulationResult(const TSharedRef<const FEquipmentRecoilPreviewResult>& InResult);
	void SetBurstDensity(const TSharedPtr<const FEquipmentRecoilBurstDensity>& InDensity);
	void SetPlaybackState(bool bInStaticPatternView, float InPlayTimeSeconds);
	void SetViewOptions(const FEquipmentRecoilCanvasViewOptions& InOptions);

	void FitTarget();
	void FitPattern();

	[[nodiscard]] const FEquipmentRecoilCanvasViewOptions& GetViewOptions() const { return ViewOptions; }
	[[nodiscard]] float GetPixelsPerMeter() const { return PixelsPerMeter; }
	[[nodiscard]] bool HasVisibleBurstDensity() const { return !DensityVertices.IsEmpty(); }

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
	void UpdateDensityGrid();

	TSharedRef<const FEquipmentRecoilPreviewResult> SimulationResult{ MakeShared<FEquipmentRecoilPreviewResult>() };
	FEquipmentRecoilCanvasViewOptions ViewOptions;
	struct FDensityVertex
	{
		FVector2D OffsetAtOneMeter;
		uint8 Opacity;
	};
	TSharedPtr<const FEquipmentRecoilBurstDensity> BurstDensity;
	TArray<FDensityVertex> DensityVertices;
	TArray<SlateIndex> DensityIndices;
	int32 DensityShotCount{ 0 };
	bool bStaticPatternView{ true };
	float PlayTimeSeconds{ 0.0f };

	static constexpr float MinPixelsPerMeter{ 30.0f };
	float WheelZoomFloor{ MinPixelsPerMeter };
	mutable float PixelsPerMeter{ 360.0f };
	mutable FVector2D PanMeters{ 0.0, 0.12 };
	mutable FVector2f LastCanvasSize{ 640.0f, 480.0f };
	mutable bool bHasAutoFitted{ false };
	bool bPatternFitted{ false };

	bool bIsDragging{ false };
	FVector2D DragStartScreen{ FVector2D::ZeroVector };
	FVector2D DragStartPanMeters{ FVector2D::ZeroVector };
};

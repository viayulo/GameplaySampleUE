#pragma once

#include "CoreTypes.h"
#include "Input/Reply.h"
#include "Recoil/EquipmentRecoilPreviewSimulation.h"
#include "Recoil/SEquipmentRecoilTargetCanvas.h"
#include "Templates/SharedPointer.h"
#include "Types/SlateEnums.h"
#include "UObject/WeakObjectPtrTemplates.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SCompoundWidget.h"

class FActiveTimerHandle;
class SEquipmentRecoilTimelineBar;
class UEquipmentRecoilProfile;
enum class EActiveTimerReturnType : uint8;
enum class ECheckBoxState : uint8;

/** Right-hand preview panel hosting recoil preview config, 2D target canvas, and sequence playback bar. */
class SEquipmentRecoilPreviewPanel final : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SEquipmentRecoilPreviewPanel) {}
		SLATE_ARGUMENT(TWeakObjectPtr<UEquipmentRecoilProfile>, RecoilProfile)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	virtual ~SEquipmentRecoilPreviewPanel() override;

	void RefreshSimulation();
	void SetBurstDensityEnabled(bool bEnabled);
	void SetDistanceMeters(float DistanceMeters);
	void SetAutoZoomOnDistanceChange(bool bEnabled);

	[[nodiscard]] const FEquipmentRecoilPreviewConfig& GetConfig() const { return Config; }
	[[nodiscard]] const FEquipmentRecoilBurstDensity* GetBurstDensity() const { return BurstDensity.Get(); }
	[[nodiscard]] const FEquipmentRecoilPreviewResult& GetSimulationResult() const { return SimulationResult.Get(); }
	[[nodiscard]] bool IsPlaying() const { return bIsPlaying; }
	[[nodiscard]] bool IsAutoZoomOnDistanceChangeEnabled() const { return bAutoZoomOnDistanceChange; }
	[[nodiscard]] float GetCanvasPixelsPerMeter() const;

private:
	void RebuildSimulation(bool bRefreshDensity = true);
	void RefreshBurstDensity();
	EActiveTimerReturnType HandleDensityTick(double InCurrentTime, float InDeltaTime);
	void UpdateCanvasPlaybackState();
	void StartActiveTimer();
	void StopActiveTimer();
	EActiveTimerReturnType HandlePlaybackTick(double InCurrentTime, float InDeltaTime);

	FReply OnPlayPauseClicked();
	FReply OnStopClicked();
	FReply OnStepShot(int32 Direction);
	FReply OnReseedClicked();
	FReply OnSetQuickDistance(float DistanceMeters);
	FReply OnSetCameraMode(EEquipmentRecoilPreviewCameraMode Mode);
	FReply OnSetPlaybackSpeed(float Speed);

	void OnScrubberChanged(float NormalizedTime);
	[[nodiscard]] float GetScrubberValue() const;
	[[nodiscard]] FText GetTimeReadoutText() const;
	[[nodiscard]] FText GetPlayButtonText() const;
	[[nodiscard]] const FSlateBrush* GetPlayButtonIcon() const;

	TWeakObjectPtr<UEquipmentRecoilProfile> RecoilProfile;
	FEquipmentRecoilPreviewConfig Config;
	TSharedRef<const FEquipmentRecoilPreviewResult> SimulationResult{ MakeShared<FEquipmentRecoilPreviewResult>() };
	FEquipmentRecoilCanvasViewOptions ViewOptions;

	TSharedPtr<SEquipmentRecoilTargetCanvas> TargetCanvas;
	TSharedPtr<SEquipmentRecoilTimelineBar> TimelineBar;
	TWeakPtr<FActiveTimerHandle> ActiveTimerHandle;
	TWeakPtr<FActiveTimerHandle> DensityTimerHandle;
	TSharedPtr<FEquipmentRecoilBurstDensity> BurstDensity;
	bool bShowBurstDensity{ false };

	bool bIsPlaying{ false };
	bool bStaticPatternView{ true };
	bool bLoopPlayback{ false };
	bool bAutoZoomOnDistanceChange{ false };
	float PlayTimeSeconds{ 0.0f };
	float PlaybackSpeed{ 1.0f };
};

#pragma once

#include "CoreTypes.h"
#include "Input/Reply.h"
#include "Spread/EquipmentSpreadPreviewSimulation.h"
#include "Spread/SEquipmentSpreadTargetCanvas.h"
#include "Templates/SharedPointer.h"
#include "Types/SlateEnums.h"
#include "UObject/WeakObjectPtrTemplates.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SCompoundWidget.h"

class FActiveTimerHandle;
class SEquipmentSpreadTimelineBar;
class UEquipmentSpreadProfile;
enum class EActiveTimerReturnType : uint8;
enum class ECheckBoxState : uint8;

/** Right-hand preview panel hosting spread preview config, 2D cone/target canvas, bloom timeline, and sequence playback bar. */
class SEquipmentSpreadPreviewPanel final : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SEquipmentSpreadPreviewPanel) {}
		SLATE_ARGUMENT(TWeakObjectPtr<UEquipmentSpreadProfile>, SpreadProfile)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	virtual ~SEquipmentSpreadPreviewPanel() override;

	void RefreshSimulation();
	void SetDistanceMeters(float DistanceMeters);
	void SetAutoZoomOnDistanceChange(bool bEnabled);
	void SetMovingEnabled(bool bEnabled);
	void SetAimingEnabled(bool bEnabled);

	[[nodiscard]] const FEquipmentSpreadPreviewConfig& GetConfig() const { return Config; }
	[[nodiscard]] const FEquipmentSpreadPreviewResult& GetSimulationResult() const { return SimulationResult.Get(); }
	[[nodiscard]] bool IsPlaying() const { return bIsPlaying; }
	[[nodiscard]] bool IsAutoZoomOnDistanceChangeEnabled() const { return bAutoZoomOnDistanceChange; }
	[[nodiscard]] float GetCanvasPixelsPerMeter() const;

private:
	void RebuildSimulation();
	void UpdateCanvasPlaybackState();
	void StartActiveTimer();
	void StopActiveTimer();
	EActiveTimerReturnType HandlePlaybackTick(double InCurrentTime, float InDeltaTime);

	FReply OnPlayPauseClicked();
	FReply OnStopClicked();
	FReply OnStepShot(int32 Direction);
	FReply OnReseedClicked();
	FReply OnSetQuickDistance(float DistanceMeters);
	FReply OnToggleMoving();
	FReply OnToggleAiming();
	FReply OnSetPlaybackSpeed(float Speed);

	void OnScrubberChanged(float NormalizedTime);
	[[nodiscard]] float GetScrubberValue() const;
	[[nodiscard]] FText GetTimeReadoutText() const;
	[[nodiscard]] FText GetPlayButtonText() const;
	[[nodiscard]] const FSlateBrush* GetPlayButtonIcon() const;

	TWeakObjectPtr<UEquipmentSpreadProfile> SpreadProfile;
	FEquipmentSpreadPreviewConfig Config;
	TSharedRef<const FEquipmentSpreadPreviewResult> SimulationResult{ MakeShared<FEquipmentSpreadPreviewResult>() };
	FEquipmentSpreadCanvasViewOptions ViewOptions;

	TSharedPtr<SEquipmentSpreadTargetCanvas> TargetCanvas;
	TSharedPtr<SEquipmentSpreadTimelineBar> TimelineBar;
	TWeakPtr<FActiveTimerHandle> ActiveTimerHandle;

	bool bIsPlaying{ false };
	bool bStaticPatternView{ true };
	bool bLoopPlayback{ false };
	bool bAutoZoomOnDistanceChange{ false };
	float PlayTimeSeconds{ 0.0f };
	float PlaybackSpeed{ 1.0f };
};

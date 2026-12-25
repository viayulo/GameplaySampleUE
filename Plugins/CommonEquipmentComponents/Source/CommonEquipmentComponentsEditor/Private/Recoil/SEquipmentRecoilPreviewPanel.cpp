#include "Recoil/SEquipmentRecoilPreviewPanel.h"

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Internationalization/Internationalization.h"
#include "Internationalization/Text.h"
#include "Layout/Geometry.h"
#include "Layout/Margin.h"
#include "Layout/SlateRect.h"
#include "Math/Color.h"
#include "Math/UnrealMathUtility.h"
#include "Math/Vector2D.h"
#include "Recoil/EquipmentRecoilProfile.h"
#include "Rendering/DrawElementTypes.h"
#include "Rendering/RenderingCommon.h"
#include "Rendering/SlateLayoutTransform.h"
#include "Styling/AppStyle.h"
#include "Styling/CoreStyle.h"
#include "Styling/SlateColor.h"
#include "Styling/SlateTypes.h"
#include "Styling/WidgetStyle.h"
#include "Types/PaintArgs.h"
#include "Types/WidgetActiveTimerDelegate.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SSlider.h"
#include "Widgets/Input/SSpinBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SSeparator.h"
#include "Widgets/Layout/SWrapBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SLeafWidget.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "EquipmentRecoilPreviewPanel"

/** Compact shot-tick and recovery-tail timeline strip drawn directly above the playback scrubber. */
class SEquipmentRecoilTimelineBar final : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SEquipmentRecoilTimelineBar) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs) {}

	void SetTimelineData(TArray<float> InShotFractions, const float InBurstEndFraction, const float InPlayheadFraction)
	{
		ShotFractions = MoveTemp(InShotFractions);
		BurstEndFraction = FMath::Clamp(InBurstEndFraction, 0.0f, 1.0f);
		PlayheadFraction = FMath::Clamp(InPlayheadFraction, 0.0f, 1.0f);
		Invalidate(EInvalidateWidgetReason::Paint);
	}

	void SetPlayheadFraction(const float InPlayheadFraction)
	{
		PlayheadFraction = FMath::Clamp(InPlayheadFraction, 0.0f, 1.0f);
		Invalidate(EInvalidateWidgetReason::Paint);
	}

	virtual FVector2D ComputeDesiredSize(float LayoutScaleMultiplier) const override
	{
		return FVector2D{ 200.0, 14.0 };
	}

	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements, const int32 LayerId, const FWidgetStyle& InWidgetStyle,
		const bool bParentEnabled) const override
	{
		const FVector2f Size{ AllottedGeometry.GetLocalSize() };
		if (Size.X <= 1.0f || Size.Y <= 1.0f)
		{
			return LayerId;
		}

		int32 Layer{ LayerId };
		const FSlateBrush* const WhiteBrush{ FAppStyle::GetBrush(TEXT("WhiteBrush")) };

		// Track background
		FSlateDrawElement::MakeBox(
			OutDrawElements, Layer++, AllottedGeometry.ToPaintGeometry(),
			WhiteBrush, ESlateDrawEffect::None, FLinearColor{ 0.06f, 0.07f, 0.09f, 1.0f });

		// Recovery tail band after final shot
		if (BurstEndFraction < 0.999f)
		{
			const float StartX{ BurstEndFraction * Size.X };
			FSlateDrawElement::MakeBox(
				OutDrawElements, Layer++,
				AllottedGeometry.ToPaintGeometry(FVector2f{ Size.X - StartX, Size.Y - 4.0f }, FSlateLayoutTransform(FVector2f{ StartX, 2.0f })),
				WhiteBrush, ESlateDrawEffect::None, FLinearColor{ 0.16f, 0.72f, 0.42f, 0.25f });
		}

		// Shot markers
		const int32 TickLayer{ Layer++ };
		const float Denominator{ static_cast<float>(FMath::Max(1, ShotFractions.Num() - 1)) };
		for (int32 Index{ 0 }; Index < ShotFractions.Num(); ++Index)
		{
			const float X{ FMath::Clamp(ShotFractions[Index], 0.0f, 1.0f) * Size.X };
			const float Alpha{ static_cast<float>(Index) / Denominator };
			const FLinearColor TickColor{ FMath::Lerp(
				FLinearColor{ 0.22f, 0.74f, 0.97f, 0.92f },
				FLinearColor{ 0.98f, 0.45f, 0.09f, 0.92f }, Alpha) };
			FSlateDrawElement::MakeLines(
				OutDrawElements, TickLayer, AllottedGeometry.ToPaintGeometry(),
				TArray<FVector2f>{ FVector2f{ X, 1.0f }, FVector2f{ X, Size.Y - 1.0f } },
				ESlateDrawEffect::None, TickColor, false, 1.6f);
		}

		// Playhead needle
		const float HeadX{ PlayheadFraction * Size.X };
		FSlateDrawElement::MakeLines(
			OutDrawElements, Layer++, AllottedGeometry.ToPaintGeometry(),
			TArray<FVector2f>{ FVector2f{ HeadX, 0.0f }, FVector2f{ HeadX, Size.Y } },
			ESlateDrawEffect::None, FLinearColor{ 0.95f, 0.97f, 1.0f, 0.95f }, false, 2.0f);

		return Layer;
	}

private:
	TArray<float> ShotFractions;
	float BurstEndFraction{ 1.0f };
	float PlayheadFraction{ 1.0f };
};

void SEquipmentRecoilPreviewPanel::Construct(const FArguments& InArgs)
{
	RecoilProfile = InArgs._RecoilProfile;

	const auto MakeModeButton = [this](const FText& Label, const EEquipmentRecoilPreviewCameraMode Mode) -> TSharedRef<SWidget>
	{
		return SNew(SButton)
			.ButtonStyle(FAppStyle::Get(), "FlatButton")
			.ContentPadding(FMargin{ 8.0f, 3.0f })
			.OnClicked(this, &SEquipmentRecoilPreviewPanel::OnSetCameraMode, Mode)
			.ButtonColorAndOpacity_Lambda([this, Mode]() -> FSlateColor
			{
				return ViewOptions.CameraMode == Mode
					? FSlateColor{ FLinearColor{ 0.16f, 0.45f, 0.85f, 1.0f } }
					: FSlateColor{ FLinearColor{ 0.16f, 0.18f, 0.22f, 1.0f } };
			})
			[
				SNew(STextBlock)
				.Text(Label)
				.Font(FCoreStyle::GetDefaultFontStyle("Regular", 9))
				.ColorAndOpacity(FLinearColor::White)
			];
	};

	const auto MakeSpeedButton = [this](const FText& Label, const float Speed) -> TSharedRef<SWidget>
	{
		return SNew(SButton)
			.ButtonStyle(FAppStyle::Get(), "FlatButton")
			.ContentPadding(FMargin{ 6.0f, 2.0f })
			.OnClicked(this, &SEquipmentRecoilPreviewPanel::OnSetPlaybackSpeed, Speed)
			.ButtonColorAndOpacity_Lambda([this, Speed]() -> FSlateColor
			{
				return FMath::IsNearlyEqual(PlaybackSpeed, Speed)
					? FSlateColor{ FLinearColor{ 0.16f, 0.45f, 0.85f, 1.0f } }
					: FSlateColor{ FLinearColor{ 0.16f, 0.18f, 0.22f, 1.0f } };
			})
			[
				SNew(STextBlock)
				.Text(Label)
				.Font(FCoreStyle::GetDefaultFontStyle("Mono", 8))
				.ColorAndOpacity(FLinearColor::White)
			];
	};

	const auto MakeQuickDistButton = [this](const float DistanceMeters) -> TSharedRef<SWidget>
	{
		return SNew(SButton)
			.ButtonStyle(FAppStyle::Get(), "SimpleButton")
			.ContentPadding(FMargin{ 5.0f, 2.0f })
			.OnClicked(this, &SEquipmentRecoilPreviewPanel::OnSetQuickDistance, DistanceMeters)
			[
				SNew(STextBlock)
				.Text(FText::Format(LOCTEXT("QuickDistFmt", "{0}m"), FText::AsNumber(FMath::RoundToInt(DistanceMeters))))
				.Font(FCoreStyle::GetDefaultFontStyle("Mono", 8))
			];
	};

	const auto MakeToggleCheck = [this](const FText& Label, bool FEquipmentRecoilCanvasViewOptions::* Member) -> TSharedRef<SWidget>
	{
		return SNew(SCheckBox)
			.IsChecked_Lambda([this, Member]() -> ECheckBoxState
			{
				return (ViewOptions.*Member) ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
			})
			.OnCheckStateChanged_Lambda([this, Member](const ECheckBoxState NewState)
			{
				ViewOptions.*Member = (NewState == ECheckBoxState::Checked);
				if (TargetCanvas.IsValid())
				{
					TargetCanvas->SetViewOptions(ViewOptions);
				}
			})
			[
				SNew(STextBlock)
				.Text(Label)
				.Font(FCoreStyle::GetDefaultFontStyle("Regular", 9))
			];
	};

	const FText RpmTooltip{ LOCTEXT("RpmTooltip",
		"Set this to match your target equipment's fire rate first. Preview-only firing cadence used to simulate overlapping kicks, recovery, and pattern resets; not saved on the profile asset.") };

	ChildSlot
	[
		SNew(SVerticalBox)

		// Designer workflow hint: set equipment RPM first
		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			SNew(SBorder)
			.BorderImage(FAppStyle::GetBrush(TEXT("WhiteBrush")))
			.BorderBackgroundColor(FLinearColor{ 0.09f, 0.19f, 0.30f, 1.0f })
			.Padding(FMargin{ 8.0f, 5.0f })
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(0.0f, 0.0f, 6.0f, 0.0f)
				[
					SNew(SImage)
					.Image(FAppStyle::GetBrush(TEXT("Icons.Info.Small")))
					.ColorAndOpacity(FLinearColor{ 0.35f, 0.78f, 1.0f, 1.0f })
				]
				+ SHorizontalBox::Slot()
				.FillWidth(1.0f)
				.VAlign(VAlign_Center)
				[
					SNew(STextBlock)
					.Text(LOCTEXT("RpmDesignerHint",
						"Hint: Set Fire Rate (RPM) to match your target equipment first. Cadence affects overlapping kicks, recovery, and pattern resets (preview only; not saved on the profile)."))
					.Font(FCoreStyle::GetDefaultFontStyle("Regular", 9))
					.ColorAndOpacity(FLinearColor{ 0.88f, 0.93f, 0.98f, 1.0f })
					.AutoWrapText(true)
				]
			]
		]

		// Row 1: Preview configuration bar (Distance, Shots, RPM, Seed)
		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			SNew(SBorder)
			.BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.GroupBorder")))
			.Padding(FMargin{ 8.0f, 6.0f })
			[
				SNew(SWrapBox)
				.UseAllottedSize(true)
				.InnerSlotPadding(FVector2D{ 12.0, 6.0 })

				// Distance (m)
				+ SWrapBox::Slot()
				.VAlign(VAlign_Center)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					.Padding(0.0f, 0.0f, 6.0f, 0.0f)
					[
						SNew(STextBlock)
						.Text(LOCTEXT("DistanceLabel", "Distance (m)"))
						.Font(FCoreStyle::GetDefaultFontStyle("Regular", 9))
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					[
						SNew(SBox)
						.WidthOverride(68.0f)
						[
							SNew(SSpinBox<float>)
							.MinValue(FEquipmentRecoilPreviewSimulation::MinDistanceMeters)
							.MaxValue(FEquipmentRecoilPreviewSimulation::MaxDistanceMeters)
							.MinSliderValue(2.0f)
							.MaxSliderValue(100.0f)
							.Delta(1.0f)
							.MaxFractionalDigits(1)
							.Value_Lambda([this]() { return Config.DistanceMeters; })
							.OnValueChanged_Lambda([this](const float NewValue)
							{
								SetDistanceMeters(NewValue);
							})
						]
					]
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(4.0f, 0.0f, 0.0f, 0.0f)[ MakeQuickDistButton(5.0f) ]
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[ MakeQuickDistButton(10.0f) ]
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[ MakeQuickDistButton(25.0f) ]
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[ MakeQuickDistButton(50.0f) ]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					.Padding(6.0f, 0.0f, 0.0f, 0.0f)
					[
						SNew(SCheckBox)
						.ToolTipText(LOCTEXT("AutoZoomDistanceTooltip", "Automatically zoom the preview to fit the recoil pattern whenever Distance changes."))
						.IsChecked_Lambda([this]() { return bAutoZoomOnDistanceChange ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
						.OnCheckStateChanged_Lambda([this](const ECheckBoxState NewState)
						{
							SetAutoZoomOnDistanceChange(NewState == ECheckBoxState::Checked);
						})
						[
							SNew(STextBlock)
							.Text(LOCTEXT("AutoZoomDistanceLabel", "Auto Zoom"))
							.Font(FCoreStyle::GetDefaultFontStyle("Regular", 9))
						]
					]
				]

				// Shot count (points)
				+ SWrapBox::Slot()
				.VAlign(VAlign_Center)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					.Padding(0.0f, 0.0f, 6.0f, 0.0f)
					[
						SNew(STextBlock)
						.Text(LOCTEXT("ShotsLabel", "Shots"))
						.Font(FCoreStyle::GetDefaultFontStyle("Regular", 9))
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					[
						SNew(SBox)
						.WidthOverride(64.0f)
						[
							SNew(SSpinBox<int32>)
							.MinValue(FEquipmentRecoilPreviewSimulation::MinShotCount)
							.MaxValue(FEquipmentRecoilPreviewSimulation::MaxShotCount)
							.Delta(1)
							.Value_Lambda([this]() { return Config.ShotCount; })
							.OnValueChanged_Lambda([this](const int32 NewValue)
							{
								Config.ShotCount = NewValue;
								RebuildSimulation();
							})
						]
					]
				]

				// Fire rate (RPM) — preview only
				+ SWrapBox::Slot()
				.VAlign(VAlign_Center)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					.Padding(0.0f, 0.0f, 6.0f, 0.0f)
					[
						SNew(STextBlock)
						.Text(LOCTEXT("RpmLabel", "Fire Rate (RPM)"))
						.ToolTipText(RpmTooltip)
						.Font(FCoreStyle::GetDefaultFontStyle("Regular", 9))
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					[
						SNew(SBox)
						.WidthOverride(76.0f)
						[
							SNew(SSpinBox<float>)
							.ToolTipText(RpmTooltip)
							.MinValue(FEquipmentRecoilPreviewSimulation::MinFireRateRPM)
							.MaxValue(FEquipmentRecoilPreviewSimulation::MaxFireRateRPM)
							.Delta(10.0f)
							.MaxFractionalDigits(0)
							.Value_Lambda([this]() { return Config.FireRateRPM; })
							.OnValueChanged_Lambda([this](const float NewValue)
							{
								Config.FireRateRPM = NewValue;
								RebuildSimulation();
							})
						]
					]
				]

				// Random seed + Reseed + Mean toggle
				+ SWrapBox::Slot()
				.VAlign(VAlign_Center)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					.Padding(0.0f, 0.0f, 6.0f, 0.0f)
					[
						SNew(STextBlock)
						.Text(LOCTEXT("SeedLabel", "Seed"))
						.Font(FCoreStyle::GetDefaultFontStyle("Regular", 9))
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					[
						SNew(SBox)
						.WidthOverride(74.0f)
						[
							SNew(SSpinBox<int32>)
							.MinValue(0)
							.MaxValue(999999)
							.Delta(1)
							.IsEnabled_Lambda([this]() { return !Config.bZeroVariation; })
							.Value_Lambda([this]() { return Config.RandomSeed; })
							.OnValueChanged_Lambda([this](const int32 NewValue)
							{
								Config.RandomSeed = NewValue;
								RebuildSimulation(false);
							})
						]
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					.Padding(4.0f, 0.0f, 6.0f, 0.0f)
					[
						SNew(SButton)
						.Text(LOCTEXT("ReseedButton", "Reseed"))
						.ToolTipText(LOCTEXT("ReseedTooltip", "Pick a new random variation seed"))
						.IsEnabled_Lambda([this]() { return !Config.bZeroVariation; })
						.OnClicked(this, &SEquipmentRecoilPreviewPanel::OnReseedClicked)
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					[
						SNew(SCheckBox)
						.ToolTipText(LOCTEXT("MeanTooltip", "Use the mean kick for each shot. Burst Density still uses the full variation curves."))
						.IsChecked_Lambda([this]() { return Config.bZeroVariation ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
						.OnCheckStateChanged_Lambda([this](const ECheckBoxState NewState)
						{
							Config.bZeroVariation = (NewState == ECheckBoxState::Checked);
							RebuildSimulation(false);
						})
						[
							SNew(STextBlock)
							.Text(LOCTEXT("MeanLabel", "Mean"))
							.Font(FCoreStyle::GetDefaultFontStyle("Regular", 9))
						]
					]
				]
			]
		]

		// Row 2: View mode & visual overlay toggles
		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			SNew(SBorder)
			.BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.DarkGroupBorder")))
			.Padding(FMargin{ 8.0f, 4.0f })
			[
				SNew(SWrapBox)
				.UseAllottedSize(true)
				.InnerSlotPadding(FVector2D{ 10.0, 4.0 })

				+ SWrapBox::Slot()
				.VAlign(VAlign_Center)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth().Padding(0.0f, 0.0f, 2.0f, 0.0f)
					[
						MakeModeButton(LOCTEXT("ModeTargetFixed", "Target Fixed"), EEquipmentRecoilPreviewCameraMode::TargetFixed)
					]
					+ SHorizontalBox::Slot().AutoWidth()
					[
						MakeModeButton(LOCTEXT("ModeFps", "FPS Reticle Fixed"), EEquipmentRecoilPreviewCameraMode::ReticleFixedFPS)
					]
				]

				+ SWrapBox::Slot().VAlign(VAlign_Center)[ MakeToggleCheck(LOCTEXT("OptSilhouette", "Upper Body"), &FEquipmentRecoilCanvasViewOptions::bShowSilhouette) ]
				+ SWrapBox::Slot().VAlign(VAlign_Center)[ MakeToggleCheck(LOCTEXT("OptPath", "Trail"), &FEquipmentRecoilCanvasViewOptions::bShowTrajectoryPath) ]
				+ SWrapBox::Slot().VAlign(VAlign_Center)[ MakeToggleCheck(LOCTEXT("OptShotNumbers", "Shot #"), &FEquipmentRecoilCanvasViewOptions::bShowShotNumbers) ]
				+ SWrapBox::Slot().VAlign(VAlign_Center)[ MakeToggleCheck(LOCTEXT("OptGrid", "Grid"), &FEquipmentRecoilCanvasViewOptions::bShowGrid) ]
				+ SWrapBox::Slot().VAlign(VAlign_Center)
				[
					SNew(SCheckBox)
					.ToolTipText(LOCTEXT("BurstDensityTooltip", "Show where impacts cluster across 4,096 simulated bursts. Brighter blue means more hits. Mean and Seed only change the displayed path."))
					.IsChecked_Lambda([this]() { return bShowBurstDensity ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
					.OnCheckStateChanged_Lambda([this](const ECheckBoxState NewState)
					{
						SetBurstDensityEnabled(NewState == ECheckBoxState::Checked);
					})
					[
						SNew(STextBlock)
						.Text(LOCTEXT("OptBurstDensity", "Burst Density"))
						.Font(FCoreStyle::GetDefaultFontStyle("Regular", 9))
					]
				]

				+ SWrapBox::Slot()
				.VAlign(VAlign_Center)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.Padding(0.0f, 0.0f, 4.0f, 0.0f)
					[
						SNew(SButton)
						.ButtonStyle(FAppStyle::Get(), "SimpleButton")
						.ContentPadding(FMargin{ 6.0f, 2.0f })
						.Text(LOCTEXT("FitTargetButton", "Fit Target"))
						.OnClicked_Lambda([this]()
						{
							if (TargetCanvas.IsValid())
							{
								TargetCanvas->FitTarget();
							}
							return FReply::Handled();
						})
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					[
						SNew(SButton)
						.ButtonStyle(FAppStyle::Get(), "SimpleButton")
						.ContentPadding(FMargin{ 6.0f, 2.0f })
						.Text(LOCTEXT("FitPatternButton", "Fit Pattern"))
						.OnClicked_Lambda([this]()
						{
							if (TargetCanvas.IsValid())
							{
								TargetCanvas->FitPattern();
							}
							return FReply::Handled();
						})
					]
				]
			]
		]

		// Center: Interactive 2D target + cross reticle canvas
		+ SVerticalBox::Slot()
		.FillHeight(1.0f)
		[
			SAssignNew(TargetCanvas, SEquipmentRecoilTargetCanvas)
		]

		// Bottom: Sequence animation playback transport bar
		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			SNew(SBorder)
			.BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.GroupBorder")))
			.Padding(FMargin{ 8.0f, 6.0f })
			[
				SNew(SVerticalBox)

				// Shot ticks + recovery tail visual strip
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(0.0f, 0.0f, 0.0f, 2.0f)
				[
					SAssignNew(TimelineBar, SEquipmentRecoilTimelineBar)
				]

				// Timeline scrubber
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(0.0f, 0.0f, 0.0f, 6.0f)
				[
					SNew(SSlider)
					.MinValue(0.0f)
					.MaxValue(1.0f)
					.Value(this, &SEquipmentRecoilPreviewPanel::GetScrubberValue)
					.OnValueChanged(this, &SEquipmentRecoilPreviewPanel::OnScrubberChanged)
				]

				// Transport controls row
				+ SVerticalBox::Slot()
				.AutoHeight()
				[
					SNew(SWrapBox)
					.UseAllottedSize(true)
					.InnerSlotPadding(FVector2D{ 8.0, 4.0 })

					// Play / Pause + Stop + Step
					+ SWrapBox::Slot()
					.VAlign(VAlign_Center)
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.Padding(0.0f, 0.0f, 4.0f, 0.0f)
						[
							SNew(SButton)
							.ButtonStyle(FAppStyle::Get(), "PrimaryButton")
							.ContentPadding(FMargin{ 10.0f, 4.0f })
							.OnClicked(this, &SEquipmentRecoilPreviewPanel::OnPlayPauseClicked)
							[
								SNew(SHorizontalBox)
								+ SHorizontalBox::Slot()
								.AutoWidth()
								.VAlign(VAlign_Center)
								.Padding(0.0f, 0.0f, 6.0f, 0.0f)
								[
									SNew(SImage)
									.Image(this, &SEquipmentRecoilPreviewPanel::GetPlayButtonIcon)
									.ColorAndOpacity(FSlateColor::UseForeground())
								]
								+ SHorizontalBox::Slot()
								.AutoWidth()
								.VAlign(VAlign_Center)
								[
									SNew(STextBlock)
									.Text(this, &SEquipmentRecoilPreviewPanel::GetPlayButtonText)
									.Font(FCoreStyle::GetDefaultFontStyle("Bold", 9))
								]
							]
						]
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.Padding(0.0f, 0.0f, 4.0f, 0.0f)
						[
							SNew(SButton)
							.ContentPadding(FMargin{ 8.0f, 4.0f })
							.ToolTipText(LOCTEXT("StopTooltip", "Stop animation and return to full static pattern view"))
							.OnClicked(this, &SEquipmentRecoilPreviewPanel::OnStopClicked)
							[
								SNew(STextBlock)
								.Text(LOCTEXT("StopButton", "Stop"))
								.Font(FCoreStyle::GetDefaultFontStyle("Regular", 9))
							]
						]
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.Padding(0.0f, 0.0f, 2.0f, 0.0f)
						[
							SNew(SButton)
							.ContentPadding(FMargin{ 6.0f, 4.0f })
							.ToolTipText(LOCTEXT("PrevShotTooltip", "Step to previous shot"))
							.OnClicked(this, &SEquipmentRecoilPreviewPanel::OnStepShot, -1)
							[
								SNew(STextBlock)
								.Text(LOCTEXT("PrevShotButton", "< Shot"))
								.Font(FCoreStyle::GetDefaultFontStyle("Regular", 9))
							]
						]
						+ SHorizontalBox::Slot()
						.AutoWidth()
						[
							SNew(SButton)
							.ContentPadding(FMargin{ 6.0f, 4.0f })
							.ToolTipText(LOCTEXT("NextShotTooltip", "Step to next shot"))
							.OnClicked(this, &SEquipmentRecoilPreviewPanel::OnStepShot, 1)
							[
								SNew(STextBlock)
								.Text(LOCTEXT("NextShotButton", "Shot >"))
								.Font(FCoreStyle::GetDefaultFontStyle("Regular", 9))
							]
						]
					]

					// Speed selector
					+ SWrapBox::Slot()
					.VAlign(VAlign_Center)
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.VAlign(VAlign_Center)
						.Padding(0.0f, 0.0f, 4.0f, 0.0f)
						[
							SNew(STextBlock)
							.Text(LOCTEXT("SpeedLabel", "Speed"))
							.Font(FCoreStyle::GetDefaultFontStyle("Regular", 9))
						]
						+ SHorizontalBox::Slot().AutoWidth().Padding(0.0f, 0.0f, 2.0f, 0.0f)[ MakeSpeedButton(LOCTEXT("Speed025", "0.25x"), 0.25f) ]
						+ SHorizontalBox::Slot().AutoWidth().Padding(0.0f, 0.0f, 2.0f, 0.0f)[ MakeSpeedButton(LOCTEXT("Speed05", "0.5x"), 0.5f) ]
						+ SHorizontalBox::Slot().AutoWidth()[ MakeSpeedButton(LOCTEXT("Speed10", "1.0x"), 1.0f) ]
					]

					// Loop checkbox
					+ SWrapBox::Slot()
					.VAlign(VAlign_Center)
					[
						SNew(SCheckBox)
						.IsChecked_Lambda([this]() { return bLoopPlayback ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
						.OnCheckStateChanged_Lambda([this](const ECheckBoxState NewState)
						{
							bLoopPlayback = (NewState == ECheckBoxState::Checked);
						})
						[
							SNew(STextBlock)
							.Text(LOCTEXT("LoopLabel", "Loop"))
							.Font(FCoreStyle::GetDefaultFontStyle("Regular", 9))
						]
					]

					// Shot & time readout
					+ SWrapBox::Slot()
					.VAlign(VAlign_Center)
					[
						SNew(STextBlock)
						.Text(this, &SEquipmentRecoilPreviewPanel::GetTimeReadoutText)
						.Font(FCoreStyle::GetDefaultFontStyle("Mono", 9))
					]
				]
			]
		]
	];

	RebuildSimulation();
}

SEquipmentRecoilPreviewPanel::~SEquipmentRecoilPreviewPanel()
{
	StopActiveTimer();
	if (const TSharedPtr<FActiveTimerHandle> Handle{ DensityTimerHandle.Pin() })
	{
		UnRegisterActiveTimer(Handle.ToSharedRef());
	}
}

void SEquipmentRecoilPreviewPanel::RefreshSimulation()
{
	RebuildSimulation();
}

void SEquipmentRecoilPreviewPanel::SetDistanceMeters(const float DistanceMeters)
{
	Config.DistanceMeters = FMath::Clamp(DistanceMeters,
		FEquipmentRecoilPreviewSimulation::MinDistanceMeters,
		FEquipmentRecoilPreviewSimulation::MaxDistanceMeters);
	RebuildSimulation(false);
	if (bAutoZoomOnDistanceChange && TargetCanvas.IsValid())
	{
		TargetCanvas->FitPattern();
	}
}

void SEquipmentRecoilPreviewPanel::SetAutoZoomOnDistanceChange(const bool bEnabled)
{
	bAutoZoomOnDistanceChange = bEnabled;
	if (bAutoZoomOnDistanceChange && TargetCanvas.IsValid())
	{
		TargetCanvas->FitPattern();
	}
}

float SEquipmentRecoilPreviewPanel::GetCanvasPixelsPerMeter() const
{
	return TargetCanvas.IsValid() ? TargetCanvas->GetPixelsPerMeter() : 0.0f;
}

void SEquipmentRecoilPreviewPanel::SetBurstDensityEnabled(const bool bEnabled)
{
	if (bShowBurstDensity != bEnabled)
	{
		bShowBurstDensity = bEnabled;
		RefreshBurstDensity();
	}
}

void SEquipmentRecoilPreviewPanel::RefreshBurstDensity()
{
	if (const TSharedPtr<FActiveTimerHandle> Handle{ DensityTimerHandle.Pin() })
	{
		UnRegisterActiveTimer(Handle.ToSharedRef());
		DensityTimerHandle.Reset();
	}
	BurstDensity.Reset();
	TargetCanvas->SetBurstDensity(nullptr);
	const UEquipmentRecoilProfile* const Profile{ RecoilProfile.Get() };
	if (bShowBurstDensity && Profile)
	{
		BurstDensity = MakeShared<FEquipmentRecoilBurstDensity>();
		if (BurstDensity->Initialize(*Profile, SimulationResult.Get()))
		{
			DensityTimerHandle = RegisterActiveTimer(0.0f,
				FWidgetActiveTimerDelegate::CreateSP(this, &SEquipmentRecoilPreviewPanel::HandleDensityTick));
		}
		else
		{
			BurstDensity.Reset();
		}
	}
}

EActiveTimerReturnType SEquipmentRecoilPreviewPanel::HandleDensityTick(double InCurrentTime, float InDeltaTime)
{
	const UEquipmentRecoilProfile* const Profile{ RecoilProfile.Get() };
	if (!Profile || !BurstDensity)
	{
		DensityTimerHandle.Reset();
		return EActiveTimerReturnType::Stop;
	}

	// Read live curves on the game thread in small batches. Publish progressively less often as the cloud converges.
	const double Deadline{ FPlatformTime::Seconds() + 0.002 };
	const int32 Before{ BurstDensity->NumBursts };
	do
	{
		BurstDensity->AddBurst(*Profile, SimulationResult.Get());
	}
	while (BurstDensity->NumBursts < FEquipmentRecoilBurstDensity::MaxBursts && FPlatformTime::Seconds() < Deadline);

	const int32 After{ BurstDensity->NumBursts };
	const bool bComplete{ After == FEquipmentRecoilBurstDensity::MaxBursts };
	if (bComplete || Before == 0 || FMath::FloorLog2(Before) != FMath::FloorLog2(After))
	{
		TargetCanvas->SetBurstDensity(BurstDensity);
	}
	if (bComplete)
	{
		DensityTimerHandle.Reset();
		return EActiveTimerReturnType::Stop;
	}
	return EActiveTimerReturnType::Continue;
}

void SEquipmentRecoilPreviewPanel::RebuildSimulation(const bool bRefreshDensity)
{
	const UEquipmentRecoilProfile* const Profile{ RecoilProfile.Get() };
	SimulationResult = MakeShared<FEquipmentRecoilPreviewResult>(Profile
		? FEquipmentRecoilPreviewSimulation::Simulate(*Profile, Config)
		: FEquipmentRecoilPreviewResult{});

	if (bStaticPatternView || PlayTimeSeconds > SimulationResult->TotalDuration)
	{
		PlayTimeSeconds = SimulationResult->TotalDuration;
	}

	if (TargetCanvas.IsValid())
	{
		TargetCanvas->SetViewOptions(ViewOptions);
		TargetCanvas->SetSimulationResult(SimulationResult);
		if (bRefreshDensity && bShowBurstDensity)
		{
			RefreshBurstDensity();
		}
	}

	if (TimelineBar.IsValid())
	{
		TArray<float> Fractions;
		Fractions.Reserve(SimulationResult->Shots.Num());
		const float Duration{ FMath::Max(SimulationResult->TotalDuration, UE_SMALL_NUMBER) };
		for (const FEquipmentRecoilPreviewShot& Shot : SimulationResult->Shots)
		{
			Fractions.Add(Shot.FireTime / Duration);
		}
		TimelineBar->SetTimelineData(MoveTemp(Fractions), SimulationResult->BurstEndTime / Duration, GetScrubberValue());
	}

	UpdateCanvasPlaybackState();
}

void SEquipmentRecoilPreviewPanel::UpdateCanvasPlaybackState()
{
	if (TargetCanvas.IsValid())
	{
		TargetCanvas->SetPlaybackState(bStaticPatternView, PlayTimeSeconds);
	}
	if (TimelineBar.IsValid())
	{
		TimelineBar->SetPlayheadFraction(GetScrubberValue());
	}
}

void SEquipmentRecoilPreviewPanel::StartActiveTimer()
{
	if (!ActiveTimerHandle.IsValid())
	{
		ActiveTimerHandle = RegisterActiveTimer(0.0f,
			FWidgetActiveTimerDelegate::CreateSP(this, &SEquipmentRecoilPreviewPanel::HandlePlaybackTick));
	}
}

void SEquipmentRecoilPreviewPanel::StopActiveTimer()
{
	if (const TSharedPtr<FActiveTimerHandle> Handle{ ActiveTimerHandle.Pin() })
	{
		UnRegisterActiveTimer(Handle.ToSharedRef());
	}
	ActiveTimerHandle.Reset();
}

EActiveTimerReturnType SEquipmentRecoilPreviewPanel::HandlePlaybackTick(const double InCurrentTime, const float InDeltaTime)
{
	if (!bIsPlaying)
	{
		ActiveTimerHandle.Reset();
		return EActiveTimerReturnType::Stop;
	}

	const float ClampedDelta{ FMath::Min(InDeltaTime, 0.05f) };
	PlayTimeSeconds += ClampedDelta * PlaybackSpeed;

	if (PlayTimeSeconds >= SimulationResult->TotalDuration)
	{
		if (bLoopPlayback && SimulationResult->TotalDuration > UE_SMALL_NUMBER)
		{
			PlayTimeSeconds = FMath::Fmod(PlayTimeSeconds, SimulationResult->TotalDuration);
		}
		else
		{
			PlayTimeSeconds = SimulationResult->TotalDuration;
			bIsPlaying = false;
			UpdateCanvasPlaybackState();
			ActiveTimerHandle.Reset();
			return EActiveTimerReturnType::Stop;
		}
	}

	UpdateCanvasPlaybackState();
	return EActiveTimerReturnType::Continue;
}

FReply SEquipmentRecoilPreviewPanel::OnPlayPauseClicked()
{
	if (bIsPlaying)
	{
		bIsPlaying = false;
		StopActiveTimer();
	}
	else
	{
		if (bStaticPatternView || PlayTimeSeconds >= SimulationResult->TotalDuration - UE_KINDA_SMALL_NUMBER)
		{
			PlayTimeSeconds = 0.0f;
		}
		bStaticPatternView = false;
		bIsPlaying = true;
		StartActiveTimer();
	}
	UpdateCanvasPlaybackState();
	return FReply::Handled();
}

FReply SEquipmentRecoilPreviewPanel::OnStopClicked()
{
	bIsPlaying = false;
	bStaticPatternView = true;
	PlayTimeSeconds = SimulationResult->TotalDuration;
	StopActiveTimer();
	UpdateCanvasPlaybackState();
	return FReply::Handled();
}

FReply SEquipmentRecoilPreviewPanel::OnStepShot(const int32 Direction)
{
	if (SimulationResult->Shots.IsEmpty())
	{
		return FReply::Handled();
	}

	bIsPlaying = false;
	StopActiveTimer();

	int32 CurrentShotIndex{ bStaticPatternView ? SimulationResult->Shots.Num() - 1 : -1 };
	if (!bStaticPatternView)
	{
		for (int32 Index{ 0 }; Index < SimulationResult->Shots.Num(); ++Index)
		{
			if (SimulationResult->Shots[Index].FireTime <= PlayTimeSeconds + UE_KINDA_SMALL_NUMBER)
			{
				CurrentShotIndex = Index;
			}
		}
	}

	const int32 TargetShotIndex{ FMath::Clamp(CurrentShotIndex + Direction, 0, SimulationResult->Shots.Num() - 1) };
	bStaticPatternView = false;
	PlayTimeSeconds = SimulationResult->Shots[TargetShotIndex].FireTime;
	UpdateCanvasPlaybackState();
	return FReply::Handled();
}

FReply SEquipmentRecoilPreviewPanel::OnReseedClicked()
{
	Config.RandomSeed = FMath::RandRange(1, 999999);
	RebuildSimulation(false);
	return FReply::Handled();
}

FReply SEquipmentRecoilPreviewPanel::OnSetQuickDistance(const float DistanceMeters)
{
	SetDistanceMeters(DistanceMeters);
	return FReply::Handled();
}

FReply SEquipmentRecoilPreviewPanel::OnSetCameraMode(const EEquipmentRecoilPreviewCameraMode Mode)
{
	ViewOptions.CameraMode = Mode;
	if (TargetCanvas.IsValid())
	{
		TargetCanvas->SetViewOptions(ViewOptions);
	}
	return FReply::Handled();
}

FReply SEquipmentRecoilPreviewPanel::OnSetPlaybackSpeed(const float Speed)
{
	PlaybackSpeed = Speed;
	return FReply::Handled();
}

void SEquipmentRecoilPreviewPanel::OnScrubberChanged(const float NormalizedTime)
{
	bIsPlaying = false;
	bStaticPatternView = false;
	StopActiveTimer();
	PlayTimeSeconds = FMath::Clamp(NormalizedTime, 0.0f, 1.0f) * SimulationResult->TotalDuration;
	UpdateCanvasPlaybackState();
}

float SEquipmentRecoilPreviewPanel::GetScrubberValue() const
{
	if (SimulationResult->TotalDuration <= UE_SMALL_NUMBER)
	{
		return 1.0f;
	}
	return FMath::Clamp(PlayTimeSeconds / SimulationResult->TotalDuration, 0.0f, 1.0f);
}

FText SEquipmentRecoilPreviewPanel::GetTimeReadoutText() const
{
	const int32 FiredCount{ bStaticPatternView
		? SimulationResult->Shots.Num()
		: SimulationResult->CountShotsFiredAtTime(PlayTimeSeconds) };
	return FText::FromString(FString::Printf(TEXT("Shot %d / %d  |  %.2fs / %.2fs"),
		FiredCount, SimulationResult->Shots.Num(), PlayTimeSeconds, SimulationResult->TotalDuration));
}

FText SEquipmentRecoilPreviewPanel::GetPlayButtonText() const
{
	return bIsPlaying
		? LOCTEXT("PauseSequence", "Pause")
		: LOCTEXT("PlaySequence", "Play Sequence");
}

const FSlateBrush* SEquipmentRecoilPreviewPanel::GetPlayButtonIcon() const
{
	return FAppStyle::GetBrush(bIsPlaying ? TEXT("Animation.Pause") : TEXT("Animation.Forward"));
}

#undef LOCTEXT_NAMESPACE

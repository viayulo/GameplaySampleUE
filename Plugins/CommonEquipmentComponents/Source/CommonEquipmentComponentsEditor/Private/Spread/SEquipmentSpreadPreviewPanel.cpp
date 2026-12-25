#include "Spread/SEquipmentSpreadPreviewPanel.h"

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
#include "Preview/EquipmentTargetDrawHelpers.h"
#include "Rendering/DrawElementTypes.h"
#include "Rendering/RenderingCommon.h"
#include "Rendering/SlateLayoutTransform.h"
#include "Spread/EquipmentSpreadProfile.h"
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
#include "Widgets/Layout/SWrapBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SLeafWidget.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "EquipmentSpreadPreviewPanel"

/** Compact bloom-envelope and shot-tick timeline strip drawn directly above the playback scrubber. */
class SEquipmentSpreadTimelineBar final : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SEquipmentSpreadTimelineBar) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs) {}

	void SetTimelineData(
		TArray<FVector2f> InNormalizedEnvelope,
		TArray<float> InShotFractions,
		const float InBurstEndFraction,
		const float InPlayheadFraction)
	{
		NormalizedEnvelope = MoveTemp(InNormalizedEnvelope);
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
		return FVector2D{ 200.0, 26.0 };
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
				WhiteBrush, ESlateDrawEffect::None, FLinearColor{ 0.16f, 0.72f, 0.42f, 0.16f });
		}

		// Spread angle envelope polyline
		if (NormalizedEnvelope.Num() >= 2)
		{
			TArray<FVector2f> CurvePoints;
			CurvePoints.Reserve(NormalizedEnvelope.Num());
			for (const FVector2f& Pt : NormalizedEnvelope)
			{
				const float X{ FMath::Clamp(Pt.X, 0.0f, 1.0f) * Size.X };
				const float Y{ (Size.Y - 3.0f) - FMath::Clamp(Pt.Y, 0.0f, 1.0f) * (Size.Y - 6.0f) };
				CurvePoints.Emplace(X, Y);
			}
			FSlateDrawElement::MakeLines(
				OutDrawElements, Layer++, AllottedGeometry.ToPaintGeometry(), MoveTemp(CurvePoints),
				ESlateDrawEffect::None, FLinearColor{ 0.18f, 0.90f, 0.48f, 0.90f }, true, 1.6f);
		}

		// Shot markers along bottom edge
		const int32 TickLayer{ Layer++ };
		const float Denominator{ static_cast<float>(FMath::Max(1, ShotFractions.Num() - 1)) };
		for (int32 Index{ 0 }; Index < ShotFractions.Num(); ++Index)
		{
			const float X{ FMath::Clamp(ShotFractions[Index], 0.0f, 1.0f) * Size.X };
			const FLinearColor TickColor{ UE::Equipment::Editor::TargetDraw::GetShotColor(static_cast<float>(Index) / Denominator) };
			FSlateDrawElement::MakeLines(
				OutDrawElements, TickLayer, AllottedGeometry.ToPaintGeometry(),
				TArray<FVector2f>{ FVector2f{ X, Size.Y - 7.0f }, FVector2f{ X, Size.Y - 1.0f } },
				ESlateDrawEffect::None, TickColor, false, 1.5f);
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
	TArray<FVector2f> NormalizedEnvelope;
	TArray<float> ShotFractions;
	float BurstEndFraction{ 1.0f };
	float PlayheadFraction{ 1.0f };
};

void SEquipmentSpreadPreviewPanel::Construct(const FArguments& InArgs)
{
	SpreadProfile = InArgs._SpreadProfile;

	const auto MakeStanceButton = [this](const FText& Label, const FText& ToolTip,
		TFunction<bool()> IsActiveFn, FOnClicked OnClickedDelegate) -> TSharedRef<SWidget>
	{
		return SNew(SButton)
			.ButtonStyle(FAppStyle::Get(), "FlatButton")
			.ContentPadding(FMargin{ 8.0f, 3.0f })
			.ToolTipText(ToolTip)
			.OnClicked(OnClickedDelegate)
			.ButtonColorAndOpacity_Lambda([IsActiveFn = MoveTemp(IsActiveFn)]() -> FSlateColor
			{
				return IsActiveFn()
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
			.OnClicked(this, &SEquipmentSpreadPreviewPanel::OnSetPlaybackSpeed, Speed)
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
			.OnClicked(this, &SEquipmentSpreadPreviewPanel::OnSetQuickDistance, DistanceMeters)
			[
				SNew(STextBlock)
				.Text(FText::Format(LOCTEXT("QuickDistFmt", "{0}m"), FText::AsNumber(FMath::RoundToInt(DistanceMeters))))
				.Font(FCoreStyle::GetDefaultFontStyle("Mono", 8))
			];
	};

	const auto MakeToggleCheck = [this](const FText& Label, bool FEquipmentSpreadCanvasViewOptions::* Member) -> TSharedRef<SWidget>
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
		"Set this to match your target equipment's fire rate first. Preview-only firing cadence used to simulate bloom accumulation, recovery, and burst resets; not saved on the profile asset.") };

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
						"Hint: Set Fire Rate (RPM) to match your target equipment first. Cadence affects bloom accumulation, recovery, and burst resets (preview only; not saved on the profile)."))
					.Font(FCoreStyle::GetDefaultFontStyle("Regular", 9))
					.ColorAndOpacity(FLinearColor{ 0.88f, 0.93f, 0.98f, 1.0f })
					.AutoWrapText(true)
				]
			]
		]

		// Row 1: Preview configuration bar (Distance + Auto Zoom, Shots, RPM, Seed)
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

				// Distance (m) + quick buttons + Auto Zoom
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
							.MinValue(FEquipmentSpreadPreviewSimulation::MinDistanceMeters)
							.MaxValue(FEquipmentSpreadPreviewSimulation::MaxDistanceMeters)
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
						.ToolTipText(LOCTEXT("AutoZoomDistanceTooltip", "Automatically zoom the preview to fit the spread cone whenever Distance changes."))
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
							.MinValue(FEquipmentSpreadPreviewSimulation::MinShotCount)
							.MaxValue(FEquipmentSpreadPreviewSimulation::MaxShotCount)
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
							.MinValue(FEquipmentSpreadPreviewSimulation::MinFireRateRPM)
							.MaxValue(FEquipmentSpreadPreviewSimulation::MaxFireRateRPM)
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

				// Random seed + Reseed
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
							.MinValue(1)
							.MaxValue(999999)
							.Delta(1)
							.Value_Lambda([this]() { return Config.RandomSeed; })
							.OnValueChanged_Lambda([this](const int32 NewValue)
							{
								Config.RandomSeed = FMath::Max(1, NewValue);
								RebuildSimulation();
							})
						]
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					.Padding(4.0f, 0.0f, 0.0f, 0.0f)
					[
						SNew(SButton)
						.Text(LOCTEXT("ReseedButton", "Reseed"))
						.ToolTipText(LOCTEXT("ReseedTooltip", "Pick a new deterministic spread seed"))
						.OnClicked(this, &SEquipmentSpreadPreviewPanel::OnReseedClicked)
					]
				]
			]
		]

		// Row 2: Stance modifiers & visual overlay toggles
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
						MakeStanceButton(
							LOCTEXT("StanceMoving", "Moving"),
							LOCTEXT("StanceMovingTooltip", "Preview spread with MovementMultiplier applied."),
							[this]() { return Config.bMoving; },
							FOnClicked::CreateSP(this, &SEquipmentSpreadPreviewPanel::OnToggleMoving))
					]
					+ SHorizontalBox::Slot().AutoWidth()
					[
						MakeStanceButton(
							LOCTEXT("StanceAds", "ADS"),
							LOCTEXT("StanceAdsTooltip", "Preview spread with ADSMultiplier applied."),
							[this]() { return Config.bAiming; },
							FOnClicked::CreateSP(this, &SEquipmentSpreadPreviewPanel::OnToggleAiming))
					]
				]

				+ SWrapBox::Slot().VAlign(VAlign_Center)[ MakeToggleCheck(LOCTEXT("OptSilhouette", "Upper Body"), &FEquipmentSpreadCanvasViewOptions::bShowSilhouette) ]
				+ SWrapBox::Slot().VAlign(VAlign_Center)[ MakeToggleCheck(LOCTEXT("OptCones", "Base/Max Cones"), &FEquipmentSpreadCanvasViewOptions::bShowReferenceCones) ]
				+ SWrapBox::Slot().VAlign(VAlign_Center)[ MakeToggleCheck(LOCTEXT("OptShotNumbers", "Shot #"), &FEquipmentSpreadCanvasViewOptions::bShowShotNumbers) ]
				+ SWrapBox::Slot().VAlign(VAlign_Center)[ MakeToggleCheck(LOCTEXT("OptGrid", "Grid"), &FEquipmentSpreadCanvasViewOptions::bShowGrid) ]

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
						.Text(LOCTEXT("FitConeButton", "Fit Cone"))
						.OnClicked_Lambda([this]()
						{
							if (TargetCanvas.IsValid())
							{
								TargetCanvas->FitCone();
							}
							return FReply::Handled();
						})
					]
				]
			]
		]

		// Center: Interactive 2D target + cones + expanding cross reticle canvas
		+ SVerticalBox::Slot()
		.FillHeight(1.0f)
		[
			SAssignNew(TargetCanvas, SEquipmentSpreadTargetCanvas)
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

				// Bloom envelope + shot tick visual strip
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(0.0f, 0.0f, 0.0f, 2.0f)
				[
					SAssignNew(TimelineBar, SEquipmentSpreadTimelineBar)
				]

				// Timeline scrubber
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(0.0f, 0.0f, 0.0f, 6.0f)
				[
					SNew(SSlider)
					.MinValue(0.0f)
					.MaxValue(1.0f)
					.Value(this, &SEquipmentSpreadPreviewPanel::GetScrubberValue)
					.OnValueChanged(this, &SEquipmentSpreadPreviewPanel::OnScrubberChanged)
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
							.OnClicked(this, &SEquipmentSpreadPreviewPanel::OnPlayPauseClicked)
							[
								SNew(SHorizontalBox)
								+ SHorizontalBox::Slot()
								.AutoWidth()
								.VAlign(VAlign_Center)
								.Padding(0.0f, 0.0f, 6.0f, 0.0f)
								[
									SNew(SImage)
									.Image(this, &SEquipmentSpreadPreviewPanel::GetPlayButtonIcon)
									.ColorAndOpacity(FSlateColor::UseForeground())
								]
								+ SHorizontalBox::Slot()
								.AutoWidth()
								.VAlign(VAlign_Center)
								[
									SNew(STextBlock)
									.Text(this, &SEquipmentSpreadPreviewPanel::GetPlayButtonText)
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
							.OnClicked(this, &SEquipmentSpreadPreviewPanel::OnStopClicked)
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
							.OnClicked(this, &SEquipmentSpreadPreviewPanel::OnStepShot, -1)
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
							.OnClicked(this, &SEquipmentSpreadPreviewPanel::OnStepShot, 1)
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
						.Text(this, &SEquipmentSpreadPreviewPanel::GetTimeReadoutText)
						.Font(FCoreStyle::GetDefaultFontStyle("Mono", 9))
					]
				]
			]
		]
	];

	RebuildSimulation();
}

SEquipmentSpreadPreviewPanel::~SEquipmentSpreadPreviewPanel()
{
	StopActiveTimer();
}

void SEquipmentSpreadPreviewPanel::RefreshSimulation()
{
	RebuildSimulation();
}

void SEquipmentSpreadPreviewPanel::SetDistanceMeters(const float DistanceMeters)
{
	Config.DistanceMeters = FMath::Clamp(DistanceMeters,
		FEquipmentSpreadPreviewSimulation::MinDistanceMeters,
		FEquipmentSpreadPreviewSimulation::MaxDistanceMeters);
	RebuildSimulation();
	if (bAutoZoomOnDistanceChange && TargetCanvas.IsValid())
	{
		TargetCanvas->FitCone();
	}
}

void SEquipmentSpreadPreviewPanel::SetAutoZoomOnDistanceChange(const bool bEnabled)
{
	bAutoZoomOnDistanceChange = bEnabled;
	if (bAutoZoomOnDistanceChange && TargetCanvas.IsValid())
	{
		TargetCanvas->FitCone();
	}
}

void SEquipmentSpreadPreviewPanel::SetMovingEnabled(const bool bEnabled)
{
	Config.bMoving = bEnabled;
	RebuildSimulation();
}

void SEquipmentSpreadPreviewPanel::SetAimingEnabled(const bool bEnabled)
{
	Config.bAiming = bEnabled;
	RebuildSimulation();
}

float SEquipmentSpreadPreviewPanel::GetCanvasPixelsPerMeter() const
{
	return TargetCanvas.IsValid() ? TargetCanvas->GetPixelsPerMeter() : 0.0f;
}

void SEquipmentSpreadPreviewPanel::RebuildSimulation()
{
	const UEquipmentSpreadProfile* const Profile{ SpreadProfile.Get() };
	SimulationResult = MakeShared<FEquipmentSpreadPreviewResult>(Profile
		? FEquipmentSpreadPreviewSimulation::Simulate(*Profile, Config)
		: FEquipmentSpreadPreviewResult{});

	if (bStaticPatternView || PlayTimeSeconds > SimulationResult->TotalDuration)
	{
		PlayTimeSeconds = SimulationResult->TotalDuration;
	}

	if (TargetCanvas.IsValid())
	{
		TargetCanvas->SetViewOptions(ViewOptions);
		TargetCanvas->SetSimulationResult(SimulationResult);
	}

	if (TimelineBar.IsValid())
	{
		const float Duration{ FMath::Max(SimulationResult->TotalDuration, UE_SMALL_NUMBER) };
		const float MaxPlotAngle{ FMath::Max3(0.1f, SimulationResult->EffectiveMaxAngleDegrees, SimulationResult->PeakAngleDegrees) };

		TArray<FVector2f> Envelope;
		Envelope.Reserve(SimulationResult->Samples.Num());
		for (const FEquipmentSpreadPreviewSample& Sample : SimulationResult->Samples)
		{
			Envelope.Emplace(Sample.Time / Duration, Sample.SpreadAngleDegrees / MaxPlotAngle);
		}

		TArray<float> Fractions;
		Fractions.Reserve(SimulationResult->Shots.Num());
		for (const FEquipmentSpreadPreviewShot& Shot : SimulationResult->Shots)
		{
			Fractions.Add(Shot.FireTime / Duration);
		}
		TimelineBar->SetTimelineData(MoveTemp(Envelope), MoveTemp(Fractions),
			SimulationResult->BurstEndTime / Duration, GetScrubberValue());
	}

	UpdateCanvasPlaybackState();
}

void SEquipmentSpreadPreviewPanel::UpdateCanvasPlaybackState()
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

void SEquipmentSpreadPreviewPanel::StartActiveTimer()
{
	if (!ActiveTimerHandle.IsValid())
	{
		ActiveTimerHandle = RegisterActiveTimer(0.0f,
			FWidgetActiveTimerDelegate::CreateSP(this, &SEquipmentSpreadPreviewPanel::HandlePlaybackTick));
	}
}

void SEquipmentSpreadPreviewPanel::StopActiveTimer()
{
	if (const TSharedPtr<FActiveTimerHandle> Handle{ ActiveTimerHandle.Pin() })
	{
		UnRegisterActiveTimer(Handle.ToSharedRef());
	}
	ActiveTimerHandle.Reset();
}

EActiveTimerReturnType SEquipmentSpreadPreviewPanel::HandlePlaybackTick(const double InCurrentTime, const float InDeltaTime)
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

FReply SEquipmentSpreadPreviewPanel::OnPlayPauseClicked()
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

FReply SEquipmentSpreadPreviewPanel::OnStopClicked()
{
	bIsPlaying = false;
	bStaticPatternView = true;
	PlayTimeSeconds = SimulationResult->TotalDuration;
	StopActiveTimer();
	UpdateCanvasPlaybackState();
	return FReply::Handled();
}

FReply SEquipmentSpreadPreviewPanel::OnStepShot(const int32 Direction)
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

FReply SEquipmentSpreadPreviewPanel::OnReseedClicked()
{
	Config.RandomSeed = FMath::RandRange(1, 999999);
	RebuildSimulation();
	return FReply::Handled();
}

FReply SEquipmentSpreadPreviewPanel::OnSetQuickDistance(const float DistanceMeters)
{
	SetDistanceMeters(DistanceMeters);
	return FReply::Handled();
}

FReply SEquipmentSpreadPreviewPanel::OnToggleMoving()
{
	SetMovingEnabled(!Config.bMoving);
	return FReply::Handled();
}

FReply SEquipmentSpreadPreviewPanel::OnToggleAiming()
{
	SetAimingEnabled(!Config.bAiming);
	return FReply::Handled();
}

FReply SEquipmentSpreadPreviewPanel::OnSetPlaybackSpeed(const float Speed)
{
	PlaybackSpeed = Speed;
	return FReply::Handled();
}

void SEquipmentSpreadPreviewPanel::OnScrubberChanged(const float NormalizedTime)
{
	bIsPlaying = false;
	bStaticPatternView = false;
	StopActiveTimer();
	PlayTimeSeconds = FMath::Clamp(NormalizedTime, 0.0f, 1.0f) * SimulationResult->TotalDuration;
	UpdateCanvasPlaybackState();
}

float SEquipmentSpreadPreviewPanel::GetScrubberValue() const
{
	if (SimulationResult->TotalDuration <= UE_SMALL_NUMBER)
	{
		return 1.0f;
	}
	return FMath::Clamp(PlayTimeSeconds / SimulationResult->TotalDuration, 0.0f, 1.0f);
}

FText SEquipmentSpreadPreviewPanel::GetTimeReadoutText() const
{
	const int32 FiredCount{ bStaticPatternView
		? SimulationResult->Shots.Num()
		: SimulationResult->CountShotsFiredAtTime(PlayTimeSeconds) };
	return FText::FromString(FString::Printf(TEXT("Shot %d / %d  |  %.2fs / %.2fs"),
		FiredCount, SimulationResult->Shots.Num(), PlayTimeSeconds, SimulationResult->TotalDuration));
}

FText SEquipmentSpreadPreviewPanel::GetPlayButtonText() const
{
	return bIsPlaying
		? LOCTEXT("PauseSequence", "Pause")
		: LOCTEXT("PlaySequence", "Play Sequence");
}

const FSlateBrush* SEquipmentSpreadPreviewPanel::GetPlayButtonIcon() const
{
	return FAppStyle::GetBrush(bIsPlaying ? TEXT("Animation.Pause") : TEXT("Animation.Forward"));
}

#undef LOCTEXT_NAMESPACE

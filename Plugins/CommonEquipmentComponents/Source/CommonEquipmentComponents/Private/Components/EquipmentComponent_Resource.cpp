#include "Components/EquipmentComponent_Resource.h"

#include "Components/EquipmentChambers.h"
#include "Components/EquipmentReloadRules.h"
#include "EquipmentGameplayTags.h"
#include "Math/UnrealMathUtility.h"

#if WITH_EDITOR
#include "Internationalization/Text.h"
#include "Misc/DataValidation.h"
#endif

#include UE_INLINE_GENERATED_CPP_BY_NAME(EquipmentComponent_Resource)

FEquipmentComponent_Resource::FEquipmentComponent_Resource()
{
	auto& Stage{ ReloadStages.AddDefaulted_GetRef() };
	Stage.StageTag = EquipmentTags::ReloadStage_Default;
	Stage.Duration = 2.0f;
	Stage.CommitMode = EEquipmentReloadStageCommitMode::FullMagazine;
}

namespace UE::CommonEquipment::Reload
{
	bool Applies(const FEquipmentReloadStageDefinition& Stage, FReloadPath Path)
	{
		using ECondition = EEquipmentReloadStageCondition;
		switch (Stage.Condition)
		{
		case ECondition::Always: return true;
		case ECondition::OnlyWhenEmpty: return Path.bStartedEmpty;
		case ECondition::OnlyWhenNotEmpty: return !Path.bStartedEmpty;
		case ECondition::OnlyWhenChamberEmpty: return Path.bChamberEmpty;
		default: return false;
		}
	}

	int32 IndexOf(const FEquipmentComponent_Resource& Comp, FGameplayTag Tag)
	{
		return Tag.IsValid() ? Comp.ReloadStages.IndexOfByPredicate([Tag](const FEquipmentReloadStageDefinition& Stage) { return Stage.StageTag == Tag; }) : INDEX_NONE;
	}

	int32 Next(const FEquipmentComponent_Resource& Comp, int32 From, FReloadPath Path, bool bSkipInserts)
	{
		for (int32 I{ From + 1 }; I < Comp.ReloadStages.Num(); ++I)
		{
			const auto& Stage{ Comp.ReloadStages[I] };
			if (Applies(Stage, Path) && (!bSkipInserts || Stage.CommitMode != EEquipmentReloadStageCommitMode::SingleUnit))
			{
				return I;
			}
		}
		return INDEX_NONE;
	}

	const TCHAR* Validate(const FEquipmentComponent_Resource& Comp, bool bAuthoring)
	{
		using ECommit = EEquipmentReloadStageCommitMode;
		constexpr FReloadPath Paths[]{ { true, true }, { false, false }, { false, true } };
		bool bFull{};
		for (int32 I{}; I < Comp.ReloadStages.Num(); ++I)
		{
			const auto& Stage{ Comp.ReloadStages[I] };
			if (IndexOf(Comp, Stage.StageTag) != I)
			{
				return TEXT("Use a unique valid tag for every stage.");
			}
			if (!FMath::IsFinite(Stage.Duration) || Stage.Duration < 0 || !FMath::IsFinite(Stage.ReferenceAnimLength) || Stage.ReferenceAnimLength < 0)
			{
				return TEXT("Stage duration and reference length must be finite and non-negative.");
			}
			if (Stage.bLoopUntilFull && Stage.CommitMode != EEquipmentReloadStageCommitMode::SingleUnit)
			{
				return TEXT("Only SingleUnit can loop.");
			}
			if (Stage.CommitMode == ECommit::RemoveMagazine && (Comp.MaxCapacity <= 0 || Comp.RefillMode != EEquipmentResourceRefillMode::ManualReload))
			{
				return TEXT("RemoveMagazine needs a magazine and manual reload.");
			}
			if (Stage.Condition == EEquipmentReloadStageCondition::OnlyWhenChamberEmpty && !Chamber::Enabled(Comp))
			{
				return TEXT("OnlyWhenChamberEmpty needs enabled chambers.");
			}
			const auto Mode{ Stage.CompletionMode };
			const float Fraction{ Stage.EarliestInteractionFraction };
			if (Mode > EEquipmentReloadStageCompletionMode::TimedOrInteraction || Stage.CommitMode > ECommit::RemoveMagazine || Stage.Condition > EEquipmentReloadStageCondition::OnlyWhenChamberEmpty
				|| Stage.InteractionTag.IsValid() != (Mode != EEquipmentReloadStageCompletionMode::Timed) || (Mode == EEquipmentReloadStageCompletionMode::Interaction && Stage.Duration != 0)
				|| !FMath::IsFinite(Fraction) || Fraction < 0 || Fraction > 1
				|| (Mode == EEquipmentReloadStageCompletionMode::TimedOrInteraction && Fraction == 1)
				|| ((Mode == EEquipmentReloadStageCompletionMode::Interaction || Mode == EEquipmentReloadStageCompletionMode::Timed) && Fraction != 0)
				|| Stage.InteractionTag == EquipmentTags::Interaction_Reload_Cancel)
			{
				return TEXT("Invalid reload mode, action, duration or interaction window.");
			}
			if (Stage.FinishLoopTag.IsValid())
			{
				if (!Stage.bLoopUntilFull || Mode == EEquipmentReloadStageCompletionMode::Timed || Stage.FinishLoopTag == Stage.InteractionTag
					|| Stage.FinishLoopTag == EquipmentTags::Interaction_Reload_Cancel)
				{
					return TEXT("Finish needs a distinct action on an interactive SingleUnit loop.");
				}
				for (const auto Path : Paths)
				{
					if (!Applies(Stage, Path)) { continue; }
					int32 Suffix{ Next(Comp, I, Path) };
					if (Suffix == INDEX_NONE) { return TEXT("Finish needs an applicable closing stage."); }
					for (; Suffix != INDEX_NONE; Suffix = Next(Comp, Suffix, Path))
					{
						if (Comp.ReloadStages[Suffix].CommitMode != EEquipmentReloadStageCommitMode::None) { return TEXT("Finish cannot bypass a transfer."); }
					}
				}
			}
			bFull |= Stage.CommitMode == EEquipmentReloadStageCommitMode::FullMagazine;
		}
		if (bAuthoring && Comp.bDiscardRemainingOnReload && !bFull)
		{
			return TEXT("Discard requires a FullMagazine stage.");
		}
		for (const auto Path : Paths)
		{
			bool bTransfer{};
			bool bRemoved{};
			for (const auto& Stage : Comp.ReloadStages)
			{
				if (!Applies(Stage, Path) || Stage.CommitMode == ECommit::None) { continue; }
				if (Stage.CommitMode == ECommit::RemoveMagazine)
				{
					if (bTransfer || bRemoved) { return TEXT("Remove the magazine once before inserting a replacement."); }
					bRemoved = true;
					continue;
				}
				if (bRemoved && Stage.CommitMode != ECommit::FullMagazine)
				{
					return TEXT("Insert a FullMagazine after RemoveMagazine.");
				}
				if (bTransfer && Comp.bDiscardRemainingOnReload && Stage.CommitMode == ECommit::FullMagazine)
				{
					return TEXT("A replacement cannot discard earlier inserts.");
				}
				bRemoved = false;
				bTransfer = true;
			}
			if (!bTransfer)
			{
				return Path.bStartedEmpty ? TEXT("Empty path needs a transfer.") : TEXT("Tactical path needs a transfer.");
			}
		}
		return nullptr;
	}
}

#if WITH_EDITOR
void FEquipmentComponent_Resource::ValidateComponent(
	const int32 ComponentIndex,
	FDataValidationContext& Context) const
{
	using namespace UE::CommonEquipment;
	if (bEnableChamber && (!Chamber::Enabled(*this) || !Chamber::IsWhole(InitialAmount)))
	{
		Context.AddError(FText::Format(NSLOCTEXT("CommonEquipmentComponents", "ResourceChamberInvalid",
			"Component[{0}] (EquipmentResource): Chambers require PerItem, ManualReload or None, 1-32 chambers, and nonnegative whole ammo counts with combined capacity at most 16777216."),
			FText::AsNumber(ComponentIndex)));
	}
	if (StorageMode == EEquipmentResourceStorageMode::PerItem)
	{
		if (RefillMode == EEquipmentResourceRefillMode::ManualReload || RefillMode == EEquipmentResourceRefillMode::ManualAndPassive)
		{
			if (const TCHAR* Problem{ UE::CommonEquipment::Reload::Validate(*this) })
			{
				Context.AddError(FText::FromString(FString::Printf(TEXT("Components[%d].ReloadStages: %s"), ComponentIndex, Problem)));
			}
		}

		if (MaxCapacity <= 0.0f && !Chamber::Enabled(*this))
		{
			Context.AddError(FText::Format(
				NSLOCTEXT(
					"CommonEquipmentComponents",
					"ResourceMaxCapacityInvalid",
					"Component[{0}] (EquipmentResource): MaxCapacity ({1}) must be positive unless loading directly into chambers."),
				FText::AsNumber(ComponentIndex),
				FText::AsNumber(MaxCapacity)));
		}

		const float InitialLimit{ Chamber::InitialLimit(*this) };
		if (InitialAmount > InitialLimit)
		{
			Context.AddError(FText::Format(
				NSLOCTEXT(
					"CommonEquipmentComponents",
					"ResourceInitialExceedsMax",
					"Component[{0}] (EquipmentResource): InitialAmount ({1}) exceeds available starting capacity ({2})."),
				FText::AsNumber(ComponentIndex),
				FText::AsNumber(InitialAmount),
				FText::AsNumber(InitialLimit)));
		}

		if ((RefillMode == EEquipmentResourceRefillMode::PassiveRegen
			|| RefillMode == EEquipmentResourceRefillMode::ManualAndPassive)
			&& RegenRatePerSecond <= 0.0f)
		{
			Context.AddError(FText::Format(
				NSLOCTEXT(
					"CommonEquipmentComponents",
					"ResourceRegenRateInvalid",
					"Component[{0}] (EquipmentResource): RegenRatePerSecond must be > 0 when passive regeneration is enabled."),
				FText::AsNumber(ComponentIndex)));
		}
	}
	else if (!ReserveResourceTag.IsValid() && !bInfiniteReserve)
	{
		Context.AddError(FText::Format(
			NSLOCTEXT(
				"CommonEquipmentComponents",
				"ResourceDirectMissingTag",
				"Component[{0}] (EquipmentResource): DirectFromProvider mode requires ReserveResourceTag or bInfiniteReserve = true."),
			FText::AsNumber(ComponentIndex)));
	}
}
#endif

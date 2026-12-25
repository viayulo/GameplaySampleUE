#pragma once

#include "Blueprint/UserWidget.h"
#include "EquipmentResourceTypes.h"
#include "GameFramework/Pawn.h"
#include "GameplayTagContainer.h"
#include "HUD/EquipmentHUDSlotWidget.h"
#include "HUD/EquipmentReticleProvider.h"
#include "Math/UnrealMathUtility.h"
#include "Templates/SharedPointer.h"
#include "Templates/UniquePtr.h"
#include "UObject/Object.h"

#include "EquipmentUITestTypes.generated.h"

UCLASS(Hidden, Transient, NotBlueprintable)
class UTestEquipmentHUDWidget : public UUserWidget
{
	GENERATED_BODY()
};

UCLASS(Hidden, Transient, NotBlueprintable)
class UTestEquipmentHUDSlot : public UEquipmentHUDSlotWidget
{
	GENERATED_BODY()

public:
	using UEquipmentHUDSlotWidget::IdleReticleWidgetClass;
	using UEquipmentHUDSlotWidget::WidgetRole;
};

UCLASS(Hidden, Transient, NotBlueprintable)
class ATestEquipmentReticlePawn : public APawn, public IEquipmentReticleProvider
{
	GENERATED_BODY()

public:
	mutable TWeakPtr<FGameplayTag> Listening;
	FEquipmentReticleFeedback Feedback;

	[[nodiscard]] virtual FEquipmentReticleFeedback GetEquipmentReticleFeedback_Implementation(
		const FEquipmentShotSolution&, EEquipmentReticleDotMode) const override
	{
		return Feedback;
	}

	[[nodiscard]] virtual TUniquePtr<FEquipmentHitSubscription> ListenForEquipmentHits(
		FGameplayTag Channel, FOnEquipmentHitConfirmed) const override
	{
		struct FTestSubscription final : FEquipmentHitSubscription
		{
			TSharedPtr<FGameplayTag> ActiveChannel;
		};
		auto Binding{ MakeUnique<FTestSubscription>() };
		Binding->ActiveChannel = MakeShared<FGameplayTag>(Channel);
		Listening = Binding->ActiveChannel;
		return Binding;
	}
};

UCLASS(Hidden, Transient, NotBlueprintable)
class UTestEquipmentHUDReserve : public UObject, public IEquipmentResourceProviderInterface
{
	GENERATED_BODY()

public:
	float Balance{ 0.0f };
	bool bInfinite{ false };
	mutable int32 BalanceReads{ 0 };

	virtual float GetResourceAmount_Implementation(FGameplayTag ResourceTag) const override
	{
		++BalanceReads;
		return Balance;
	}

	virtual bool HasInfiniteResource_Implementation(FGameplayTag ResourceTag) const override { return bInfinite; }

	virtual float AddResource_Implementation(FGameplayTag ResourceTag, float Amount) override
	{
		Balance += Amount;
		return Amount;
	}

	virtual bool TryConsumeResourceExact_Implementation(FGameplayTag ResourceTag, float Amount) override
	{
		if (Balance < Amount)
		{
			return false;
		}
		Balance -= Amount;
		return true;
	}

	virtual float TryConsumeResource_Implementation(FGameplayTag ResourceTag, float Amount) override
	{
		const float Taken{ FMath::Min(Amount, Balance) };
		Balance -= Taken;
		return Taken;
	}
};

#pragma once

#include "EquipmentLoadoutTypes.h"
#include "EquipmentResourceTypes.h"
#include "GameFramework/SaveGame.h"
#include "Templates/Function.h"
#include "UObject/Object.h"

#include "EquipmentResourceTestTypes.generated.h"

UCLASS(NotBlueprintable, Hidden)
class UTestEquipmentResourceSaveGame : public USaveGame
{
	GENERATED_BODY()

public:
	UPROPERTY(SaveGame)
	FEquipmentLoadoutSnapshot Snapshot;
};

/** Headless test resource provider implementing IEquipmentResourceProviderInterface. */
UCLASS(NotBlueprintable, Transient, Hidden)
class UTestEquipmentResourceProvider : public UObject, public IEquipmentResourceProviderInterface
{
	GENERATED_BODY()

public:
	TMap<FGameplayTag, float> Balances;
	TSet<FGameplayTag> InfiniteTags;
	bool bRejectExact{};
	bool bRejectPartial{};
	int32 ExactCalls{};
	int32 PartialCalls{};
	TFunction<void()> OnWithdrawal;

	virtual float GetResourceAmount_Implementation(const FGameplayTag ResourceTag) const override
	{
		if (const float* Found = Balances.Find(ResourceTag))
		{
			return *Found;
		}
		return 0.0f;
	}

	virtual bool HasInfiniteResource_Implementation(const FGameplayTag ResourceTag) const override
	{
		return InfiniteTags.Contains(ResourceTag);
	}

	virtual bool TryConsumeResourceExact_Implementation(const FGameplayTag ResourceTag, const float Amount) override
	{
		++ExactCalls;
		if (bRejectExact || Amount <= 0.0f)
		{
			return false;
		}
		if (InfiniteTags.Contains(ResourceTag))
		{
			return true;
		}
		float* Balance{ Balances.Find(ResourceTag) };
		if (!Balance || *Balance < Amount)
		{
			return false;
		}
		*Balance -= Amount;
		return true;
	}

	virtual float TryConsumeResource_Implementation(const FGameplayTag ResourceTag, const float Amount) override
	{
		++PartialCalls;
		if (OnWithdrawal)
		{
			OnWithdrawal();
		}
		if (bRejectPartial || Amount <= 0.0f)
		{
			return 0.0f;
		}
		if (InfiniteTags.Contains(ResourceTag))
		{
			return Amount;
		}
		float* Found = Balances.Find(ResourceTag);
		if (!Found || *Found <= 0.0f)
		{
			return 0.0f;
		}
		const float Consumed = FMath::Min(*Found, Amount);
		*Found -= Consumed;
		return Consumed;
	}

	virtual float AddResource_Implementation(const FGameplayTag ResourceTag, const float Amount) override
	{
		if (Amount <= 0.0f)
		{
			return 0.0f;
		}
		float& Balance = Balances.FindOrAdd(ResourceTag, 0.0f);
		Balance += Amount;
		return Amount;
	}
};

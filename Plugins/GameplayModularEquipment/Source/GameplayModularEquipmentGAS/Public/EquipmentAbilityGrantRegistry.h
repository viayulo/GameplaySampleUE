#pragma once

#include "Containers/Array.h"
#include "GameplayAbilitySpecHandle.h"
#include "Net/Serialization/FastArraySerializer.h"
#include "UObject/Object.h"
#include "UObject/ObjectPtr.h"
#include "EquipmentAbilityGrantRegistry.generated.h"

#define UE_API GAMEPLAYMODULAREQUIPMENTGAS_API

class UAbilitySystemComponent;
class UEquipmentInstance;
class UEquipmentManagerComponent;

USTRUCT()
struct FEquipmentAbilityGrant : public FFastArraySerializerItem
{
	GENERATED_BODY()

	UPROPERTY()
	FGameplayAbilitySpecHandle SpecHandle;
	UPROPERTY()
	TObjectPtr<UAbilitySystemComponent> AbilitySystem{};
	UPROPERTY()
	TObjectPtr<UEquipmentInstance> RootInstance{};
	UPROPERTY()
	int32 NodeSerialId{};
	UPROPERTY()
	int32 ComponentIndex{ INDEX_NONE };
};

USTRUCT()
struct FEquipmentAbilityGrantList : public FFastArraySerializer
{
	GENERATED_BODY()

	UPROPERTY()
	TArray<FEquipmentAbilityGrant> Items;

	bool NetDeltaSerialize(FNetDeltaSerializeInfo& Info)
	{
		return FastArrayDeltaSerialize<FEquipmentAbilityGrant, FEquipmentAbilityGrantList>(Items, Info, *this);
	}
};

template<>
struct TStructOpsTypeTraits<FEquipmentAbilityGrantList> : TStructOpsTypeTraitsBase2<FEquipmentAbilityGrantList>
{
	enum { WithNetDeltaSerializer = true };
};

UCLASS(MinimalAPI)
class UEquipmentAbilityGrantRegistry final : public UObject
{
	GENERATED_BODY()

public:
	[[nodiscard]] virtual bool IsSupportedForNetworking() const override { return true; }
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& Out) const override;
#if UE_WITH_IRIS
	virtual void RegisterReplicationFragments(UE::Net::FFragmentRegistrationContext& Context,
		UE::Net::EFragmentRegistrationFlags Flags) override;
#endif
	[[nodiscard]] static UE_API UEquipmentInstance* ResolveLiveGrantedNode(const UAbilitySystemComponent& ASC,
		FGameplayAbilitySpecHandle Handle, int32* ComponentIndex = nullptr);
	[[nodiscard]] static bool Owns(const UAbilitySystemComponent& ASC, FGameplayAbilitySpecHandle Handle,
		const UEquipmentInstance& Source, int32 ComponentIndex = INDEX_NONE);
	[[nodiscard]] static bool Install(UAbilitySystemComponent& ASC, UEquipmentInstance& Source,
		FGameplayAbilitySpecHandle Handle, int32 ComponentIndex);
	static void Remove(UAbilitySystemComponent& ASC, FGameplayAbilitySpecHandle Handle, UEquipmentManagerComponent* Manager = nullptr);

private:
	[[nodiscard]] static UEquipmentAbilityGrantRegistry* Find(const UEquipmentManagerComponent* Manager);
	[[nodiscard]] const FEquipmentAbilityGrant* Lookup(const UAbilitySystemComponent& ASC, FGameplayAbilitySpecHandle Handle) const;

	UPROPERTY(Replicated)
	FEquipmentAbilityGrantList Grants;
};

#undef UE_API

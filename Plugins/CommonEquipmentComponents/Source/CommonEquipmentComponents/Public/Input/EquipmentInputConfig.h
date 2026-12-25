#pragma once

#include "Engine/DataAsset.h"
#include "GameplayTagContainer.h"

#include "EquipmentInputConfig.generated.h"

#define UE_API COMMONEQUIPMENTCOMPONENTS_API

class UInputAction;
class UInputMappingContext;

/** Pairs one Enhanced Input action with a static physical InputTag emitted to UEquipmentManagerComponent::HandleRawInput. */
USTRUCT(BlueprintType)
struct FEquipmentInputActionMapping
{
	GENERATED_BODY()

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Input")
	TObjectPtr<const UInputAction> InputAction{ nullptr };

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Input", meta = (Categories = "Input"))
	FGameplayTag InputTag;

	/** For continuous actions such as aim, start a fresh route when the previous target leaves the hand.
	 *  The Enhanced Input action must keep firing Triggered while held. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Input")
	bool bReacquireWhileHeld{ false };
};

/**
 * Defines the single common UInputMappingContext and InputAction -> InputTag bindings
 * used by UEquipmentInputBinderComponent without ever swapping mapping contexts for routing.
 */
UCLASS(MinimalAPI, BlueprintType, Const)
class UEquipmentInputConfig : public UDataAsset
{
	GENERATED_BODY()

public:
	/** Single common IMC added when a local player possesses the owning pawn. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Input")
	TObjectPtr<const UInputMappingContext> MappingContext{ nullptr };

	/** Priority passed to UEnhancedInputLocalPlayerSubsystem::AddMappingContext. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Input", meta = (UIMin = "0", UIMax = "10"))
	int32 MappingPriority{ 0 };

	/** Physical InputActions forwarded into UEquipmentManagerComponent::HandleRawInput. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Input")
	TArray<FEquipmentInputActionMapping> InputActions;
};

#undef UE_API

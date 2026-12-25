#pragma once

#include "Components/ActorComponent.h"
#include "Containers/Array.h"
#include "EquipmentTypes.h"
#include "GameplayTagContainer.h"
#include "UObject/WeakObjectPtrTemplates.h"

#include "EquipmentInputBinderComponent.generated.h"

#define UE_API COMMONEQUIPMENTCOMPONENTS_API

class AController;
class APawn;
class UEnhancedInputComponent;
class UEnhancedInputLocalPlayerSubsystem;
class UEquipmentInputConfig;
class UEquipmentManagerComponent;

/**
 * Local-only pawn component that manages the single common equipment UInputMappingContext
 * on possession/unpossession and binds Started/Completed/Canceled to HandleRawInput.
 */
UCLASS(MinimalAPI, ClassGroup = (Equipment), meta = (BlueprintSpawnableComponent))
class UEquipmentInputBinderComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UE_API UEquipmentInputBinderComponent();

	//~ Begin UActorComponent Interface
	UE_API virtual void BeginPlay() override;
	UE_API virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	//~ End UActorComponent Interface

	/** Binds all configured InputActions on the provided UEnhancedInputComponent (safe to call from SetupPlayerInputComponent). */
	UFUNCTION(BlueprintCallable, Category = "Equipment|Input")
	UE_API void BindInputActions(UEnhancedInputComponent* EnhancedInputComponent);

	/** Removes this component's bindings and cancels any presses they still own. */
	UFUNCTION(BlueprintCallable, Category = "Equipment|Input")
	UE_API void UnbindInputActions();

	/** Updates InputConfig at runtime, refreshing the IMC and bindings if currently locally controlled. */
	UFUNCTION(BlueprintCallable, Category = "Equipment|Input")
	UE_API void SetInputConfig(const UEquipmentInputConfig* NewConfig);

	[[nodiscard]] const UEquipmentInputConfig* GetInputConfig() const { return InputConfig.Get(); }

protected:
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Equipment|Input")
	TObjectPtr<const UEquipmentInputConfig> InputConfig{ nullptr };

private:
	UFUNCTION()
	UE_API void HandlePawnControllerChanged(APawn* Pawn, AController* OldController, AController* NewController);

	struct FBoundAction
	{
		FGameplayTag InputTag;
		TWeakObjectPtr<UEquipmentManagerComponent> Manager;
		uint64 PressId{ 0 };

		void Finish(EEquipmentInputEvent Event) const;
	};

	void HandleAction(uint32 Revision, int32 Index, EEquipmentInputEvent Event);
	bool ClearBindings();

	void AddMappingContextForController(const AController* Controller);
	void RemoveMappingContextForController(const AController* Controller);
	[[nodiscard]] static UEnhancedInputLocalPlayerSubsystem* ResolveSubsystem(const AController* Controller);

	TWeakObjectPtr<UEnhancedInputComponent> BoundInputComponent;
	TArray<uint32> BoundHandles;
	TArray<FBoundAction> BoundActions;
	uint32 BindingRevision{ 0 };
	bool bMappingContextAdded{ false };
	TWeakObjectPtr<const AController> MappedController;
};

#undef UE_API

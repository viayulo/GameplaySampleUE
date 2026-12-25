#pragma once

#include "Components/ActorComponent.h"
#include "EquipmentComponent.h"
#include "EquipmentGlobalSystem.h"
#include "EquipmentReloadTypes.h"
#include "Templates/Function.h"

#include "EquipmentReloadInteraction.generated.h"

#define UE_API GAMEPLAYMODULAREQUIPMENT_API

class UEquipmentInstance;

UENUM(BlueprintType)
enum class EEquipmentReloadReceiptResult : uint8 { AcceptedWaiting, Advanced, Denied, Stale };

UENUM(BlueprintType)
enum class EEquipmentReloadDenial : uint8
{
	None, InvalidEntry, RateLimit, Source, Action, TooEarly, Latched, Evidence, Superseded
};

USTRUCT()
struct FEquipmentReloadInteractionRequest
{
	GENERATED_BODY()

	UPROPERTY()
	TObjectPtr<UEquipmentInstance> Root{};

	UPROPERTY()
	FEquipmentReloadEntryKey Entry;

	UPROPERTY()
	FGameplayTag Action;

	UPROPERTY()
	int64 Attempt{};

	UPROPERTY()
	int64 PhysicalId{};
};

USTRUCT(BlueprintType)
struct [[nodiscard("Check the receipt before treating a reload interaction as accepted.")]] FEquipmentReloadReceipt
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Reload")
	FEquipmentReloadEntryKey Entry;

	UPROPERTY(BlueprintReadOnly, Category = "Reload")
	int64 Attempt{};

	UPROPERTY(BlueprintReadOnly, Category = "Reload")
	EEquipmentReloadReceiptResult Result{ EEquipmentReloadReceiptResult::Stale };

	UPROPERTY(BlueprintReadOnly, Category = "Reload")
	EEquipmentReloadDenial Reason{ EEquipmentReloadDenial::InvalidEntry };

	UPROPERTY(BlueprintReadOnly, Category = "Reload")
	int64 Sequence{};

	UPROPERTY(BlueprintReadOnly, Category = "Reload")
	int32 GateRevision{};
};

DECLARE_MULTICAST_DELEGATE_OneParam(FOnEquipmentReloadReceipt, const FEquipmentReloadReceipt&);

USTRUCT(BlueprintType)
struct FEquipmentReloadBinding
{
	GENERATED_BODY()

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Reload", meta = (Categories = "EquipmentAction"))
	FGameplayTag EquipmentActionTag;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Reload", meta = (Categories = "Equipment.Resource"))
	FGameplayTag ResourceIdTag;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Reload", meta = (Categories = "Equipment.Interaction.Reload"))
	FGameplayTag InteractionTag;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Reload")
	bool bLogical{ true };

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Reload")
	bool bPhysical{};

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Reload")
	bool bAuthorityAI{};

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Reload")
	bool bAllowStowed{};

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Reload")
	bool bRootHost{};
};

USTRUCT(BlueprintType, meta = (DisplayName = "Reload Interaction Input"))
struct FEquipmentComponent_ReloadInput : public FEquipmentComponent
{
	GENERATED_BODY()

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Reload")
	TArray<FEquipmentReloadBinding> Bindings;

#if WITH_EDITOR
	UE_API virtual void ValidateComponent(int32 ComponentIndex, FDataValidationContext& Context) const override;
#endif
};

UCLASS(MinimalAPI, Hidden, NotBlueprintable)
class UEquipmentGlobalSystem_ReloadInput : public UEquipmentGlobalSystem
{
	GENERATED_BODY()

public:
	[[nodiscard]] UE_API virtual const UScriptStruct* GetTargetComponentType() const override;
	[[nodiscard]] UE_API virtual EEquipmentActionInputRole GetActionInputRole(const FEquipmentGlobalContext& Context,
		FConstStructView Data, FGameplayTag Action, int32& Priority) const override;
	UE_API virtual void OnActionInput(const FEquipmentGlobalContext& Context, FConstStructView Data,
		FGameplayTag Action, EEquipmentInputEvent Event) const override;
	[[nodiscard]] UE_API static bool Capture(const FEquipmentGlobalContext& Context, FConstStructView Data,
		FGameplayTag Action, FEquipmentReloadEntryKey& Entry, FGameplayTag& Interaction);
};

/** Implemented by an authority-owned adapter. No device runtime is needed in Core. */
UCLASS(Abstract, MinimalAPI)
class UEquipmentReloadPhysicalSource : public UActorComponent
{
	GENERATED_BODY()

public:
	[[nodiscard]] virtual bool Supports(const UEquipmentInstance& Source, FGameplayTag Action) const { return false; }
	virtual void Retire(const FEquipmentReloadEntryKey& Entry) {}
	[[nodiscard]] virtual bool Reserve(const FEquipmentReloadEntryKey& Entry, FGameplayTag Action, int64 Id) { return false; }
	[[nodiscard]] virtual bool StillValid(const FEquipmentReloadEntryKey& Entry, int64 Id) const { return false; }
	virtual void Release(const FEquipmentReloadEntryKey& Entry, int64 Id, bool bAccepted, bool bTransferred) {}
};

/** All callbacks capture weak objects and an activation generation. */
struct FEquipmentReloadDriverHooks
{
	TFunction<bool()> IsCurrent;
	TFunction<void(const FEquipmentReloadStepResult&, double)> Schedule;
	TFunction<void(const FEquipmentReloadStepResult&)> End;
};

#undef UE_API

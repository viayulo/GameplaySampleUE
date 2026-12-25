#pragma once

#include "EquipmentLoadoutProvider.h"

#include "EquipmentLoadoutProvider_SaveGame.generated.h"

#define UE_API COMMONEQUIPMENTCOMPONENTS_API

class USaveGame;

/**
 * Loadout provider backed by UGameplayStatics::AsyncLoadGameFromSlot and IEquipmentLoadoutSaveGameInterface.
 */
UCLASS(MinimalAPI, BlueprintType, EditInlineNew, DefaultToInstanced, meta = (DisplayName = "SaveGame Loadout Provider"))
class UEquipmentLoadoutProvider_SaveGame : public UEquipmentLoadoutProvider
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Loadout|SaveGame")
	FString SlotName{ TEXT("EquipmentLoadout") };

	/** Local player / SaveGame user slot index passed to AsyncLoadGameFromSlot. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Loadout|SaveGame", meta = (ClampMin = "0", UIMin = "0", UIMax = "3"))
	int32 UserIndex{ 0 };

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Loadout|SaveGame")
	FName LoadoutKey{ FName(TEXT("Default")) };

	UE_API virtual void RequestLoadout(UEquipmentManagerComponent& Manager, FOnEquipmentLoadoutResolved Callback) override;

	/**
	 * Captures Manager's current loadout snapshot, writes it to SaveGameObject under InLoadoutKey
	 * via IEquipmentLoadoutSaveGameInterface, and saves the slot to disk (async or sync).
	 */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Equipment|Loadout")
	[[nodiscard]] static UE_API bool SaveLoadout(
		const UEquipmentManagerComponent* Manager,
		USaveGame* SaveGameObject,
		const FString& InSlotName,
		int32 InUserIndex,
		FName InLoadoutKey,
		bool bAsync = true);
};

#undef UE_API

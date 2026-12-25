#include "Loadout/EquipmentLoadoutProvider_SaveGame.h"

#include "CommonEquipmentLog.h"
#include "EquipmentLoadoutTypes.h"
#include "EquipmentManagerComponent.h"
#include "GameFramework/SaveGame.h"
#include "Kismet/GameplayStatics.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(EquipmentLoadoutProvider_SaveGame)

void UEquipmentLoadoutProvider_SaveGame::RequestLoadout(
	UEquipmentManagerComponent& Manager,
	FOnEquipmentLoadoutResolved Callback)
{
	if (SlotName.IsEmpty() || !UGameplayStatics::DoesSaveGameExist(SlotName, UserIndex))
	{
		Callback.ExecuteIfBound(EEquipmentLoadoutResult::NotAvailable, FEquipmentLoadoutSnapshot());
		return;
	}

	const FName RequestedKey = LoadoutKey;
	TWeakObjectPtr<UEquipmentLoadoutProvider_SaveGame> WeakThis(this);

	UGameplayStatics::AsyncLoadGameFromSlot(
		SlotName,
		UserIndex,
		FAsyncLoadGameFromSlotDelegate::CreateLambda(
			[WeakThis, RequestedKey, MovedCallback = MoveTemp(Callback)](
				const FString& LoadedSlotName,
				const int32 LoadedUserIndex,
				USaveGame* LoadedSaveGame)
			{
				if (!LoadedSaveGame)
				{
					UE_LOG(LogCommonEquipment, Warning,
						TEXT("UEquipmentLoadoutProvider_SaveGame: AsyncLoadGameFromSlot failed for slot '%s' (user %d)."),
						*LoadedSlotName,
						LoadedUserIndex);
					MovedCallback.ExecuteIfBound(EEquipmentLoadoutResult::Failed, FEquipmentLoadoutSnapshot());
					return;
				}

				if (!LoadedSaveGame->GetClass()->ImplementsInterface(UEquipmentLoadoutSaveGameInterface::StaticClass()))
				{
					UE_LOG(LogCommonEquipment, Error,
						TEXT("UEquipmentLoadoutProvider_SaveGame: SaveGame '%s' (%s) does not implement IEquipmentLoadoutSaveGameInterface."),
						*LoadedSlotName,
						*LoadedSaveGame->GetClass()->GetName());
					MovedCallback.ExecuteIfBound(EEquipmentLoadoutResult::Failed, FEquipmentLoadoutSnapshot());
					return;
				}

				FEquipmentLoadoutSnapshot Snapshot;
				if (!IEquipmentLoadoutSaveGameInterface::Execute_GetEquipmentLoadout(LoadedSaveGame, RequestedKey, Snapshot))
				{
					MovedCallback.ExecuteIfBound(EEquipmentLoadoutResult::NotAvailable, FEquipmentLoadoutSnapshot());
					return;
				}

				MovedCallback.ExecuteIfBound(EEquipmentLoadoutResult::Provided, Snapshot);
			}));
}

bool UEquipmentLoadoutProvider_SaveGame::SaveLoadout(
	const UEquipmentManagerComponent* Manager,
	USaveGame* SaveGameObject,
	const FString& InSlotName,
	const int32 InUserIndex,
	const FName InLoadoutKey,
	const bool bAsync)
{
	if (!Manager || !SaveGameObject || InSlotName.IsEmpty())
	{
		return false;
	}

	if (!SaveGameObject->GetClass()->ImplementsInterface(UEquipmentLoadoutSaveGameInterface::StaticClass()))
	{
		UE_LOG(LogCommonEquipment, Error,
			TEXT("UEquipmentLoadoutProvider_SaveGame::SaveLoadout: SaveGame '%s' does not implement IEquipmentLoadoutSaveGameInterface."),
			*SaveGameObject->GetClass()->GetName());
		return false;
	}

	const FEquipmentLoadoutSnapshot Snapshot = Manager->CaptureLoadoutSnapshot();
	IEquipmentLoadoutSaveGameInterface::Execute_SetEquipmentLoadout(SaveGameObject, InLoadoutKey, Snapshot);

	if (bAsync)
	{
		UGameplayStatics::AsyncSaveGameToSlot(SaveGameObject, InSlotName, InUserIndex);
		return true;
	}

	return UGameplayStatics::SaveGameToSlot(SaveGameObject, InSlotName, InUserIndex);
}

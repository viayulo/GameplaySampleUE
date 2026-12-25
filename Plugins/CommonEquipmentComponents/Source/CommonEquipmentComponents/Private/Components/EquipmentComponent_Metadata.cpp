#include "Components/EquipmentComponent_Metadata.h"

#include "EquipmentDefinition.h"
#include "EquipmentInstance.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(EquipmentComponent_Metadata)

#if WITH_GAMEPLAY_DEBUGGER
FString FEquipmentComponent_Metadata::GetGameplayDebuggerInfo(const FEquipmentComponentDebugContext& Context) const
{
	const FString NameStr = DisplayName.IsEmpty() ? TEXT("<Empty>") : DisplayName.ToString();
	const FString MakerStr = Manufacturer.IsEmpty() ? TEXT("<None>") : Manufacturer.ToString();
	const FString IconStr = Icon.IsNull() ? TEXT("None") : Icon.ToSoftObjectPath().ToString();
	return FString::Printf(
		TEXT("{grey}Name: {white}%s  {grey}Manufacturer: {white}%s  {grey}Icon: {white}%s"),
		*NameStr,
		*MakerStr,
		*IconStr);
}
#endif

bool UEquipmentMetadataBlueprintLibrary::GetEquipmentMetadataFromDefinition(
	const UEquipmentDefinition* Definition,
	FEquipmentComponent_Metadata& OutMetadata)
{
	if (const FEquipmentComponent_Metadata* Found = Definition ? Definition->FindComponent<FEquipmentComponent_Metadata>() : nullptr)
	{
		OutMetadata = *Found;
		return true;
	}

	OutMetadata = FEquipmentComponent_Metadata();
	return false;
}

bool UEquipmentMetadataBlueprintLibrary::GetEquipmentMetadataFromInstance(
	const UEquipmentInstance* Instance,
	FEquipmentComponent_Metadata& OutMetadata)
{
	return GetEquipmentMetadataFromDefinition(Instance ? Instance->GetDefinition() : nullptr, OutMetadata);
}

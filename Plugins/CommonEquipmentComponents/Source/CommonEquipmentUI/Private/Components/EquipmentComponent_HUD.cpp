#include "Components/EquipmentComponent_HUD.h"

#include "Blueprint/UserWidget.h"
#include "ViewModels/EquipmentHUDViewModel.h"

#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

#include UE_INLINE_GENERATED_CPP_BY_NAME(EquipmentComponent_HUD)

#if WITH_EDITOR
void FEquipmentComponent_HUD::ValidateComponent(
	const int32 ComponentIndex,
	FDataValidationContext& Context) const
{
	if (ReticleWidgetClass.IsNull() && ResourceBarWidgetClass.IsNull())
	{
		Context.AddWarning(FText::Format(
			NSLOCTEXT(
				"CommonEquipmentUI",
				"EquipmentHUDNoWidgets",
				"Component[{0}] (EquipmentHUD): Both ReticleWidgetClass and ResourceBarWidgetClass are unset."),
			FText::AsNumber(ComponentIndex)));
	}
}
#endif

#if WITH_GAMEPLAY_DEBUGGER
FString FEquipmentComponent_HUD::GetGameplayDebuggerInfo(const FEquipmentComponentDebugContext& Context) const
{
	const FComponentLocalState_HUD* LocalState = Context.GetLocalState<FComponentLocalState_HUD>();
	if (!LocalState)
	{
		return TEXT("{red}No local HUD state.");
	}

	return FString::Printf(
		TEXT("{grey}Equipped: {white}%s  {grey}Mounted: {white}%s"),
		LocalState->bIsEquipped ? TEXT("true") : TEXT("false"),
		LocalState->Mount.IsValid() ? TEXT("true") : TEXT("false"));
}
#endif

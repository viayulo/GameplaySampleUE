#pragma once

#include "Blueprint/UserWidget.h"
#include "Math/Vector2D.h"
#include "Styling/SlateBrush.h"
#include "UObject/ObjectMacros.h"
#include "UObject/ObjectPtr.h"
#include "UObject/SoftObjectPtr.h"

#include "EquipmentReticleWidget.generated.h"

#define UE_API COMMONEQUIPMENTUI_API

class UEquipmentHUDViewModel;
class UMaterialInterface;

/** Ready-to-use reticle for a full-player-screen Equipment HUD Slot. */
UCLASS(MinimalAPI, Blueprintable, meta = (DisplayName = "Equipment Reticle"))
class UEquipmentReticleWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	UE_API void SetEquipmentViewModel(UEquipmentHUDViewModel* InViewModel);

	/** Hide the aiming marks and ammo independently of reload progress and confirmed hits. */
	UE_API void SetAimMarksVisible(bool bVisible);

	/** Keeps small projected offsets at the crosshair center. Use the same scale as the HUD's dot size. */
	UFUNCTION(BlueprintPure, Category = "Equipment|UI|Reticle")
	[[nodiscard]] static UE_API FVector2D ResolvePredictedDot(FVector2D Center, FVector2D ProjectedPoint, double HudScale);

protected:
	UE_API virtual void NativeConstruct() override;
	UE_API virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	UE_API virtual int32 NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry,
		const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements,
		int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;

	/** The mounted item’s reticle and resource data. */
	UPROPERTY(Transient, BlueprintReadOnly, Category = "Equipment|Reticle")
	TObjectPtr<UEquipmentHUDViewModel> EquipmentViewModel;

private:
	void RequestReticleMaterial(const TSoftObjectPtr<UMaterialInterface>& Material);
	void SetReticleMaterial(UMaterialInterface* Material);

	bool bShowAimMarks{ true };

	TSoftObjectPtr<UMaterialInterface> RequestedMaterial;
	UPROPERTY(Transient)
	FSlateBrush MaterialBrush;
	FVector2f MaterialSize{ FVector2f::ZeroVector };
	FVector2f MaterialPosition{ FVector2f::ZeroVector };
};

#undef UE_API

#pragma once

#include "Containers/Array.h"
#include "GameFramework/Actor.h"
#include "UObject/ObjectPtr.h"
#include "UObject/WeakObjectPtrTemplates.h"

#include "RangeEquipmentWall.generated.h"

class APawn;
class UBoxComponent;
class UEquipmentDefinition;
class UEquipmentInstance;
class UStaticMeshComponent;
class UTextRenderComponent;

/** The shared display is immutable. Each operator requisitions a fresh instance for their active slot. */
UCLASS()
class ARangeEquipmentWall : public AActor
{
	GENERATED_BODY()

public:
	ARangeEquipmentWall();
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	[[nodiscard]] int32 FindBay(const APawn& Operator) const;
	[[nodiscard]] const UEquipmentDefinition* GetReplacement(const APawn& Operator, int32 Bay,
		const UEquipmentInstance& Current) const;
	void ShowSelection(int32 Bay, const UEquipmentInstance* Current);

private:
	[[nodiscard]] bool CanReach(const APawn& Operator, int32 Bay) const;
	[[nodiscard]] double BayCenter(int32 Bay) const;

	UPROPERTY(VisibleAnywhere, Category = "Range")
	TObjectPtr<UBoxComponent> Collision;

	UPROPERTY(VisibleAnywhere, Category = "Range")
	TObjectPtr<UStaticMeshComponent> Display;

	UPROPERTY(VisibleAnywhere, Category = "Range")
	TObjectPtr<UStaticMeshComponent> Highlight;

	UPROPERTY(VisibleAnywhere, Category = "Range")
	TObjectPtr<UTextRenderComponent> Prompt;

	/** Front view, left to right. Hard references keep each definition and its projectile available on both peers. */
	UPROPERTY(EditInstanceOnly, Category = "Range")
	TArray<TObjectPtr<UEquipmentDefinition>> Weapons;

	int32 HighlightedBay{ INDEX_NONE };
	TWeakObjectPtr<const UEquipmentInstance> HighlightedItem;
};

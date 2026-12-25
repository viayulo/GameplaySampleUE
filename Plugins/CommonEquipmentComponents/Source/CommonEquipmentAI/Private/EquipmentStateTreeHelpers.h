#pragma once

#include "EquipmentInputTypes.h"
#include "EquipmentStateTreeTypes.h"
#include "GameFramework/Controller.h"
#include "GameFramework/Pawn.h"
#include "Templates/SharedPointer.h"
#include "UObject/WeakObjectPtrTemplates.h"

struct FEquipmentResourceQuery;

namespace UE::Equipment::AI
{
	struct [[nodiscard]] FResolvedTarget
	{
		UEquipmentManagerComponent* Manager{};
		UEquipmentInstance* Root{};
		UEquipmentInstance* Source{};
		UEquipmentInstance* Host{};
	};

	FResolvedTarget Resolve(APawn& Pawn, const FEquipmentAITarget& Target);
	[[nodiscard]] bool QueryResource(const FResolvedTarget& Target, FGameplayTag Pool, FEquipmentResourceQuery& Info);
	[[nodiscard]] bool ResolveAim(const FEquipmentAIAimInputs& Inputs, FVector& Point);
	void FinishPress(UEquipmentManagerComponent* Manager, FGameplayTag Tag, uint64& Id, EEquipmentInputEvent Event);
	[[nodiscard]] bool OwnsPress(const UEquipmentManagerComponent* Manager, FGameplayTag Tag, uint64 Id);

	// The notifier retains a weak reference. Explicitly remove it on teardown,
	// including when a component cannot supply its pawn to StateTree::Stop.
	struct FControllerSubscription
	{
		TWeakObjectPtr<AController> Controller;
		FDelegateHandle Handle;

		template<class T>
		void Bind(APawn& Pawn, const TSharedRef<T>& Guard)
		{
			Reset();
			if (AController* Current{ Pawn.GetController() })
			{
				Controller = Current;
				Handle = Current->GetOnNewPawnNotifier().AddLambda(
					[Weak = Guard.ToWeakPtr(), Bound = TWeakObjectPtr<APawn>{ &Pawn }](APawn* NewPawn)
					{
						if (NewPawn && NewPawn == Bound.Get()) { return; }
						if (auto Owner{ Weak.Pin() }) { Owner->OnPossessionLost(); }
					});
			}
		}

		void Reset()
		{
			if (Controller.IsValid()) { Controller->GetOnNewPawnNotifier().Remove(Handle); }
			Controller.Reset();
			Handle.Reset();
		}

		~FControllerSubscription() { Reset(); }
	};
}

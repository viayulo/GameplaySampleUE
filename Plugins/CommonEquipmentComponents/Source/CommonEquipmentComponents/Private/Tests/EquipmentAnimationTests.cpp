#if WITH_DEV_AUTOMATION_TESTS

#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Components/EquipmentComponent_Animation.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "EquipmentAnimationTestTypes.h"
#include "EquipmentGlobalContext.h"
#include "EquipmentGameplayTags.h"
#include "EquipmentInstance.h"
#include "EquipmentManagerComponent.h"
#include "EquipmentReloadBlueprintLibrary.h"
#include "EquipmentSlotTypes.h"
#include "EquipmentTypes.h"
#include "GameFramework/Pawn.h"
#include "Misc/AutomationTest.h"
#include "GlobalSystems/EquipmentGlobalSystem_Animation.h"
#include "StructUtils/StructView.h"
#include "Tests/EquipmentTestAccess.h"
#include "UObject/UObjectGlobals.h"

BEGIN_DEFINE_SPEC(FEquipmentAnimationSpec, "Equipment.Common.Animation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	struct FFixture
	{
		UWorld* World{ UWorld::CreateWorld(EWorldType::Game, false) };
		APawn* Pawn{ World->SpawnActor<APawn>() };
		UEquipmentManagerComponent* Manager{ NewObject<UEquipmentManagerComponent>(Pawn) };
		const UEquipmentGlobalSystem_Animation* GlobalSystem{ GetDefault<UEquipmentGlobalSystem_Animation>() };
		FEquipmentComponent_Animation Config;
		FComponentLocalState_Animation States[2];
		FEquipmentAttachTargetHandle Mounts[2];
		FEquipmentGlobalContext Hands[2]{
			FEquipmentGlobalContext{ *NewObject<UEquipmentInstance>(Manager), Manager },
			FEquipmentGlobalContext{ *NewObject<UEquipmentInstance>(Manager), Manager }
		};

		FFixture()
		{
			Config.DefaultAnimLayerClass = UEquipmentTestLayerGraph::StaticClass();
			Hands[0].ActiveWieldingPoint = EquipmentTags::RejectReason_InvalidSlot;
			Hands[1].ActiveWieldingPoint = EquipmentTags::RejectReason_EmptySlot;
			FEquipmentTestAccess::SetLocal(Hands[0], FStructView::Make(States[0]));
			FEquipmentTestAccess::SetLocal(Hands[1], FStructView::Make(States[1]));
		}

		~FFixture() { World->DestroyWorld(false); }

		UEquipmentTestLayerGraph* SetMesh()
		{
			auto* Mesh{ NewObject<USkeletalMeshComponent>(Pawn) };
			auto* Graph{ NewObject<UEquipmentTestLayerGraph>(Mesh) };
			Mesh->AnimScriptInstance = Graph;
			FEquipmentAttachTarget Target;
			Target.TargetComponent = Mesh;
			for (int32 Index{}; Index < 2; ++Index)
			{
				Manager->UnregisterAttachTarget(Mounts[Index]);
				Mounts[Index] = Manager->RegisterAttachTarget(Hands[Index].ActiveWieldingPoint, Target);
			}
			return Graph;
		}

		void Equip(int32 Hand) { GlobalSystem->OnEquipBegin(Hands[Hand], FConstStructView::Make(Config)); }
		void Stow(int32 Hand)
		{
			GlobalSystem->OnUnequipBegin(Hands[Hand], FConstStructView::Make(Config));
			GlobalSystem->OnUnequipped(Hands[Hand], FConstStructView::Make(Config));
		}
	};
END_DEFINE_SPEC(FEquipmentAnimationSpec)

void FEquipmentAnimationSpec::Define()
{
	It("fits montage sections to the full stage and preserves animation blueprint ownership", [this]()
	{
		using FHelpers = UEquipmentReloadBlueprintLibrary;
		auto* Montage{ NewObject<UAnimMontage>() };
		Montage->SetCompositeLength(4.0f);
		Montage->RateScale = 2.0f;
		FEquipmentReloadEventPayload Payload;
		Payload.bIsReloading = true;
		Payload.EffectiveStageDuration = 0.5f;
		Payload.StageStartProgress = 0.6f;
		TestEqual(TEXT("Scale applied once"), FHelpers::ComputeAnimSequenceReloadPlayRate(Montage, Payload), 4.0f);
		TestEqual(TEXT("Clamp"), FHelpers::ComputeReloadStagePlayRate(6, 0.1f), 10.0f);
		TestEqual(TEXT("Instant"), FHelpers::ComputeReloadStagePlayRate(2, 0), 0.0f);
		TestEqual(TEXT("Missing section"), FHelpers::ComputeMontageSectionReloadPlayRate(Montage, TEXT("Missing"), Payload), 0.0f);
#if WITH_EDITOR
		Montage->AddAnimCompositeSection(TEXT("Open"), 0.0f);
		Montage->AddAnimCompositeSection(TEXT("Insert"), 1.0f);
		Payload.bTimeSatisfied = true;
		Payload.bWaitingForReloadInteraction = true;
		TestTrue(TEXT("Hold waiting pose"), FHelpers::ShouldHoldReloadPose(Payload));
		Payload.bHistorical = true;
		TestFalse(TEXT("Ignore obsolete poses"), FHelpers::ShouldHoldReloadPose(Payload));
		Payload.bHistorical = false;
		TestEqual(TEXT("Waiting graph owns the pose"), FHelpers::ComputeMontageSectionReloadPlayRate(Montage, TEXT("Open"), Payload), 0.0f);
		Payload.bTimeSatisfied = Payload.bWaitingForReloadInteraction = false;
		TestEqual(TEXT("Section length"), FHelpers::ComputeMontageSectionReloadPlayRate(Montage, TEXT("Open"), Payload), 1.0f);
#endif
		auto* Mesh{ NewObject<USkeletalMeshComponent>() };
		TestFalse(TEXT("Preserve graph mode"), FHelpers::PlayReloadStageAnimationOnMesh(Mesh, Montage, Payload));
		Montage->RateScale = -1;
		TestEqual(TEXT("No reverse"), FHelpers::ComputeAnimSequenceReloadPlayRate(Montage, Payload), 0.0f);
		Montage->RateScale = 0;
		TestEqual(TEXT("No zero scale"), FHelpers::ComputeAnimSequenceReloadPlayRate(Montage, Payload), 0.0f);
	});

	It("shares one layer until the last hand leaves in either order, including rollback and repeated teardown", [this]()
	{
		for (int32 First{}; First < 2; ++First)
		{
			FFixture Fixture;
			auto* Graph{ Fixture.SetMesh() };
			Fixture.Equip(0);
			Fixture.Equip(1);
			Fixture.Equip(First);
			TestEqual(TEXT("One link for both hands"), Graph->Links, 1);
			Fixture.Hands[First].Flags = EEquipmentTransitionFlags::Rollback;
			Fixture.Stow(First);
			Fixture.GlobalSystem->OnUnslotted(Fixture.Hands[First], FConstStructView::Make(Fixture.Config));
			TestEqual(TEXT("Other hand still owns the layer"), Graph->Unlinks, 0);
			Fixture.Stow(1 - First);
			TestEqual(TEXT("Last release unlinks once"), Graph->Unlinks, 1);
			Fixture.Equip(First);
			TestEqual(TEXT("A fresh equip links again"), Graph->Links, 2);
			Fixture.Stow(First);
		}
	});

	It("keeps separate layer classes independent on the same graph", [this]()
	{
		FFixture Fixture;
		auto* Graph{ Fixture.SetMesh() };
		Fixture.Config.AnimLayersByWieldingPoint.Add(Fixture.Hands[1].ActiveWieldingPoint, UAnimInstance::StaticClass());
		Fixture.Equip(0);
		Fixture.Equip(1);
		TestEqual(TEXT("One link per class"), Graph->Links, 2);
		Fixture.Stow(1);
		TestEqual(TEXT("First class released immediately"), Graph->Unlinks, 1);
		Fixture.Stow(0);
		TestEqual(TEXT("Both classes released"), Graph->Unlinks, 2);
	});

	It("releases the original graph even when an unequip montage resolves another mesh", [this]()
	{
		FFixture Fixture;
		auto* Original{ Fixture.SetMesh() };
		Fixture.Equip(0);
		auto* Replacement{ Fixture.SetMesh() };
		Fixture.Equip(1);
		Fixture.Config.UnequipMontage = NewObject<UAnimMontage>();
		Fixture.Stow(0);
		TestEqual(TEXT("Original graph released"), Original->Unlinks, 1);
		TestEqual(TEXT("Replacement has its own link"), Replacement->Links, 1);
		TestEqual(TEXT("Replacement untouched by original stow"), Replacement->Unlinks, 0);
		Fixture.Stow(1);
		TestEqual(TEXT("Replacement released by its own hand"), Replacement->Unlinks, 1);
	});
}

#endif

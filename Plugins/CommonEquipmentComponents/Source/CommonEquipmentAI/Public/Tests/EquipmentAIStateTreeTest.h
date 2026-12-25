#pragma once

#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS

#include "AIController.h"
#include "Components/StateTreeAIComponent.h"
#include "Components/StateTreeAIComponentSchema.h"
#include "Components/StateTreeComponent.h"
#include "Components/StateTreeComponentSchema.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "Logging/LogMacros.h"
#include "StateTree.h"
#include "StateTreeCompiler.h"
#include "StateTreeCompilerLog.h"
#include "StateTreeEditorData.h"
#include "StateTreeEditorNode.h"
#include "StateTreeExecutionTypes.h"
#include "StateTreeInstanceData.h"
#include "PropertyBindingPath.h"
#include "StateTreeReference.h"
#include "StructUtils/PropertyBag.h"
#include "StateTreeState.h"
#include "UObject/UnrealType.h"
#include "StateTreeTypes.h"
#include "UObject/UObjectGlobals.h"

namespace UE::Equipment::AI::Tests
{
	// Compiles a transient tree for the actual component schema. No content packages or PIE required.
	struct FTree
	{
		UStateTree* Asset{ NewObject<UStateTree>() };
		UStateTreeEditorData* Data{ NewObject<UStateTreeEditorData>(Asset) };
		UStateTreeState& Root{ Data->AddRootState() };
		UStateTreeComponent* Component;
		AActor* AimTarget{};

		explicit FTree(APawn& Pawn, bool bController = false)
		{
			Asset->EditorData = Data;
			if (bController)
			{
				Data->Schema = NewObject<UStateTreeAIComponentSchema>(Data);
				Component = NewObject<UStateTreeAIComponent>(Pawn.GetController());
			}
			else
			{
				Data->Schema = NewObject<UStateTreeComponentSchema>(Data);
				Component = NewObject<UStateTreeComponent>(&Pawn);
			}
			Root.AddTransition(EStateTreeTransitionTrigger::OnStateSucceeded, EStateTreeTransitionType::Succeeded);
			Root.AddTransition(EStateTreeTransitionTrigger::OnStateFailed, EStateTreeTransitionType::Failed);
		}

		// Simulate the property copy that happens immediately before Tick and ExitState.
		template<class T>
		T* Runtime()
		{
			const auto* Property{ FindFProperty<FStructProperty>(Component->GetClass(), TEXT("InstanceData")) };
			if (!Property) { return nullptr; }
			auto* Storage{ Property->ContainerPtrToValuePtr<FStateTreeInstanceData>(Component) };
			for (int32 Index{}; Index < Storage->Num(); ++Index)
			{
				if (auto* Value{ Storage->GetMutableStruct(Index).GetPtr<T>() }) { return Value; }
			}
			return nullptr;
		}

		void BindTarget(const FStateTreeEditorNode& Node, AActor* Actor)
		{
			// The tree contains a parameter, never a serialized level actor reference.
			AimTarget = Actor;
			const auto* Field{ FindFProperty<FStructProperty>(Data->GetClass(), TEXT("RootParameterPropertyBag")) };
			check(Field);
			auto* Bag{ Field->ContainerPtrToValuePtr<FInstancedPropertyBag>(Data) };
			Bag->AddProperty(TEXT("TargetActor"), EPropertyBagPropertyType::Object, AActor::StaticClass());
			FPropertyBindingPath From, To;
			From.SetStructID(Data->GetRootParametersGuid());
			To.SetStructID(Node.ID);
			From.FromString(TEXT("TargetActor"));
			To.FromString(TEXT("TargetActor"));
			Data->AddPropertyBinding(From, To);
		}

		bool Start()
		{
			FStateTreeCompilerLog Log;
			FStateTreeCompiler Compiler{ Log };
			if (!Compiler.Compile(*Asset))
			{
				Log.DumpToLog(Asset, LogTemp);
				return false;
			}
			Component->SetStartLogicAutomatically(false);
			FStateTreeReference Reference;
			Reference.SetStateTree(Asset);
			if (AimTarget)
			{
				const auto* Desc{ Reference.GetParameters().FindPropertyDescByName(TEXT("TargetActor")) };
				if (!Desc) { return false; }
				Reference.SetPropertyOverridden(Desc->ID, true);
				Reference.GetMutableParameters().SetValueObject(TEXT("TargetActor"), AimTarget);
			}
			Component->SetStateTreeReference(Reference);
			Component->RegisterComponent();
			Component->StartLogic();
			return true;
		}

		EStateTreeRunStatus Tick(float Delta = 0.01f)
		{
			if (Component->GetStateTreeRunStatus() == EStateTreeRunStatus::Running)
			{
				Component->TickComponent(Delta, LEVELTICK_All, &Component->PrimaryComponentTick);
			}
			return Component->GetStateTreeRunStatus();
		}

		void Stop()
		{
			if (Component->IsRunning()) { Component->StopLogic(TEXT("Test complete")); }
		}

		~FTree()
		{
			Stop();
			Component->DestroyComponent();
		}
	};

	struct FTestWorld
	{
		UWorld* World{ UWorld::CreateWorld(EWorldType::Game, false) };
		AAIController* Controller{ World->SpawnActor<AAIController>() };

		~FTestWorld()
		{
			Controller->UnPossess();
			World->DestroyWorld(false);
		}
	};
}

#endif

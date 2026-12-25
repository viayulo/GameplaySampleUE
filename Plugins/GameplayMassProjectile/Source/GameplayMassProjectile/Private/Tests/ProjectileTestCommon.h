#pragma once

#include "Misc/AutomationTest.h"

#if WITH_AUTOMATION_TESTS

#include "Components/BoxComponent.h"
#include "CoreTypes.h"
#include "Engine/EngineBaseTypes.h"
#include "Engine/EngineTypes.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "MassEntityConfigAsset.h"
#include "MassEntityManager.h"
#include "MassEntitySubsystem.h"
#include "Math/Rotator.h"
#include "Math/Vector.h"
#include "ProjectileCoreTrait.h"
#include "ProjectileFragments.h"
#include "ProjectileNetClock.h"
#include "ProjectileWorldSubsystem.h"
#include "Tests/AutomationCommon.h"
#include "UObject/NameTypes.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"

namespace UE::MassProjectile::Tests
{
	/** Every scenario owns a fresh trait, even when repeated in the same editor process. */
	[[nodiscard]] inline UMassEntityConfigAsset* MakeConfigAsset(FName BaseName, const FProjectileCoreConfigSharedFragment& Core,
		const FProjectileNetConfigSharedFragment& Net = {})
	{
		auto* Outer{ GetTransientPackage() };
		const FName Name{ MakeUniqueObjectName(Outer, UMassEntityConfigAsset::StaticClass(), BaseName) };
		auto* Asset{ NewObject<UMassEntityConfigAsset>(Outer, Name, RF_Transient) };
		auto* Trait{ NewObject<UProjectileCoreTrait>(Asset) };
		Trait->CoreConfig = Core;
		Trait->NetConfig = Net;
		Asset->GetMutableConfig().AddTrait(*Trait);
		return Asset;
	}

	class FMockNetClock final : public IProjectileNetClock
	{
	public:
		double CurrentServerTime{1.0};
		float PlayerRttSeconds{0.0f};

		virtual double GetServerTimeSeconds(const UWorld* World) const override { return CurrentServerTime; }
		virtual float GetPlayerRttSeconds(const APlayerController* PC) const override { return PlayerRttSeconds; }
	};

	struct [[nodiscard]] FScopedTestWorld
	{
		FTestWorldWrapper Wrapper;
		UWorld* World{nullptr};
		UProjectileWorldSubsystem* Subsystem{nullptr};
		FMassEntityManager* EntityManager{nullptr};

		[[nodiscard]] bool Init(ENetMode InNetMode = NM_Standalone)
		{
			if (!Wrapper.CreateTestWorld(EWorldType::Game) || !Wrapper.BeginPlayInTestWorld())
			{
				return false;
			}

			World = Wrapper.GetTestWorld();
			if (!World)
			{
				return false;
			}

			Subsystem = World->GetSubsystem<UProjectileWorldSubsystem>();
			UMassEntitySubsystem* MassEntitySubsystem = World->GetSubsystem<UMassEntitySubsystem>();
			EntityManager = MassEntitySubsystem ? &MassEntitySubsystem->GetMutableEntityManager() : nullptr;
			if (Subsystem && InNetMode != NM_Standalone)
			{
				Subsystem->SetNetModeOverrideForTests(InNetMode);
			}
			return Subsystem != nullptr && EntityManager != nullptr;
		}

		~FScopedTestWorld()
		{
			// The wrapper ends play and destroys the world after the test overrides are gone.
			if (Subsystem)
			{
				Subsystem->SetNetClock(nullptr);
				Subsystem->SetNetTransportOverrideForTests(nullptr);
				Subsystem->ClearNetModeOverrideForTests();
				Subsystem->ClearLocalOwnerPlayerIndexOverrideForTests();
				Subsystem->SetSimulateDedicatedServerForTests(false);
			}
		}

		bool Tick(float DeltaTime = 1.0f / 60.0f)
		{
			const bool bOk = Wrapper.TickTestWorld(DeltaTime);
			if (bOk && Subsystem && EntityManager && Subsystem->IsNetworkedWorld() && World && World->GetNetMode() == NM_Standalone)
			{
				if (Subsystem->IsAuthoritativeWorld())
				{
					Subsystem->RecordLagCompFrame();
				}
				Subsystem->FlushNetworkSend(*EntityManager, DeltaTime);
			}
			return bOk;
		}

		AActor* SpawnBlockingBox(const FVector& Location, const FVector& BoxExtent)
		{
			FActorSpawnParameters SpawnParams;
			SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			AActor* BoxActor = World->SpawnActor<AActor>(AActor::StaticClass(), Location, FRotator::ZeroRotator, SpawnParams);
			if (!BoxActor)
			{
				return nullptr;
			}

			UBoxComponent* BoxComp = NewObject<UBoxComponent>(BoxActor, TEXT("BlockingBox"));
			BoxComp->SetBoxExtent(BoxExtent, false);
			BoxComp->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
			BoxComp->SetCollisionObjectType(ECC_WorldStatic);
			BoxComp->SetCollisionResponseToAllChannels(ECR_Block);
			BoxActor->SetRootComponent(BoxComp);
			BoxComp->SetWorldLocation(Location);
			BoxComp->RegisterComponent();
			return BoxActor;
		}
	};
}

#endif // WITH_AUTOMATION_TESTS

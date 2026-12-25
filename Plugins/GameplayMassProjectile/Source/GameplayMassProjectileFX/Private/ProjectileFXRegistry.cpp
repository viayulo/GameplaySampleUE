#include "ProjectileFXRegistry.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SceneComponent.h"
#include "Engine/CollisionProfile.h"
#include "Engine/Engine.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "Logging/StructuredLog.h"
#include "Materials/MaterialInterface.h"
#include "Math/Rotator.h"
#include "Misc/App.h"
#include "NiagaraActor.h"
#include "NiagaraComponent.h"
#include "NiagaraComponentPoolMethodEnum.h"
#include "NiagaraDataChannel.h"
#include "NiagaraDataChannelAsset.h"
#include "NiagaraDataChannel_Global.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "ProjectileLog.h"
#include "ProjectileWorldSubsystem.h"
#include "Stats/Stats.h"
#include "UObject/Object.h"

void UProjectileFXRegistry::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	if (UProjectileWorldSubsystem* ProjSubsystem = Collection.InitializeDependency<UProjectileWorldSubsystem>())
	{
		OnEntitiesDestroyedHandle = ProjSubsystem->OnEntitiesDestroyedInFunnel.AddUObject(
			this,
			&UProjectileFXRegistry::ReleaseISMInstances);
	}
}

void UProjectileFXRegistry::Deinitialize()
{
	if (const UWorld* World = GetWorld())
	{
		if (UProjectileWorldSubsystem* ProjSubsystem = World->GetSubsystem<UProjectileWorldSubsystem>())
		{
			ProjSubsystem->OnEntitiesDestroyedInFunnel.Remove(OnEntitiesDestroyedHandle);
		}
	}
	OnEntitiesDestroyedHandle.Reset();

	for (const auto& Pair : GlobalSystemComponents)
	{
		if (IsValid(Pair.Value))
		{
			Pair.Value->DestroyComponent();
		}
	}
	GlobalSystemComponents.Reset();
	Channels.Reset();
	AssetPathToChannelIndex.Reset();
	AssetObjToChannelIndex.Reset();
	KeepAliveChannelAssets.Reset();
	EntityToISMInstance.Reset();
	ISMPools.Reset();
	KeepAliveISMComponents.Reset();

	if (IsValid(ISMHostActor))
	{
		const UWorld* World = GetWorld();
		if (World && !World->bIsTearingDown && GEngine && GEngine->GetWorldContextFromWorld(World))
		{
			ISMHostActor->Destroy();
		}
	}
	ISMHostActor = nullptr;
	SET_DWORD_STAT(STAT_MassProjectile_ISMInstances, 0);

	Super::Deinitialize();
}

uint16 UProjectileFXRegistry::RegisterChannel(
	const TSoftObjectPtr<UNiagaraDataChannelAsset>& AssetRef,
	EProjectileNDCChannelKind Kind,
	int32 MaxEntriesPerFrame)
{
	check(IsInGameThread());

	if (AssetRef.IsNull())
	{
		return InvalidChannelIndex;
	}

	const FSoftObjectPath AssetPath = AssetRef.ToSoftObjectPath();
	UNiagaraDataChannelAsset* Asset = AssetRef.Get();
	if (!Asset && AssetPath.IsValid())
	{
		Asset = AssetRef.LoadSynchronous();
	}

	if (!Asset || !Asset->Get())
	{
		UE_LOG(LogMassProjectile, Warning, TEXT("UProjectileFXRegistry::RegisterChannel failed to resolve NDC asset '%s'."), *AssetPath.ToString());
		return InvalidChannelIndex;
	}

	return RegisterResolvedAsset(Asset, AssetPath, Kind, MaxEntriesPerFrame);
}

uint16 UProjectileFXRegistry::RegisterResolvedAsset(
	UNiagaraDataChannelAsset* Asset,
	const FSoftObjectPath& AssetPath,
	EProjectileNDCChannelKind Kind,
	int32 MaxEntriesPerFrame)
{
	const uint8 KindKey = static_cast<uint8>(Kind);
	const TPair<TObjectKey<UNiagaraDataChannelAsset>, uint8> ObjKey(TObjectKey<UNiagaraDataChannelAsset>(Asset), KindKey);
	if (const uint16* ExistingIdx = AssetObjToChannelIndex.Find(ObjKey))
	{
		if (MaxEntriesPerFrame > 0)
		{
			SetChannelMaxEntriesPerFrame(*ExistingIdx, MaxEntriesPerFrame);
		}
		return *ExistingIdx;
	}

	if (AssetPath.IsValid())
	{
		const TPair<FSoftObjectPath, uint8> PathKey(AssetPath, KindKey);
		if (const uint16* ExistingByPath = AssetPathToChannelIndex.Find(PathKey))
		{
			AssetObjToChannelIndex.Add(ObjKey, *ExistingByPath);
			if (MaxEntriesPerFrame > 0)
			{
				SetChannelMaxEntriesPerFrame(*ExistingByPath, MaxEntriesPerFrame);
			}
			return *ExistingByPath;
		}
	}

	if (Channels.Num() >= InvalidChannelIndex)
	{
		UE_LOG(LogMassProjectile, Error, TEXT("UProjectileFXRegistry reached max channel capacity (%u)."), InvalidChannelIndex);
		return InvalidChannelIndex;
	}

	const uint16 NewIndex = static_cast<uint16>(Channels.Num());
	Channels.Add(new FProjectileRegisteredNDCChannel{});
	FProjectileRegisteredNDCChannel& NewChannel{Channels[NewIndex]};
	NewChannel.Kind = Kind;
	NewChannel.AssetPath = AssetPath;
	NewChannel.ChannelAsset = Asset;
	NewChannel.MaxEntriesPerFrame = FMath::Max(0, MaxEntriesPerFrame);

	if (const UNiagaraDataChannel* NDC = Asset->Get())
	{
		switch (Kind)
		{
		case EProjectileNDCChannelKind::Impact:
			NewChannel.ImpactWriter.Init(NDC);
			break;
		case EProjectileNDCChannelKind::Trail:
			NewChannel.TrailWriter.Init(NDC);
			break;
		case EProjectileNDCChannelKind::Body:
			NewChannel.BodyWriter.Init(NDC);
			break;
		}
	}

	KeepAliveChannelAssets.AddUnique(Asset);
	AssetObjToChannelIndex.Add(ObjKey, NewIndex);
	if (AssetPath.IsValid())
	{
		AssetPathToChannelIndex.Add(TPair<FSoftObjectPath, uint8>(AssetPath, KindKey), NewIndex);
	}

	return NewIndex;
}

void UProjectileFXRegistry::RegisterGlobalSystem(uint16 ChannelIndex, const TSoftObjectPtr<UNiagaraSystem>& SystemRef)
{
	check(IsInGameThread());
	if (SystemRef.IsNull() || !FApp::CanEverRender())
	{
		return;
	}

	FProjectileRegisteredNDCChannel* Channel{GetMutableChannel(ChannelIndex)};
	const UNiagaraDataChannelAsset* Asset{Channel ? Channel->ChannelAsset.Get() : nullptr};
	if (!Asset || !Asset->Get() || !Asset->Get()->IsA<UNiagaraDataChannel_Global>()
		|| Channel->Kind == EProjectileNDCChannelKind::Impact)
	{
		return;
	}

	const UWorld* World{GetWorld()};
	const auto* Subsystem{UWorld::GetSubsystem<UProjectileWorldSubsystem>(World)};
	if (!Subsystem || Subsystem->IsFXDisabledForWorld() || !World->IsGameWorld() || World->bIsTearingDown)
	{
		return;
	}

	// Resolve alongside the NDC asset so the per-frame flush never has to load a system.
	UNiagaraSystem* System{SystemRef.LoadSynchronous()};
	if (!System)
	{
		UE_LOGFMT(LogMassProjectile, Warning, "Failed to load Niagara system {System} for Global NDC {Channel}.",
			SystemRef.ToString(), Asset->GetPathName());
		return;
	}
	if (System->GetNumEmitters() == 0)
	{
		UE_LOGFMT(LogMassProjectile, Warning, "Niagara system {System} for Global NDC {Channel} has no emitters.",
			System->GetPathName(), Asset->GetPathName());
		return;
	}
	if (const UNiagaraSystem* Existing{Channel->GlobalSystem.Get()}; Existing && Existing != System)
	{
		UE_LOGFMT(LogMassProjectile, Warning, "Global NDC {Channel} already uses {Existing}. Ignoring conflicting system {System}.",
			Asset->GetPathName(), Existing->GetPathName(), System->GetPathName());
		return;
	}

	Channel->GlobalSystem = System;
	GlobalSystemComponents.FindOrAdd(System);
}

void UProjectileFXRegistry::EnsureGlobalSystem(uint16 ChannelIndex)
{
	check(IsInGameThread());
	FProjectileRegisteredNDCChannel* Channel{GetMutableChannel(ChannelIndex)};
	UNiagaraSystem* System{Channel ? Channel->GlobalSystem.Get() : nullptr};
	UWorld* World{GetWorld()};
	if (!System || !World || World->bIsTearingDown)
	{
		return;
	}

	UNiagaraComponent* Component{GlobalSystemComponents.FindRef(System)};
	if (!IsValid(Component))
	{
		// Respect existing level actors without holding them alive across level streaming.
		const auto IsReading = [System](const UNiagaraComponent* Candidate)
		{
			return IsValid(Candidate) && Candidate->IsRegistered() && Candidate->IsActive() && Candidate->GetAsset() == System;
		};
		if (IsReading(Channel->PlacedGlobalComponent.Get()))
		{
			return;
		}
		for (TActorIterator<ANiagaraActor> It{World}; It; ++It)
		{
			if (UNiagaraComponent* Placed{It->GetNiagaraComponent()}; IsReading(Placed))
			{
				Channel->PlacedGlobalComponent = Placed;
				return;
			}
		}

		Component = UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, System, FVector::ZeroVector,
			FRotator::ZeroRotator, FVector::OneVector, /*bAutoDestroy=*/false, /*bAutoActivate=*/false,
			ENCPoolMethod::None, /*bPreCullCheck=*/false);
		if (!Component)
		{
			return;
		}
		GlobalSystemComponents.Add(System, Component);
		// Distance from the world origin says nothing about the positions in a Global NDC.
		Component->SetAllowScalability(false);
	}

	if (!Component->IsActive())
	{
		Component->Activate();
	}
}

void UProjectileFXRegistry::SetChannelMaxEntriesPerFrame(uint16 ChannelIndex, int32 MaxEntriesPerFrame)
{
	check(IsInGameThread());
	if (Channels.IsValidIndex(static_cast<int32>(ChannelIndex)))
	{
		Channels[static_cast<int32>(ChannelIndex)].MaxEntriesPerFrame = FMath::Max(0, MaxEntriesPerFrame);
	}
}

void UProjectileFXRegistry::ResetFrameStats()
{
	check(IsInGameThread());
	for (FProjectileRegisteredNDCChannel& Channel : Channels)
	{
		Channel.FrameStats = FProjectileNDCChannelFrameStats{};
	}
	LastNDCFlushMs = 0.0;
}

void UProjectileFXRegistry::RecordChannelFlushStats(uint16 ChannelIndex, int32 NumWriteCalls, int32 NumWritten, int32 NumDropped)
{
	check(IsInGameThread());
	if (Channels.IsValidIndex(static_cast<int32>(ChannelIndex)))
	{
		FProjectileNDCChannelFrameStats& Stats = Channels[static_cast<int32>(ChannelIndex)].FrameStats;
		Stats.WriteCallsThisFrame += NumWriteCalls;
		Stats.EntriesWrittenThisFrame += NumWritten;
		Stats.EntriesDroppedThisFrame += NumDropped;
	}
}

FProjectileRegisteredNDCChannel* UProjectileFXRegistry::GetMutableChannel(uint16 ChannelIndex)
{
	check(IsInGameThread());
	const int32 Index = static_cast<int32>(ChannelIndex);
	return Channels.IsValidIndex(Index) ? &Channels[Index] : nullptr;
}

const FProjectileRegisteredNDCChannel* UProjectileFXRegistry::GetChannel(uint16 ChannelIndex) const
{
	check(IsInGameThread());
	const int32 Index = static_cast<int32>(ChannelIndex);
	return Channels.IsValidIndex(Index) ? &Channels[Index] : nullptr;
}

FProjectileNDCChannelFrameStats UProjectileFXRegistry::GetChannelStats(uint16 ChannelIndex) const
{
	check(IsInGameThread());
	const int32 Index = static_cast<int32>(ChannelIndex);
	return Channels.IsValidIndex(Index) ? Channels[Index].FrameStats : FProjectileNDCChannelFrameStats{};
}

void UProjectileFXRegistry::EnsureISMHostActor()
{
	if (IsValid(ISMHostActor))
	{
		return;
	}

	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	FActorSpawnParameters Params;
	Params.Name = TEXT("ProjectileFXISMHost");
	Params.NameMode = FActorSpawnParameters::ESpawnActorNameMode::Requested;
	Params.ObjectFlags = RF_Transient;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	ISMHostActor = World->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, Params);
	if (ISMHostActor)
	{
		USceneComponent* Root = NewObject<USceneComponent>(ISMHostActor, TEXT("Root"));
		if (Root)
		{
			ISMHostActor->SetRootComponent(Root);
			Root->RegisterComponent();
		}
		ISMHostActor->SetActorEnableCollision(false);
	}
}

UInstancedStaticMeshComponent* UProjectileFXRegistry::GetOrCreateISMComponent(
	UStaticMesh* Mesh,
	TConstArrayView<UMaterialInterface*> Materials,
	const FProjectileISMPoolKey& Key)
{
	check(IsInGameThread());
	if (!Mesh)
	{
		return nullptr;
	}

	if (const TWeakObjectPtr<UInstancedStaticMeshComponent>* Found = ISMPools.Find(Key))
	{
		if (UInstancedStaticMeshComponent* Existing = Found->Get())
		{
			return Existing;
		}
	}

	EnsureISMHostActor();
	if (!ISMHostActor)
	{
		return nullptr;
	}

	UInstancedStaticMeshComponent* NewISM = NewObject<UInstancedStaticMeshComponent>(ISMHostActor);
	if (!NewISM)
	{
		return nullptr;
	}

	NewISM->SetStaticMesh(Mesh);
	for (int32 MatIdx = 0; MatIdx < Materials.Num(); ++MatIdx)
	{
		if (Materials[MatIdx])
		{
			NewISM->SetMaterial(MatIdx, Materials[MatIdx]);
		}
	}

	NewISM->SetCollisionProfileName(UCollisionProfile::NoCollision_ProfileName);
	NewISM->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	NewISM->SetGenerateOverlapEvents(false);
	NewISM->SetCanEverAffectNavigation(false);
	NewISM->SetCastShadow(false);
	NewISM->SetHasPerInstancePrevTransforms(true);
	NewISM->SetUseConservativeBounds(true);

	NewISM->SetupAttachment(ISMHostActor->GetRootComponent());
	NewISM->RegisterComponent();

	ISMPools.Add(Key, NewISM);
	KeepAliveISMComponents.Add(NewISM);
	return NewISM;
}

bool UProjectileFXRegistry::FindISMInstance(
	FMassEntityHandle Entity,
	FProjectileISMPoolKey& OutKey,
	FPrimitiveInstanceId& OutInstanceId) const
{
	check(IsInGameThread());
	if (const FISMInstanceBinding* Binding = EntityToISMInstance.Find(Entity))
	{
		OutKey = Binding->Key;
		OutInstanceId = Binding->InstanceId;
		return true;
	}
	return false;
}

void UProjectileFXRegistry::RegisterISMInstance(
	FMassEntityHandle Entity,
	const FProjectileISMPoolKey& Key,
	FPrimitiveInstanceId InstanceId)
{
	check(IsInGameThread());
	FISMInstanceBinding& Binding = EntityToISMInstance.FindOrAdd(Entity);
	Binding.Key = Key;
	Binding.InstanceId = InstanceId;
	SET_DWORD_STAT(STAT_MassProjectile_ISMInstances, EntityToISMInstance.Num());
}

void UProjectileFXRegistry::ReleaseISMInstances(TConstArrayView<FMassEntityHandle> DestroyedEntities)
{
	check(IsInGameThread());
	if (DestroyedEntities.IsEmpty() || EntityToISMInstance.IsEmpty())
	{
		return;
	}

	TMap<FProjectileISMPoolKey, TArray<FPrimitiveInstanceId>> RemovalsByPool;
	for (const FMassEntityHandle Entity : DestroyedEntities)
	{
		FISMInstanceBinding Binding;
		if (EntityToISMInstance.RemoveAndCopyValue(Entity, Binding))
		{
			RemovalsByPool.FindOrAdd(Binding.Key).Add(Binding.InstanceId);
		}
	}

	for (const TPair<FProjectileISMPoolKey, TArray<FPrimitiveInstanceId>>& Pair : RemovalsByPool)
	{
		if (const TWeakObjectPtr<UInstancedStaticMeshComponent>* FoundISM = ISMPools.Find(Pair.Key))
		{
			if (UInstancedStaticMeshComponent* ISM = FoundISM->Get())
			{
				ISM->RemoveInstancesById(Pair.Value, false);
			}
		}
	}

	SET_DWORD_STAT(STAT_MassProjectile_ISMInstances, EntityToISMInstance.Num());
}

UInstancedStaticMeshComponent* UProjectileFXRegistry::FindISMComponentForMesh(const UStaticMesh* Mesh) const
{
	check(IsInGameThread());
	if (!Mesh)
	{
		return nullptr;
	}

	const TObjectKey<UStaticMesh> TargetKey(Mesh);
	for (const TPair<FProjectileISMPoolKey, TWeakObjectPtr<UInstancedStaticMeshComponent>>& Pair : ISMPools)
	{
		if (Pair.Key.MeshKey == TargetKey)
		{
			return Pair.Value.Get();
		}
	}
	return nullptr;
}

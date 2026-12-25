#include "ProjectileGASBridgeSubsystem.h"
#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "ActiveGameplayEffectHandle.h"
#include "Containers/Map.h"
#include "Containers/ContainerAllocationPolicies.h"
#include "Containers/Set.h"
#include "Engine/HitResult.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameplayCueManager.h"
#include "GameplayEffect.h"
#include "MassEntityConfigAsset.h"
#include "MassEntityManager.h"
#include "MassEntitySubsystem.h"
#include "Math/UnrealMathUtility.h"
#include "Math/Vector.h"
#include "PhysicalMaterials/PhysicalMaterial.h"
#include "ProjectileAreaEffect.h"
#include "ProjectileAreaGASComponent.h"
#include "ProjectileGASEffectTrait.h"
#include "ProjectileGASLog.h"
#include "ProjectileGASTags.h"
#include "ProjectileGASTypes.h"
#include "ProjectileInterfaces.h"
#include "ProjectileWorldSubsystem.h"
#include "StructUtils/InstancedStruct.h"
#include "Subsystems/SubsystemCollection.h"
#include "Templates/Casts.h"
#include "Templates/Function.h"
#include "Templates/SharedPointer.h"
#include "Templates/SubclassOf.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/Object.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/WeakObjectPtr.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ProjectileAreaGASComponent)

namespace UE::MassProjectile::GASPrivate
{
	static void EnsureGlobalAbilityDataInitialized()
	{
		UAbilitySystemGlobals& Globals = UAbilitySystemGlobals::Get();
		if (!Globals.IsAbilitySystemGlobalsInitialized())
		{
			Globals.InitGlobalData();
		}
	}

	[[nodiscard]] static TSharedPtr<FGameplayEffectSpec> BuildFallbackSpec(
		TSubclassOf<UGameplayEffect> EffectClass,
		float Level,
		AActor* InstigatorActor,
		AActor* CauserActor,
		UObject* SourceObj)
	{
		if (!EffectClass)
		{
			return nullptr;
		}

		const UGameplayEffect* EffectCDO = EffectClass->GetDefaultObject<UGameplayEffect>();
		if (!EffectCDO)
		{
			return nullptr;
		}

		EnsureGlobalAbilityDataInitialized();

		UAbilitySystemComponent* SourceASC = InstigatorActor
			? UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(InstigatorActor)
			: nullptr;

		if (SourceASC)
		{
			FGameplayEffectContextHandle Context = SourceASC->MakeEffectContext();
			if (CauserActor && Context.GetEffectCauser() == nullptr)
			{
				Context.AddInstigator(InstigatorActor, CauserActor);
			}
			if (SourceObj)
			{
				Context.AddSourceObject(SourceObj);
			}
			FGameplayEffectSpecHandle SpecHandle = SourceASC->MakeOutgoingSpec(EffectClass, Level, Context);
			return SpecHandle.Data;
		}

		FGameplayEffectContextHandle Context(UAbilitySystemGlobals::Get().AllocGameplayEffectContext());
		if (InstigatorActor || CauserActor)
		{
			Context.AddInstigator(InstigatorActor, CauserActor);
		}
		if (SourceObj)
		{
			Context.AddSourceObject(SourceObj);
		}

		return MakeShared<FGameplayEffectSpec>(EffectCDO, Context, Level);
	}

	static FActiveGameplayEffectHandle ApplyClonedSpecToTarget(
		const FGameplayEffectSpec& TemplateSpec,
		UAbilitySystemComponent& TargetASC,
		const FHitResult& HitResult,
		bool bAddOrigin,
		const FVector& Origin,
		AActor* InstigatorActor,
		AActor* CauserActor,
		UObject* SourceObj,
		TFunctionRef<void(FGameplayEffectSpec&)> ConfigureSetByCaller)
	{
		EnsureGlobalAbilityDataInitialized();

		TSharedPtr<FGameplayEffectSpec> ClonedSpec = MakeShared<FGameplayEffectSpec>(TemplateSpec);
		FGameplayEffectContextHandle ClonedContext = ClonedSpec->GetContext().IsValid()
			? ClonedSpec->GetContext().Duplicate()
			: FGameplayEffectContextHandle(UAbilitySystemGlobals::Get().AllocGameplayEffectContext());

		ClonedContext.AddHitResult(HitResult, /*bReset=*/true);
		if (bAddOrigin)
		{
			ClonedContext.AddOrigin(Origin);
		}
		if ((InstigatorActor || CauserActor) && ClonedContext.GetInstigator() == nullptr && ClonedContext.GetEffectCauser() == nullptr)
		{
			ClonedContext.AddInstigator(InstigatorActor, CauserActor);
		}
		if (SourceObj && ClonedContext.GetSourceObject() == nullptr)
		{
			ClonedContext.AddSourceObject(SourceObj);
		}

		ClonedSpec->SetContext(ClonedContext, /*bSkipRecaptureSourceActorTags=*/true);
		ConfigureSetByCaller(*ClonedSpec);

		return TargetASC.ApplyGameplayEffectSpecToSelf(*ClonedSpec);
	}
}

void UProjectileGASBridgeSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	UProjectileWorldSubsystem* ProjectileSubsystem = Collection.InitializeDependency<UProjectileWorldSubsystem>();
	if (!ProjectileSubsystem)
	{
		ProjectileSubsystem = GetWorld() ? GetWorld()->GetSubsystem<UProjectileWorldSubsystem>() : nullptr;
	}

	CachedProjectileSubsystem = ProjectileSubsystem;
	if (ProjectileSubsystem)
	{
		ProjectileSubsystem->OnBuildServerPayload.AddUObject(this, &UProjectileGASBridgeSubsystem::BuildServerPayload);
		ProjectileSubsystem->OnProjectileAreaCreated.AddUObject(this, &UProjectileGASBridgeSubsystem::HandleAreaCreated);
		ImpactsBatchHandle = ProjectileSubsystem->OnProjectileImpactsBatch.AddUObject(
			this,
			&UProjectileGASBridgeSubsystem::HandleImpactsBatch);
		DetonationsBatchHandle = ProjectileSubsystem->OnProjectileDetonationsBatch.AddUObject(
			this,
			&UProjectileGASBridgeSubsystem::HandleDetonationsBatch);
	}
}

void UProjectileGASBridgeSubsystem::Deinitialize()
{
	if (UProjectileWorldSubsystem* ProjectileSubsystem = CachedProjectileSubsystem.Get())
	{
		ProjectileSubsystem->OnBuildServerPayload.RemoveAll(this);
		ProjectileSubsystem->OnProjectileAreaCreated.RemoveAll(this);
		if (ImpactsBatchHandle.IsValid())
		{
			ProjectileSubsystem->OnProjectileImpactsBatch.Remove(ImpactsBatchHandle);
		}
		if (DetonationsBatchHandle.IsValid())
		{
			ProjectileSubsystem->OnProjectileDetonationsBatch.Remove(DetonationsBatchHandle);
		}
	}

	ServerPayloadBuilder.Unbind();
	ImpactsBatchHandle.Reset();
	DetonationsBatchHandle.Reset();
	CachedProjectileSubsystem.Reset();
	TargetFilter.Reset();
	ExecutedCueHistory.Reset();
	ExecutedCueCountForTests = 0;

	Super::Deinitialize();
}

void UProjectileGASBridgeSubsystem::HandleAreaCreated(AProjectileAreaEffect& Area, FMassEntityHandle Entity)
{
	const auto& Source{ Area.GetAreaSource() };
	const auto* Payload{ ResolvePayload(&Source.CustomPayload) };
	const auto* Entities{ GetWorld()->GetSubsystem<UMassEntitySubsystem>() };
	const auto* Config{ ResolveEffectConfig(Entities ? &Entities->GetEntityManager() : nullptr, Entity) };
	if (!Config && Source.Config)
	{
		const auto* Trait{ Cast<UProjectileGASEffectTrait>(Source.Config->FindTrait(UProjectileGASEffectTrait::StaticClass())) };
		if (Trait) Config = &Trait->EffectConfig;
	}
	if (!Config && !Payload) return;
	const auto ResolveAreaSpec = [&](const FGameplayEffectSpecHandle FProjectileGASPayload::* Spec,
		const TSubclassOf<UGameplayEffect> FProjectileGASEffectConfigSharedFragment::* Effect)
	{
		if (Payload && (Payload->*Spec).IsValid()) return Payload->*Spec;
		FGameplayEffectSpecHandle Result;
		if (Config && Config->*Effect)
		{
			auto* Object{ Source.GetNetworkSourceObject() };
			Result.Data = UE::MassProjectile::GASPrivate::BuildFallbackSpec(Config->*Effect, Config->EffectLevel,
				Source.Instigator.Get(), Cast<AActor>(Object), Object);
		}
		return Result;
	};
	auto Enter{ ResolveAreaSpec(&FProjectileGASPayload::AreaEnterSpec, &FProjectileGASEffectConfigSharedFragment::AreaEnterEffectClass) };
	auto Pulse{ ResolveAreaSpec(&FProjectileGASPayload::AreaPulseSpec, &FProjectileGASEffectConfigSharedFragment::AreaPulseEffectClass) };
	auto Exit{ ResolveAreaSpec(&FProjectileGASPayload::AreaExitSpec, &FProjectileGASEffectConfigSharedFragment::AreaExitEffectClass) };
	if (!Enter.IsValid() && !Pulse.IsValid() && !Exit.IsValid()) return;
	auto* Binding{ NewObject<UProjectileAreaGASComponent>(&Area) };
	Binding->Bridge = this;
	Binding->Enter = MoveTemp(Enter);
	Binding->Pulse = MoveTemp(Pulse);
	Binding->Exit = MoveTemp(Exit);
	if (Payload) Binding->MagnitudeTag = Payload->AreaMagnitudeTag;
	Binding->RegisterComponent();
	Area.OnAreaScan.AddUObject(Binding, &UProjectileAreaGASComponent::Scan);
}

FActiveGameplayEffectHandle UProjectileAreaGASComponent::Apply(UAbilitySystemComponent& ASC,
	const FGameplayEffectSpecHandle& Spec, const FProjectileAreaContact& Contact, bool bScalePulse)
{
	const auto* Area{ GetOwner<AProjectileAreaEffect>() };
	if (!Area || !Spec.IsValid()) return {};
	const auto& Source{ Area->GetAreaSource() };
	auto* Object{ Source.GetNetworkSourceObject() };
	return UE::MassProjectile::GASPrivate::ApplyClonedSpecToTarget(*Spec.Data, ASC, Contact.Hit, true, Area->GetActorLocation(),
		Source.Instigator.Get(), Cast<AActor>(Object), Object, [&](FGameplayEffectSpec& Copy)
		{
			if (bScalePulse && MagnitudeTag.IsValid())
			{
				if (float* Amount{ Copy.SetByCallerTagMagnitudes.Find(MagnitudeTag) }) *Amount *= Contact.Strength;
			}
			Copy.SetSetByCallerMagnitude(UE::MassProjectile::GASTags::SetByCaller_Projectile_AreaStrength, Contact.Strength);
			Copy.SetSetByCallerMagnitude(UE::MassProjectile::GASTags::SetByCaller_Projectile_Distance, Contact.Hit.Distance);
		});
}

void UProjectileAreaGASComponent::Leave(UAbilitySystemComponent& ASC, const FMember& Member, bool bApplyExit)
{
	if (Member.EnterHandle.IsValid()) ASC.RemoveActiveGameplayEffect(Member.EnterHandle, 1);
	if (bApplyExit && IsValid(&ASC)) Apply(ASC, Exit, Member.Contact);
}

void UProjectileAreaGASComponent::Scan(const TArray<FProjectileAreaContact>& Contacts, bool bPulse)
{
	const auto* Area{ GetOwner<AProjectileAreaEffect>() };
	if (!Area || !Bridge.IsValid() || bEnded) return;
	const auto& Source{ Area->GetAreaSource() };
	TSet<TWeakObjectPtr<UAbilitySystemComponent>> Present;
	for (const auto& Contact : Contacts)
	{
		auto* Target{ Contact.Hit.GetActor() };
		if (!IsValid(Target) || !Bridge->PassesTargetFilters(Source.Instigator.Get(), Target, Source.SourceObject.Get(), true)) continue;
		auto* ASC{ UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Target) };
		if (!IsValid(ASC) || Present.Contains(ASC)) continue;
		Present.Add(ASC);
		if (auto* Existing{ Members.Find(ASC) })
		{
			Existing->Contact = Contact;
		}
		else
		{
			const auto Handle{ Apply(*ASC, Enter, Contact) };
			if (bEnded)
			{
				if (IsValid(ASC) && Handle.IsValid()) ASC->RemoveActiveGameplayEffect(Handle, 1);
				return;
			}
			Members.Add(ASC, FMember{ Contact, Handle });
		}
		if (bPulse && IsValid(ASC)) Apply(*ASC, Pulse, Contact, true);
		if (bEnded) return;
	}
	// Removal and exit effects may call back into gameplay and destroy this area.
	TArray<TWeakObjectPtr<UAbilitySystemComponent>> Departed;
	for (const auto& Pair : Members)
	{
		if (!Present.Contains(Pair.Key)) Departed.Add(Pair.Key);
	}
	for (const auto& Key : Departed)
	{
		const FMember Member{ Members.FindAndRemoveChecked(Key) };
		if (auto* ASC{ Key.Get() }) Leave(*ASC, Member, true);
		if (bEnded) return;
	}
}

void UProjectileAreaGASComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	bEnded = true;
	for (const auto& Pair : Members)
	{
		if (auto* ASC{ Pair.Key.Get() }) Leave(*ASC, Pair.Value, Reason == EEndPlayReason::Destroyed);
	}
	Members.Reset();
	Super::EndPlay(Reason);
}

void UProjectileGASBridgeSubsystem::SetTargetFilter(UObject* InTargetFilter)
{
	TargetFilter = InTargetFilter;
}

bool UProjectileGASBridgeSubsystem::ValidateDamageEffectCues(const UGameplayEffect* EffectDef, FString& OutError)
{
	return UProjectileGASEffectTrait::ValidateGameplayEffectHasNoCues(EffectDef, &OutError);
}

void UProjectileGASBridgeSubsystem::ResetExecutedCueStatsForTests()
{
	ExecutedCueHistory.Reset();
	ExecutedCueCountForTests = 0;
}

bool UProjectileGASBridgeSubsystem::PassesTargetFilters(AActor* InstigatorActor, AActor* TargetActor, UObject* SourceObj,
	bool bSourceAlreadyChecked) const
{
	if (!TargetActor)
	{
		return false;
	}

	auto CheckFilter = [InstigatorActor, TargetActor, SourceObj](UObject* FilterObj) -> bool
	{
		if (FilterObj && FilterObj->Implements<UProjectileTargetFilter>())
		{
			return IProjectileTargetFilter::Execute_ShouldAffectTarget(FilterObj, InstigatorActor, TargetActor, SourceObj);
		}
		return true;
	};

	if (!CheckFilter(TargetFilter.Get()))
	{
		return false;
	}
	if (bSourceAlreadyChecked) return true;
	if (!CheckFilter(SourceObj))
	{
		return false;
	}
	if (InstigatorActor && InstigatorActor != SourceObj && !CheckFilter(InstigatorActor))
	{
		return false;
	}

	return true;
}

void UProjectileGASBridgeSubsystem::BuildServerPayload(const FProjectileLaunchRequest& Request, FInstancedStruct& OutPayload)
{
	if (!OutPayload.IsValid() && ServerPayloadBuilder.IsBound())
	{
		FProjectileGASPayload Payload{};
		if (ServerPayloadBuilder.Execute(Request, Payload))
		{
			OutPayload = FInstancedStruct::Make<FProjectileGASPayload>(MoveTemp(Payload));
		}
	}
}

const FProjectileGASPayload* UProjectileGASBridgeSubsystem::ResolvePayload(const FInstancedStruct* CustomPayload) const
{
	if (CustomPayload && CustomPayload->IsValid() && CustomPayload->GetScriptStruct() == FProjectileGASPayload::StaticStruct())
	{
		return CustomPayload->GetPtr<FProjectileGASPayload>();
	}
	return nullptr;
}

const FProjectileGASEffectConfigSharedFragment* UProjectileGASBridgeSubsystem::ResolveEffectConfig(
	const FMassEntityManager* EntityManager,
	FMassEntityHandle Entity) const
{
	if (!EntityManager || !Entity.IsSet() || !EntityManager->IsEntityActive(Entity))
	{
		return nullptr;
	}

	return EntityManager->GetConstSharedFragmentDataPtr<FProjectileGASEffectConfigSharedFragment>(Entity);
}

bool UProjectileGASBridgeSubsystem::ShouldSuppressCue(
	const FProjectileHandle& Handle,
	bool bIsDetonation,
	AActor* TargetActor,
	const FGameplayTag& CueTag,
	const FVector& Location,
	float DedupeDistanceCm) const
{
	if (!TargetActor)
	{
		return true;
	}

	const FObjectKey TargetKey(TargetActor);
	const double MaxDistSq = FMath::Square(static_cast<double>(FMath::Max(0.0f, DedupeDistanceCm)));

	for (const FExecutedGASCueRecord& Record : ExecutedCueHistory)
	{
		if (Record.bIsDetonation != bIsDetonation || Record.CueTag != CueTag || Record.TargetActorKey != TargetKey)
		{
			continue;
		}

		const bool bMatchesNet = (Handle.NetworkId != 0 && Record.NetworkId == Handle.NetworkId);
		const bool bMatchesPred = (Handle.PredictionId != 0 && Record.PredictionId == Handle.PredictionId
			&& (Handle.NetworkId == 0 || Record.NetworkId == 0));
		const bool bMatchesLocalEntity = (Handle.NetworkId == 0 && Handle.PredictionId == 0 && Handle.Entity.IsSet() && Record.Entity == Handle.Entity);

		if ((bMatchesNet || bMatchesPred || bMatchesLocalEntity) && FVector::DistSquared(Record.Location, Location) <= MaxDistSq)
		{
			return true;
		}
	}

	return false;
}

void UProjectileGASBridgeSubsystem::RecordExecutedCue(
	const FProjectileHandle& Handle,
	bool bIsDetonation,
	AActor* TargetActor,
	const FGameplayTag& CueTag,
	const FVector& Location,
	double WorldTimeSeconds)
{
	FExecutedGASCueRecord& Record = ExecutedCueHistory.AddDefaulted_GetRef();
	Record.NetworkId = Handle.NetworkId;
	Record.PredictionId = Handle.PredictionId;
	Record.Entity = Handle.Entity;
	Record.bIsDetonation = bIsDetonation;
	Record.TargetActorKey = FObjectKey(TargetActor);
	Record.CueTag = CueTag;
	Record.Location = Location;
	Record.WorldTimeSeconds = WorldTimeSeconds;
}

void UProjectileGASBridgeSubsystem::ExecuteNonReplicatedCues(
	const UProjectileWorldSubsystem& ProjectileSubsystem,
	const FProjectileHandle& Handle,
	bool bIsDetonation,
	bool bAuthoritative,
	AActor* TargetActor,
	AActor* InstigatorActor,
	UObject* SourceObj,
	const FHitResult& Hit,
	const FGameplayTagContainer& CueTags,
	float DedupeDistanceCm)
{
	// Skip dedicated servers (no visuals/cues) and world-only hits with no target actor (§8 cue policy).
	if (CueTags.IsEmpty() || !TargetActor || ProjectileSubsystem.IsFXDisabledForWorld())
	{
		return;
	}

	// Execute only on local predicted/cosmetic paths or listen-server/standalone authoritative paths.
	if (bAuthoritative && !ProjectileSubsystem.IsAuthoritativeWorld())
	{
		return;
	}

	const UWorld* World = GetWorld();
	const double WorldTime = World ? World->GetTimeSeconds() : 0.0;
	const FVector CueLocation(Hit.ImpactPoint);

	FGameplayCueParameters CueParams;
	CueParams.Location = CueLocation;
	CueParams.Normal = FVector(Hit.ImpactNormal);
	CueParams.PhysicalMaterial = Hit.PhysMaterial;
	CueParams.Instigator = InstigatorActor;
	CueParams.EffectCauser = Cast<AActor>(SourceObj);
	CueParams.SourceObject = SourceObj;

	for (const FGameplayTag& CueTag : CueTags)
	{
		if (!CueTag.IsValid())
		{
			continue;
		}

		if (ShouldSuppressCue(Handle, bIsDetonation, TargetActor, CueTag, CueLocation, DedupeDistanceCm))
		{
			continue;
		}

		RecordExecutedCue(Handle, bIsDetonation, TargetActor, CueTag, CueLocation, WorldTime);
		++ExecutedCueCountForTests;
		OnNonReplicatedCueExecutedNative.Broadcast(TargetActor, CueTag, CueParams);
		UGameplayCueManager::ExecuteGameplayCue_NonReplicated(TargetActor, CueTag, CueParams);
	}
}

void UProjectileGASBridgeSubsystem::HandleImpactsBatch(TConstArrayView<FProjectileImpactEvent> Events)
{
	UWorld* World = GetWorld();
	UProjectileWorldSubsystem* ProjectileSubsystem = CachedProjectileSubsystem.Get();
	if (!World || !ProjectileSubsystem || Events.IsEmpty())
	{
		return;
	}

	const double WorldTime = World->GetTimeSeconds();
	constexpr double CueRetentionSeconds = 5.0;
	ExecutedCueHistory.RemoveAll([WorldTime, CueRetentionSeconds](const FExecutedGASCueRecord& Record)
	{
		return (WorldTime - Record.WorldTimeSeconds) > CueRetentionSeconds;
	});

	UMassEntitySubsystem* MassSubsystem = World->GetSubsystem<UMassEntitySubsystem>();
	const FMassEntityManager* EntityManager = MassSubsystem ? &MassSubsystem->GetEntityManager() : nullptr;

	// A spray dispatches exactly one batch per payment. Several actors can share an ASC.
	TSet<UAbilitySystemComponent*, DefaultKeyFuncs<UAbilitySystemComponent*>, TInlineSetAllocator<8>> SprayTargets;
	for (const FProjectileImpactEvent& Event : Events)
	{
		const bool bSpray{ Event.ImpactType == EProjectileImpactType::SprayPulse };
		const bool bBeam{ bSpray || Event.ImpactType == EProjectileImpactType::BeamPulse || Event.ImpactType == EProjectileImpactType::WaterPulse };
		if (!bBeam && Event.ImpactType != EProjectileImpactType::Penetrated && Event.ImpactType != EProjectileImpactType::TerminalHit)
		{
			continue;
		}

		AActor* TargetActor = Event.Hit.GetActor();
		if (!TargetActor)
		{
			// World-only hit: no target ASC and skips GameplayCues per §8.
			continue;
		}

		const FProjectileGASPayload* Payload = ResolvePayload(Event.CustomPayload);
		const FProjectileGASEffectConfigSharedFragment* EffectConfig = ResolveEffectConfig(EntityManager, Event.Handle.Entity);
		if (bBeam && Event.BeamConfig.IsValid())
		{
			// Beams have no flying entity. Read the same fallback effects from their authored trait.
			const auto* Trait{ Cast<UProjectileGASEffectTrait>(Event.BeamConfig->FindTrait(UProjectileGASEffectTrait::StaticClass())) };
			EffectConfig = Trait ? &Trait->EffectConfig : nullptr;
		}
		if (!Payload && !EffectConfig)
		{
			continue;
		}

		AActor* InstigatorActor = Event.Instigator.Get();
		UObject* SourceObj = Event.GetNetworkSourceObject();
		AActor* CauserActor = Cast<AActor>(SourceObj);

		if (Event.bAuthoritative && PassesTargetFilters(InstigatorActor, TargetActor, Event.SourceObject.Get(), bSpray))
		{
			if (UAbilitySystemComponent* TargetASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(TargetActor))
			{
				if (bSpray)
				{
					if (SprayTargets.Contains(TargetASC)) continue;
					SprayTargets.Add(TargetASC);
				}
				TArray<const FGameplayEffectSpec*, TInlineAllocator<4>> SpecsToApply;
				TArray<TSharedPtr<FGameplayEffectSpec>, TInlineAllocator<4>> OwnedFallbackSpecs;

				if (Payload && Payload->ImpactEffectSpec.IsValid())
				{
					SpecsToApply.Add(Payload->ImpactEffectSpec.Data.Get());
				}
				else if (EffectConfig && EffectConfig->ImpactEffectClass)
				{
					if (TSharedPtr<FGameplayEffectSpec> FallbackSpec = UE::MassProjectile::GASPrivate::BuildFallbackSpec(
						EffectConfig->ImpactEffectClass,
						EffectConfig->EffectLevel,
						InstigatorActor,
						CauserActor,
						SourceObj))
					{
						SpecsToApply.Add(FallbackSpec.Get());
						OwnedFallbackSpecs.Add(MoveTemp(FallbackSpec));
					}
				}

				if (Payload && !Payload->AdditionalEffectSpecs.IsEmpty())
				{
					for (const FGameplayEffectSpecHandle& ExtraHandle : Payload->AdditionalEffectSpecs)
					{
						if (ExtraHandle.IsValid())
						{
							SpecsToApply.Add(ExtraHandle.Data.Get());
						}
					}
				}
				else if (EffectConfig && !EffectConfig->AdditionalEffectClasses.IsEmpty())
				{
					for (const TSubclassOf<UGameplayEffect>& ExtraClass : EffectConfig->AdditionalEffectClasses)
					{
						if (TSharedPtr<FGameplayEffectSpec> FallbackExtra = UE::MassProjectile::GASPrivate::BuildFallbackSpec(
							ExtraClass,
							EffectConfig->EffectLevel,
							InstigatorActor,
							CauserActor,
							SourceObj))
						{
							SpecsToApply.Add(FallbackExtra.Get());
							OwnedFallbackSpecs.Add(MoveTemp(FallbackExtra));
						}
					}
				}

				for (const FGameplayEffectSpec* SrcSpec : SpecsToApply)
				{
					if (SrcSpec)
					{
						auto PopulateImpactSetByCaller = [&Event, bSpray, Payload, SrcSpec](FGameplayEffectSpec& Spec)
						{
							if (bSpray)
							{
								if (Payload && Payload->SprayMagnitudeTag.IsValid() && Payload->ImpactEffectSpec.IsValid()
									&& SrcSpec == Payload->ImpactEffectSpec.Data.Get())
								{
									if (float* Value{ Spec.SetByCallerTagMagnitudes.Find(Payload->SprayMagnitudeTag) })
									{
										*Value *= Event.SprayStrength;
									}
								}
								Spec.SetSetByCallerMagnitude(UE::MassProjectile::GASTags::SetByCaller_Projectile_SprayStrength, Event.SprayStrength);
							}
							Spec.SetSetByCallerMagnitude(UE::MassProjectile::GASTags::SetByCaller_Projectile_Distance, Event.DistanceTraveled);
							Spec.SetSetByCallerMagnitude(UE::MassProjectile::GASTags::SetByCaller_Projectile_SpeedRatio, Event.SpeedRatio);
							Spec.SetSetByCallerMagnitude(UE::MassProjectile::GASTags::SetByCaller_Projectile_PenetrationCount, static_cast<float>(Event.PenetrationCount));
							Spec.SetSetByCallerMagnitude(UE::MassProjectile::GASTags::SetByCaller_Projectile_BounceCount, static_cast<float>(Event.BounceCount));
						};
						UE::MassProjectile::GASPrivate::ApplyClonedSpecToTarget(
							*SrcSpec,
							*TargetASC,
							Event.Hit,
							/*bAddOrigin=*/false,
							FVector::ZeroVector,
							InstigatorActor,
							CauserActor,
							SourceObj,
							PopulateImpactSetByCaller);
					}
				}
			}
		}

		// Optional non-replicated extra reaction cues.
		FGameplayTagContainer MergedCueTags;
		if (Payload)
		{
			MergedCueTags.AppendTags(Payload->ExtraImpactCueTags);
		}
		if (EffectConfig)
		{
			MergedCueTags.AppendTags(EffectConfig->ExtraImpactCueTags);
		}

		if (!MergedCueTags.IsEmpty())
		{
			const float DedupeDist = Payload
				? Payload->CueDedupeDistanceCm
				: (EffectConfig ? EffectConfig->CueDedupeDistanceCm : 50.0f);

			ExecuteNonReplicatedCues(
				*ProjectileSubsystem,
				Event.Handle,
				/*bIsDetonation=*/false,
				Event.bAuthoritative,
				TargetActor,
				InstigatorActor,
				SourceObj,
				Event.Hit,
				MergedCueTags,
				DedupeDist);
		}
	}
}

void UProjectileGASBridgeSubsystem::HandleDetonationsBatch(TConstArrayView<FProjectileDetonationEvent> Events)
{
	UWorld* World = GetWorld();
	UProjectileWorldSubsystem* ProjectileSubsystem = CachedProjectileSubsystem.Get();
	if (!World || !ProjectileSubsystem || Events.IsEmpty())
	{
		return;
	}

	const double WorldTime = World->GetTimeSeconds();
	constexpr double CueRetentionSeconds = 5.0;
	ExecutedCueHistory.RemoveAll([WorldTime, CueRetentionSeconds](const FExecutedGASCueRecord& Record)
	{
		return (WorldTime - Record.WorldTimeSeconds) > CueRetentionSeconds;
	});

	UMassEntitySubsystem* MassSubsystem = World->GetSubsystem<UMassEntitySubsystem>();
	const FMassEntityManager* EntityManager = MassSubsystem ? &MassSubsystem->GetEntityManager() : nullptr;

	for (const FProjectileDetonationEvent& Event : Events)
	{
		if (Event.Targets.IsEmpty())
		{
			// World-only detonation with no actors skips effects and cues per §8.
			continue;
		}

		const FProjectileGASPayload* Payload = ResolvePayload(Event.CustomPayload);
		const FProjectileGASEffectConfigSharedFragment* EffectConfig = ResolveEffectConfig(EntityManager, Event.Handle.Entity);
		if (!Payload && !EffectConfig)
		{
			continue;
		}

		AActor* InstigatorActor = Event.Instigator.Get();
		UObject* SourceObj = Event.GetNetworkSourceObject();
		AActor* CauserActor = Cast<AActor>(SourceObj);

		FGameplayTagContainer MergedCueTags;
		if (Payload)
		{
			MergedCueTags.AppendTags(Payload->ExtraDetonationCueTags);
		}
		if (EffectConfig)
		{
			MergedCueTags.AppendTags(EffectConfig->ExtraDetonationCueTags);
		}

		const float DedupeDist = Payload
			? Payload->CueDedupeDistanceCm
			: (EffectConfig ? EffectConfig->CueDedupeDistanceCm : 50.0f);

		if (Event.bAuthoritative)
		{
			TArray<const FGameplayEffectSpec*, TInlineAllocator<4>> SpecsToApply;
			TArray<TSharedPtr<FGameplayEffectSpec>, TInlineAllocator<4>> OwnedFallbackSpecs;

			if (Payload && Payload->DetonationEffectSpec.IsValid())
			{
				SpecsToApply.Add(Payload->DetonationEffectSpec.Data.Get());
			}
			else if (EffectConfig && EffectConfig->DetonationEffectClass)
			{
				if (TSharedPtr<FGameplayEffectSpec> FallbackSpec = UE::MassProjectile::GASPrivate::BuildFallbackSpec(
					EffectConfig->DetonationEffectClass,
					EffectConfig->EffectLevel,
					InstigatorActor,
					CauserActor,
					SourceObj))
				{
					SpecsToApply.Add(FallbackSpec.Get());
					OwnedFallbackSpecs.Add(MoveTemp(FallbackSpec));
				}
			}

			if (Payload && !Payload->AdditionalEffectSpecs.IsEmpty())
			{
				for (const FGameplayEffectSpecHandle& ExtraHandle : Payload->AdditionalEffectSpecs)
				{
					if (ExtraHandle.IsValid())
					{
						SpecsToApply.Add(ExtraHandle.Data.Get());
					}
				}
			}
			else if (EffectConfig && !EffectConfig->AdditionalEffectClasses.IsEmpty())
			{
				for (const TSubclassOf<UGameplayEffect>& ExtraClass : EffectConfig->AdditionalEffectClasses)
				{
					if (TSharedPtr<FGameplayEffectSpec> FallbackExtra = UE::MassProjectile::GASPrivate::BuildFallbackSpec(
						ExtraClass,
						EffectConfig->EffectLevel,
						InstigatorActor,
						CauserActor,
						SourceObj))
					{
						SpecsToApply.Add(FallbackExtra.Get());
						OwnedFallbackSpecs.Add(MoveTemp(FallbackExtra));
					}
				}
			}

			// Dedupe by ASC per detonation event (§8).
			TSet<UAbilitySystemComponent*, DefaultKeyFuncs<UAbilitySystemComponent*>, TInlineSetAllocator<16>> AffectedASCs;

			for (const FProjectileDetonationTarget& Target : Event.Targets)
			{
				AActor* TargetActor = Target.Hit.GetActor();
				if (!TargetActor || !PassesTargetFilters(InstigatorActor, TargetActor, Event.SourceObject.Get()))
				{
					continue;
				}

				UAbilitySystemComponent* TargetASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(TargetActor);
				if (TargetASC)
				{
					bool bAlreadyAffected = false;
					AffectedASCs.Add(TargetASC, &bAlreadyAffected);
					if (bAlreadyAffected)
					{
						continue;
					}

					const float LinearRatio = (Event.Radius > KINDA_SMALL_NUMBER)
						? FMath::Clamp(1.0f - (Target.ClosestPointDistance / Event.Radius), 0.0f, 1.0f)
						: 1.0f;
					const float DistanceRatio = EffectConfig ? EffectConfig->EvaluateRadialFalloff(LinearRatio) : LinearRatio;

					auto PopulateDetonationSetByCaller = [DistanceRatio](FGameplayEffectSpec& Spec)
					{
						Spec.SetSetByCallerMagnitude(UE::MassProjectile::GASTags::SetByCaller_Projectile_ExplosionDistanceRatio, DistanceRatio);
					};

					for (const FGameplayEffectSpec* SrcSpec : SpecsToApply)
					{
						if (SrcSpec)
						{
							UE::MassProjectile::GASPrivate::ApplyClonedSpecToTarget(
								*SrcSpec,
								*TargetASC,
								Target.Hit,
								/*bAddOrigin=*/true,
								Event.Origin,
								InstigatorActor,
								CauserActor,
								SourceObj,
								PopulateDetonationSetByCaller);
						}
					}
				}

				if (!MergedCueTags.IsEmpty())
				{
					ExecuteNonReplicatedCues(
						*ProjectileSubsystem,
						Event.Handle,
						/*bIsDetonation=*/true,
						Event.bAuthoritative,
						TargetActor,
						InstigatorActor,
						SourceObj,
						Target.Hit,
						MergedCueTags,
						DedupeDist);
				}
			}
		}
		else if (!MergedCueTags.IsEmpty())
		{
			for (const FProjectileDetonationTarget& Target : Event.Targets)
			{
				AActor* TargetActor = Target.Hit.GetActor();
				if (TargetActor)
				{
					ExecuteNonReplicatedCues(
						*ProjectileSubsystem,
						Event.Handle,
						/*bIsDetonation=*/true,
						Event.bAuthoritative,
						TargetActor,
						InstigatorActor,
						SourceObj,
						Target.Hit,
						MergedCueTags,
						DedupeDist);
				}
			}
		}
	}
}

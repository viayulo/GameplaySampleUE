#include "GlobalSystems/EquipmentGlobalSystem_AttachmentMesh.h"

#include "Animation/AnimInstance.h"
#include "Components/EquipmentComponent_AttachmentMesh.h"
#include "Components/EquipmentComponent_Cosmetics.h"
#include "Components/MeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/AssetManager.h"
#include "Engine/EngineTypes.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/StreamableManager.h"
#include "Engine/World.h"
#include "EquipmentCamoDefinition.h"
#include "EquipmentDefinition.h"
#include "EquipmentInstance.h"
#include "EquipmentManagerComponent.h"
#include "EquipmentSkinDefinition.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Pawn.h"
#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif
#include "Materials/MaterialInstanceDynamic.h"
#include "GlobalSystems/EquipmentGlobalSystem_Cosmetics.h"
#include "Templates/Casts.h"
#include "UObject/SoftObjectPath.h"
#include "UObject/UObjectGlobals.h"

struct FEquipmentMeshBinding
{
private:
	friend class UEquipmentGlobalSystem_AttachmentMesh;

	using FLocal = FComponentLocalState_AttachmentMesh;
	using FConfig = FEquipmentComponent_AttachmentMesh;

	[[nodiscard]] static FLocal* State(UEquipmentInstance& Node)
	{
		const auto* Type{ FConfig::StaticStruct() };
		const auto Context{ UEquipmentGlobalSystem_AttachmentMesh::BindForUpdate(Node, Node.FindComponentIndexByType(Type), Type) };
		return Context.GetLocalState<FLocal>();
	}

	[[nodiscard]] static UMeshComponent* GetPartMesh(const UEquipmentInstance& Node)
	{
		const auto* Local{ Node.FindStateForComponent<FConfig, FLocal>() };
		return Local ? Local->Mesh.Get() : nullptr;
	}

	static AActor* Receiver(UEquipmentInstance& Node)
	{
		const auto* Config{ Node.GetDefinition()->FindComponent<FConfig>() };
		return Config && Config->Host == EEquipmentMeshHost::PawnAttachTarget
			? Node.GetOwnerPawn() : Node.GetRootInstance()->GetPrimaryVisualActor();
	}

	static void ReleaseTargets(UEquipmentInstance& Node, FLocal& Local)
	{
		if (auto* Manager{ Node.GetOwningManager() })
		{
			Manager->SetAttachConsumer(Node, Node.FindComponentIndexByType(FConfig::StaticStruct()), nullptr);
			auto Handles{ MoveTemp(Local.ProvidedHandles) };
			Local.ProviderComponent.Reset();
			for (auto Handle : Handles) { Manager->UnregisterAttachTarget(Handle); }
		}
	}

	static void RestoreBones(FLocal& Local)
	{
		if (auto* Parent{ Local.HiddenParent.Get() })
		{
			for (FName Name : Local.HiddenBones)
			{
				if (auto* Manager{ Local.Root.IsValid() ? Local.Root->GetOwningManager() : nullptr })
				{
					Manager->SetEquipmentBoneHidden(*Parent, Name, false);
				}
			}
		}
		Local.HiddenParent.Reset();
	}

	static void ClearReceiver(UEquipmentInstance& Node, FLocal& Local)
	{
		++Local.Generation;
		if (Local.Stream)
		{
			Local.Stream->CancelHandle();
			Local.Stream.Reset();
		}
		ReleaseTargets(Node, Local);
		RestoreBones(Local);
		Local.HiddenBones.Reset();
		if (IsValid(Local.Mesh.Get()))
		{
			Local.Mesh->DestroyComponent();
		}
		Local.Mesh = nullptr;
	}

	// Rebind both when the child finishes streaming and when its parent is replaced.
	static void BindPose(FLocal& Local, UMeshComponent& Mesh)
	{
		auto* Parent{ Cast<USkeletalMeshComponent>(Mesh.GetAttachParent()) };
		if (auto* Skinned{ Cast<USkeletalMeshComponent>(&Mesh) }; Skinned && Local.bFollowsParentPose)
		{
			Skinned->SetLeaderPoseComponent(Parent);
		}
		if (Local.HiddenParent.Get() == Parent)
		{
			return;
		}
		RestoreBones(Local);
		Local.HiddenParent = Parent;
		if (Parent)
		{
			for (FName Name : Local.HiddenBones)
			{
				if (auto* Manager{ Local.Root.IsValid() ? Local.Root->GetOwningManager() : nullptr })
				{
					Manager->SetEquipmentBoneHidden(*Parent, Name, true);
				}
			}
		}
	}

	static void Snap(UEquipmentInstance& Node, UMeshComponent& Mesh, AActor& Receiver)
	{
		const auto* Config{ Node.GetDefinition()->FindComponent<FConfig>() };
		if (Config && Config->Host == EEquipmentMeshHost::PawnAttachTarget)
		{
			if (auto* Manager{ Node.GetOwningManager() })
			{
				Manager->SetAttachConsumer(Node, Node.FindComponentIndexByType(FConfig::StaticStruct()), &Mesh,
					Config->PawnAttachPoint, Config->RelativeOffset);
			}
			return;
		}
		auto* Parent{ Node.GetParentInstance() };
		const auto* Slot{ Parent ? Parent->GetDefinition()->FindAttachmentSlot(Node.GetAttachedSlotTag()) : nullptr };
		USceneComponent* Target{ Parent ? GetPartMesh(*Parent) : nullptr };
		if (!Target)
		{
			Target = Receiver.GetRootComponent();
		}
		if (Target && Config && Target != &Mesh
			&& Mesh.AttachToComponent(Target, FAttachmentTransformRules::SnapToTargetNotIncludingScale, Slot ? Slot->ParentSocketName : NAME_None))
		{
			Mesh.SetRelativeTransform(Slot ? Config->RelativeOffset * Slot->AttachOffset : Config->RelativeOffset);
		}
	}

	static void Apply(UEquipmentInstance& Node, const FEquipmentPartMesh& Part, FComponentState_Cosmetics Cosmetics, uint32 Generation)
	{
		auto* Local{ State(Node) };
		auto* Actor{ Receiver(Node) };
		if (!Local || Local->Generation != Generation || !IsValid(Actor) || !Local->Root.IsValid())
		{
			return;
		}
		UMeshComponent* Mesh{};
		if (Part.SkeletalMesh.IsValid())
		{
			auto* Skeletal{ NewObject<USkeletalMeshComponent>(Actor) };
			Skeletal->SetSkeletalMeshAsset(Part.SkeletalMesh.Get());
			if (Part.Mode == EEquipmentMeshMode::StandaloneAnimClass)
			{
				Skeletal->SetAnimInstanceClass(Part.AnimClass.Get());
			}
			Mesh = Skeletal;
		}
		else if (Part.StaticMesh.IsValid())
		{
			auto* Static{ NewObject<UStaticMeshComponent>(Actor) };
			Static->SetStaticMesh(Part.StaticMesh.Get());
			Mesh = Static;
		}
		if (!Mesh)
		{
			return;
		}
		Mesh->SetIsReplicated(false);
		Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Mesh->SetGenerateOverlapEvents(false);
		auto* Old{ Local->Mesh.Get() };
		ReleaseTargets(Node, *Local);
		RestoreBones(*Local);
		Local->Mesh = Mesh;
		// Registering the consumer can synchronously rebind the pose and hide bones.
		Local->bFollowsParentPose = Part.Mode == EEquipmentMeshMode::LeaderPoseFromParent;
		Local->HiddenBones = Part.HideParentBones;
		Snap(Node, *Mesh, *Actor);
		Mesh->RegisterComponent();
		BindPose(*Local, *Mesh);
		const auto* Camo{ UAssetManager::Get().GetPrimaryAssetObject<UEquipmentCamoDefinition>(Cosmetics.CamoId) };
		if (Camo)
		{
			const auto Color{ Camo->Tint };
			const float Seed{ static_cast<float>(Cosmetics.PatternSeed & 0xffffff) };
			Mesh->SetCustomPrimitiveDataFloatArray(Camo->PrimitiveDataStart,
				TArray<float>{ Color.R, Color.G, Color.B, Color.A, Cosmetics.Wear, Seed });
			if (Camo->bUseMaterialInstances)
			{
				for (FName Name : Part.PaintableMaterialSlotNames)
				{
					const int32 Index{ Mesh->GetMaterialIndex(Name) };
					if (Index != INDEX_NONE)
					{
						if (auto* MID{ Mesh->CreateDynamicMaterialInstance(Index) })
						{
							MID->SetVectorParameterValue(TEXT("CamoTint"), Color);
							MID->SetScalarParameterValue(TEXT("Wear"), Cosmetics.Wear);
							MID->SetScalarParameterValue(TEXT("PatternSeed"), Seed);
						}
					}
				}
			}
		}
		if (auto* Manager{ Node.GetOwningManager() })
		{
			const auto& Entries{ Node.GetDefinition()->FindComponent<FConfig>()->ProvidedTargets };
			Local->ProviderComponent = Mesh;
			for (int32 I{}; I < Entries.Num(); ++I)
			{
				Local->ProvidedHandles.Add(Manager->RegisterProvidedTarget(Node, Node.FindComponentIndexByType(FConfig::StaticStruct()), *Mesh, Entries[I], I));
			}
		}
		for (const auto& Slot : Node.GetDefinition()->AttachmentSlots)
		{
			if (auto* Child{ Node.FindAttachedPart(Slot.SlotTag) })
			{
				if (auto* Attached{ GetPartMesh(*Child) })
				{
					Snap(*Child, *Attached, *Actor);
					if (auto* ChildState{ State(*Child) }) { BindPose(*ChildState, *Attached); }
				}
			}
		}
		if (IsValid(Old))
		{
			Old->DestroyComponent();
		}
	}

	static void LoadMesh(UEquipmentInstance& Node, FComponentState_Cosmetics Cosmetics, uint32 Generation)
	{
		auto* Local{ State(Node) };
		if (!Local || Local->Generation != Generation || !Local->Root.IsValid())
		{
			return;
		}
		auto Part{ Node.GetDefinition()->FindComponent<FConfig>()->Mesh };
		if (const auto* Skin{ UAssetManager::Get().GetPrimaryAssetObject<UEquipmentSkinDefinition>(Cosmetics.SkinId) })
		{
			for (const auto& Override : Skin->Parts)
			{
				if (Override.PartDefinition == Node.GetDefinitionId())
				{
					Part = Override.Replacement;
					break;
				}
			}
		}
		TArray<FSoftObjectPath> MeshPaths{ Part.StaticMesh.ToSoftObjectPath(), Part.SkeletalMesh.ToSoftObjectPath(), Part.AnimClass.ToSoftObjectPath() };
		MeshPaths.RemoveAll([](const auto& Path) { return Path.IsNull(); });
		if (!MeshPaths.ContainsByPredicate([](const FSoftObjectPath& Path) { return !Path.ResolveObject(); }))
		{
			Apply(Node, Part, Cosmetics, Generation);
		}
		else
		{
			auto Pin{ Local->Stream };
			Local->Stream = UAssetManager::GetStreamableManager().RequestAsyncLoad(MoveTemp(MeshPaths),
				FStreamableDelegate::CreateWeakLambda(&Node, [&Node, Part, Cosmetics, Generation, Pin]()
				{
					Apply(Node, Part, Cosmetics, Generation);
				}));
		}
	}
};

const UScriptStruct* UEquipmentGlobalSystem_AttachmentMesh::GetTargetComponentType() const
{
	return FEquipmentComponent_AttachmentMesh::StaticStruct();
}

FTransform UEquipmentGlobalSystem_AttachmentMesh::GetRelativeOffset(FConstStructView Config) const
{
	return Config.Get<FEquipmentComponent_AttachmentMesh>().RelativeOffset;
}

bool UEquipmentGlobalSystem_AttachmentMesh::TryGetSocketLocation(
	const UEquipmentInstance& Node, const FName Socket, FVector& OutLocation) const
{
	const auto* Mesh{ FEquipmentMeshBinding::GetPartMesh(Node) };
	if (Socket.IsNone() || !IsValid(Mesh) || !Mesh->DoesSocketExist(Socket))
	{
		return false;
	}
	OutLocation = Mesh->GetSocketLocation(Socket);
	return true;
}

void UEquipmentGlobalSystem_AttachmentMesh::Refresh(UEquipmentInstance& Node)
{
	auto* Local{ FEquipmentMeshBinding::State(Node) };
	if (!Local || !Local->Root.IsValid() || !Node.GetWorld() || Node.GetWorld()->IsNetMode(NM_DedicatedServer)
		|| !FEquipmentMeshBinding::Receiver(Node) || !UAssetManager::IsInitialized())
	{
		return;
	}
	const uint32 Generation{ ++Local->Generation };
	if (Local->Stream)
	{
		Local->Stream->CancelHandle();
		Local->Stream.Reset();
	}
	const auto Cosmetics{ UEquipmentGlobalSystem_Cosmetics::Resolve(Node) };
	TArray<FSoftObjectPath> Paths;
	for (const auto& Id : { Cosmetics.SkinId, Cosmetics.CamoId })
	{
		if (Id.IsValid())
		{
			const auto Path{ UAssetManager::Get().GetPrimaryAssetPath(Id) };
			if (Path.IsValid())
			{
				Paths.Add(Path);
			}
		}
	}
	if (!Paths.ContainsByPredicate([](const FSoftObjectPath& Path) { return !Path.ResolveObject(); }))
	{
		FEquipmentMeshBinding::LoadMesh(Node, Cosmetics, Generation);
	}
	else
	{
		Local->Stream = UAssetManager::GetStreamableManager().RequestAsyncLoad(MoveTemp(Paths),
			FStreamableDelegate::CreateWeakLambda(&Node, [&Node, Cosmetics, Generation]()
			{
				FEquipmentMeshBinding::LoadMesh(Node, Cosmetics, Generation);
			}));
	}
}

void UEquipmentGlobalSystem_AttachmentMesh::OnParentAttachmentChanged(const FEquipmentGlobalContext& Context, FConstStructView) const
{
	auto& Node{ Context.Instance };
	auto* Local{ FEquipmentMeshBinding::State(Node) };
	auto* Receiver{ FEquipmentMeshBinding::Receiver(Node) };
	if (auto* Mesh{ FEquipmentMeshBinding::GetPartMesh(Node) }; Mesh && Receiver && Local)
	{
		FEquipmentMeshBinding::Snap(Node, *Mesh, *Receiver);
		FEquipmentMeshBinding::BindPose(*Local, *Mesh);
	}
}

void UEquipmentGlobalSystem_AttachmentMesh::OnSlotted(const FEquipmentGlobalContext& Context, FConstStructView Data) const
{
	auto& Node{ Context.Instance };
	auto* Local{ FEquipmentMeshBinding::State(Node) };
	if (Local && Node.GetWorld() && !Node.GetWorld()->IsNetMode(NM_DedicatedServer))
	{
		Local->Root = Node.GetRootInstance();
		Local->AppearanceHandle = Node.OnAppearanceChanged.AddWeakLambda(&Node, [&Node]() { Refresh(Node); });
		if (Data.Get<FEquipmentComponent_AttachmentMesh>().Host == EEquipmentMeshHost::PawnAttachTarget && Context.Manager)
		{
			Local->TargetsHandle = Context.Manager->OnAttachTargetsChangedNative.AddWeakLambda(&Node, [&Node]()
			{
				auto* Current{ FEquipmentMeshBinding::State(Node) };
				if (Current && IsValid(Current->Mesh.Get())) { FEquipmentMeshBinding::BindPose(*Current, *Current->Mesh); }
			});
			Refresh(Node);
			return;
		}
		Local->ActorHandle = Local->Root->OnVisualActorChanged.AddWeakLambda(&Node, [&Node]()
		{
			if (auto* Current{ FEquipmentMeshBinding::State(Node) })
			{
				FEquipmentMeshBinding::ClearReceiver(Node, *Current);
				Refresh(Node);
			}
		});
		Refresh(Node);
	}
}

void UEquipmentGlobalSystem_AttachmentMesh::OnUnslotted(const FEquipmentGlobalContext& Context, FConstStructView Data) const
{
	if (auto* Local{ FEquipmentMeshBinding::State(Context.Instance) })
	{
		Context.Instance.OnAppearanceChanged.Remove(Local->AppearanceHandle);
		Local->AppearanceHandle.Reset();
		if (auto* Root{ Local->Root.Get() })
		{
			Root->OnVisualActorChanged.Remove(Local->ActorHandle);
		}
		Local->ActorHandle.Reset();
		if (Context.Manager) { Context.Manager->OnAttachTargetsChangedNative.Remove(Local->TargetsHandle); }
		Local->TargetsHandle.Reset();
		FEquipmentMeshBinding::ClearReceiver(Context.Instance, *Local);
		Local->Root.Reset();
	}
}

#if WITH_EDITOR
void FEquipmentComponent_AttachmentMesh::ValidateComponent(int32 ComponentIndex, FDataValidationContext& Context) const
{
	if (Host == EEquipmentMeshHost::PawnAttachTarget && !PawnAttachPoint.IsValid())
	{
		Context.AddError(INVTEXT("Pawn-mounted meshes require a valid pawn attach point."));
	}
	if (!ProvidedTargets.IsEmpty())
	{
		Context.AddWarning(INVTEXT("Mesh providers are cosmetic. Use an Equipment Actor provider for sockets required on dedicated servers."));
	}
	for (const auto& Target : ProvidedTargets)
	{
		if (!Target.PointTag.IsValid() || !Target.RelativeOffset.IsValid())
		{
			Context.AddError(INVTEXT("Each mesh provider needs a valid point and relative offset."));
		}
	}
}
#endif

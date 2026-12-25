#include "EquipmentMuzzleEditorLibrary.h"

#include "Components/EquipmentComponent_Muzzle.h"
#include "Components/EquipmentComponent_AttachmentMesh.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/SkeletalMeshSocket.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshSocket.h"
#include "EquipmentDefinition.h"
#include "Internationalization/Text.h"
#include "Misc/DataValidation.h"
#include "ReferenceSkeleton.h"
#include "Math/Transform.h"
#include "ScopedTransaction.h"

[[nodiscard]] static bool ReadMeshTransform(const UEquipmentDefinition& Owner, FName SocketName, FTransform& Out)
{
	const auto* Component{ Owner.FindComponent<FEquipmentComponent_AttachmentMesh>() };
	if (!Component || SocketName.IsNone())
	{
		return false;
	}
	if (const auto* Static{ Component->Mesh.StaticMesh.LoadSynchronous() })
	{
		if (const auto* Socket{ Static->FindSocket(SocketName) })
		{
			Out = FTransform{ Socket->RelativeRotation, Socket->RelativeLocation, Socket->RelativeScale };
			return true;
		}
	}
	if (const auto* Mesh{ Component->Mesh.SkeletalMesh.LoadSynchronous() })
	{
		if (const auto* Socket{ Mesh->FindSocket(SocketName) })
		{
			const auto& Skeleton{ Mesh->GetRefSkeleton() };
			int32 Bone{ Skeleton.FindBoneIndex(Socket->BoneName) };
			if (Bone == INDEX_NONE)
			{
				return false;
			}
			Out = Socket->GetSocketLocalTransform();
			while (Bone != INDEX_NONE)
			{
				Out = Out * Skeleton.GetRefBonePose()[Bone];
				Bone = Skeleton.GetParentIndex(Bone);
			}
			return true;
		}
	}
	return false;
}

void UEquipmentMuzzleEditorLibrary::ValidateMuzzles(const UEquipmentDefinition& Definition, FDataValidationContext& Context)
{
	if (!Definition.FindComponent<FEquipmentComponent_AttachmentMesh>())
	{
		return;
	}
	for (const auto& Data : Definition.Components)
	{
		const auto* Muzzle{ Data.GetPtr<FEquipmentComponent_Muzzle>() };
		if (!Muzzle || Muzzle->SocketName.IsNone())
		{
			continue;
		}
		FTransform Expected;
		if (!ReadMeshTransform(Definition, Muzzle->SocketName, Expected))
		{
			Context.AddError(FText::FromString(TEXT("The authored attachment mesh has no matching muzzle socket.")));
		}
		else if (!Expected.Equals(Muzzle->AuthoredRelativeTransform, 0.01f))
		{
			Context.AddWarning(FText::FromString(TEXT("Muzzle socket changed. Run Bake Muzzle Transform From Mesh.")));
		}
	}
}

bool UEquipmentMuzzleEditorLibrary::BakeMuzzleTransformFromMesh(UEquipmentDefinition* Definition, int32 ComponentIndex)
{
	if (!Definition || !Definition->Components.IsValidIndex(ComponentIndex))
	{
		return false;
	}
	auto* Data{ Definition->Components[ComponentIndex].GetMutablePtr<FEquipmentComponent_Muzzle>() };
	FTransform Current;
	if (!Data || !ReadMeshTransform(*Definition, Data->SocketName, Current) || Current.Equals(Data->AuthoredRelativeTransform))
	{
		return false;
	}
	const FScopedTransaction Transaction{ NSLOCTEXT("Equipment", "BakeMuzzle", "Bake Muzzle Transform From Mesh") };
	Definition->Modify();
	Data->AuthoredRelativeTransform = Current;
	Definition->PostEditChange();
	return true;
}

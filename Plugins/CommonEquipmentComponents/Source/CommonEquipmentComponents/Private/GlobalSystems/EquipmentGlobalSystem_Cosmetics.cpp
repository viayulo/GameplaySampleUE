#include "GlobalSystems/EquipmentGlobalSystem_Cosmetics.h"

#include "Components/EquipmentComponent_Cosmetics.h"
#include "EquipmentDefinition.h"
#include "EquipmentInstance.h"
#include "Math/UnrealMathUtility.h"

const UScriptStruct* UEquipmentGlobalSystem_Cosmetics::GetTargetComponentType() const
{
	return FEquipmentComponent_Cosmetics::StaticStruct();
}

FComponentState_Cosmetics UEquipmentGlobalSystem_Cosmetics::Resolve(const UEquipmentInstance& Node)
{
	const auto* Current{ &Node };
	for (int32 Depth{}; Current && Current->GetDefinition() && Depth <= UE::Equipment::MaxAttachmentDepth; ++Depth)
	{
		const auto* Config{ Current->GetDefinition()->FindComponent<FEquipmentComponent_Cosmetics>() };
		if (!Current->GetParentInstance() || (Config && !Config->bInheritParentCosmetics))
		{
			const auto* State{ Current->FindStateForComponent<FEquipmentComponent_Cosmetics, FComponentState_Cosmetics>() };
			return State ? *State : FComponentState_Cosmetics{};
		}
		Current = Current->GetParentInstance();
	}
	return {};
}

static void RefreshCosmetics(UEquipmentInstance& Node)
{
	Node.ForEachTreeNodeCanonical([](UEquipmentInstance& Part, int32)
	{
		Part.OnAppearanceChanged.Broadcast();
	});
}

bool UEquipmentGlobalSystem_Cosmetics::SetCosmetics(UEquipmentInstance* Node, const FComponentState_Cosmetics& Cosmetics)
{
	if (!Node || !Node->HasAuthority() || !Node->GetDefinition()
		|| (Cosmetics.SkinId.IsValid() && Cosmetics.SkinId.PrimaryAssetType != FPrimaryAssetType(TEXT("EquipmentSkin")))
		|| (Cosmetics.CamoId.IsValid() && Cosmetics.CamoId.PrimaryAssetType != FPrimaryAssetType(TEXT("EquipmentCamo"))))
	{
		return false;
	}
	const int32 Index{ Node->GetDefinition()->FindComponentIndex<FEquipmentComponent_Cosmetics>() };
	if (Index == INDEX_NONE)
	{
		return false;
	}
	const auto Context{ BindForUpdate(*Node, Index, FEquipmentComponent_Cosmetics::StaticStruct()) };
	auto* State{ Context.EditReplicatedState<FComponentState_Cosmetics>() };
	if (!State)
	{
		return false;
	}
	*State = Cosmetics;
	State->Wear = FMath::Clamp(State->Wear, 0.0f, 1.0f);
	Context.MarkReplicatedStateDirty();
	RefreshCosmetics(*Node);
	return true;
}

void UEquipmentGlobalSystem_Cosmetics::OnReplicatedStateChanged(const FEquipmentGlobalContext& Context, FConstStructView Data) const
{
	RefreshCosmetics(Context.Instance);
}

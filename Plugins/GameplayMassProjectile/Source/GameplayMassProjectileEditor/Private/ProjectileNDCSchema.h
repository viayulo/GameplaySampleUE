#pragma once

#include "Containers/Array.h"
#include "CoreTypes.h"
#include "Math/Vector.h"
#include "NiagaraDataChannelVariable.h"
#include "NiagaraTypes.h"
#include "ProjectileFXRegistry.h"
#include "UObject/NameTypes.h"

namespace UE::MassProjectileEditor
{
	inline void AddNDCVar(TArray<FNiagaraDataChannelVariable>& OutVars, FName VarName, const FNiagaraTypeDefinition& TypeDef)
	{
		FNiagaraDataChannelVariable& Var{OutVars.AddDefaulted_GetRef()};
		Var.SetName(VarName);
		Var.SetType(TypeDef);
	}

	[[nodiscard]] inline TArray<FNiagaraDataChannelVariable> RequiredNDCVariables(EProjectileNDCChannelKind Kind)
	{
		TArray<FNiagaraDataChannelVariable> Vars{};
		switch (Kind)
		{
		case EProjectileNDCChannelKind::Impact:
			AddNDCVar(Vars, TEXT("Location"), FNiagaraTypeHelper::GetTypeDef<FNiagaraPosition>());
			AddNDCVar(Vars, TEXT("Normal"), FNiagaraTypeHelper::GetTypeDef<FVector>());
			AddNDCVar(Vars, TEXT("SurfaceVariant"), FNiagaraTypeHelper::GetTypeDef<int32>());
			AddNDCVar(Vars, TEXT("Scale"), FNiagaraTypeHelper::GetTypeDef<float>());
			AddNDCVar(Vars, TEXT("bAuthoritative"), FNiagaraTypeHelper::GetTypeDef<bool>());
			break;
		case EProjectileNDCChannelKind::Trail:
			AddNDCVar(Vars, TEXT("Location"), FNiagaraTypeHelper::GetTypeDef<FNiagaraPosition>());
			AddNDCVar(Vars, TEXT("PrevLocation"), FNiagaraTypeHelper::GetTypeDef<FNiagaraPosition>());
			AddNDCVar(Vars, TEXT("TrailId"), FNiagaraTypeHelper::GetTypeDef<int32>());
			AddNDCVar(Vars, TEXT("Age"), FNiagaraTypeHelper::GetTypeDef<float>());
			break;
		case EProjectileNDCChannelKind::Body:
			AddNDCVar(Vars, TEXT("Location"), FNiagaraTypeHelper::GetTypeDef<FNiagaraPosition>());
			AddNDCVar(Vars, TEXT("PrevLocation"), FNiagaraTypeHelper::GetTypeDef<FNiagaraPosition>());
			AddNDCVar(Vars, TEXT("Velocity"), FNiagaraTypeHelper::GetTypeDef<FVector>());
			AddNDCVar(Vars, TEXT("Scale"), FNiagaraTypeHelper::GetTypeDef<float>());
			break;
		}
		return Vars;
	}
}

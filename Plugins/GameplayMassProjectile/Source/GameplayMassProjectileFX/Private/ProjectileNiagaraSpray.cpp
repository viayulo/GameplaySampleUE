#include "ProjectileNiagaraSpray.h"

#include "NiagaraComponent.h"
#include "NiagaraDataInterfaceArrayFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "UObject/NameTypes.h"
#include "UObject/UObjectGlobals.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ProjectileNiagaraSpray)

void AProjectileNiagaraSpray::UpdateSprayEffects(const FProjectileSprayCone& NewCone, const TArray<FVector>& Tips)
{
	if (!SpraySystem) return;
	const bool bStarting{ !SprayFX };
	if (bStarting)
	{
		SprayFX = NewObject<UNiagaraComponent>(this);
		SprayFX->SetupAttachment(GetRootComponent());
		SprayFX->SetAutoActivate(false);
		SprayFX->SetAutoDestroy(false);
		SprayFX->SetAsset(SpraySystem);
		SprayFX->RegisterComponent();
	}
	SprayFX->SetVariablePosition(TEXT("User.SprayOrigin"), NewCone.Origin);
	SprayFX->SetVariableVec3(TEXT("User.SprayDirection"), NewCone.Direction);
	SprayFX->SetVariableFloat(TEXT("User.SprayRange"), NewCone.Range);
	SprayFX->SetVariableFloat(TEXT("User.HalfAngleDeg"), NewCone.HalfAngleDeg);
	SprayFX->SetVariableLinearColor(TEXT("User.SprayColor"), BeamColor);
	UNiagaraDataInterfaceArrayFunctionLibrary::SetNiagaraArrayPosition(SprayFX, TEXT("User.SprayTips"), Tips);
	if (bStarting) SprayFX->Activate();
}

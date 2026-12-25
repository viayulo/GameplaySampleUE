#include "ProjectileNiagaraWaterStream.h"

#include "Containers/Array.h"
#include "Math/Vector.h"
#include "NiagaraComponent.h"
#include "NiagaraDataInterfaceArrayFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "UObject/NameTypes.h"
#include "UObject/UObjectGlobals.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ProjectileNiagaraWaterStream)

void AProjectileNiagaraWaterStream::UpdateWaterEffects(const FProjectileWaterPath& NewPath)
{
	if (!WaterSystem) return;
	const bool bStarting{ !WaterFX };
	if (bStarting)
	{
		WaterFX = NewObject<UNiagaraComponent>(this);
		WaterFX->SetupAttachment(GetRootComponent());
		WaterFX->SetAutoActivate(false);
		WaterFX->SetAutoDestroy(false);
		WaterFX->SetAsset(WaterSystem);
		WaterFX->RegisterComponent();
	}

	TArray<FVector> Positions;
	Positions.Append(NewPath.Points);
	UNiagaraDataInterfaceArrayFunctionLibrary::SetNiagaraArrayPosition(WaterFX, TEXT("User.StreamPoints"), Positions);
	WaterFX->SetVariableInt(TEXT("User.BreakBeforeMask"), NewPath.BreakBeforeMask);
	WaterFX->SetVariableFloat(TEXT("User.Pressure"), NewPath.Pressure);
	WaterFX->SetVariableBool(TEXT("User.HasSplash"), NewPath.bHasSplash);
	WaterFX->SetVariablePosition(TEXT("User.SplashPosition"), NewPath.SplashPosition);
	WaterFX->SetVariableVec3(TEXT("User.SplashNormal"), NewPath.SplashNormal);
	if (bStarting) WaterFX->Activate();
}

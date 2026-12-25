#include "ProjectileNiagaraAreaEffect.h"

#include "CoreTypes.h"
#include "NiagaraComponent.h"
#include "NiagaraSystem.h"
#include "ProjectileAreaEffectTrait.h"
#include "UObject/NameTypes.h"
#include "UObject/UObjectGlobals.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ProjectileNiagaraAreaEffect)

void AProjectileNiagaraAreaEffect::UpdateAreaEffects(const FVector& Center, const FVector& HalfExtent, float LifeFraction)
{
	if (!AreaSystem) return;
	const bool bStarting{ !AreaFX };
	if (bStarting)
	{
		AreaFX = NewObject<UNiagaraComponent>(this);
		AreaFX->SetupAttachment(GetRootComponent());
		AreaFX->SetAutoActivate(false);
		AreaFX->SetAutoDestroy(false);
		AreaFX->SetAsset(AreaSystem);
		AreaFX->RegisterComponent();
	}
	AreaFX->SetVariablePosition(TEXT("User.AreaCenter"), Center);
	AreaFX->SetVariableVec3(TEXT("User.AreaExtent"), HalfExtent);
	AreaFX->SetVariableInt(TEXT("User.AreaShape"), static_cast<int32>(Settings.Shape));
	AreaFX->SetVariableLinearColor(TEXT("User.AreaColor"), Settings.Color);
	AreaFX->SetVariableFloat(TEXT("User.LifeFraction"), LifeFraction);
	if (bStarting) AreaFX->Activate();
}

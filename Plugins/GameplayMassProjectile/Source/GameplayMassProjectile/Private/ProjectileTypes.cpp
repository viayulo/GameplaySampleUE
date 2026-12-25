#include "ProjectileTypes.h"
#include "Containers/UnrealString.h"

FString FProjectileHandle::ToString() const
{
	return FString::Printf(
		TEXT("ProjectileHandle(Entity=%s, NetId=%u, PredId=%u)"),
		*Entity.DebugGetDescription(),
		NetworkId,
		PredictionId);
}

bool UProjectileHandleBlueprintLibrary::IsValid(const FProjectileHandle& Handle)
{
	return Handle.IsValid();
}

bool UProjectileHandleBlueprintLibrary::Equal_ProjectileHandle(const FProjectileHandle& A, const FProjectileHandle& B)
{
	return A == B;
}

FString UProjectileHandleBlueprintLibrary::Conv_ProjectileHandleToString(const FProjectileHandle& Handle)
{
	return Handle.ToString();
}

FProjectileImpactEventBP FProjectileImpactEventBP::FromNative(const FProjectileImpactEvent& NativeEvent)
{
	FProjectileImpactEventBP Out;
	Out.ImpactType = NativeEvent.ImpactType;
	Out.Beam = NativeEvent.Beam;
	Out.WaterPressure = NativeEvent.WaterPressure;
	Out.SprayStrength = NativeEvent.SprayStrength;
	Out.Handle = NativeEvent.Handle;
	Out.Hit = NativeEvent.Hit;
	Out.ImpactVelocity = NativeEvent.ImpactVelocity;
	Out.DistanceTraveled = NativeEvent.DistanceTraveled;
	Out.SpeedRatio = NativeEvent.SpeedRatio;
	Out.PenetrationCount = NativeEvent.PenetrationCount;
	Out.BounceCount = NativeEvent.BounceCount;
	Out.bAuthoritative = NativeEvent.bAuthoritative;
	Out.bPredicted = NativeEvent.bPredicted;
	Out.bFromHitbox = NativeEvent.bFromHitbox;
	Out.Instigator = NativeEvent.Instigator;
	Out.SourceObject = NativeEvent.SourceObject;
	if (NativeEvent.CustomPayload && NativeEvent.CustomPayload->IsValid())
	{
		Out.CustomPayload = *NativeEvent.CustomPayload;
	}
	return Out;
}

FProjectileDetonationEventBP FProjectileDetonationEventBP::FromNative(const FProjectileDetonationEvent& NativeEvent)
{
	FProjectileDetonationEventBP Out;
	Out.Handle = NativeEvent.Handle;
	Out.Origin = NativeEvent.Origin;
	Out.Radius = NativeEvent.Radius;
	Out.Targets = NativeEvent.Targets;
	Out.bAuthoritative = NativeEvent.bAuthoritative;
	Out.bPredicted = NativeEvent.bPredicted;
	Out.Instigator = NativeEvent.Instigator;
	Out.SourceObject = NativeEvent.SourceObject;
	if (NativeEvent.CustomPayload && NativeEvent.CustomPayload->IsValid())
	{
		Out.CustomPayload = *NativeEvent.CustomPayload;
	}
	return Out;
}

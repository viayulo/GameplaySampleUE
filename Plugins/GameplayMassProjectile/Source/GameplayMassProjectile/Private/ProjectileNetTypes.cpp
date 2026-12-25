#include "ProjectileNetTypes.h"
#include "GameFramework/Actor.h"
#include "Math/UnrealMathUtility.h"
#include "Serialization/Archive.h"
#include "UObject/CoreNet.h"

#if UE_WITH_IRIS
#include "Iris/ReplicationState/PropertyNetSerializerInfoRegistry.h"

// The wire layouts include compact non-reflected fields. Forward Iris RPC parameters
// through the same NetSerialize implementations as the generic driver.
namespace UE::Net
{
	UE_NET_IMPLEMENT_NAMED_STRUCT_LASTRESORT_NETSERIALIZER_AND_REGISTRY_DELEGATES(ProjectileNetLaunch)
	UE_NET_IMPLEMENT_NAMED_STRUCT_LASTRESORT_NETSERIALIZER_AND_REGISTRY_DELEGATES(ProjectilePredictionAck)
	UE_NET_IMPLEMENT_NAMED_STRUCT_LASTRESORT_NETSERIALIZER_AND_REGISTRY_DELEGATES(ProjectileNetCommand)
	UE_NET_IMPLEMENT_NAMED_STRUCT_LASTRESORT_NETSERIALIZER_AND_REGISTRY_DELEGATES(ProjectileNetTerminalEvent)
	UE_NET_IMPLEMENT_NAMED_STRUCT_LASTRESORT_NETSERIALIZER_AND_REGISTRY_DELEGATES(ProjectileNetGuidanceChannelUpdate)
}
#endif

namespace UE::MassProjectile::NetTypes::Private
{
	static void SerializeTagCompat(FArchive& Ar, UPackageMap* Map, FGameplayTag& Tag, bool& bOutSuccess)
	{
		if (Map)
		{
			bool bTagSuccess = true;
			Tag.NetSerialize(Ar, Map, bTagSuccess);
			bOutSuccess &= bTagSuccess;
		}
		else
		{
			FName TagName = Ar.IsSaving() ? Tag.GetTagName() : NAME_None;
			Ar << TagName;
			if (Ar.IsLoading())
			{
				Tag = (TagName != NAME_None) ? FGameplayTag::RequestGameplayTag(TagName, false) : FGameplayTag();
			}
		}
	}

	static void SerializeNameCompat(FArchive& Ar, UPackageMap* Map, FName& Name)
	{
		if (Map)
		{
			Map->SerializeName(Ar, Name);
		}
		else
		{
			Ar << Name;
		}
	}
}

uint16 FProjectileNetLaunch::QuantizeSpeedOverride(float SpeedCmPerSec)
{
	if (SpeedCmPerSec <= 0.0f)
	{
		return 0;
	}
	const int32 Quantized = FMath::Clamp(FMath::RoundToInt(SpeedCmPerSec / 10.0f), 1, 65535);
	return static_cast<uint16>(Quantized);
}

float FProjectileNetLaunch::DequantizeSpeedOverride(uint16 SpeedQ)
{
	return static_cast<float>(SpeedQ) * 10.0f;
}

bool FProjectileNetLaunch::NetSerialize(FArchive& Ar, UPackageMap* Map, bool& bOutSuccess)
{
	bOutSuccess = true;

	Ar << PredictionId;
	Ar << ConfigIndex;

	bool bSuccess = true;
	Origin.NetSerialize(Ar, Map, bSuccess);
	bOutSuccess &= bSuccess;

	Direction.NetSerialize(Ar, Map, bSuccess);
	bOutSuccess &= bSuccess;

	Ar << FireServerTime;
	Ar << SpreadSeed;
	Ar << SpeedOverrideQ;
	Ar << OwnerPlayerIndex;

	uint8 Flags = 0;
	if (Ar.IsSaving())
	{
		if (Token.IsBound())
		{
			Flags |= (1u << 3);
		}
		if (NetworkId && (PelletCount != 1 || PelletSpreadHalfAngleQ))
		{
			Flags |= (1u << 4);
		}
		if (NetworkId != 0)
		{
			Flags |= (1u << 0);
		}
		if (GroupTag.IsValid())
		{
			Flags |= (1u << 1);
		}
		if (GuidanceChannelId != 0)
		{
			Flags |= (1u << 2);
		}
	}
	Ar << Flags;

	if (Flags & (1u << 3))
	{
		Ar << Token.IssuerId << Token.ActivationId << Token.AttemptIndex << Token.PelletCount;
		bOutSuccess &= Token.IsValid() && (!PredictionId || FProjectileLaunchToken::IsValidBlock(PredictionId, Token.PelletCount));
	}
	else if (Ar.IsLoading())
	{
		Token = {};
	}

	if (Flags & (1u << 4))
	{
		Ar << PelletCount << PelletSpreadHalfAngleQ;
		bOutSuccess &= (Flags & 1u) && PelletCount && PelletCount <= FProjectileLaunchToken::MaxSupportedPelletsPerShot && PelletSpreadHalfAngleQ <= 9000;
	}
	else if (Ar.IsLoading())
	{
		PelletCount = 1;
		PelletSpreadHalfAngleQ = 0;
	}

	if (Flags & (1u << 0))
	{
		Ar << NetworkId;
	}
	else if (Ar.IsLoading())
	{
		NetworkId = 0;
	}

	if (NetworkId)
	{
		bOutSuccess &= FProjectileLaunchToken::IsValidBlock(NetworkId, PelletCount);
	}

	if (Flags & (1u << 1))
	{
		UE::MassProjectile::NetTypes::Private::SerializeTagCompat(Ar, Map, GroupTag, bOutSuccess);
	}
	else if (Ar.IsLoading())
	{
		GroupTag = FGameplayTag();
	}

	if (Flags & (1u << 2))
	{
		Ar << GuidanceChannelId;
	}
	else if (Ar.IsLoading())
	{
		GuidanceChannelId = 0;
	}

	return true;
}

bool FProjectilePredictionAck::NetSerialize(FArchive& Ar, UPackageMap* Map, bool& bOutSuccess)
{
	bOutSuccess = true;

	Ar << PredictionId;
	Ar << NetworkId;

	uint8 AcceptedByte = bAccepted ? 1 : 0;
	Ar.SerializeBits(&AcceptedByte, 1);
	if (Ar.IsLoading())
	{
		bAccepted = (AcceptedByte != 0);
	}

	if (bAccepted)
	{
		bool bSuccess = true;
		Ar << PelletCount << ServerPelletSpreadHalfAngleQ << ServerSpeedOverrideQ << ServerSpreadSeed;
		bOutSuccess &= FProjectileLaunchToken::IsValidBlock(PredictionId, PelletCount)
			&& FProjectileLaunchToken::IsValidBlock(NetworkId, PelletCount) && ServerPelletSpreadHalfAngleQ <= 9000;
		ServerOrigin.NetSerialize(Ar, Map, bSuccess);
		bOutSuccess &= bSuccess;

		ServerDirection.NetSerialize(Ar, Map, bSuccess);
		bOutSuccess &= bSuccess;
	}
	else if (Ar.IsLoading())
	{
		PelletCount = 1;
		ServerPelletSpreadHalfAngleQ = 0;
		ServerSpeedOverrideQ = 0;
		ServerSpreadSeed = 0;
		ServerOrigin = FVector::ZeroVector;
		ServerDirection = FVector::ForwardVector;
	}

	return true;
}

bool FProjectileNetCommand::NetSerialize(FArchive& Ar, UPackageMap* Map, bool& bOutSuccess)
{
	bOutSuccess = true;

	Ar << NetworkId;
	Ar << PredictionId;

	uint8 TypeByte = static_cast<uint8>(CommandType);
	Ar << TypeByte;
	if (Ar.IsLoading())
	{
		CommandType = static_cast<EProjectileNetCommandType>(TypeByte);
	}

	uint8 Flags = 0;
	if (Ar.IsSaving())
	{
		if (GroupTag.IsValid())
		{
			Flags |= (1u << 0);
		}
		if (CommandType == EProjectileNetCommandType::SetGuidanceTarget)
		{
			Flags |= (1u << 1);
		}
		if (GuidanceChannelId != 0)
		{
			Flags |= (1u << 2);
		}
	}
	Ar << Flags;

	if (Flags & (1u << 0))
	{
		UE::MassProjectile::NetTypes::Private::SerializeTagCompat(Ar, Map, GroupTag, bOutSuccess);
	}
	else if (Ar.IsLoading())
	{
		GroupTag = FGameplayTag();
	}

	if (Flags & (1u << 1))
	{
		uint8 ModeByte = static_cast<uint8>(GuidanceMode);
		Ar << ModeByte;
		if (Ar.IsLoading())
		{
			GuidanceMode = static_cast<EProjectileGuidanceMode>(ModeByte);
		}

		bool bSuccess = true;
		TargetLocation.NetSerialize(Ar, Map, bSuccess);
		bOutSuccess &= bSuccess;
	}
	else if (Ar.IsLoading())
	{
		GuidanceMode = EProjectileGuidanceMode::None;
		TargetLocation = FVector::ZeroVector;
	}

	if (Flags & (1u << 2))
	{
		Ar << GuidanceChannelId;
	}
	else if (Ar.IsLoading())
	{
		GuidanceChannelId = 0;
	}

	return true;
}

bool FProjectileNetTerminalEvent::NetSerialize(FArchive& Ar, UPackageMap* Map, bool& bOutSuccess)
{
	bOutSuccess = true;

	Ar << NetworkId;

	uint8 EventTypeByte = static_cast<uint8>(EventType);
	Ar << EventTypeByte;
	if (Ar.IsLoading())
	{
		EventType = static_cast<EProjectileImpactType>(EventTypeByte);
	}

	bool bSuccess = true;
	Location.NetSerialize(Ar, Map, bSuccess);
	bOutSuccess &= bSuccess;

	Normal.NetSerialize(Ar, Map, bSuccess);
	bOutSuccess &= bSuccess;

	Ar << SurfaceType;
	Ar << OwnerPlayerIndex;

	uint8 bHasOwnerPrediction{ static_cast<uint8>(OwnerPredictionId != 0) };
	Ar.SerializeBits(&bHasOwnerPrediction, 1);
	if (bHasOwnerPrediction)
	{
		Ar << OwnerPredictionId;
	}
	else if (Ar.IsLoading())
	{
		OwnerPredictionId = 0;
	}

	if (EventType == EProjectileImpactType::Stuck)
	{
		uint8 StickFlags = 0;
		if (Ar.IsSaving())
		{
			if (Map != nullptr && AttachedActor.IsValid())
			{
				StickFlags |= (1u << 0);
			}
			if (AttachedComponentName != NAME_None)
			{
				StickFlags |= (1u << 2);
			}
			if (BoneName != NAME_None)
			{
				StickFlags |= (1u << 1);
			}
		}
		Ar << StickFlags;

		if (StickFlags & (1u << 0))
		{
			UObject* Obj = Ar.IsSaving() ? AttachedActor.Get() : nullptr;
			if (Map)
			{
				bOutSuccess &= Map->SerializeObject(Ar, AActor::StaticClass(), Obj);
			}
			if (Ar.IsLoading())
			{
				AttachedActor = Cast<AActor>(Obj);
			}
		}
		else if (Ar.IsLoading())
		{
			AttachedActor.Reset();
		}

		if (StickFlags & (1u << 1))
		{
			UE::MassProjectile::NetTypes::Private::SerializeNameCompat(Ar, Map, BoneName);
		}
		else if (Ar.IsLoading())
		{
			BoneName = NAME_None;
		}

		if (StickFlags & (1u << 2))
		{
			UE::MassProjectile::NetTypes::Private::SerializeNameCompat(Ar, Map, AttachedComponentName);
		}
		else if (Ar.IsLoading())
		{
			AttachedComponentName = NAME_None;
		}

		RelativeLoc.NetSerialize(Ar, Map, bSuccess);
		bOutSuccess &= bSuccess;
	}
	else if (Ar.IsLoading())
	{
		AttachedActor.Reset();
		AttachedComponentName = NAME_None;
		BoneName = NAME_None;
		RelativeLoc = FVector::ZeroVector;
	}

	return true;
}

bool FProjectileNetGuidanceChannelUpdate::NetSerialize(FArchive& Ar, UPackageMap* Map, bool& bOutSuccess)
{
	bOutSuccess = true;

	Ar << ChannelId;

	bool bSuccess = true;
	Location.NetSerialize(Ar, Map, bSuccess);
	bOutSuccess &= bSuccess;

	return true;
}

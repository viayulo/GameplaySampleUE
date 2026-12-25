#include "Net/EquipmentTopologyNetSerializer.h"

#include "EquipmentAttachmentTypes.h"
#include "Serialization/Archive.h"

bool FEquipmentTopologyManifest::NetSerialize(FArchive& Ar, UPackageMap*, bool& bOutSuccess)
{
	Ar << bTopologyInitialized << TopologyRevision << TopologyDigest << ActiveModuleSerialId << ActiveModuleRequestId;
	uint32 Count = ExpectedNodeSerials.Num();
	Ar.SerializeIntPacked(Count);
	if (Count > MAX_uint16)
	{
		Ar.SetError();
		bOutSuccess = false;
		return false;
	}
	if (Ar.IsLoading()) { ExpectedNodeSerials.SetNum(Count); }
	for (int32& Serial : ExpectedNodeSerials) { Ar << Serial; }
	bOutSuccess = !Ar.IsError();
	return true;
}

#if UE_WITH_IRIS
#include "Iris/ReplicationState/PropertyNetSerializerInfoRegistry.h"
#include "Iris/Serialization/NetBitStreamUtil.h"
#include "Iris/Serialization/NetSerializerArrayStorage.h"
#include "Iris/Serialization/NetSerializerConfig.h"
#include "HAL/UnrealMemory.h"

namespace UE::Net
{
struct FEquipmentTopologyManifestNetSerializer
{
	static constexpr uint32 Version{ 1 };
	static constexpr bool bHasDynamicState{ true };
	using SourceType = FEquipmentTopologyManifest;
	using ConfigType = FNetSerializerConfig;
	static inline const ConfigType DefaultConfig{};

	struct QuantizedType
	{
		uint32 Revision;
		uint32 Digest;
		int32 Active;
		uint16 Request;
		bool bReady;
		FNetSerializerArrayStorage<int32> Nodes;
	};

	static bool Validate(FNetSerializationContext&, const FNetValidateArgs& Args)
	{
		return reinterpret_cast<const SourceType*>(Args.Source)->ExpectedNodeSerials.Num() <= MAX_uint16;
	}

	static void Serialize(FNetSerializationContext& Context, const FNetSerializeArgs& Args)
	{
		const auto& Q{ *reinterpret_cast<const QuantizedType*>(Args.Source) };
		auto* Writer{ Context.GetBitStreamWriter() };
		Writer->WriteBool(Q.bReady);
		WritePackedUint32(Writer, Q.Revision);
		Writer->WriteBits(Q.Digest, 32);
		WritePackedUint32(Writer, Q.Active);
		Writer->WriteBits(Q.Request, 16);
		Writer->WriteBits(Q.Nodes.Num(), 16);
		for (uint32 I{}; I < Q.Nodes.Num(); ++I) { WritePackedUint32(Writer, Q.Nodes.GetData()[I]); }
	}

	static void Deserialize(FNetSerializationContext& Context, const FNetDeserializeArgs& Args)
	{
		auto& Q{ *reinterpret_cast<QuantizedType*>(Args.Target) };
		auto* Reader{ Context.GetBitStreamReader() };
		Q.bReady = Reader->ReadBool();
		Q.Revision = ReadPackedUint32(Reader);
		Q.Digest = Reader->ReadBits(32);
		Q.Active = ReadPackedUint32(Reader);
		Q.Request = static_cast<uint16>(Reader->ReadBits(16));
		Q.Nodes.AdjustSize(Context, Reader->ReadBits(16));
		for (uint32 I{}; I < Q.Nodes.Num() && !Reader->IsOverflown(); ++I) { Q.Nodes.GetData()[I] = ReadPackedUint32(Reader); }
	}

	static void Quantize(FNetSerializationContext& Context, const FNetQuantizeArgs& Args)
	{
		const auto& S{ *reinterpret_cast<const SourceType*>(Args.Source) };
		auto& Q{ *reinterpret_cast<QuantizedType*>(Args.Target) };
		Q.bReady = S.bTopologyInitialized;
		Q.Revision = S.TopologyRevision;
		Q.Digest = S.TopologyDigest;
		Q.Active = S.ActiveModuleSerialId;
		Q.Request = S.ActiveModuleRequestId;
		Q.Nodes.AdjustSize(Context, S.ExpectedNodeSerials.Num());
		if (Q.Nodes.Num()) { FMemory::Memcpy(Q.Nodes.GetData(), S.ExpectedNodeSerials.GetData(), Q.Nodes.Num() * sizeof(int32)); }
	}

	static void Dequantize(FNetSerializationContext&, const FNetDequantizeArgs& Args)
	{
		const auto& Q{ *reinterpret_cast<const QuantizedType*>(Args.Source) };
		auto& S{ *reinterpret_cast<SourceType*>(Args.Target) };
		S.bTopologyInitialized = Q.bReady;
		S.TopologyRevision = Q.Revision;
		S.TopologyDigest = Q.Digest;
		S.ActiveModuleSerialId = Q.Active;
		S.ActiveModuleRequestId = Q.Request;
		S.ExpectedNodeSerials.Reset(Q.Nodes.Num());
		if (Q.Nodes.Num()) { S.ExpectedNodeSerials.Append(Q.Nodes.GetData(), Q.Nodes.Num()); }
	}

	static bool IsEqual(FNetSerializationContext&, const FNetIsEqualArgs& Args)
	{
		if (!Args.bStateIsQuantized)
		{
			return *reinterpret_cast<const SourceType*>(Args.Source0) == *reinterpret_cast<const SourceType*>(Args.Source1);
		}
		const auto& A{ *reinterpret_cast<const QuantizedType*>(Args.Source0) };
		const auto& B{ *reinterpret_cast<const QuantizedType*>(Args.Source1) };
		return A.bReady == B.bReady && A.Revision == B.Revision && A.Digest == B.Digest && A.Active == B.Active
			&& A.Request == B.Request && A.Nodes.Num() == B.Nodes.Num()
			&& (!A.Nodes.Num() || FMemory::Memcmp(A.Nodes.GetData(), B.Nodes.GetData(), A.Nodes.Num() * sizeof(int32)) == 0);
	}

	static void CloneDynamicState(FNetSerializationContext& Context, const FNetCloneDynamicStateArgs& Args)
	{
		const auto& Source{ *reinterpret_cast<const QuantizedType*>(Args.Source) };
		auto& Target{ *reinterpret_cast<QuantizedType*>(Args.Target) };
		Target.bReady = Source.bReady;
		Target.Revision = Source.Revision;
		Target.Digest = Source.Digest;
		Target.Active = Source.Active;
		Target.Request = Source.Request;
		Target.Nodes.Clone(Context, Source.Nodes);
	}

	static void FreeDynamicState(FNetSerializationContext& Context, const FNetFreeDynamicStateArgs& Args)
	{
		reinterpret_cast<QuantizedType*>(Args.Source)->Nodes.Free(Context);
	}
};
}

// Dynamic storage is zero-initialized and owned by the Iris clone/free callbacks.
template<> struct TIsPODType<UE::Net::FEquipmentTopologyManifestNetSerializer::QuantizedType>
{
	enum { Value = true };
};

namespace UE::Net
{
UE_NET_IMPLEMENT_SERIALIZER(FEquipmentTopologyManifestNetSerializer);
UE_NET_IMPLEMENT_FORWARDING_NETSERIALIZER_AND_REGISTRY_DELEGATES(EquipmentTopologyManifest, FEquipmentTopologyManifestNetSerializer);
}
#endif

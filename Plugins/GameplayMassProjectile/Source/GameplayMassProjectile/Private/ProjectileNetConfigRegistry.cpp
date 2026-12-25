#include "ProjectileNetConfigRegistry.h"
#include "MassEntityConfigAsset.h"
#include "UObject/SoftObjectPath.h"

uint16 UProjectileNetConfigRegistry::FindConfigIndex(const UMassEntityConfigAsset* Config) const
{
	if (!Config)
	{
		return InvalidConfigIndex;
	}

	const FSoftObjectPath TargetPath(Config);
	for (int32 Index = 0; Index < RegisteredConfigs.Num(); ++Index)
	{
		if (RegisteredConfigs[Index].Get() == Config || RegisteredConfigs[Index].ToSoftObjectPath() == TargetPath)
		{
			if (Index < static_cast<int32>(TransientIndexFlag))
			{
				return static_cast<uint16>(Index);
			}
			return InvalidConfigIndex;
		}
	}

	for (int32 Index = 0; Index < TransientTestConfigs.Num(); ++Index)
	{
		if (TransientTestConfigs[Index].Get() == Config)
		{
			if (Index < static_cast<int32>(TransientIndexFlag - 1))
			{
				return static_cast<uint16>(TransientIndexFlag | static_cast<uint16>(Index));
			}
			return InvalidConfigIndex;
		}
	}

	return InvalidConfigIndex;
}

UMassEntityConfigAsset* UProjectileNetConfigRegistry::ResolveConfig(uint16 ConfigIndex) const
{
	if (ConfigIndex == InvalidConfigIndex)
	{
		return nullptr;
	}

	if ((ConfigIndex & TransientIndexFlag) != 0)
	{
		const int32 TransientIndex = static_cast<int32>(ConfigIndex & ~TransientIndexFlag);
		if (TransientTestConfigs.IsValidIndex(TransientIndex))
		{
			return TransientTestConfigs[TransientIndex].Get();
		}
		return nullptr;
	}

	const int32 RegisteredIndex = static_cast<int32>(ConfigIndex);
	if (!RegisteredConfigs.IsValidIndex(RegisteredIndex))
	{
		return nullptr;
	}

	UMassEntityConfigAsset* Loaded = RegisteredConfigs[RegisteredIndex].Get();
	if (!Loaded && !RegisteredConfigs[RegisteredIndex].IsNull())
	{
		Loaded = RegisteredConfigs[RegisteredIndex].LoadSynchronous();
	}
	return Loaded;
}

uint16 UProjectileNetConfigRegistry::RegisterTransientConfigForTests(UMassEntityConfigAsset* Config)
{
	if (!Config)
	{
		return InvalidConfigIndex;
	}

	const uint16 Existing = FindConfigIndex(Config);
	if (Existing != InvalidConfigIndex)
	{
		return Existing;
	}

	const int32 NewIdx = TransientTestConfigs.Add(Config);
	if (NewIdx >= static_cast<int32>(TransientIndexFlag - 1))
	{
		TransientTestConfigs.Pop();
		return InvalidConfigIndex;
	}

	return static_cast<uint16>(TransientIndexFlag | static_cast<uint16>(NewIdx));
}

void UProjectileNetConfigRegistry::ClearTransientConfigsForTests()
{
	TransientTestConfigs.Reset();
}

const UProjectileNetConfigRegistry* UProjectileNetConfigRegistry::GetDefaultRegistry()
{
	return GetDefault<UProjectileNetConfigRegistry>();
}

UProjectileNetConfigRegistry* UProjectileNetConfigRegistry::GetMutableDefaultRegistry()
{
	return GetMutableDefault<UProjectileNetConfigRegistry>();
}

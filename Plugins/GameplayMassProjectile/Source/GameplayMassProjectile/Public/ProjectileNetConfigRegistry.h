#pragma once

#include "Containers/Array.h"
#include "CoreTypes.h"
#include "Engine/DeveloperSettings.h"
#include "UObject/SoftObjectPtr.h"
#include "UObject/WeakObjectPtr.h"
#include "ProjectileNetConfigRegistry.generated.h"

class UMassEntityConfigAsset;

/**
 * Project-wide deterministic registry mapping UMassEntityConfigAsset assets to compact 16-bit network ConfigIndex values.
 * Server validates every incoming ConfigIndex against this table before resolving the projectile config.
 */
UCLASS(Config=Game, DefaultConfig, meta=(DisplayName="Projectile Net Config Registry"))
class GAMEPLAYMASSPROJECTILE_API UProjectileNetConfigRegistry : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	static constexpr uint16 InvalidConfigIndex = 0xFFFF;
	static constexpr uint16 TransientIndexFlag = 0x8000;

	/** Deterministic ordered list of network-replicable projectile config assets. */
	UPROPERTY(Config, EditAnywhere, Category="Projectile|Net")
	TArray<TSoftObjectPtr<UMassEntityConfigAsset>> RegisteredConfigs;

	/** Returns the deterministic ConfigIndex for Config, or InvalidConfigIndex if unregistered. */
	[[nodiscard]] uint16 FindConfigIndex(const UMassEntityConfigAsset* Config) const;

	/** Resolves a network ConfigIndex back to its UMassEntityConfigAsset, or nullptr if invalid. */
	[[nodiscard]] UMassEntityConfigAsset* ResolveConfig(uint16 ConfigIndex) const;

	/** Registers a transient config asset for automation tests without modifying ini config files. */
	uint16 RegisterTransientConfigForTests(UMassEntityConfigAsset* Config);

	/** Clears transient test registrations. */
	void ClearTransientConfigsForTests();

	[[nodiscard]] static const UProjectileNetConfigRegistry* GetDefaultRegistry();
	[[nodiscard]] static UProjectileNetConfigRegistry* GetMutableDefaultRegistry();

private:
	UPROPERTY(Transient)
	TArray<TWeakObjectPtr<UMassEntityConfigAsset>> TransientTestConfigs;
};

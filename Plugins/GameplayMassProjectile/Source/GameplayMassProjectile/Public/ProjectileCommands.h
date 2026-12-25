#pragma once

#include "CoreTypes.h"
#include "Math/Vector.h"
#include "ProjectileNetTypes.h"
#include "ProjectileTypes.h"
#include "StructUtils/InstancedStruct.h"
#include "Templates/Function.h"
#include "UObject/NameTypes.h"
#include "UObject/WeakObjectPtr.h"
#include "ProjectileCommands.generated.h"

class USceneComponent;
struct FMassEntityManager;
struct FMassExecutionContext;
class UProjectileWorldSubsystem;

/**
 * Thread-safe command envelope enqueued into UProjectileWorldSubsystem::QueueCommand.
 */
USTRUCT(BlueprintType)
struct GAMEPLAYMASSPROJECTILE_API FProjectileCommand
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Projectile|Command")
	FProjectileHandle TargetHandle{};

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Projectile|Command")
	FInstancedStruct Payload;
};

/**
 * Command payload requesting immediate detonation of the target projectile.
 */
USTRUCT(BlueprintType)
struct GAMEPLAYMASSPROJECTILE_API FProjectileCmd_Detonate
{
	GENERATED_BODY()
};

/**
 * Command payload requesting immediate destruction of the target projectile.
 */
USTRUCT(BlueprintType)
struct GAMEPLAYMASSPROJECTILE_API FProjectileCmd_Destroy
{
	GENERATED_BODY()
};

/**
 * Command payload updating the target projectile's runtime guidance mode and target.
 */
USTRUCT(BlueprintType)
struct GAMEPLAYMASSPROJECTILE_API FProjectileCmd_SetGuidanceTarget
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Projectile|Guidance")
	EProjectileGuidanceMode Mode{EProjectileGuidanceMode::None};

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Projectile|Guidance")
	TWeakObjectPtr<USceneComponent> TargetComponent;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Projectile|Guidance")
	FName TargetSocketName{NAME_None};

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Projectile|Guidance")
	FVector TargetLocation{FVector::ZeroVector};

	uint32 ChannelId{0};
};

/**
 * Authoritative terminal reconciliation command queued from AProjectileNetManager::Multicast_TerminalEvents.
 */
USTRUCT()
struct GAMEPLAYMASSPROJECTILE_API FProjectileCmd_TerminalCorrection
{
	GENERATED_BODY()

	FProjectileNetTerminalEvent Event{};
};

/** Signature for custom command handlers registered by command struct type. */
using FProjectileCommandHandler = TFunction<void(
	UProjectileWorldSubsystem& /*Subsystem*/,
	FMassEntityManager& /*EntityManager*/,
	FMassExecutionContext& /*Context*/,
	const FProjectileHandle& /*TargetHandle*/,
	const FInstancedStruct& /*Payload*/)>;

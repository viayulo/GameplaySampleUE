# Maintenance — GameplayMassProjectileGAS

## Critical Invariants & Gotchas

| Area | Invariant / Trap |
|---|---|
| **Per-Target Context Cloning** | Multi-target penetrations and radial AoE detonations reuse a single template `FGameplayEffectSpec`. `UProjectileGASBridgeSubsystem` must clone both the spec and its `FGameplayEffectContext` per target so `HitResult`, `BoneName`, `Origin`, and `SetByCaller` values never bleed across targets or mutate the caller's handle. |
| **Source attribution** | Keep `SourceObject` for local listeners and filters. Use `GetNetworkSourceObject()` in effect contexts and cues. `DeadInstigatorAndWorldTrapAttribution` covers a local child with an explicit network source and a source without a separate network override. |
| **Dead Instigator & World Traps** | Always apply effects through `TargetASC->ApplyGameplayEffectSpecToSelf` so dead/destroyed instigators retain attribution and captured source tags. When no `CustomPayload` or instigator ASC exists (world traps), fall back to `UProjectileGASEffectTrait` (`FProjectileGASEffectConfigSharedFragment`). |
| **Predicted launch effects** | Build per-shot specs with the server bridge's `ServerPayloadBuilder`. Keep the builder world-scoped, preserve any existing payload, and validate the instigator and configured weapon on the server. |
| **Cue deduplication** | Distinct nonzero network IDs identify different shots even when players reuse a prediction ID. A locally predicted cue can still match its server confirmation. |
| **Damage GE Cue Policy** | Damage `UGameplayEffect` classes referenced by `UProjectileGASEffectTrait` must **not** carry embedded `GameplayCues`. Visuals come from NDC in `GameplayMassProjectileFX`; optional reaction cues route through `UGameplayCueManager::ExecuteGameplayCue_NonReplicated`. Enforced by `UProjectileGASEffectTrait::ValidateGameplayEffectHasNoCues`, `ValidateDamageEffectCues`, and `IsDataValid`. |
| **Cue Dedupe & Dedicated Server Skip** | Extra non-replicated cues skip on dedicated servers and world-only hits without a target actor, and deduplicate across predicted/reconciled events within `CueDedupeDistanceCm` (`ExecutedCueHistory`). |
| **Module Boundary Rule** | `GameplayMassProjectile` and `GameplayMassProjectileEditor` must never take a hard dependency on `GameplayMassProjectileGAS`. Per-trait validation works through `UProjectileConfigValidator` forwarding `IsDataValid`. |
| **DLL Export & IWYU** | Public symbols use `GAMEPLAYMASSPROJECTILEGAS_API`. Follow strict UE IWYU (never include `CoreMinimal.h`, `Engine.h`, or `UnrealEd.h`). Do not add copyright/license banners to new or edited files. |
| **Test Helper Gotchas** | `Private/Tests/ProjectileGASTestHelpers.h` must `#include "AbilitySystemComponent.h"` before `ATTRIBUTE_ACCESSORS_BASIC(...)`. Keep `TStrongObjectPtr` guards on transient `UMassEntityConfigAsset`s when calling `CollectGarbage` in tests. |

## Extension Playbook

### Adding a New `SetByCaller` Gameplay Tag
1. Declare `extern GAMEPLAYMASSPROJECTILEGAS_API FNativeGameplayTag SetByCaller_Projectile_<Name>;` in `Source/GameplayMassProjectileGAS/Public/ProjectileGASTags.h`.
2. Define it with `UE_DEFINE_GAMEPLAY_TAG_COMMENT` in `Source/GameplayMassProjectileGAS/Private/ProjectileGASTags.cpp`.
3. Populate it in `UProjectileGASBridgeSubsystem::HandleImpactsBatch` and/or `HandleDetonationsBatch` (`Private/ProjectileGASBridgeSubsystem.cpp`).
4. Assert validity and propagation in `Private/Tests/ProjectileGASTests.cpp`.

### Extending `FProjectileGASPayload`
1. Add the field with `UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Projectile|GAS")` and `{}` default initialization in `Public/ProjectileGASTypes.h`.
2. Add corresponding fallback config fields on `FProjectileGASEffectConfigSharedFragment` if designers need asset-level defaults.
3. Consume it in `UProjectileGASBridgeSubsystem` while preserving per-target isolation.

### Adding a GAS Automation Test
1. Reuse local test actors/GEs in `Private/Tests/ProjectileGASTestHelpers.h`.
2. Add the test in `Private/Tests/ProjectileGASTests.cpp` named `GameplayMassProjectile.GAS.<TestName>`.
3. Use `UE::MassProjectile::GASTests::MakeConfig(Core, Net)` for the base config. Omit `Net` for defaults and add any GAS traits the case needs.
4. Rebuild the host project’s Development Editor target and run the [GAS bridge tests](README.md#run-gas-bridge-tests) with the `GameplayMassProjectile.GAS.` filter.

The GAS tests include `ServerPayloadFromValidatedLaunch`, which verifies that rejected requests bypass spec construction and a validated request damages its target without a fallback trait. `CuePolicyAndDamageGEValidator` also checks two server shots with the same player-local prediction ID. `Beam.CommittedPulses` checks per-pulse effects, filtering, context isolation and the absence of damage between payments.

`Water.PaidFlight` checks delayed hits after release, independent effect payloads, config fallback and the absence of gameplay effects from visual samples. `Spray.DamageAndHealing` checks damage and positive healing on multiple recipients, per-target falloff, target filtering, shared ASC deduplication and source spec isolation.

`Area.EntryPulseExit` verifies that a cloud outlives its projectile, keeps a single entry effect per ASC and removes it on departure or expiry. `Area.OverlappingZones` checks that each area removes its own effect handle and scales its own pulse spec.

### Gameplay cue discovery

UE searches all of `/Game/` when `GameplayCueNotifyPaths` is empty. For projects with cue assets, set **Gameplay Abilities Settings → Gameplay Cue → Gameplay Cue Notify Paths** to the directories containing the project's cue notifies and restart the editor. This host setting affects all abilities. The plugin leaves it unchanged.

## Known Technical Debt

Automated scan of `Source/` (excluding `Intermediate/` and `Binaries/`) found **0** `TODO`, `FIXME`, `HACK`, or `XXX` markers.

| Area | Observation | Location |
|---|---|---|
| Packaging Filter | `Config/FilterPlugin.ini` contains only default template comments; review before adding non-standard files to package. | `Config/FilterPlugin.ini` |

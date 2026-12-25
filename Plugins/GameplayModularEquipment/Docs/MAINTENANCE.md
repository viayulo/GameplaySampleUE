# Maintenance Rules, Invariants & Extension Playbook

## 1. Critical Invariants & Gotchas

### Module Boundary Rules
- Keep Core free of GameplayAbilities, StateTree, Enhanced Input and Common dependencies.
- GAS and XR may depend on Core independently. The game can supply higher-level orchestration in a separate module.
- Keep asset tooling and editor dependencies in the editor module. Guard runtime validation with `WITH_EDITOR`.

### UHT, DLL Export & IWYU Hygiene
- **Zero `CoreMinimal.h`:** All plugin headers use direct IWYU includes (e.g., `GameplayTagContainer.h`, `Misc/Optional.h`, `Templates/SubclassOf.h`). Do not reintroduce `#include "CoreMinimal.h"`.
- **`MinimalAPI` & `UE_API` Pairs:** Public `UCLASS` declarations use `UCLASS(MinimalAPI, ...)` paired with `#define UE_API <MODULE>_API` / `#undef UE_API` and per-member `UE_API` exports. Never combine class-level `UE_API` with `MinimalAPI`.
- **Debug Macro Reflection Trap:** Never declare `UPROPERTY` or `UFUNCTION` inside `#if WITH_GAMEPLAY_DEBUGGER` blocks — UHT treats preprocessor `#if WITH_GAMEPLAY_DEBUGGER` inconsistently with Shipping/Editor C++ compilation.
- **Automation Test Reflection Trap:** Put all reflected test `UCLASS` / `USTRUCT` helpers in `Private/Tests/*TestTypes.h` **without** `#if WITH_DEV_AUTOMATION_TESTS` or `#if WITH_EDITOR` guards, and include only runtime headers there.
- **Brace Initialization:** Use brace initialization (`Type Name{ Value };`) for member default initializers across plugin structs and classes.
- **`MustImplement` Script Path & Validation:** When restricting `TSubclassOf<AActor>` properties to `UEquipmentActorInterface` (such as `FEquipmentComponent_EquipmentActor::ActorClass` in `CommonEquipmentComponents`), use `meta = (MustImplement = "/Script/GameplayModularEquipment.EquipmentActorInterface")` (no `U` prefix) and mirror the check in `#if WITH_EDITOR` `ValidateComponent`.
- **Complete Types for Inline `TWeakObjectPtr` Assignments:** Any header assigning to `TWeakObjectPtr<T>` inside inline functions (including `_Implementation` overrides in `*TestTypes.h`) must `#include` `T`'s header rather than forward-declaring `T`, since UHT's `.gen.cpp` compiles headers standalone.

### Shipping & Constructor Safety Traps
- CDO constructors can run before Gameplay Tags and asset systems initialize. Defer `NewObject` and tag resolution until the owning service is ready.
- Global system CDOs hold no per-item handles. Keep handles private to their integration, release them on teardown and check identities again after callbacks. Latent work must tolerate unslotting and controller changes.
- **Blueprint `Wait` Task Name Collision:** Never name a `UAbilityTask` factory `static` function the same as a private member variable (triggers MSVC `C2365` / `C2440`; see `AbilityTask_EquipmentTriggerWait.h`).

### Manager changes and asset lifetime

- In `Tests/EquipmentTestManager.h`, `UE::Equipment::Tests::MakeTestManager({ Primary, Secondary })` creates slots from tags and isolates the system registry. Pass a registry as the second argument to share it across simulated peers.
- For actors that need BeginPlay without an engine world context, use `UE::Equipment::Tests::FScopedTestWorld` from `Tests/EquipmentTestWorld.h`. Check `World` before spawning actors. The fixture ends play and destroys the world on scope exit.
- In an in-memory reload fixture, call `UE::Equipment::Tests::AddReloadCoordinator(*Manager)` from `Tests/EquipmentTestManager.h` on each simulated peer. Test the same setup with `MakeTestManager` alone. Without the coordinator, `QueryBalance` should report `bCanReload = false` for an otherwise reloadable pool while unrelated equipment actions remain available.
- Keep runtime access in `FEquipmentManagerAccess` and `FEquipmentInstanceAccess` within Core. Add a narrowly scoped operation when a helper needs it. Keep test-only access separate.
- `Equipment.Core.Input` covers cancellation inside a consumer or observer and item removal during a server press. Check both the delivered observer sequence and the outgoing batch. An observer skipped by cancellation must receive neither edge.
- `Equipment.GAS.AbilitySet` grants an ability during an active press and revokes the original item during release. Preserve the ability list lock around GAS input and revalidate each activation after callbacks. `Equipment.GAS.AttachmentAbilities` covers an inactive module, an active trigger and a non-cancelling ability that finishes after detachment. Check the grant mapping for the exact ASC, handle and component index at each input edge.
- `Equipment.Core.Trigger` covers removal inside a veto callback. `Equipment.Core.Manager` checks stale IDs across the shared request sequence at wraparound. When testing nested mode changes in multiplayer, verify both server mode changes in order. A final mode matching the initial value alone cannot prove delivery.
- `Equipment.Core.Manager` exercises stale and unresolved server requests, independent hand swaps, nested requests, replicated point conflicts and acknowledgements arriving after slot updates. It invokes server handlers and simulates replication. Add [dedicated server tests](README.md#dedicated-server-regression-tests) in your project for reliable RPC delivery, replacement of an item with the same definition and owner-only acknowledgements.
- `Equipment.Core.Attachments` exercises the readiness gate, delayed state and shot delivery, stale loads, revision wrap, selection acknowledgements and reparenting. Keep both state-first and topology-first removal cases. An early future row must survive an intermediate commit. An outgoing row must remain writable until its final teardown hook.
- The wire format lives in `EquipmentTopology.cpp` and `Net/EquipmentTopologyNetSerializer.cpp`. After changing identifiers or state rows, test generic replication and Iris with the [server and client in separate processes](README.md#separate-process-check). Never put a local child pointer in a replicated property, RPC, cue or effect context.
- Put editor-based transport tests in an editor-only module in your project. Use public requests on the owning client, change possession on authority and wait for observable state on both clients. Keep the test definition registered until teardown so each item can resolve its replicated primary asset ID. Reuse gameplay tags registered by a runtime module.
- If you use CQTest to duplicate an unsaved map for each peer, mark the test PIE worlds as having stable network names during initialization so the generic driver can resolve the persistent level and its world settings. Remove any world delegates at teardown and release possession before the connections close.
- `Equipment.Core.Loadout` exercises slot reuse during transfer checks, duplicate snapshot entries, nested resets from slot hooks and direct restores during teardown or conflict stows. Keep the generation checks around each callback that can start newer work.
- When changing loadout validation, check [application reports](API_AND_CONFIG.md#loadout-application-reports) for mixed inputs, missing defaults and rejected component records. `Equipment.Core.Loadout` checks the authority report, summary and Gameplay Debugger counts. Preserve the source indices when filtering entries.
- `Equipment.Core.Foundation.EventBus` and `Equipment.Core.Manager` exercise event feedback and deferred slot changes. A limit warning indicates a callback loop or an oversized burst. The manager regression reuses a slot at the limit, forces GC before the next tick and checks exactly one teardown with the original reason. It collects again to check that the manager released the removed item.
- Use the [manager responsibility table](ARCHITECTURE.md#manager-implementation) to locate the implementation. Keep reflected properties, RPCs and replication callbacks on the component. The helpers borrow the component for one call. Avoid capturing a helper's `this` in deferred work.
- Keep definition requests scoped. `FEquipmentDefinitionLoad::Track` accepts a fresh unmanaged handle and a pending field on its owner. A completed request holds its assets until application finishes. Cancel via `FEquipmentDefinitionLoad::Cancel` so the old callback cannot consume a newer request. Do not call `UnloadPrimaryAsset` from an equipment removal hook.
- `Equipment.Core.Manager` covers a shared two-blocker swap, reentrant handle replacement, client readiness cleanup and garbage collection across 16 soft-default replacements with two managers. Keep `RegisterDefinitionForTest` out of collection tests because that registry intentionally pins its definitions. `Equipment.Core.Input` covers held-input cancellation across replicated replacement.
- For a catalog check in multiplayer PIE, alternate between previously unloaded definitions, share one between two pawns and remove it from each in turn. After garbage collection, inspect the remaining runtime references with `obj refs`. Account for editor references and independent project loads when measuring residency.

### Saved component identity
- Snapshots and transfers match the exact component struct path, nonempty `PersistenceId` and scope. Keep each key stable and unique within the exact type. Changing a key or reusing it for another component can lose or misapply saved state.
- `Equipment.Core.Loadout` covers reordering, removal, collisions, scope and type checks, transfers, provider failures and timeouts.

---

## 2. Extension Playbook

### Recipe 1. Add an optional component

For at most one record per definition, place `EQUIPMENT_SINGLETON_COMPONENT(FMyEquipmentComponent)` on the family base. Derived records share the family. The definition validator reports duplicates and the Details panel marks the family. Leave the macro off for repeatable records such as resource pools.

1. Derive an immutable `FEquipmentComponent_<Name>` from `FEquipmentComponent`. Declare owned state types derived from `FEquipmentComponentState` and use `EQUIPMENT_COMPONENT_STATES(RepStateOrVoid, LocalStateOrVoid)`. Use `void` where no row is necessary. Pure data components can return false from `RequiresGlobalSystem()`.
2. Give the component only its own data and explicit inputs. Declare `GetLocalReadModelType` and publish copied values with `PublishLocalReadModel`. Reflected models and payloads reject object, interface and delegate fields recursively, including inside containers and dynamic instanced structs. Review native fields such as `FDelegateHandle` separately because reflection cannot inspect them. Place rules that combine components in ordered Local steps or the game's Global system. Missing required input skips a step. A missing feature must leave other equipment operations usable.
3. For engine integration, derive `UEquipmentGlobalSystem_<Name>` from `UEquipmentGlobalSystem`. Override `GetTargetComponentType` and the relevant lifecycle, input, replication or `DeliverSignal` hooks. Use the bound `FEquipmentGlobalContext` only during the call. Read `GetReplicatedState<T>()` or `GetLocalState<T>()`. Check `EditReplicatedState<T>()` before authority writes and call `MarkReplicatedStateDirty()` after changes.
4. Validate owned config in `ValidateComponent(int32 ComponentIndex, FDataValidationContext& Context) const` under `WITH_EDITOR`. Put integration checks in `ValidateBinding` or subscribe to `UEquipmentDefinition::OnValidateDefinition()` and unsubscribe during module shutdown. Under `WITH_GAMEPLAY_DEBUGGER` use `GetGameplayDebuggerInfo` for component-only values and `DescribeIntegration` for live engine diagnostics.
5. For saved state implement `GetStatePersistence`, then use the Global system's `PreparePersistentState` and `OnPersistentStateRestored` on detached or freshly allocated rows. Preserve the state type and rebase saved times on the destination clock. In-memory transfers can copy transient fields, so clear session-specific bookkeeping.

See [Ability Set config](../Source/GameplayModularEquipmentGAS/Public/Components/EquipmentComponent_AbilitySet.h) and its [Global system](../Source/GameplayModularEquipmentGAS/Public/GlobalSystems/EquipmentGlobalSystem_AbilitySet.h). To control registration, return false from `ShouldAutoRegister()`. Register the CDO before slotting on every peer. Unregister to prevent new bindings and unslot existing items before unloading the provider module. To replace a live system, remove and re-add the item with its persistent snapshot. See [initialization and lifecycle](ARCHITECTURE.md#2-initialization--lifecycle-order).

### Recipe 2: Add a New Trigger Mode
1. Declare an immutable `FTriggerMode_<Name> : public FEquipmentTriggerMode` with `UPROPERTY(EditDefaultsOnly)` tuning fields (`ClampMin`/`UIMin`/`UIMax`) and a `/** ... */` doc comment tooltip on every designer-facing `UPROPERTY`. Use `Units = "s"` on duration fields and omit `Units` metadata on RPM fields (to avoid UE unit-conversion display mismatches).
2. If per-weapon mode state is needed beyond `FEquipmentTriggerRuntimeState`, declare `FTriggerModeState_<Name> : public FEquipmentTriggerModeState` and return its `StaticStruct()` from `GetModeStateType()`.
3. Override `OnPress`, `OnRelease`, `OnWaitElapsed`, `OnTriggerResult`, `OnCancel`, `GetNormalizedProgress`, and `#if WITH_GAMEPLAY_DEBUGGER` `GetGameplayDebuggerInfo`. Use `FEquipmentTriggerScheduler` for drift-free RPM intervals.
4. Use `Context.ScaleRPM` and `Context.ScaleDuration` for equipment-adjusted rates. Emit `FEquipmentTriggerEvent::MakeFire(ShotCount, NormalizedPower, bBypassCadence, EventTag)`. A mode supplies intent and timing. The action handles costs and launch.
5. See `Source/GameplayModularEquipment/Public/Trigger/TriggerMode_Instant.h` and `TriggerMode_Safety.h`, plus the trigger modes in Common.

#### Reading the wielder's tags

A custom mode can read `Context.GetOwnerTags()` during each trigger callback. For example, derive from `FTriggerMode_SemiAuto` and give the mode an immutable `FGameplayTagQuery CoverQuery` that requires `State.InCover` and excludes `State.Aiming`. Delegate allowed presses to the base mode to preserve its cadence and buffering.

```cpp
FEquipmentTriggerEvent OnPress(const FEquipmentTriggerContext& Context) const override
{
    const FGameplayTagContainer& Tags{ Context.GetOwnerTags() };
    return CoverQuery.Matches(Tags) ? Super::OnPress(Context) : FEquipmentTriggerEvent::MakeBlocked();
}
```

For a single condition, `Tags.HasTag(InCoverTag)` also matches children such as `State.InCover.Low`. Use `Tags.HasTagExact(HasteTag)` for an exact match. Register the tags in your game and set the mode's tag fields or query accordingly.

The context owns a copy. The reference stays stable during the callback, even if a synchronous effect changes the wielder's tags. Read it again in `OnWaitElapsed` to check a held trigger. A tag change alone leaves the selected mode, chamber time and pending wait intact. Keep any decision needed across a wait in per-instance mode state and let the context expire.

A native driver can supply tags without GAS. Use the granting source's `DispatchTrigger` for each step so the effective mode, Local rate adjustments and runtime state are resolved together. An unresolved selector returns false. Omitting `Input.Tags` supplies an empty snapshot.

```cpp
FEquipmentTriggerInput Input;
Input.Step = EEquipmentTriggerStep::Press;
Input.Now = Now;
Input.TriggerRate = TriggerRate;
Input.ChargeRate = ChargeRate;
Input.Tags = OwnerTags;
FEquipmentTriggerOutput Output;
if (Source.DispatchTrigger(Selector, Input, Output))
{
    HandleTriggerEvent(Output.Event, Output.PreviousDeadline, Output.NextDeadline);
}
```

Here `Source` is a `UEquipmentInstance&` and `HandleTriggerEvent` is the game's event handler. Feed the result of a fire batch back with `EEquipmentTriggerStep::Result` and `Input.bSucceeded`. Send `Cancel` on cancellation and `ClearHeld` on ordinary early completion so a release-sensitive mode cannot fire again during cleanup.

##### Granting a temporary tag with a Gameplay Effect

1. Register `Buff.Haste` in the game and assign it to the custom mode's `HasteTag`.
2. In the Gameplay Effect's **Class Defaults → Duration**, set **Duration Policy** to **Has Duration** and **Duration Magnitude** to 5 seconds. Under **Components**, add **Grant Tags to Target Actor** and put `Buff.Haste` in **Add Tags**.
3. Apply the effect to the wielder's Ability System Component (ASC). `Context.GetOwnerTags().HasTagExact(HasteTag)` is true during the grant and false on the first callback after the last grant ends.

The snapshot reports presence only. The effect needs no numeric modifier. The mode decides how to respond, and the game supplies any tags the owning client needs for prediction.

### Recipe 3. Manage GAS effects for an action

1. Add `GameplayModularEquipmentGAS` to the integrating module and include `EquipmentGameplayEffects.h`. In the authority action, call `FEquipmentGameplayEffects::Begin(Source)`. Check the returned pointer. A detached source, client or unavailable ASC leaves this feature inactive.
2. Keep the returned `TSharedPtr<FEquipmentGameplayEffects>` on the action. Use `ExecuteCue` for a one-shot cue, `StartLoop` for a persistent cue and `ApplyEffect` for a grant. Use distinct loop tags per ASC. Removable effects require **No Stacking**. Pass `bRemoveOnEnd = false` only for effects with a separate GAS lifetime.
3. Call `End()` when the action ends, is canceled or loses its owner. Unslotting or dropping the last shared reference also cleans up. For grants following slot or equip lifetime directly, choose the [Ability Set grant policy](API_AND_CONFIG.md#revocable-effects).
4. Run `Equipment.GAS.ActionEffects` and `Equipment.GAS.AbilitySet`. Check two concurrent sources, reentrant removal and cleanup on the original ASC.

### Recipe 4: Expose a New Equipment Asset in Content Browser
1. In the owning plugin's editor module, include `EquipmentDataAssetEditor.h`. Keep concrete definitions and factories in `Private/`. A dependent plugin can use `GameplayModularEquipmentEditor` without adding a reverse dependency.
2. Derive `UAssetDefinition_<Asset>` from `UAssetDefinition_EquipmentDataAsset`. Implement `GetAssetClass()`, `GetAssetDisplayName()` and `GetAssetDescription()`. The base defaults to **Core** and its amber stripe. For **Input**, override `GetAssetSection()` and return `GetInputSection()`. For a new section, return a reference to a static `FEquipmentAssetSection` with a localized label and an sRGB `FColor`. The base uses that section for both `GetAssetCategories()` and `GetAssetColor()`.
3. Derive `U<Asset>Factory` from `UEquipmentDataAssetFactory` and set `SupportedClass` to the same native data asset class in its constructor. See `Private/AssetDefinition_EquipmentInputRoutingPolicy.h` and its implementation.
4. Add `<Asset>_16.svg` and `<Asset>_64.svg` under the owning plugin's `Resources/Icons/` directory and register `ClassIcon.<Asset>` / `ClassThumbnail.<Asset>` in that editor module's `FSlateStyleSet`.
5. With CommonEquipmentComponents enabled, add the type, expected section, color and default name to `EquipmentAssetMenuTests.cpp`. Run `Equipment.Editor.AssetMenu` (and `Equipment.Core.Editor.AssetIcons` for Core assets) to verify the Content Browser entry, stripe color, factory and icons.

### Recipe 5: Write an Automation Spec Test
1. Define all reflected `UCLASS` / `USTRUCT` test types in `Private/Tests/*TestTypes.h` with **no** `#if WITH_DEV_AUTOMATION_TESTS` or `#if WITH_EDITOR` wrappers.
2. Wrap the test `.cpp` implementation in `#if WITH_DEV_AUTOMATION_TESTS`. Add `&& WITH_EDITOR` when a test needs editor APIs.
3. Create a local `UEquipmentGlobalSystemRegistry`, call `RebuildRegistry()`, and inject via `Manager->SetGlobalSystemRegistryOverrideForTest(Registry)` to isolate tests from unrelated engine CDOs. Reset `inline` test counters before each `It(...)`.
4. See `Source/GameplayModularEquipment/Private/Tests/EquipmentManagerTests.cpp` and `EquipmentLocalSystemsTests.cpp`. Use `FEquipmentTestAccess` for fixture state injection only. Keep production tests of feature behavior on the public commands and read-only snapshots.

Run the [plugin automation tests](README.md#run-automation-test-suites-equipment) with the `Equipment.Core.` filter. `Equipment.Core.Foundation` checks discovery, priority and suppression. `Equipment.Core.Manager` covers replacement through teardown, queued swaps and stale timers. `Equipment.Core.Input` checks cancellation during dispatch and presses accepted just before equip completes. `Equipment.Core.Loadout` drives overlapping completions through the Blueprint request helper.

If the GAS module is enabled, also run `Equipment.GAS.EquipmentTrigger` for possession changes, delayed fire and cost-free shot attempts. `Equipment.GAS.ResourceAndReload` checks prediction keys on delayed shots, partial batches and activation rejection.

When changing components, modes or Local steps, review direct lookups, cross-component calls and public state or value fields, including nested records, macros, indirect calls and game-defined event payloads. Run `Equipment.Core.Foundation.ComponentOwnership` and `Equipment.Core.LocalSystems.Schedule` to check isolated writes, preset order, reentrancy and cleanup. In your integration tests, exercise empty and complete definitions, each component alone and each omission.

When changing module dependencies, check the plugin descriptors, included sources and `.Build.cs` dependencies for each [combination of integrations](README.md#select-integrations-for-a-source-distribution) you distribute. Build each combination in a clean host project to catch undeclared dependencies.

### Recipe 6: Implement Visual Reactions on a Spawned Equipment Actor
1. Add `UEquipmentActorInterface` to the spawned `AActor` (in Blueprint via **Class Settings -> Interfaces -> Add -> EquipmentActorInterface**, or in C++ by inheriting `public IEquipmentActorInterface`).
2. Override only the reactions you need (`OnEquipmentSlotted`, `OnEquipmentUnslotted`, `OnEquipmentEquipBegin`, `OnEquipmentEquipped`, `OnEquipmentUnequipBegin`, `OnEquipmentUnequipped`, `OnEquipmentEvent`). Each receives `const FEquipmentActorPresentation& Presentation`. The value identifies the item by `InstanceSerialId` within its manager and carries `SlotTag` and an optional `ActiveWieldingPoint`. Keep gameplay authority in the game or Global systems.
3. Respect `bInstant` on transition hooks for predicted rollback, skipped transitions and late binding. Branch on `Event.EventTag` in `OnEquipmentEvent`. Common sends the tag and payload on a separate event with an empty `Instigator`. Author presentation payloads as values only. Never embed live item, manager, actor or subsystem references in them.
4. **References:** `Source/GameplayModularEquipment/Public/EquipmentActorInterface.h` and `Plugins/CommonEquipmentComponents/Source/CommonEquipmentComponents/Private/GlobalSystems/EquipmentGlobalSystem_EquipmentActor.cpp`.

### Recipe 7: Configure Ammo, Quivers, Energy/Overheat, Consumables & Reloads
1. Implement `UEquipmentResourceProviderInterface` on your pawn, player state or inventory component, or register it with `SetResourceProvider`. Implement [exact shot debits](API_AND_CONFIG.md#shot-costs-and-resource-providers) separately from partial reload withdrawals. Keep provider mutations synchronous and avoid callbacks that tear down equipment during a debit.
2. Add `FEquipmentComponent_Resource` (`Plugins/CommonEquipmentComponents/Source/CommonEquipmentComponents/Public/Components/EquipmentComponent_Resource.h`) to `UEquipmentDefinition::Components`:
   - **Guns and shotguns** use `StorageMode = PerItem` and `RefillMode = ManualReload`. Only `FullMagazine` supports `bDiscardRemainingOnReload`. With `SingleUnit`, each successful insert retains earlier rounds so `bLoopUntilFull` can stop at capacity even with infinite reserve.
   - **Bows / Crossbows:** Either `StorageMode = DirectFromProvider` (draws directly from quiver) or `PerItem` (`MaxCapacity = 1.0`, a `SingleUnit` stage).
   - **Energy / Overheat Weapons:** `StorageMode = PerItem`, `RefillMode = PassiveRegen` (or `ManualAndPassive`), zero-tick lazy math via `RegenRatePerSecond` / `RegenDelaySeconds`, optional `bOverheatWhenDepleted` + `OverheatRecoveryRatio`.
   - **Consumables (Grenades / Medkits):** `StorageMode = PerItem`, `RefillMode = None`, `DepletionPolicy = RemoveItemWhenEmpty` (auto-unslots with `EquipmentTags::RemoveReason_Consumed`).
3. For paid fire, enable **Charge Equipment** on `UGameplayAbility_EquipmentTrigger` and select the pool and amount. Check the mechanical lock separately even for free shots. For manual reload, add the pawn's reload coordinator and grant `UGameplayAbility_EquipmentReload` (`EquipmentTags::Action_Reload`). The reload grant blocks fire by default. Opt into interruption only for eligible shots. See the [reload driver and input workflow](API_AND_CONFIG.md#reload-commits-and-hud-events).
   - For manual actions add [reload bindings](API_AND_CONFIG.md#interaction-input) to the granting source. Validate both empty and tactical paths, including the mandatory operation on resume. Check that changing controller, stowing, removing the source or losing the provider can end an indefinite wait. Keep the source usable while stowed only when both the grant and binding allow it.
   - Run `Equipment.XR` for simulated crossings and controls. Verify the coordinator's interaction RPCs and receipts on a [dedicated server](README.md#dedicated-server-regression-tests) and in [separate processes](README.md#separate-process-check). Test both hand assignments on each target runtime. Check grip loss, tracking recovery, geometry alignment, vibration timing and prop restoration during interruption.
4. A resource Global system implements `MatchesResourceComponent` with component data. Match the exact ID for named requests and accept an empty ID for primary selection. The payment path enforces uniqueness. Override `SupportsReloadBinding` if the configuration rules out manual reload. A Global validator can use `UEquipmentDefinition::ValidateResourceBinding` for named or reload selections. Check an empty payment selector for uniqueness separately.
   - Read `Context.ResourceOperation` in the commit hook and implement `ResolveResourceOperation` for rejection and activation end. Use the same operation on each peer. Publish debit events and depletion through `Context.Instance.DispatchResourceNotification`. Capture values and weak identities because the execution context and borrowed state views can expire before callbacks run.
   - Run `Equipment.GAS.ResourceAndReload` to check refusal before GAS cost application and predicted debits. Its test Global system exercises the contract independently of Common.
5. `Equipment.GAS.ResourceAndReload` covers late cost refusal, the last paid shot, predicted reloads, both stow policies and the existing deadline after cancellation was refused, including a reserve change during that wait. Run `Equipment.Core.Input` to verify that two tags bound to the same action each deliver one release or cancellation.
6. For [dedicated server tests](README.md#dedicated-server-regression-tests), use finite reserves on separate player states. Wait for both clients to see the first shell before changing possession or the reserve provider so replication cannot skip the intermediate balance. Count GAS cancellation requests before the driver can discard them. Expect one on predicted stow and zero from the former owner after possession changes.

---

## 3. Technical Debt & Watchpoints

| Area | Location | Observation & Impact |
| :--- | :--- | :--- |
| Unused Module Dependency | `Source/GameplayModularEquipment/GameplayModularEquipment.Build.cs` | Lists `"DeveloperSettings"` in `PublicDependencyModuleNames`, though no `UDeveloperSettings` subclass exists yet (tuning uses per-component properties, CVars, and `DefaultEngine.ini`). |
| Host `.ini` Dependency | Host project `Config/` | Configure `PrimaryAssetTypesToScan` in `DefaultGame.ini` for equipment definition discovery. For Iris, configure `InstancedStruct.MaxCachedReplicationStateDescriptors` in `DefaultEngine.ini`. |
| Optional integrations | `UEquipmentDefinition`, `UEquipmentLocalSystemPreset` | Keep missing-feature cases in the tests. A skipped step must leave unrelated steps active. Validate malformed selectors and refused payments independently. |

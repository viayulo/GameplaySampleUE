# Maintenance Rules, Invariants & Extension Playbook

## 1. Critical Invariants & Gotchas

### Module Boundary Rules
- When adding a dependency, compare the plugin descriptor and each affected `.Build.cs` with the [dependency matrix](ARCHITECTURE.md#dependency-matrix-uplugin--buildcs). Verify that the base runtime and editor modules build without the HUD, MVVM, GAS or Mass modules. Test both projectile bridges in the full build. Check components, Local systems and trigger modes for access to live objects or other components' state, including through indirect calls and macros.
- **`CommonEquipmentComponents` Isolation:** Must never depend on or include `UMG`, `Slate`, `ModelViewViewModel`, `GameplayAbilities`, or `StateTree`.
- **`CommonEquipmentUI` Isolation:** Depends on `UMG`, `SlateCore`, `FieldNotification`, `ModelViewViewModel`, `GameplayModularEquipment`, and `CommonEquipmentComponents`. Never introduce `GameplayAbilities` or `StateTree` dependencies here.
- **Keep Core & GAS Decoupled:** Neither `GameplayModularEquipment` nor `GameplayModularEquipmentGAS` may ever include headers from `Plugins/CommonEquipmentComponents/`. Cross-plugin integration goes exclusively through Core contracts (`UEquipmentGlobalSystem`, `UEquipmentActorInterface`, `UEquipmentResourceProviderInterface`, `FEquipmentEvent`).

### StateTree verification

Run `Equipment.AI.` for compiled controller and pawn trees with Core fixtures. In your project's editor test module, add integration cases for the Common resource, GAS trigger and reload abilities and shot solver if you use them.

To verify a minimal AI distribution, use a clean project with default plugins disabled. Include only `CommonEquipmentAI` in the Common distribution and omit the GAS module from Core. Enable `GameplayModularEquipment`, `CommonEquipmentComponents`, `StateTree` and `GameplayStateTree`. Compile the Editor target and run `Equipment.AI.` there. If UE 5.9 logs missing `fx.GPUSimulationTextureSizeX` and `fx.GPUSimulationTextureSizeY` variables, pass `-EnablePlugins=Cascade` to the test executable for that run. The AI module has no Cascade dependency.

Keep the possession-change listener alive while a pawn tree sleeps. Stop controller logic before releasing the pawn when normal task exits matter. Test replacement presses, mandatory reload cleanup and overlapping focus owners whenever changing state exit or delegate lifetime.

### Local-Player & Authority Safety
- **Camera recoil** uses `IEquipmentShotReaction::OnShotExecuted` on the winning Recoil binding because trigger tags can be absent or cover several shots. Keep motion on the owning camera modifier. A second rotation write in the firing ability or a camera shake would double the kick. Test with `Equipment.Common.Recoil`, `Equipment.GAS.EquipmentTrigger` and `Equipment.GAS.ResourceAndReload`.
- **HUD Strictly Local-Player Only:** `UEquipmentHUDSubsystem::GetForPawn` returns `nullptr` for dedicated servers, AI-controlled NPCs, and simulated proxies. Never mount widgets or allocate `UEquipmentHUDViewModel` outside a verified `ULocalPlayer`. Always pair `OnOwnerControllerChanged` unmount + conditional remount so pawn possession/unpossession never leaks HUD widgets.
- **Never Destroy World-Less Actors:** `UEquipmentGlobalSystem_EquipmentActor::OnUnslotted` checks `if (Actor->GetWorld())` before `Actor->Destroy()` so headless tests and shutdown teardown stay safe.
- **`MustImplement` Script Path & Validation:** Keep `meta = (MustImplement = "/Script/GameplayModularEquipment.EquipmentActorInterface")` (no `U` prefix) on `FEquipmentComponent_EquipmentActor::ActorClass`, mirrored by `ValidateComponent` (`#if WITH_EDITOR`).

### Resource State & Persistence Traps
- `Equipment.Common.Resource` checks a provider refusing an exact debit despite sufficient reported balance, a partial reload and final-shot sequence advancement for both storage modes. Pair it with `Equipment.GAS.ResourceAndReload` for cost ordering and predicted reload cancellation.
- `Equipment.Common.UI` checks two views sharing a reserve through pickups, direct use, reloads, provider replacement and a simulated replication notification. If a counter stays stale after an inventory change, check the reserve tag and the local manager receiving `NotifyReserveChanged`. Keep provider queries in the Resource Global system.
- `Equipment.Common.Resource` replaces and refills consumables inside the empty event for both `PerItem` and `DirectFromProvider`. It also verifies that the next uninterrupted depletion still removes the item. Preserve the original slot and instance through notifications and transfer approval.
- Use `Equipment.Common.Resource` for history arriving before or after the resource snapshot, the original 0.35 s deadline across repeated updates, one `StateSync` on timeout, late duplicates, overflow and removal while waiting. Verify that authority publishes interruption before retiring the host's history. A replica must release local state on unslot without depending on the final row.
- Preserve the coordinator's attempt window across reserve and module changes. Check controller handoff during cancellation so a stale disposition cannot be replayed to the next owner. In worldless tests, use `UE::Equipment::Tests::AddReloadCoordinator(*Manager)` on reload-capable peers.
- Keep the authority decision and resource balance in the same replicated state. `Equipment.Common.Resource` simulates FastArray delivery and `Equipment.Common.UI` checks HUD listeners. In [dedicated server tests](../../GameplayModularEquipment/Docs/README.md#dedicated-server-regression-tests), verify rejection followed by a paid shot, reload completion and cancellation, and possession transfer. Check that the old local player loses its reticle registration and the new owner has exactly one. For manual packet-loss testing, sustain automatic fire and cancel a delayed burst on authority. The HUD should settle without another shot.
- **SaveGame Seed Guard:** `UEquipmentGlobalSystem_Resource::OnSlotted` seeds `AnchorAmount` only when `Context.HasAuthority() && Comp->StorageMode == PerItem && !RepState->bInitialized`. Never reset `AnchorAmount` unconditionally on `OnSlotted`, or persisted loadout snapshots will be clobbered.
- Keep the resource save copy independent of live replication. Unreal's SaveGame helper serializes non-transient properties and in-memory transfers can also copy transient properties. Build the saved and restored states from fresh defaults so revisions, consumption sequences and operation receipts stay local to the session.
- `Equipment.Common.Resource` covers a `SaveGameToMemory` / `LoadGameFromMemory` round trip, overheat recovery after a clock reset, partial delay on a transfer to a later clock, tagged pool reordering and duplicate key validation.
- When editing resource selection, run `Equipment.Common.Resource` for missing and duplicate IDs, manual reload eligibility, predicted debit refusal and empty-ID behavior. Run `Equipment.Common.UI` for optional and named HUD pools. Include the [host network cases](../../GameplayModularEquipment/Docs/README.md#dedicated-server-regression-tests) to exercise the same named magazine across GAS, resource state and HUD.
- For a partially restored save, inspect [Get Last Loadout Apply Report](../../GameplayModularEquipment/Docs/API_AND_CONFIG.md#loadout-application-reports) on authority. Match the entry and state indices to the saved snapshot before changing persistence keys.
- **Zero-Tick Energy Math:** Keep energy regeneration lazy (`UEquipmentGlobalSystem_Resource::EvaluateLazyRegen` + `NeedsContinuousRefresh()`). Never enable per-frame `UEquipmentManagerComponent` tick for energy bars.
- **Blueprint Property Types:** Never expose `uint16` or `uint64` to Blueprint (`FComponentState_Resource::Revision` and `LastSeenRevision` use `int32`; internal handles like `RegistrationId` stay non-`UPROPERTY`).

### UHT, IWYU & Designer Property Hygiene
- Run `Equipment.Common.Metadata` when changing data-only components. With `RequiresGlobalSystem()` false, metadata without a handler displays as **Data only** in the editor and Gameplay Debugger.
- Use `Equipment.Common.DynamicTargets` and `Equipment.Common.AttachmentMeshSwap` when changing actor or mesh attachment. Check both registration orders, failed physical links, duplicate manual IDs, mesh replacement, overlapping hidden bones and synchronous fallback. Release provider handles before destroying a mesh or actor.
- Use `Equipment.Common.Sound.Delivery` for stage-specific modifier overrides. Compare both fields of `FEquipmentComponentAddress` when targeting a request. Two nodes can have identical component indices.
- Keep `Equipment.Common.Resource` checks for independent modules. A paid shot changes ammo without dirtying the separate reload history. Detaching during a reload must publish one interruption before the outgoing state is released.
- **Zero `CoreMinimal.h`:** All headers and `.cpp` files use direct IWYU includes. Do not reintroduce `#include "CoreMinimal.h"`.
- **`MinimalAPI` + `UE_API`:** Use `UCLASS(MinimalAPI, ...)` paired with `#define UE_API <MODULE>_API` / `#undef UE_API` and per-member `UE_API`.
- **Brace Initialization:** Use `{ Value }` for all new member variable initializers.
- **UPROPERTY Tooltips & Units:** Every designer-facing `UPROPERTY` requires a `/** ... */` doc comment. Use `Units = "s"` on duration properties; omit `Units` metadata on RPM properties to avoid UE unit-conversion display bugs.
- **Inline `TWeakObjectPtr<T>` Assignments:** Any header (especially `*TestTypes.h`) assigning to `TWeakObjectPtr<T>` inside inline `_Implementation` methods must `#include` `T`'s header rather than forward-declaring `T`, because UHT `.gen.cpp` compiles headers standalone.
- **No `#if WITH_GAMEPLAY_DEBUGGER` `UPROPERTY`/`UFUNCTION`:** Never place reflected properties inside `#if WITH_GAMEPLAY_DEBUGGER` or `#if WITH_DEV_AUTOMATION_TESTS`. Keep test `UCLASS`/`USTRUCT` helpers in `Private/Tests/*TestTypes.h` with only runtime includes.

---

## 2. Extension Playbook

### Recipe 1: Wire an MVVM Reticle + ResourceBar HUD (Including Dual-Wielding)
1. Enable Unreal Engine's **ModelViewViewModel** plugin in `.uproject` and ensure `CommonEquipmentUI` is compiled.
2. Place two `UEquipmentHUDSlotWidget` instances on your player's HUD widget and configure their roles.
   - Set the reticle slot to `WidgetRole = Reticle` and `bSingleActiveWidget = true`. For [idle and aiming](API_AND_CONFIG.md#idle-and-equipment-reticles), assign the optional idle widget on this slot and set visibility on the equipment. Run `Equipment.Common.UI` to check aim changes, weapon replacement and hip-fire markers.
   - Resource bar slot: `WidgetRole = ResourceBar`, `bSingleActiveWidget = false` (or `true` for single-weapon-only HUDs).
3. For the [native spread reticle](API_AND_CONFIG.md#spread-and-reticle), fill the player view with the Reticle slot and select **Equipment Reticle** on the item. See [reticle appearance and feedback](API_AND_CONFIG.md#reticle-appearance-and-feedback) for the optional material, ADS setting, target colors and **Hit Confirm Message** tag. For a custom Reticle or ResourceBar `UserWidget` Blueprint, use the bindings below.
   - Add `UEquipmentHUDViewModel` in the **Viewmodels** panel with **Creation Type = `Manual`**.
   - Bind text/progress widgets to `DisplayName`, `Description`, `Manufacturer`, `MetadataTags`, `GetCurrentResourceInt`, `GetReserveResourceInt`, `GetResourcePercent`, `bIsOverheated`, `bIsReloading`, `TriggerModeName`, and `TriggerChargeProgress`.
   - Handle dual-wield layout inside the widget using `bIsDualWielding`, `EquippedItemCount`, `ActiveWieldingPoint` (e.g., aligning off-hand vs. dominant bar on `Hand.OffHand` vs. `Hand.Dominant`), and `OccupiedWieldingPoints`.
4. Add `FEquipmentComponent_HUD` to the `UEquipmentDefinition` and assign `ReticleWidgetClass` and optional `ResourceBarWidgetClass`. For reload state, [bind the HUD and ability to the same resource](API_AND_CONFIG.md#reload-events-and-animation-notifies). Check cancellation before the first commit and between shells with `Equipment.Common.UI` and `Equipment.GAS.ResourceAndReload` in the [full Editor suite](README.md#quick-start-build-package--test-commands).

Keep shot sampling in the shared solver. Select the active action’s preview settings when changing actions. Repeated HUD queries must preserve the sample until a shot executes or a server correction arrives. `Equipment.Common.Spread` checks continuous fire, delayed snapshots and receipt eviction. Retire resolved shots in `OnRep_ShotState` while preserving later pending shots. With packet delay enabled, reject one predicted shot on authority and accept the next. Check preview rollback and final balance. A completed semi-auto shot should preserve cadence and let the HUD stop polling. For visual checks, test near cover from both shoulders and verify that a dry trigger leaves the reticle still.

### Recipe 2: Add Game-Specific Fields to the Equipment HUD ViewModel
1. Subclass `UEquipmentHUDViewModel` (in Blueprint or C++ with `BlueprintReadOnly, FieldNotify` properties + `UE_MVVM_SET_PROPERTY_VALUE`).
2. Assign that subclass to `FEquipmentComponent_HUD::ViewModelClass` on the weapon's `UEquipmentDefinition`.
3. `UEquipmentHUDSubsystem::Mount` creates one view model for the local player’s root item. The slot widget passes it to `UMVVMView::SetViewModelByClass(...)`. Publish additional values through the integration and let widgets bind to `FieldNotify` properties.

### Recipe 3: Configure Single-IMC Enhanced Input
1. Choose **Content Browser → Add → Equipment → Equipment Input Config**. Assign one common `UInputMappingContext` and the `(UInputAction, FGameplayTag InputTag)` pairs.
2. Add `UEquipmentInputBinderComponent` to your Pawn alongside `UEquipmentManagerComponent`, assign `InputConfig`, and call `BindInputActions(EnhancedInputComponent)` from `SetupPlayerInputComponent`.
3. Choose **Add → Equipment → Equipment Input Routing Policy**. Map physical input tags to action tags and assign the policy on **Equipment Manager → Details → Equipment → Input → Input Routing Policy**. Keep the same mapping context across weapons.
4. For actions such as Aim, enable [Reacquire While Held](API_AND_CONFIG.md#holding-an-input-across-weapon-changes) to resume on the next ready weapon. Leave it off for actions that require a new button press.
5. To replace mappings at runtime, call `SetInputConfig`. A held action receives `Canceled` when its binding is removed. Run `Equipment.Common.InputBinder` and `Equipment.Core.Input` after changing binding or cancellation behavior.

### Recipe 4: Configure Guns, Bows, Energy Weapons & Consumables
1. Implement `UEquipmentResourceProviderInterface` (`EquipmentResourceTypes.h`) on your Pawn, PlayerState, or Inventory component (or register via `UEquipmentManagerComponent::SetResourceProvider(...)`).
2. Add `FEquipmentComponent_Resource` to `UEquipmentDefinition::Components`:
   - **Guns and shotguns** use `StorageMode = PerItem` and `RefillMode = ManualReload`. Use `FullMagazine` for magazine replacement or `SingleUnit` for individual inserts. Enable **Loop Until Full** on the insert stage to repeat. Clear the discard flag for an insert-only path. See [reload style](API_AND_CONFIG.md#reload-style) for stage settings. Add the pawn's reload coordinator, then bind separate Insert, Finish and Cancel actions for a manual insert. Verify that two presses followed by Finish spend exactly two shells and that holding the button never repeats. Use `Equipment.Common.Resource` for the four modes, save and transfer, lock recovery, input routing, exhausted reserve and the instant-loop budget. Use `Equipment.Common.UI` to check that an elapsed AND can remain active without polling.
   - **Bows and crossbows** use `DirectFromProvider` with `TryConsumeResourceExact` for finite quivers, or `PerItem` with `MaxCapacity = 1.0` for a loaded bolt.
   - **Energy / Overheat:** `StorageMode = PerItem`, `RefillMode = PassiveRegen`, `RegenRatePerSecond`, `RegenDelaySeconds`, `bOverheatWhenDepleted`, `OverheatRecoveryRatio`.
   - **Consumables** such as grenades and medkits use `StorageMode = PerItem`, `RefillMode = None` and `DepletionPolicy = RemoveItemWhenEmpty`.
3. Choose the game action’s payment policy and [bind the correct pool](API_AND_CONFIG.md#pricing-a-fire-action). Test a free action with the chamber locked, an exact debit refused after an affordable query and an action using the final unit. For projectile actions, implement **Compensate Failed Launch** for your payment sources.

---

## 3. Technical Debt & Watchpoints

Static scan found **0** `TODO`, `FIXME`, `HACK`, or `XXX` markers in `Plugins/CommonEquipmentComponents/Source/`. Watchpoints:

| Area | Location | Observation & Impact |
| :--- | :--- | :--- |
| HUD trigger selection | `UEquipmentHUDViewModel::NeedsContinuousRefresh()` | Uses the selected resource query's refresh flag and trigger occurrence `0`. For multi-trigger items, ensure the displayed charge corresponds to the trigger used by the ability. |
| ViewModel Class Assignment Type | `FEquipmentComponent_HUD::ViewModelClass` vs `UMVVMView::SetViewModelByClass` | `SetViewModelByClass` matches exact class or child class registered in the widget's `Viewmodels` panel (`Manual`); designers should declare `UEquipmentHUDViewModel` (or their base subclass) in UMG so child overrides bind cleanly. |

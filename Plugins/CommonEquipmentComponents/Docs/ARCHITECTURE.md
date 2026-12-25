# System Architecture & Runtime Flow

## 1. Module Dependency Graph & Isolation Boundaries

The base Common runtime and editor modules depend on Core without linking GAS or StateTree. The full [plugin descriptor](../CommonEquipmentComponents.uplugin) enables `ModelViewViewModel` for `CommonEquipmentUI`. Only the HUD module needs that dependency. The editor module adds five creation entries to the existing **Equipment** category.

```mermaid
flowchart LR
    UI[CommonEquipmentUI<br/>Runtime HUD/MVVM] --> Common[CommonEquipmentComponents<br/>Runtime Components]
    UI --> Core[GameplayModularEquipment<br/>Runtime Core]
    UI --> MVVM[UE Built-in<br/>ModelViewViewModel + UMG]
    AI[CommonEquipmentAI] --> Core
    AI --> ST[StateTree + GameplayStateTree + AIModule]
    Common --> Core
    Common --> EI[EnhancedInput]
    Bridge[CommonEquipmentProjectileGAS] --> Projectile[CommonEquipmentProjectile]
    Bridge --> GAS[GameplayModularEquipmentGAS]
    Bridge --> MassGAS[GameplayMassProjectileGAS]
    Projectile --> Common
    Projectile --> Mass[GameplayMassProjectile]
    Editor[CommonEquipmentComponentsEditor<br/>Editor] --> Common
    Editor --> Core
    Editor --> CoreEditor[GameplayModularEquipmentEditor<br/>Editor]
```

### Dependency Matrix (`.uplugin` & `.Build.cs`)

| Module | Type | Dependencies (public unless marked private) | Support Macros |
| :--- | :--- | :--- | :--- |
| `CommonEquipmentComponents` | `Runtime` | `Core`, `CoreUObject`, `Engine`, `GameplayTags`, `EnhancedInput`, `GameplayModularEquipment`, **Private** `NetCore` | `SetupGameplayDebuggerSupport` |
| `CommonEquipmentComponentsEditor` | `Editor` | **Private** `AssetDefinition`, `AssetTools`, `CommonEquipmentComponents`, `Core`, `CoreUObject`, `Engine`, `GameplayModularEquipment`, `GameplayModularEquipmentEditor`, `InputCore`, `Projects`, `PropertyEditor`, `Slate`, `SlateCore`, `ToolMenus`, `UnrealEd` | None |
| `CommonEquipmentAI` | `Runtime` | `Core`, `CoreUObject`, `Engine`, `GameplayTags`, `AIModule`, `StateTreeModule`, `GameplayStateTreeModule`, `GameplayModularEquipment` | `StateTreeEditorModule` and `PropertyBindingUtils` for editor tests |
| `CommonEquipmentUI` | `Runtime` | `Core`, `CoreUObject`, `Engine`, `GameplayTags`, `UMG`, `Slate`, `SlateCore`, `FieldNotification`, `ModelViewViewModel`, `GameplayModularEquipment`, `CommonEquipmentComponents` | `SetupGameplayDebuggerSupport` |
| `CommonEquipmentProjectile` | `Runtime` | `Core`, `CoreUObject`, `Engine`, `GameplayTags`, `GameplayModularEquipment`, `CommonEquipmentComponents`, `GameplayMassProjectile`, `MassCore`, `MassEntity`, `MassSpawner`, `PhysicsCore` | None |
| `CommonEquipmentProjectileGAS` | `Runtime` | The projectile module and its dependencies plus `GameplayModularEquipmentGAS`, `GameplayMassProjectileGAS`, `GameplayAbilities` and `GameplayTasks` | None |

**Isolation rules**

- `CommonEquipmentComponents` **never** includes or depends on `UMG`, `Slate`, `ModelViewViewModel`, `GameplayAbilities`, or `StateTree`.
- `CommonEquipmentUI` **never** includes or depends on `GameplayAbilities` or `StateTree`.
- `CommonEquipmentAI` uses Core interfaces for inputs, resources, trigger modes and reloads. Its plugin dependencies are `GameplayModularEquipment`, `StateTree` and `GameplayStateTree`. Keep concrete Common systems, Enhanced Input and GAS in their own modules.
- Core has no dependency on the common plugin. The editor modules share `UAssetDefinition_EquipmentDataAsset` and `UEquipmentDataAssetFactory` from `GameplayModularEquipmentEditor`. Keep these types out of runtime modules.

---

### StateTree ownership and lifecycle

The [equipment nodes](API_AND_CONFIG.md#statetree-equipment-nodes) request an external pawn. A controller tree receives its controlled pawn. A pawn tree receives its owner. Each resolves the manager and optional coordinator on that pawn. The slot root identifies occupancy, the selected source identifies the trigger and the execution host owns balances and reload history.

Slot Status holds a weak execution context. It rebinds on slot, active module and attachment changes, then forwards matching native events to the tree. Controller changes detach listeners and release owned input and focus. Pawn-owned trees retain a controller-change listener so a new controller can restore event forwarding without a tick.

The trigger task freezes the target and input tag on entry and checks the press ID before release. The reload task captures its pool and observes startup after any replacement cancellation. It commits a native handle directly or requires one unambiguous routed run for that source. Receipts match the entire entry key. State exit leaves joined runs alone.

### Projectile bridge

The projectile bridge lives in two optional runtime modules. `CommonEquipmentProjectile` implements trace queries and the server authorizer using Mass. `CommonEquipmentProjectileGAS` adds the firing ability and effect specs. The equipment core and Common's shot solver obtain the effective sweep radius and trace channel through `QueryProjectileTraceParams`.

A launch keeps the local execution host in `SourceObject` for filtering. `NetworkSourceObject` identifies the replicated slot root. The projectile context pool carries both through impact and detonation. Effect specs, fallback effects and cues use the network source. Launches without an explicit network source use the original source.

The [continuous beam ability](API_AND_CONFIG.md#continuous-laser-beams) shares the projectile preflight, source identity and impact spec builder. One accepted Full Auto step can contain several separately paid shots. Each committed shot triggers one server pulse. Lasers trace immediately. A [water stream](API_AND_CONFIG.md#continuous-ballistic-water-streams) carries each shot's effect spec until ballistic contact. A [cone spray](API_AND_CONFIG.md#continuous-cone-sprays) uses one payment for all exposed targets and applies each target's distance multiplier to its own copy of the configured effect magnitude. Between pulses, the beam uses a non-consuming shot query to follow the muzzle. A change of source or config retires the old beam. `EndAbility` stops emission before the trigger releases its source.

## 2. Components, Local systems and Global systems

- **Components** own their configuration and operate on their own state or supplied values. `PublishLocalReadModel` returns a copy. Component code must never recover a manager, equipment instance, sibling component or world through a getter, outer, global or callback.
- **Local systems** evaluate copies of declared inputs. Lifecycle stages run on the declaring node. Trigger preparation and action notifications run on the execution host, followed by its modifiers in canonical order. Independent modules have their own action schedules. Select inputs on the declaring node, the host or the effective component in that partition. Missing required arguments skip a step. Optional ones stay unbound.
- **Global systems** resolve live state, contribute defaults and deliver the selected signals. They own traces, projectiles, actor attachment, grants and HUD subscriptions. `PrepareTrigger` adjusts a copy of fire and charge rates and emits no external signals. An empty preset still allows Global defaults.

### Common component catalog

| Component (`FEquipmentComponent`) | Replicated / Local States | Global integration | Responsibility |
| :--- | :--- | :--- | :--- |
| `FEquipmentComponent_EquipmentActor` | `FComponentState_EquipmentActor` / `FComponentLocalState_EquipmentActor` | `UEquipmentGlobalSystem_EquipmentActor` | Server-authoritative actor spawn/destroy, deterministic local attachment (`AttachTiming`), `UEquipmentActorInterface` visual callbacks. |
| `FEquipmentComponent_HandInteraction` | Pawn component owns the replicated plan and local handles | `UEquipmentGlobalSystem_HandInteraction` | Registers equipped roots with the [hand reservation system](API_AND_CONFIG.md#hand-reservations-and-holding-modes). |
| `FEquipmentComponent_Animation` | `void` / `FComponentLocalState_Animation` | `UEquipmentGlobalSystem_Animation` | Links wielding-point or default Anim Layer class on equip and plays equip/unequip montages scaled to transition duration. |
| `FEquipmentComponent_Recoil` | `void` / `FComponentLocalState_Recoil` | `UEquipmentGlobalSystem_Recoil` | Subscribes to successful shots and adds pitch and yaw to the owning player's control rotation. |
| `FEquipmentComponent_Spread` | `FComponentState_Spread` / `void` | `UEquipmentGlobalSystem_Spread` | Seed, optional dispersion and bloom. The shared shot solver also serves items without Spread. |
| `FEquipmentComponent_Sound` | `void` / `void` | `FEquipmentLocalSystem_Sound` and `UEquipmentGlobalSystem_Sound` | Maps selected stages to sound requests, then delivers them through the engine. |
| `FEquipmentComponent_Muzzle` | `void` / `void` | Shot solver and editor baking library | Optional channel, socket and authored transform. |
| `FEquipmentComponent_AttachmentMesh` | `void` / `FComponentLocalState_AttachmentMesh` | `UEquipmentGlobalSystem_AttachmentMesh` | Loads visual parts and updates sockets and materials. |
| `FEquipmentComponent_Cosmetics` | `FComponentState_Cosmetics` / `void` | `UEquipmentGlobalSystem_Cosmetics` | Skin, camo, wear and inherited appearance. |
| `FEquipmentComponent_Projectile` | `void` / `void` | `UEquipmentGlobalSystem_Projectile` and world subsystem | Launch settings, trace parameters and authorization. |
| `FEquipmentComponent_ProjectileGAS` | `void` / `void` | Projectile firing ability | Optional effect settings for authority. |
| `FEquipmentComponent_Resource` | `FComponentState_Resource` *(SaveGame)* / `FComponentLocalState_Resource` | `UEquipmentGlobalSystem_Resource` | Per-item ammo/energy/consumable storage or direct reserve provider reads, lazy timestamp regen, overheat lockout, manual reload (`FullMagazine` / `SingleUnit`), auto-remove at 0. |
| `FEquipmentComponent_Metadata` | `void` / `void` | `RequiresGlobalSystem()` returns false | HUD, inventory, tooltip, shop and kill-feed systems read metadata through `UEquipmentMetadataBlueprintLibrary`. Validation and instance resolution permit a missing handler. A registered handler can still run. |
| `FEquipmentComponent_HUD` | `void` / `FComponentLocalState_HUD` | `UEquipmentGlobalSystem_HUD` | Local-player mounting of `ReticleWidgetClass` and optional `ResourceBarWidgetClass`, binding a shared `UEquipmentHUDViewModel`. |

### Hand reservations

`UEquipmentHandInteractionComponent` evaluates physical left and right hand occupancy across participating roots. Authority tries the authored modes in order and backtracks when a later item needs a fixed hand. A failed request leaves the previous plan intact. After an external equipment change, the solver keeps compatible reservations in priority order. If even the unreserved layout is impossible, the items report a conflict and block use until the layout changes.

The replicated plan identifies each item by instance serial and carries the control hand, holding mode index and transition deadline. The pawn keeps handles and priorities locally on authority. Peers reconcile the plan when either the plan or the equipment arrives. The existing Equipment Actor consumer applies the chosen pose at the configured wielding time. A single server timer advances pending grants independently of cosmetic montage playback. Attachments and trigger checks use the root's holding state.

### Animation layer ownership

`UEquipmentAnimLayerSubsystem` counts equipment users of each animation instance and layer class within a world. The first equip links the layer. The last release unlinks it, including during rollback and unslot. Two hands can share a layer, and replacing a mesh or animation instance creates a separate owner. The registry uses object keys so it cannot keep discarded animation graphs alive.

The Animation Global system keeps its layer, montage and playback handles private in `FComponentLocalState_Animation`. Changing the montage target leaves the original layer owner intact. Cleanup checks the animation instance and playback ID before stopping a montage so another item's newer playback of the same asset can finish.

### Standard Trigger Modes (`Source/CommonEquipmentComponents/Public/Trigger/`)

The standard modes ignore owner tags. A [custom trigger mode](../../GameplayModularEquipment/Docs/MAINTENANCE.md#reading-the-wielders-tags) can read `Context.GetOwnerTags()` to gate a press or recheck a condition when a wait expires.

All 7 modes extend Core's immutable `FEquipmentTriggerMode` and keep per-instance runtime state in `FEquipmentTriggerRuntimeState` / mode-specific `FEquipmentTriggerModeState`:
- `FTriggerMode_SemiAuto` — 1 shot per press, RPM cadence cap, pre-input buffer window.
- `FTriggerMode_Auto` — optional spool-up duration (`SpoolStartEventTag`), catch-up shots (`MaxCatchUpShots`), RPM fire loop.
- `FTriggerMode_AutoUnstoppable` — spool + catch-up automatic burst that continues after release until cooldown/cancel.
- `FTriggerMode_Burst` — fixed `BurstRounds` burst at `BurstRPM`, `EEquipmentBurstCamMode`, interruptible flag, and `BurstBufferWindow`.
- `FTriggerMode_Binary` — fires once on press and once on release (`bReleaseFiresEvenIfHeldTooShort` / RPM guard).
- `FTriggerMode_ChargeAndWaitForRelease` — holds until `ChargeDuration`, emits `ChargeReadyEventTag` or `ChargeFailedEventTag`, fires on release with normalized power and `ServerChargeGraceSeconds`.
- `FTriggerMode_ChargeAndAutoRelease` — auto-triggers at 100% charge with optional partial trigger (`bAllowPartialTrigger`, `MinChargeRatio`).

---

## 3. Key Runtime Flows

### A. Visual Actor Attachment & `UEquipmentActorInterface` (`UEquipmentGlobalSystem_EquipmentActor`)
1. On **Authority** `OnSlotted`, spawns `Comp->ActorClass` (`bReplicates = true`, `SetReplicateMovement(false)`, `bNetUseOwnerRelevancy = true`) and replicates it via `FComponentState_EquipmentActor::SpawnedActor`.
2. On every peer, `ApplyAttachment` selects the wielding point or holster point at the configured `AttachTiming`. The manager resolves consumers in slot, tree and component order. It excludes a consumer's own root and any provider that closes a cycle. The logical pass ignores replaceable scene links. The physical pass detaches conflicts, attaches providers before dependents, then retries with a lower-ranked target on failure.
3. **Non-Dedicated-Server machines** call `BindVisualActorIfNeeded` and dispatch `IEquipmentActorInterface::Execute_OnEquipmentSlotted`, transition hooks (`OnEquipmentEquipBegin`..`OnEquipmentUnequipped` with `bInstant` during `Synthesized | SkipTransition`), and `OnEquipmentEvent`. If `SpawnedActor` replicates to a client *after* equip transitions already finished, `OnReplicatedStateChanged` replays `OnEquipmentSlotted` and the current effective activation state (`bInstant = true`).

Each actor callback receives a value snapshot (`FEquipmentActorPresentation`). For normal event delivery and targeted reload replay, the visual copy retains the tag and payload and leaves `Instigator` empty. Supply value-only payloads without live equipment, manager or owner references.

Pawn-mounted meshes and spawned actors register their provided sockets when available. They unregister before destruction. A streamed replacement uses the same canonical order as the original mesh. During reparenting, `OnParentAttachmentChanged` updates sockets and leader pose without replaying slot hooks. The manager tracks hidden bones by parent mesh and bone name. The last release restores the initial visibility.

### B. Zero-Tick Resource Pool, Reload & Prediction (`UEquipmentGlobalSystem_Resource`)

The Resource Global system matches an explicit `ResourceIdTag` by exact equality. `QueryBalance` and exact debits require a single match even when the selector is empty. The general `QueryResourceInfo`, reload and mechanical-lock paths retain first-pool selection when unnamed. Use explicit tags on multi-pool definitions. The game action chooses the price, payment sources and mechanical lock separately. See [pool selection](API_AND_CONFIG.md#choosing-a-resource-pool).

1. `OnSlotted` on authority seeds `AnchorAmount` from `InitialAmount` only while `!RepState->bInitialized`. It clamps to `MaxCapacity` plus any chambers available at spawn.
   - For [chambered weapons](API_AND_CONFIG.md#chambered-weapons), `AnchorAmount` is the total. The population of `Chambers.LoadedMask` is the chambered subset. Independent positions preserve their individual bits and `NextIndex`. Shared positions keep the lowest bits packed. Authority and prediction use the same whole-round debit and feed rules. Cycling and barrel selection change the revision without settling a shot.
   - Public queries expose combined capacity. Reload planning allows a magazine plus retained rounds, or the chamber capacity for a weapon with no magazine. A direct insert fills the vacant position at commit. A magazine feeds on completion of the final stage, including a resumed mechanical step. Moving a round between magazine and chamber leaves both the total and reserve untouched.
   - Snapshots and transfers capture only per-item pools. `PreparePersistentState` evaluates the authoritative amount and overheat flag at capture time. In the saved copy, `AnchorServerTime` is relative to a clock fixed at zero. It ranges from `-RegenDelaySeconds` to zero and records how much of the delay has elapsed.
   - `OnPersistentStateRestored` clamps the saved amount to current capacity, rebases the delay on the destination server clock and starts a fresh revision and consumption history. If regeneration was underway it resumes immediately. A partial delay finishes before regeneration resumes. Time spent offline or in transit earns no resources.
   - A missing or ambiguous record leaves the pool uninitialized so normal slotting seeds it.
2. **Zero-Tick Energy Regen (`EvaluateLazyRegen`):** Computes regenerated amount purely on demand from `(Now - AnchorServerTime - RegenDelaySeconds) * RegenRatePerSecond`. When `bOverheatWhenDepleted` trips at `0`, firing stays blocked until energy regenerates to `OverheatRecoveryRatio * MaxCapacity` or a manual vent/reload runs.
3. **Per-operation client prediction** stores the local rollback ID, shared operation, cost and predicted server time in `PendingPredictions`. Authority replicates up to 32 recent ranges of consecutive decisions in `ResolvedOperations` with the balance. A range settles only the attempts it covers against the current balance, including failed attempts with no debit. Gaps remain pending. Closing an activation replaces its individual decisions and settles every remaining attempt for that source and activation.
   - `ConsumeSequence` counts paid debits. A zero-cost attempt leaves the amount, regeneration anchor, revision and debit counts unchanged. A reload revision alone cannot settle a pending shot. The matching operation receipt, rejection, timeout or baseline reset settles it. Controller handoff clears pending operations and authority decision history.
   - The Resource Global system reconciles before external replication listeners run. `OnResourceStateChanged` refreshes the HUD with the reconciled amount. Queries ignore a prediction after 0.5 seconds. Reconciliation prunes the expired record. A late decision for an expired keyed attempt leaves newer attempts pending.
4. **Direct debits** use `TryConsumeResourceExact` on a finite provider. An affordability query is advisory. A refused debit leaves the reserve unchanged and emits no change or empty events. Reloads use `TryConsumeResource` so they can accept the last few units of reserve.
5. **Consumable depletion** follows resource notifications and lifecycle events. The default GAS fire ability delays those callbacks until the action has executed and published its shot. Standalone use publishes them immediately. With `RemoveItemWhenEmpty`, authority calls `RemoveEquipmentIf` for the original slot and instance with `RemoveReason_Consumed`. The condition reads the current per-item amount including lazy regeneration, or checks that the same provider still has a finite, empty balance. A replacement, refill or provider change cancels removal while the use stays committed.
6. **Staged reload** uses the Resource Global system in `EquipmentResourceReload.cpp`. `OnlyWhenEmpty` and `OnlyWhenNotEmpty` use the starting balance. `OnlyWhenChamberEmpty` reads occupancy when selecting the next step, including after insertion. Completion records preserve that decision before the final feed so replay reports the correct stage count. A shot that drains a paused tactical weapon reevaluates only the unfinished suffix. Each activation scales the full path once with `Equipment.Stat.ReloadDuration`, counting looping stages once. Pure interactions contribute zero duration. Repeated inserts use the same scale and a new entry sequence each time. The Global system reads the server clock before evaluating an action, so the OR deadline wins ties. A hybrid window uses the scaled virtual start. Early actions are discarded. AND records the first satisfied condition and waits for the second. A resume uses a virtual start time of server time minus saved fraction times scaled duration.
   - `RemoveMagazine` commits the loss of magazine rounds at the end of the pull, leaving the chamber bits intact. It advances the resource revision without acknowledging shots or spending reserve. A blocking pull leaves insertion mandatory on interruption. A blocking insertion carries the lock into chambering only if that step applies.
7. **Transfers and recovery** are authoritative. A positive replacement can discard old ammo. Each successful insert adds at most one unit. A zero grant ends the loop. An explicit Finish or an unavailable pending insert records StageSkipped without increasing the insert count. An inherited mechanical lock moves to the closing step. A latched insert must resolve or be canceled before Finish. Exhaustion skips unavailable inserts and still runs required closing steps. The last step clears the lock. The mechanical cursor can keep a full weapon eligible for Chamber with no reserve. Paid and zero-cost shots both recheck the lock.
8. **Save and transfer** pause a copy of the live state. Mandatory recovery survives all interruption policies and disabled optional persistence. The reload path signature includes the completion mode, interaction and Finish tags, and interaction window. Changing duration preserves normalized timing. Changed input semantics invalidate incompatible optional progress. A compatible mandatory mechanical role can survive a changed input method. A preserved elapsed AND carries a separate bit. No interaction, reservation, entry identity or pending attempt survives capture. An unmappable required step logs a warning and releases the orphaned lock. Balances survive. Restored items start idle or paused with fresh runtime identities.
9. **Presentation** matches the host's compact resource snapshot with [Core transition history](../../GameplayModularEquipment/Docs/ARCHITECTURE.md#reload-replication) on the optional pawn coordinator. `OnReloadHistoryChanged` checks the host serial, component index and observed sequence. Early history waits for its snapshot. A recoverable gap after the initial snapshot can wait up to 0.35 s for the missing records. Timeout or overflow synchronizes the current state once. Late rows cannot replay old effects. Unslot clears predicted playback and cancels the pending match. Predicted inserts never increase spendable ammo. A predicted shot can suppress playback until its receipt or timeout. The Animation Global system tracks its own montage instance, section, pool, run and iteration. A live sync seeks significant drift, while a new entry starts a new playback. Stow stops character playback. Binding a visual actor sends only that actor the latest state of each pool.

### C. Enhanced Input Single-IMC Binding (`UEquipmentInputBinderComponent`)
- By default, the pawn's binder calls `BeginInputPress` on `Started`. With `bReacquireWhileHeld` enabled, it calls `TryBeginInputPress` on `Triggered` instead. An existing route keeps its press id. After a weapon change cancels that route, the next eligible target gets a fresh press if the action is still triggering.
- The binder records the manager, input tag and local press id for each successful press. `Completed` forwards `Released` and `Canceled` forwards `Canceled` only while that mapping still owns the press. The manager dispatches `Held` for routes that request it.
- Unbinding, rebinding, changing config or losing the controller detaches the old callbacks and cancels outstanding presses. A copied callback from an earlier binding is ignored. Removing a binding leaves other sources and newer presses on the same tag alone.
- Dynamically adds/removes `UEquipmentInputConfig::MappingContext` via `UEnhancedInputLocalPlayerSubsystem` in `HandlePawnControllerChanged` only when possessed by a local `APlayerController` — never swapping IMCs on weapon switches.

### D. MVVM HUD & Dual-Wield Pipeline (`CommonEquipmentUI`)
The view model resolves the selected pool on mount and refreshes from queries on state changes and live events. The instance and resolved pool must both match. Timed steps refresh their fraction with the resource clock. A static prompt, elapsed AND or paused progress alone needs no tick. Module swaps and input remaps refresh the selected prompt. Rebinding or removing the item clears the old fields. See [reload events and animation](API_AND_CONFIG.md#reload-events-and-animation-notifies).

1. `UEquipmentGlobalSystem_HUD` asks the local player's subsystem to mount on equip begin or equipped, and to unmount on unequipped or unslotted. A controller change unmounts the old player first. The component's local state keeps an equipped flag and a weak mount reference.
2. `UEquipmentHUDSubsystem::GetForPawn` immediately returns `nullptr` for dedicated servers, AI NPCs, and simulated proxies (`!Pawn->IsLocallyControlled()` or non-local controller).
3. `UEquipmentHUDSubsystem::Mount` creates at most one view model per root for that player and registers the selected soft widget classes. Unmount cancels pending loads. The private `FEquipmentHUDSource` follows the effective active module and attachment tree, subscribes to changes and supplies display values. An independent module can select its own HUD resource ID without creating another mount. A missing pool leaves the resource fields empty.
4. `UEquipmentHUDViewModel` reads current amount, capacity, finite reserve, infinite supply, reload eligibility and time-dependent refresh from one `FEquipmentResourceQuery`. The Resource Global system checks for infinite supply and reads a finite balance at most once per query. Manually reloadable per-item pools without a reserve tag use unlimited internal spares. Passive-only pools have no implicit reserve.
5. `OnResourceStateChanged` refreshes fields after reconciliation. `OnReserveChangedNative` refreshes matching views on the same manager after a pickup, direct debit or finite reload. A provider or controller change refreshes all pools. `FEquipmentHUDSource` also listens to `OnReloadInputChanged` on the coordinator when present. A pawn without that component can still display ordinary resource fields. A paid direct shot publishes the reserve change after shot execution. Detaching a view removes its subscriptions.
6. `UEquipmentHUDSlotWidget` listens to `OnRoleRegistrationsChanged`, reuses widgets by `RegistrationId` and injects the ViewModel via `UMVVMView::SetViewModelByClass`. `NativeTick` calls `RefreshDynamicFields()` only while `NeedsContinuousRefresh()` is true. The cached resource flag covers lazy regeneration and outstanding predictions. Trigger charge can independently request updates.
7. `UEquipmentHUDViewModel::RefreshDualWieldState()` updates `bIsDualWielding` (`EquippedItemCount >= 2`), `EquippedItemCount`, `OccupiedWieldingPoints`, `ActiveWieldingPoint`, `SlotTag`, and `ActivationState` so widget designers can adapt reticle/bar placement per hand or dual-wield count in UMG/Blueprint.

### E. Camera recoil

1. Each successful shot calls the effective Recoil Global system through `IEquipmentShotReaction`. A modifier can supply Recoil even when the host has none. GAS and native drivers use the same path.
2. The first shot creates a camera modifier for the equipped instance when the local player possesses and views its pawn. The modifier samples each axis's variation, strength and recovery ratio at the same shot index. `FEquipmentRecoilAxis::GetShotKick` supplies the same base angle, deviation and multiplier to the camera and preview. Each impulse keeps its own elapsed time and recovery ratio. During overlap, the modifier sums the recoverable portions of the kicks and scales the sum by the fraction of the combined kick that reached the camera.
3. `ProcessViewRotation` adds the change in kick to the view before UE applies look input and commits control rotation. Opposing input always reduces the recoverable pitch angle. It reduces the recoverable yaw angle when `UEquipmentRecoilProfile::bEnableHorizontalCounterInput` is enabled (disabled by default). Both axes always use the actual input when checking camera limits so clipped kick cannot cause an extra return. Partial recovery leaves the rest in the player's aim.
4. The modifier disables itself at rest. Controller changes detach it. Unequipping, unslotting or detaching the effective modifier releases its camera binding. Teardown discards pending motion and preserves the current aim. No extra equipment tick, replicated recoil state, weapon animation, spread or projectile logic is involved.

The editor records each impact before applying its kick. With **Burst Density** enabled, a Slate timer samples 4,096 bursts in small batches using fixed seeds and the same motion solver and shot indices as the visible path. The samples include overlapping kicks, recovery and pattern resets. Edits to the profile, shot count or fire rate restart sampling. The editor stores offsets at one meter so distance, camera, seed and Mean changes can reuse the samples.

The canvas bins impacts by position for the shots fired so far, skipping shots with no spread. It smooths the counts on a 128 × 128 grid and uses the square root of each count relative to the peak for opacity. The cached mesh follows the target during pan, zoom and playback.

### F. Shot spread and reticle

1. The Global system registry discovers the stateless `UEquipmentShotSolver_Common` CDO. A world can select its own solver via `UEquipmentWorldSubsystem::SetShotSolverOverride`. `QueryNextShot` uses the selected preview settings. `QueryShotWithSettings` accepts explicit action settings. A game-specific `ResolveShot` override takes precedence. The optional Spread Global system seeds dispersion on authority when slotted. Missing Spread gives zero angular deviation. A present Spread with an empty profile uses the built-in rifle profile.
2. The solver derives the central ray from view rotation and optional seed, shot number and half-angle. It reads cached deepest-first muzzle candidates and authored offsets from the host partition, then samples the current socket transform through the pinned socket provider. Reticle updates and shot queries need no tree traversal. The solver checks clearance from the safe anchor and limits convergence. A projectile can supply its own collision channel and a larger radius. An independently configured multi-pellet cone applies around the resolved ray. These traces and previews never consume a shot.
3. The execution host groups `FEquipmentShotState`, local `FEquipmentShotPrediction` and preview settings in `FEquipmentShotRuntime`. Only the shot state replicates. `NotifyShotFired` advances each successful shot once, including free shots and every execution in a catch-up batch. The winning Spread reaction updates bloom once using effective tuning and host state when available, or modifier state when only the modifier supplies Spread. The host then runs the Local `ShotFired` stage and publishes live feedback. Failed attempts advance only the decision record. `ResolveShotAttempts` with attempt zero closes an activation.
   - Authority retains the highest processed attempt for each of the 16 most recent source and activation pairs. `OnRep_ShotState` reconciles the owner's queue. Previews replay undecided shots in order without mutating the queue. Each keyed prediction expires after 0.5 seconds. Controller changes clear pending predictions and the previous owner's decisions.
   - Anonymous shots have a separate count. A continuous lead expires 0.5 seconds after its first unconfirmed shot. Use shared attempt IDs for exact correction during sustained fire. Pose, timing and collision can still affect the server hit.
4. The local **Reticle** slot calls `RefreshReticle` each frame while mounted, including when the equipment widget is collapsed. The resource bar slot skips this trace. When the owning player is viewing the pawn, `FEquipmentHUDSource` offers the current shot and dot mode to its optional `IEquipmentReticleProvider`. The resulting `ReticleFeedback` holds the aiming flag, target classification, hit opacity and critical flag. The game owns target eligibility, teams and hit confirmation.
   - The slot owns one optional [idle widget](API_AND_CONFIG.md#idle-and-equipment-reticles) per player HUD. It stays outside equipment registration, mount callbacks and `GetMountedWidgets`. After a mount change or feedback refresh, the slot shows idle when no mounted equipment reticle claims the view. Aim changes preserve the widget, ViewModel and material instance.
   - During an idle hit, the native widget draws the marker over the idle view. The shared layout suppresses arms, dot and projected offset for both Slate and the material. Custom User Widgets stay collapsed while idle unless their visibility policy selects them.
   - For a native widget with **Show Reload Reticle** enabled, the slot hides the idle widget during an active reload unless visibility is **Hidden**. The shared layout suppresses the aiming marks and keeps the existing ammo visibility. Slate draws the reload ring from the bound ViewModel’s stage progress. Reload completion and interruption restore the usual visibility without remounting the widget.
5. If **Hit Confirm Message** is set, the source subscribes through the pawn's native game adapter. It tracks the confirmation time and critical flag for the active module, calculates the fade on refresh and drops the subscription at unmount. Leaving the tag empty lets the pawn supply hit feedback directly.
6. `UEquipmentReticleWidget` shares the [dot positioning and ADS rules](API_AND_CONFIG.md#spread-and-reticle) between Slate marks and the optional UI material. In Predicted Shot mode the scaled center dead zone affects only display. The widget starts loading the material when it receives the ViewModel so an aim-only reticle can prepare while collapsed. It checks the requested path on completion and creates its own dynamic instance so split-screen players and equipment mounts have independent parameters. In the Editor it requests missing material shaders in the background and draws native marks while they compile. The split ring uses the same target classification and suppresses both the crosshair and dot. Slate draws the ring and ammo readout using the slot's visibility and the mounted ViewModel's magazine snapshot. Neither needs a separate resource widget or an additional shot query.

# System Architecture & Runtime Flow

## 1. Module Dependency Graph & Isolation Boundaries

Core owns equipment state, dispatch and replication. XR, the editor and GAS depend on Core independently. Core has no StateTree dependency. The optional `CommonEquipmentAI` module consumes Core through the same manager and coordinator APIs.

The full plugin builds Core, XR, GAS and the editor module for editor targets. A [custom source distribution](README.md#select-integrations-for-a-source-distribution) can omit the GAS module and its `GameplayAbilities` dependency. Keep the `/Script/` names of the retained modules unchanged.

```mermaid
flowchart LR
    Editor[GameplayModularEquipmentEditor<br/>Editor] --> Core
    XR[GameplayModularEquipmentXR<br/>Runtime] --> Core[GameplayModularEquipment<br/>Runtime Core]
    GAS[GameplayModularEquipmentGAS<br/>Runtime] --> Core
```

### Dependency Matrix (`.uplugin` & `.Build.cs`)

| Module | Type | Public Dependencies | Private Dependencies | Support Macros |
| :--- | :--- | :--- | :--- | :--- |
| `GameplayModularEquipment` | `Runtime` | `Core`, `CoreUObject`, `Engine`, `GameplayTags`, `NetCore`, `DeveloperSettings` | *(none)* | `SetupGameplayDebuggerSupport`, `SetupIrisSupport` |
| `GameplayModularEquipmentEditor` | `Editor` | `AssetDefinition`, `AssetTools`, `Core`, `CoreUObject`, `Engine`, `GameplayModularEquipment`, `UnrealEd` | `GameplayTags`, `InputCore`, `Projects`, `PropertyEditor`, `Slate`, `SlateCore` | `SetupGameplayDebuggerSupport` |
| `GameplayModularEquipmentXR` | `Runtime` | `Core`, `CoreUObject`, `Engine`, `GameplayTags`, `GameplayModularEquipment` | *(none)* | *(none)* |
| `GameplayModularEquipmentGAS` | `Runtime` | `Core`, `CoreUObject`, `Engine`, `GameplayModularEquipment`, `GameplayAbilities`, `GameplayTasks`, `GameplayTags` | *(none)* | `SetupGameplayDebuggerSupport`, `SetupIrisSupport` |

**Dependency rules**
- Core stays independent of GAS, Enhanced Input and all Common modules.
- GAS and XR use Core contracts. Neither requires the other or any Common module.
- `GameplayModularEquipmentEditor` compiles only for editor targets. Runtime modules have no editor module dependency.

---

## 2. Initialization & Lifecycle Order

1. **Module Startup (`StartupModule` / `ShutdownModule`):**
   - `FGameplayModularEquipmentModule` registers/unregisters Gameplay Debugger category `"Equipment"` (`FGameplayDebuggerCategory_Equipment`) under `#if WITH_GAMEPLAY_DEBUGGER`.
   - `FGameplayModularEquipmentEditorModule` registers `FGameplayModularEquipmentEditorStyle` (`ClassIcon.*` and `ClassThumbnail.*` SVG brushes under `Resources/Icons/`), registers advanced Content Browser asset category `"Equipment"` via `IAssetTools`, registers `FEquipmentDefinitionCustomization` for `UEquipmentDefinition`, and registers Details panel `"Equipment"` sections for `UObject` and `UEquipmentDefinition`.
   - `FGameplayModularEquipmentGASModule` defines `LogEquipmentGAS`. GAS grants bind through the Global system registry.
   - Concrete subclasses of `UAssetDefinition_EquipmentDataAsset` register with `UAssetDefinitionRegistry` via `UAssetDefinition::PostCDOContruct()`. Each corresponding `UEquipmentDataAssetFactory` subclass supplies a creation entry under **Equipment**. Other plugins can add entries from their own editor modules.
2. **Global system discovery (`UEquipmentGlobalSystemRegistry`)**
   - At startup and on module load or unload, `RebuildRegistry()` discovers eligible `UEquipmentGlobalSystem` class default objects (CDOs) with `ShouldAutoRegister() == true` and merges explicit registrations. Each rebuild advances `Generation` and resets missing-type diagnostics.
   - `UnregisterGlobalSystem()` removes the manual entry and suppresses discovery by class path until `RegisterGlobalSystem()` or subsystem shutdown. Repeating an explicit registration or removal leaves the generation unchanged.
   - The nearest matching component struct wins. Within that type the highest `GetPriority()` wins. Equal priorities log an error and resolve by class path. A missing required Global system warns once per type per generation. Data-only components can override `RequiresGlobalSystem()` to return false and still accept a registered handler.
3. **Component Lifecycle (`UEquipmentManagerComponent`):**
   - Constructor sets `bReplicateUsingRegisteredSubObjectList = true`.
   - `OnRegister()` binds `SlotList` and `LoadoutStatus` owner pointers and initializes component tick disabled (zero-idle).
   - `BeginPlay()` binds pawn controller-change notifications (`HandlePawnControllerChanged`), resolves `DefaultAttachTargets`, and on authority runs `ApplyLoadout` per `EEquipmentLoadoutApplyTiming` (`OnBeginPlay`, `OnPossessed`, or `Manual`).
   - `EndPlay()` tears down pending loadout handles/timers, unslots active instances (`Equipment.RemoveReason.OwnerDestroyed`), removes registered replicated subobjects, and unregisters tick requesters.
   - **Conditional Tick:** Ticking stays disabled unless `ExternalTickRequesters` is non-empty (`SetTickRequester(Key, true)`) or an active input route requires `bDispatchHeld`.

---

## 3. Core Types, Ownership & GC Model

### Ownership and access

- `UEquipmentDefinition` is immutable shared configuration. It holds `AllowedSlotTags`, `FEquipmentWieldingRule`, optional component records and an optional Local system preset. A missing feature is a valid definition. A malformed record or selector still merits a diagnostic. The Details panel marks singleton families with `[Singleton]`. Validation counts a base type and its descendants together on each definition. Children have independent component lists.
- Each `FEquipmentComponent` can read its configuration, its own state and explicit operation inputs. Keep manager, item, owner and sibling lookups outside components. `PublishLocalReadModel` publishes a copy. Validation and debugger callbacks follow the same boundary.
- The slot root owns `ReplicatedStates`. A row belongs to a node serial and a component index. Each node owns its `LocalStates` and exposes only const views or detached copies. Component edits on authority dirty the row on the root. A local prediction never edits the authority row.
- `FEquipmentLocalSystem` evaluates the copied values declared by each step. The definition's preset determines order. Missing required input skips the step, and a missing optional input retains an unbound argument. An empty schedule leaves independent operations available.
- `UEquipmentGlobalSystem` runs on its stateless CDO. `FEquipmentGlobalContext` binds one component's state plus the item and manager for integration work. Use `GetReplicatedState<T>()` to read, `EditReplicatedState<T>()` on authority for the bound row and `GetLocalState<T>()` for local work. Check returned pointers and mark changed authority rows dirty. Keep item references and this context out of Local evaluation.
- Shot queries use the instance override, then the world override, then the registry-selected `UEquipmentShotSolver`. Solvers are stateless CDOs. Register a custom solver with `RegisterShotSolver` or use `UEquipmentWorldSubsystem::SetShotSolverOverride` to isolate a single world. Clear the override with `nullptr`.
- [EquipmentCapabilities.h](../Source/GameplayModularEquipment/Public/EquipmentCapabilities.h) defines optional resource, reload, trace, socket and shot reaction interfaces. A Global system implements the relevant interfaces and returns itself from the corresponding `As*()` methods. Check the result on the pinned CDO before each use. A missing capability disables only its operation.
- The manager is the outer for every `UEquipmentInstance`. It registers one replicated equipment subobject per occupied slot. A child lives locally on each peer, mirrors the slot tag and returns `false` from `IsSupportedForNetworking()`. Use a root reference and a node serial for network identity.
- Spawned visual actors implement `UEquipmentActorInterface` for effects, sounds, material parameters and animations. Hooks receive an `FEquipmentActorPresentation` value snapshot. Visual event copies carry the tag and payload with no instigator. Transitions use `bInstant` for rollback, skipped transitions and late joins. Dedicated servers skip cosmetic work.

### Binding and ordering Local systems

Choose **Content Browser → Add → Equipment → Equipment Local System Preset**. In **Steps**, choose a stage and a concrete **System** for each entry. Set **Equipment Definition → Equipment → Local System Preset** on any number of definitions. The definition holds a hard reference. There is no extra scan or per-item tick. Leave the property empty for equipment that needs only the built-in integrations and game actions.

The **Equipment Systems** preview shows the stage, selector scope and available read models. **Declaring Node** selects the node that supplies the preset. **Execution Host** selects the root of its execution partition. **Effective In Partition** selects the winning compatible component among that host and overriding modifiers. Only the declaring node is available to lifecycle stages. The editor resolves local selectors immediately and leaves mounted bindings to the runtime tree.

A named selector requires one matching `ComponentId` among compatible components on a node, including derived types. An empty name selects a zero-based occurrence. A missing required argument skips the entry. A missing optional argument keeps its position with `IsBound() == false`. A bound `FEquipmentComponentAddress` contains both the node serial and component index.

| Stage | Who runs it | Order and effects |
| --- | --- | --- |
| Slotted, Equipped | Manager lifecycle | Global hooks run first, then Local steps in preset order. A parent starts before its children. |
| Prepare Trigger | `DispatchTrigger` | Steps can adjust a copy of the selected trigger's effective rates before the mode evaluates. This stage emits no external signals. |
| Trigger Pressed, Dry Trigger | The game action on its source item | GAS fire publishes both notifications. Native actions can use `NotifyLocalStage`. |
| Shot Fired | `NotifyShotFired` on the execution host | Each executed shot has its own event. A failed shot and a preview produce no report. |
| Unequipped, Unslotted | Manager lifecycle | Children unwind first. Local steps run in reverse order before Global cleanup. |

For example, add **Scale trigger rates** at **Prepare Trigger**, select occurrence `1` and set **Trigger Rate Multiplier** to `1.5`. Only the second trigger receives 1.5 times the action's resolved rate. A mode that ignores cadence remains unchanged. The preset cannot authorize the action or determine its price.

The slot, equip, unequip and unslot stages run per node. Action stages run across one execution partition. The host contributes its preset first, followed by host modifiers in authored preorder. Independent modules compile their own schedules. A step keeps its scratch when the declaring serial, preset, step index and host stay the same. Moving across hosts resets scratch. Unslotting releases it. Scratch is transient and local.

To extend this in C++, derive a reflected value type from `FEquipmentLocalSystem`. Implement `SupportsStage` and declare inputs in `DescribeInputs`. Publish copies through `PublishLocalReadModel` and use only the supplied values during `Evaluate`.

Each `FEquipmentLocalArgument` exposes a component address and a borrowed `FConstStructView`. Read the declared type during the call only. Trigger, Resource and Spread publish `FEquipmentTriggerReadModel`, `FEquipmentResourceReadModel` and `FEquipmentSpreadReadModel`. A component without a projection can still bind for presence. An external resource has no item balance. A Global projection may compute a value from the supplied row, local state and timestamp.

Set **Stage Tag** to an `Equipment.Stage.*` tag. Custom tags default to forward notifications. Use `FEquipmentLocalStageTraits::Register` to specify a payload type, delivery policy and reverse order, and unregister before unloading your module. `EvaluateLocalStageSync` borrows a matching mutable `FEquipmentStagePayload` for the call. `NotifyLocalStage` takes ownership of an optional immutable payload. Only the built-in cleanup stage can use terminal delivery. `Equipment.Stage.Unslotted` runs immediately in reverse order and invalidates queued work before unbinding.

Append signals to `Call.Signals` with a tag, the full address of a declared input and an optional `FEquipmentSignalPayload`. Later steps can inspect earlier requests. The target Global system receives `DeliverSignal` after evaluation. Nested notifications use a bounded FIFO. Removing an item invalidates undelivered requests. See the [sound example](../../CommonEquipmentComponents/Docs/API_AND_CONFIG.md#trigger-and-shot-sounds).

### Public Types by Module

| Module | Classes and interfaces | Related types |
| :--- | :--- | :--- |
| `GameplayModularEquipment` | `UEquipmentManagerComponent`, `UEquipmentReloadCoordinatorComponent`, `UEquipmentInstance`, `UEquipmentDefinition`, `UEquipmentInputRoutingPolicy`, `UEquipmentLocalSystemPreset`, `UEquipmentGlobalSystem`, `UEquipmentGlobalSystemRegistry`, `UEquipmentGlobalSystem_TriggerMode` | `FEquipmentComponent`, `FEquipmentComponentState`, `FEquipmentLocalSystem`, `FEquipmentGlobalContext`, `FEquipmentTriggerInput`, `FEquipmentTriggerOutput`, `FEquipmentShotSettings`, `FEquipmentShotSolution`, `FEquipmentResourceQuery`, `FEquipmentResourceOperation`, `FEquipmentLoadoutStatus`, `FEquipmentLoadoutApplyReport` |
| `GameplayModularEquipmentEditor` | `UAssetDefinition_EquipmentDataAsset`, `UEquipmentDataAssetFactory` (abstract), `UAssetDefinition_EquipmentDefinition`, `UEquipmentDefinitionFactory`, `UAssetDefinition_EquipmentInputRoutingPolicy`, `UEquipmentInputRoutingPolicyFactory` | `FGameplayModularEquipmentEditorModule`, `FEquipmentDefinitionCustomization` *(non-USTRUCT)* |
| `GameplayModularEquipmentGAS` | `UEquipmentGlobalSystem_AbilitySet`, `UGameplayAbility_Equipment`, `UGameplayAbility_EquipmentTrigger`, `UGameplayAbility_EquipmentReload`, `UAbilityTask_EquipmentTriggerWait` | `FEquipmentComponent_AbilitySet`, `FEquipmentGameplayEffects`, `FEquipmentAbilityEntry`, `FEquipmentGameplayEffectEntry`, `FEquipmentTriggerParams`, `EEquipmentGrantPolicy`, `EEquipmentAbilityActivationPolicy`, `EEquipmentTriggerModeChangePolicy` |
| `GameplayModularEquipmentXR` | `UEquipmentReloadTracking` | `FEquipmentReloadAnchor`, `FEquipmentReloadPose`, `FEquipmentReloadStroke`, `EEquipmentReloadMotion` |

### Manager implementation

`UEquipmentManagerComponent` owns slot, wielding, input, module and loadout state, including their RPCs and timers. The ordinary C++ helpers in [Private/Manager](../Source/GameplayModularEquipment/Private/Manager/) operate on that state for the duration of a call. Timer and asynchronous callbacks target the component or instance. [`FEquipmentManagerAccess`](../Source/GameplayModularEquipment/Private/Manager/EquipmentManagerAccess.h) and [`FEquipmentInstanceAccess`](../Source/GameplayModularEquipment/Private/EquipmentInstanceAccess.h) are private to Core. They limit runtime helpers to specific operations such as binding rows, pinning a slot or advancing a transition. Extensions use the public API and `FEquipmentGlobalContext`.

| Helper | Responsibility |
|---|---|
| `FEquipmentTransitionPlanner` | Computes conflicts, occupied points, interruption progress and ordered steps from a slot snapshot. |
| `FEquipmentTransitionExecutor` | Uses the same phase and blocker rules for authority and prediction. Checks the current occupant before applying a step or completing a timer. |
| `FEquipmentPredictionState` | Allocates request IDs, initiates predicted plans and reconciles slot and trigger overlays. |
| `FEquipmentLifecycleDispatcher` | Diffs effective states, defers reentrant updates and invokes Global hooks and Local stages in setup or teardown order. |
| `FEquipmentInputRouter` | Resolves and latches targets, delivers held input, batches client events and dispatches server input. |
| `FEquipmentLoadoutResolver` | Coordinates providers, timeouts, fallback, definition loading and snapshot application on authority. |

### GC & Memory Rules
- Each node owns a lifecycle schedule. Each execution host owns its action schedule and recent feedback. Unequipping preserves scratch and unslotting releases it.
- `UEquipmentInstance` holds Global system CDOs in a transient, GC-traced array. Outside a slot lifecycle, the next lookup refreshes a stale generation. Immediately before the first `OnSlotted` callback the dispatcher freezes the entire selection, including missing entries. Input, events, the debugger and reverse teardown see that selection through the last `OnUnslotted` callback. A subsequent slot can use a replacement. Equip and unequip alone keep the binding.
- A client instance owns `DefinitionLoadHandle`. The authority manager owns `PendingLoadoutAssetHandle` for a loadout batch. `FEquipmentDefinitionLoad` checks the request identity and detaches the pending handle before callbacks. It keeps the completed request active through application, including previously resident assets in a mixed batch, then releases it. A callback can start another request safely.
- Each live instance holds its definition through the transient `Definition` property. Removed items and their definitions become collectible after the last strong reference disappears. Other equipped instances and external asset owners keep their own references. Equipment teardown never globally unloads a primary asset.
- A displaced client instance loses its readiness binding and pending load when it leaves its last slot. Definition changes and destruction cancel pending instance requests. Reset and manager teardown cancel pending loadout work.

---

## 4. Key Runtime Flows

### A. Slot & Wielding State Machine (`Equip` / `Unequip` / `Swap`)
1. `RequestEquipSlot`, `RequestUnequipSlot`, or `RequestSwapToSlot` runs identically on Authority and Autonomous Proxy.
2. `UEquipmentManagerComponent::ResolveEquipPlan(...)` computes deterministic conflict steps across `AllowedSlotTags`, `PreferredWieldingPoint`, `AlternateWieldingPoints`, `AdditionalOccupiedPoints`, and `EEquipmentSwapPolicy` (`Sequential` vs `Concurrent`).
3. **Authority** updates `SlotList` (`FEquipmentSlotList`), marks entries dirty, starts world timers for `EquipDuration`/`UnequipDuration`, and calls `ApplyEffectiveSlotState(SlotTag)`.
4. **Owning client** allocates a nonzero `uint16 RequestId` and sends the planned instance and slot to the server before running prediction hooks. This preserves reliable RPC order when a hook issues another command. `PredictedOverlay` records each applied step under its request ID. `LastAckedRequestId` and `Client_RejectEquipRequest` reconcile overlays and timers, then recheck any later swaps that were waiting on those steps.
5. `ApplyEffectiveSlotState` diffs **Effective State** against `LastAppliedStates[SlotTag]` and invokes `OnSlotted`, `OnEquipBegin`, `OnEquipped`, `OnUnequipBegin`, `OnUnequipped`, `OnUnslotted`.

Each step carries a weak `ExpectedInstance`. Authority and prediction check the slot occupant before applying the step and when its timer expires. Predicted timers also check the request ID. Replicated replacement invalidates stale overlays and timers before lifecycle hooks observe the batch.

The executor reserves the incoming slot, primary point and `AdditionalOccupiedPoints` before the first stow hook. A newer plan supersedes a pending equip if it acts on that target slot or needs any of its points. Independent left and right swaps can wait at the same time. Before starting an equip, the executor checks all live occupants. An equipping or equipped competitor cancels the pending target. A stowing competitor delays a `Sequential` swap and allows a `Concurrent` swap. Removing the target cancels its equip. Removing a blocker can release it.

Nested calls to `BroadcastEquipmentEvent` run in FIFO order after the current event reaches Global systems and delegates. Each outer call accepts up to 64 nested events per instance, including events generated while draining the queue. Excess events are dropped with one warning. The next independent call has a fresh budget.

Lifecycle hooks also defer nested calls. The manager handles up to 64 deferred slot updates per pass. Beyond that limit it retains the latest flags for each affected slot and resumes on the next manager tick. The extra tick request ends when the queue empties.

Each update compares the live slot with its last delivered state. The snapshots use weak references. A separate transient map, `LifecycleInstances`, holds each applied item from just before `OnSlotted` through the last teardown hook. This keeps an outgoing item alive across garbage collection even after the replicated slot is empty. Only that item can set the pending removal reason. A replacement added and removed before its first hook cannot overwrite it.

On each item, Global setup hooks run in component order before the `Slotted` and `Equipped` Local stages. The `Unequipped` and `Unslotted` stages run in reverse preset order before reverse Global teardown. The dispatcher drops the schedule after the `Unslotted` stage, then broadcasts `OnUnslottedNative` after the Global hooks.

### B. Client Readiness Gate (`UEquipmentInstance`)
The root serial and definition identify the slot occupant. `FEquipmentTopologyManifest` carries the initialized flag, revision, digest, expected node serials, selected module serial and request ID together. Generic replication uses `NetSerialize`. Iris uses the registered `FEquipmentTopologyManifestNetSerializer`. A module switch can change the selection without changing the topology revision.

1. Match the manifest to the topology FastArray. Require unique serials, a rooted tree, unique slots, bounded depth and row revisions no newer than the manifest. Compute the digest from the root identity and canonically sorted child rows. Use little-endian integers and length-prefixed, ASCII-lowercased UTF-8 names. Fold `FXxHash64` to 32 bits. On revision wrap, restamp live rows at revision 1.
2. Preload unique definitions together. A completion must match its generation, revision and digest. Check every required live state row against its declared type. Each independent module also needs a shot row. Incomplete data keeps the gate closed.
3. Reuse nodes by serial, rebuild parent links in authored slot order and apply child shot state. Reconcile shot predictions without emitting authority receipts. Rebuild stat modifiers, partition caches and Local schedules before publishing readiness.
4. Compare the committed tree with the last applied tree. Teardown visits removed nodes in reverse preorder and respects their applied activation state. A slotted item receives only `OnUnslotted`. Slot additions in forward preorder. A transferred node keeps its grants and receives `OnParentAttachmentChanged`. A change of execution host also cancels latched inputs and active item actions, invalidates its reload source and invokes `OnExecutionPartitionChanged`.
5. Deliver queued component notifications in canonical order, reconcile the module prediction and broadcast `OnAttachmentTreeChanged`. A switch to a different serial at an identical path counts as a different module.

Authority stages state on each new node until adoption. Both peers retain outgoing state through teardown, whether state removal or topology arrives first. Authority can still record reload interruption without dirtying removed rows. Clients emit removal notifications once. Keep early state and shot updates whose `IntroducedTopologyRevision` is newer than the committed revision. Retire superseded serials with a wrap-safe comparison and a bounded removal history.

The partition cache indexes compatible struct types, including base types. Higher override priority wins, then greater depth and canonical order. A declining trace provider lets the next candidate supply the parameters. Discard candidate views on topology changes.

#### Iris attachment scale

To measure attachment cost in your project, keep the number of occupied slots fixed and vary the number of attachments. Each slot root registers as a replicated subobject. Check that adding child nodes increases the size of the root's tables without registering extra equipment instances. Count any owner-only extensions separately.

For example, spawn 32 or 64 pawns on a dedicated server and bring half into relevance together. Compare two slot roots per pawn with and without attachments, using 16 ready nodes per pawn in the attached case. Run a third configuration with empty slots as a baseline. Keep the frame rate and simulated latency fixed. Take the median of three runs for each setup.

Record peak IrisState growth per pawn, entry traffic per newly relevant pawn, saturated frames at entry and mean server flush times during idle and active play. The flush times include the net driver, so compare them with the empty-slot baseline when setting your project's performance budgets.

### C. Pure-Tag Input Routing & Latching
`HandleRawInput(InputTag, EEquipmentInputEvent)` evaluates `UEquipmentInputRoutingPolicy::Rules` (first matching `OccupiedPointsQuery` wins) against currently occupied wielding points. Each Global system declares its action role and network policy.
- On `Pressed`, filter by module eligibility, then choose one `Consumer` by input priority, active partition, depth and canonical order. The client and authority resolve the winner independently using `GetActionInputRole`. Ability sets match the configured action tag and ability class even while the owner's ASC or grants are unavailable. Execution checks the ASC and skips a missing spec without passing the press to another consumer.
- The manager latches the consumer and each observer as an instance and component index with `{Instance, ActionTag, InputTag}`. The physical input tag travels in `FEquipmentNetInputEvent`, so releasing one binding leaves a second binding for the same action active. Each release or cancellation consumes its own latch once. `Held` stays local and uses the latched winner.
- Native input adapters can use `BeginInputPress(InputTag)` to get a local `PressId`. Before forwarding a terminal edge through `HandleRawInput`, check that the original manager still holds that id for the tag in `GetActiveInputRoutes()`. A replacement press receives a new id. The id stays local.
- Authority may accept a press during the last `ServerEquipReadyTolerance` seconds of `Equipping`. Normal completion on the same item and wielding point keeps the press. Interrupting equip, rolling back to `Slotted`, changing point, replacing or removing the item cancels the old targets before teardown. Manager shutdown also cancels outstanding input locally.
- The router resolves observer roles and network policies once per press on each peer. It calls the winning consumer first, then registers each eligible observer immediately before calling `OnActionObserved(...)`. If a callback cancels or replaces the press, only participants that entered `Pressed` receive its terminal edge. The old dispatch stops before the next observer, including during `Held`.
- `GetInputNetPolicy()` selects `LocalOnly`, `ServerOnly` or `Both` for each participant. Only presses, releases and cancellations with a server participant enter the owner's batch for `Server_HandleActionInputs`. The router queues each edge before local callbacks so a synchronous cancellation follows its press. A canceled route stops dispatching to remaining targets.
- On a controller change, the manager detaches local and server latches, discards unsent input and delivers `Canceled` to the original targets without queuing another RPC. It rolls back predicted slots and trigger modes, clears predicted timers and queued swaps, then calls `OnOwnerControllerChanged` on ready items. Authority transitions and external tick requests survive the handoff.

### D. Trigger Modes & Fire Ability
- `UEquipmentGlobalSystem_AbilitySet` owns authority grants for **While Slotted** or **While Equipped**. Revocable effects use **No Stacking** so each grant keeps an independent handle on its original ASC. Runtime skips stacking grants. Input activation requires a matching spec for the granting source.
- `UEquipmentAbilityGrantRegistry` is an owner-only extension of the manager. It maps an ASC and spec handle to a root, node serial and granting component index before `GiveAbility` runs. Each spec carries the root in `SourceObject` and `INDEX_NONE` in `InputID`. Activation requires a live mapping to a committed, ready node. A running ability retains a traced reference for cleanup. Non-cancelling grants can finish after removal, while further activation is blocked.
- `HostPolicy = Self` uses the nearest execution host. `RootWeapon` selects the slot root. Trigger selection stays on the granting source. The granting Ability Set's exact component index determines module eligibility. A direct grant uses `OnlyWhenActiveModule` by default.
- `FEquipmentComponent_TriggerMode` holds immutable `TInstancedStruct<FEquipmentTriggerMode>` strategies. Without a valid trigger matching the configured selector, this fire ability cannot activate. Mode changes veto or cancel only the fire ability bound to that trigger on that source. Other abilities remain available.
- `UGameplayAbility_EquipmentTrigger` supplies an `FEquipmentTriggerInput` for each press, release, wait expiry, result or cancellation. It copies the actor info ASC's [wielder tags](MAINTENANCE.md#reading-the-wielders-tags), rates, time, tolerance and result. A missing ASC during teardown supplies an empty snapshot. Only authority handling a remote player applies `ServerTriggerTolerance`.
- `DispatchTrigger` resolves the active mode and the source's own runtime row afresh. `PrepareTrigger` steps may adjust a local copy of the rates. Only finite positive adjustments are accepted. This stage emits no external signals. `FEquipmentComponent_TriggerMode::Evaluate` returns the event and deadlines before and after the step. The ability schedules `WaitUntil` via `UAbilityTask_EquipmentTriggerWait` without ticking.
- The predicting owner and authority sample independently. Only the server accepts shots. A disagreement uses the existing activation closure and ammo reconciliation, including restoring predicted reload presentation after refusal. No tag snapshot is stored on equipment or sent with a shot.
- A terminal step can end the fire ability before an input release arrives. Normal completion clears `bTriggerHeld` while preserving the last shot time and next allowed fire time. Calling `OnRelease` during cleanup could fire a second shot on a binary trigger. A cancelled activation follows the mode's `OnCancel` path.
- Fire price belongs to the action. GAS charging defaults on and equipment charging defaults off. The action can select either, both or neither. `bBypassCadence` affects timing and cooldown only. The execution host checks its separate `TriggerLockResourceIdTag` even for free shots.
- A paid action requires exactly one matching payment pool, including when the selector is empty. The display, reload and fire lock queries retain first-match selection for an empty ID. The pinned Global system handles the selected row. See [payment rules](API_AND_CONFIG.md#shot-costs-and-resource-providers).
- For each attempted shot, the ability computes the requested equipment amount once if enabled. After affordability it calls `QueryShotWithSettings` and `CanExecuteResolvedShot` before payment. An instance-specific `ResolveShot` takes precedence over the installed solver. Common installs an optional solver that also handles zero dispersion. A game requiring a valid solution can reject it in preflight.
- `CommitTriggerCost` checks the enabled GAS cost, commits the exact equipment amount if selected, then applies the enabled GAS cost. Refusal spends neither. GAS's ignore-costs setting affects only its own cost. A failed payment check can emit `DryTrigger` on the granting source. `TryExecuteCommittedShot` normally calls `ExecuteTrigger` with the original solution. A synchronous launch failure calls the game's `CompensateFailedLaunch` and skips shot publication.
- Predicted shots use the activation key, a source derived from the granting serial and resolved trigger component index, and one-based attempts across waits and catch-up batches. A paid shot shares its attempt identity with the debit. Free shots use the same numbering. The execution host maintains `FEquipmentShotState` independently of resources and dispersion.
- On success, `NotifyShotFired` records the authority sequence or owner prediction, calls each effective `IEquipmentShotReaction` once, runs the host's `ShotFired` Local stage, broadcasts `OnShotFiredNative` and then publishes `OnShotResolved` if the solution is valid. Only the first successful shot of a batch forwards its optional trigger tag. Camera effects must filter for the local player.
- If a batch stops early, authority settles the remaining ordinals and publishes `OnShotAttemptsResolved` through the last skipped attempt. Attempt zero closes the activation. GAS rejection also closes it locally. Clients replay pending shots over the replicated baseline without repeating effects. A confirmed activation can still contain refused shots.
- `RunWithDeferredResourceNotifications` covers one shot. The debit is visible immediately. `DispatchResourceNotification` delays callbacks and automatic removal through execution and notifications. The queue drains synchronously before the next shot. Removal can end the batch.
- After notifications, [auto-reload](API_AND_CONFIG.md#reload-commits-and-hud-events) checks the payment pool and stops the batch at zero. Both peers finish the trigger step. Only authority rechecks the item and reload grant after fire ends and asks GAS to activate it. For a locally predicted reload, the activation request can reach the owner before the final ammo update. Check `bEntryConfirmed` when comparing the owner's starting balance with the server's.
- Trigger mode changes fire `OnTriggerModeChanging` so `UEquipmentGlobalSystem_AbilitySet` can block or cancel active fire abilities per `EEquipmentTriggerModeChangePolicy`. The manager checks that the item is still slotted after the veto callbacks. The predicting owner sends the reliable mode request before publishing the change. A listener can therefore request another mode or an equip operation without reversing delivery order.
- Slot, active-module and trigger-mode requests share one nonzero 16-bit sequence per owner. Authority records receipt before running gameplay callbacks, including for requests it subsequently rejects. Duplicate and older IDs cannot execute again or move the acknowledgement backwards. The comparison supports wrap from 65535 to 1. The generic acknowledgement leaves module predictions in place. A committed manifest with a matching or newer nonzero request ID retires them. Rejection, target invalidation and controller reset also clear them. Server-initiated selection changes preserve the request ID until controller handoff. Only an effective change emits `OnActiveModuleChanged`.
- `FEquipmentShotRuntime` groups an execution host's state, predictions and preview settings. The root replicates its own shot state directly and independent module states through `ChildPartitionShotStates`. A paid shot and its resource debit share an operation ID. Each reconciles independently of slot acknowledgements and reload receipts.
- The ability set snapshots active ability instances and prediction keys and holds a GAS ability list lock during the input callback. Before each replicated input event it looks up the handle again, excludes pending removals and checks the source item and activation. A grant or removal during input cannot redirect the event to another spec.
- For equipment fire, `Canceled` stops the ability without triggering a release shot. The ability set remembers the input's ability system component through a weak reference so cancellation can still reach it after the pawn loses its PlayerState. Controller changes also cancel delayed fire without a held route and clear trigger buffers and mode state while preserving weapon cadence.
- `UGameplayAbility_EquipmentReload` captures the granting instance, execution host, slot, avatar, controller and tagged provider. GAS commits once and owns the timer task. The resource Global system owns eligibility, step deadlines, transfers, recovery and the authoritative outcome. Stow normally cancels a reload. A slotted grant can opt into continuing while stowed. Controller handoff, removal and provider replacement invalidate the old activation.
- Each `UEquipmentReloadCoordinatorComponent` registers at most one driver per execution host and pool, using weak source, host and activation references. The coordinator binds the run after startup callbacks. Native drivers own a one-shot world timer. GAS uses a task generation and the same entry key. Each wake rechecks live context and reads the current step. The driver yields after 128 immediate steps. An action-only wait has no stage timer. Provider, module, controller, slot and reserve changes revalidate waits. A projected passive refill can schedule a capacity check. Native, GAS and tracked XR interactions use the same host lookup. Requests carry the replicated root and the entry key. The source serial in the request and host serial in the key distinguish a magazine attached to an underbarrel from the rifle itself.
- The owner predicts timed visuals up to the first interaction-capable step, including OR. A GAS end releases timers and retains the pending request until the server result arrives. A result arriving first stops prediction. A live correction replaces the timer using `OnReloadCorrection`. The server emits only one outcome per started run. A refused request synchronizes presentation without a success callback.
- A fire grant may pass conflict checks only for an interruptible, mechanically ready reload on the same host and fire lock pool. It waits for a real trigger shot, checks costs and resolves the shot before asking authority to cancel. The shot fails on refused or deferred cancellation. Recheck the source, host, lock and costs after cancellation. The predicted shot uses its own receipt and never sends a separate reload cancellation.

#### Reload replication

The optional [reload coordinator](../Source/GameplayModularEquipment/Public/EquipmentReloadCoordinatorComponent.h) is a replicated pawn component with no tick. It binds to the sibling manager at `BeginPlay` or on an earlier `Find(Manager)` lookup. It owns driver registrations, authority request IDs, the physical adapter, pending actions and receipts. `ReloadControl` replicates only to the owner. The execution host retains the resource snapshot, reload commands and queries.

| Change | Driver and history lifetime |
| --- | --- |
| Stow with `bAllowStowed` and a valid source | Keep the driver and history while the item stays slotted. Recheck the source, host and provider. |
| Stow without permission | Interrupt cancelable work. If a timed GAS ability refuses cancellation, keep its existing deadline for the next readiness check. Reserve notifications cannot force that check early while stowed. |
| Remove the granting source or host | Invalidate the binding and stop its drivers. Authority broadcasts the interruption locally. After unslot hooks, retire the removed host's rows and cancel its waits. Peers clear local state on removal even if replication coalesces the final transition and row deletion. |
| Controller handoff | Clear pending actions, attempt counters, recent dispositions and the rate window. A handoff inside a gameplay callback cannot deliver the outgoing receipt to the new owner. Reserve and active-module changes only revalidate drivers. |

An input edge captures the live granting source and a key containing host serial, component index, pool ID, run and entry sequence. The coordinator's reliable `Server_ReloadInteraction` carries the replicated slot root and the key with its source serial, exact action, attempt number and optional physical reference. `Client_ReloadReceipt` returns the disposition to the owner. Authority checks the driver, slot membership, control scheme, binding and clock. It limits new requests to 32 per second, remembers 32 recent remote dispositions and rejects older unknown attempts. Controller changes reset the attempt window. Local server actions use the same validation without consuming the remote owner's sequence. A receipt can acknowledge waiting or advancement, deny an action or mark it stale. Read the snapshot for the resulting balance and the history for ordered transitions.

Each new entry resets the time and action bits and `GateRevision`. Latching, revocation or an elapsed AND can update only the snapshot. A same-entry correction updates the driver and publishes an idempotent StateSync without replaying an entry, charging reserve or advancing shot receipts. Owner feedback allows one pending attempt per entry. Denial allows a fresh press. A late receipt cannot restore a prompt.

The coordinator replicates `FEquipmentReloadHistory` as a separate push-based FastArray. Each `(HostSerial, ComponentIndex)` row retains the latest 16 transitions. The host's resource snapshot carries the current step and last terminal identity, so a late joiner can reconstruct the current state. A run includes the owner epoch, source serial, request and start sequence. Entry sequence and iteration distinguish repeated stages.

The Resource Global system matches history to the snapshot on slot attachment and on changes to either object. It adopts the first snapshot and ignores duplicates. Early history stays buffered until a matching snapshot arrives. If a later snapshot leads history by a recoverable range, the coordinator holds up to 32 pending matches across the pawn. Each host and component pair has one 0.35 s deadline. Repeated updates cannot extend it. A one-shot timer services the earliest deadline.

A complete range plays in order. A timeout, full pending buffer, reset, invalid range or gap beyond 16 transitions produces an idempotent `StateSync` of the current state, including idle. A matching terminal snapshot can still settle an owner prediction. Late history cannot replay transitions already covered by the sync. Local sync never enters replicated history. See the [driver and event contract](API_AND_CONFIG.md#reload-commits-and-hud-events).
- During a possession handoff, authority cancels the outgoing activation. `UGameplayAbility_Equipment::CancelAbility` still performs local cleanup on the former owner. A client forwards cancellation through GAS only while the ASC owner has a network connection and any pawn avatar remains locally controlled. This preserves predicted stow cancellation and avoids a stale `ServerCancelAbility` RPC from the former owner.

### E. Signals, effects and confirmed feedback

Pinned Global systems contribute default signals even without a preset. For each component family and signal tag, overriding modifiers compete by descending priority, then depth, then earlier tree order and component index. The winner replaces host defaults for that signal at this stage. Additive modifiers keep their signals. Ordered Local steps can modify the result. The target node runs `DeliverSignal` and broadcasts `OnLocalSignal`. Delivery stops if a callback replaces the schedule.

For an action with a bounded lifetime, an authority integration can hold an [`FEquipmentGameplayEffects` scope](API_AND_CONFIG.md#revocable-effects). Each application checks the source still belongs to a live slot with the same ASC. Cues carry the pawn instigator, replicated root source and optional primary visual actor as effect causer. Ending the scope removes its loops and revocable effects from the original ASC.

Spatial presentation uses the manager's unreliable `MulticastStageFeedback`. The event ID identifies the source serial, sequence and optional action attempt. The target address identifies the destination. The receiver verifies that both nodes belong to the same committed partition, validates the binding, tags and origin, and suppresses repeat confirmations using the host's last 64 records. Remote listeners receive `OnLocalSignal` after `DeliverSignal`. Late joiners receive no historical effects.

---

### F. Loadout snapshots and transfers

1. `CaptureLoadoutSnapshot` records the attached parts in a flat array and stores the active slot path. Each `FEquipmentSnapshotEntry` identifies the item by `DefinitionId`. For each opted-in scope, `CapturePersistentStates` copies the state and calls the resolved Global system's `PreparePersistentState` on the detached copy. The live state stays unchanged.
2. A direct restore uses resident definitions. A provider returning `Provided` starts definition loading. An empty snapshot represents an intentionally empty loadout. A provider failure or timeout follows `bFallbackToDefaultOnProviderFailure`.
3. New instances allocate default state first. Snapshots and item transfers use the same lookup. Each record must match exactly one persistent component by struct path and nonempty `PersistenceId`. The component must accept the saved scope and the state struct must match. Duplicate records for the same type, ID and scope are all skipped. Valid scopes still restore independently.
4. For each accepted record, the Global system's `OnPersistentStateRestored` runs on the destination state before dirty marking and `OnSlotted`. The same hooks run for roots and attached parts.
5. The resolver owns its snapshot entries throughout application. A newer reset or valid direct restore stops the older teardown, restore and equip passes at callback boundaries. Completed writes remain until another operation changes them. The final equip pass checks both the generation and the instance it slotted, so duplicate entries cannot pass an earlier equip to a replacement.
6. Immediate equip after `AddEquipment` targets only the added instance. Removal validates the same occupant through transfer approval and snapshot capture. A failed removal leaves the output snapshot untouched and sends no removal notification for that attempt.
7. Each application collects its own [loadout report](API_AND_CONFIG.md#loadout-application-reports). Only the current generation publishes it. After the equip pass the resolver checks the live occupants, so a duplicate slot counts once and a later equip can displace an earlier one. Application diagnostics stay on authority. The replicated resolution status carries counts and the phase.

## 5. Threading, Async & Networking Summary

- Equipment mutations, Local evaluation, Global hooks and GAS calls execute on the game thread.
- Client definitions and provider snapshots use scoped `UAssetManager::PreloadPrimaryAssets` requests. Soft defaults use `RequestAsyncLoad`. `ProviderTimeoutSeconds` limits each provider query.
- The manager accepts a provider result or timeout only for the current resolution generation and provider index. A configured Blueprint provider holds a transient request instance until completion, reset, timeout or teardown. Each instance owns a single-use callback. See [Blueprint loadout providers](API_AND_CONFIG.md#blueprint-loadout-providers).
- **Replication & Iris:**
  - The manager, slot roots and owner extensions use PushModel. Slots, topology, component states, child shot states, reload history and ability grants use FastArrays. The manifest serializes as one property.
  - Core and GAS use `SetupIrisSupport(Target)`. The [host configuration](API_AND_CONFIG.md#3-configuration-cvars--native-gameplay-tags) enables Iris and registered subobject lists. Keep client and server builds matched.
  - `Server_RequestEquip`, `Server_RequestUnequip`, `Server_RequestSwapToSlot` and `Server_RequestRemoveEquipment` carry the expected `UEquipmentInstance` alongside the slot. After rate limiting, the server rejects an unresolved or mismatched instance. Predicted requests receive `RejectReason_InvalidInstance` and an acknowledgement. Removal is unpredicted and a stale request has no effect. Deploy matching client and server builds for these RPC signatures.
  - `Client_RejectEquipRequest`, `Server_HandleActionInputs`, `Server_RequestSetTriggerMode` and `Server_RequestSetActiveModule` use reliable delivery. Mode requests identify a root and node serial. Module requests also include the slot path so the server can reject a replacement at the same path.

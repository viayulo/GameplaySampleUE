# Public API, Configuration & Editor Integration

## 1. Exported C++ APIs (`*_API`)

Public headers identify the module export macro, usually through a local `UE_API` definition. Include the owning header and add its module to the build rules.

C++ callers should check `[[nodiscard]]` results before proceeding. A failed `QueryResourceInfo` can leave the output unchanged. Only `EEquipmentPaymentResult::Committed` confirms an exact debit. Keep the scope returned by `FEquipmentGameplayEffects::Begin` for the action's lifetime because dropping the last reference releases its revocable grants.

### Primary C++ Entry Points by Module

| Module & Export Macro | Class / Struct | Source Header | Responsibility |
| :--- | :--- | :--- | :--- |
| `GAMEPLAYMODULAREQUIPMENT_API` | `UEquipmentManagerComponent` | `Source/GameplayModularEquipment/Public/EquipmentManagerComponent.h` | Slot/wielding requests, `ResolveEquipPlan`, attach targets, loadout, add/remove, input routing, trigger mode switching, tick requesters. |
| `GAMEPLAYMODULAREQUIPMENT_API` | `UEquipmentInstance` | `Source/GameplayModularEquipment/Public/EquipmentInstance.h` | Read-only component views, pinned Global system bindings, readiness, events, persistent snapshots, trigger steps, shot execution notifications and resource operations. |
| `GAMEPLAYMODULAREQUIPMENT_API` | `UEquipmentDefinition` | `Source/GameplayModularEquipment/Public/EquipmentDefinition.h` | Immutable `UPrimaryDataAsset` defining `AllowedSlotTags`, `FEquipmentWieldingRule`, optional `Components` and `LocalSystemPreset`. Editor validation includes `OnValidateDefinition()`. |
| `GAMEPLAYMODULAREQUIPMENT_API` | `FEquipmentComponent` | `EquipmentComponent.h` | `GetSingletonFamily`, configuration, owned state types, persistence, `PublishLocalReadModel` and per-component validation and diagnostics. |
| `GAMEPLAYMODULAREQUIPMENT_API` | `UEquipmentLocalSystemPreset`, `FEquipmentLocalSystem` | `EquipmentLocalSystem.h` | Ordered `Steps` per stage. `DescribeInputs` declares component values, and `Evaluate` operates on copies and per-step scratch. |
| `GAMEPLAYMODULAREQUIPMENT_API` | `FEquipmentComponentSelector`, `FEquipmentComponentAddress` | `EquipmentComponentSelector.h` | Select an input within a Local stage and identify its node and component. |
| `GAMEPLAYMODULAREQUIPMENT_API` | `FEquipmentAttachTargetHandle`, `FEquipmentProvidedAttachTarget` | `EquipmentSlotTypes.h` | Manage individual registrations and author equipment sockets. |
| `GAMEPLAYMODULAREQUIPMENT_API` | `UEquipmentGlobalSystem`, `FEquipmentGlobalContext` | `EquipmentGlobalSystem.h`, `EquipmentGlobalContext.h` | Stateless integration hooks for lifecycle, input, events, replicated changes, resources, visual actors and delivery of Local signals. Only the integration receives the bound item and state views. |
| `GAMEPLAYMODULAREQUIPMENT_API` | `UEquipmentActorInterface` / `IEquipmentActorInterface` / `FEquipmentActorPresentation` | `Source/GameplayModularEquipment/Public/EquipmentActorInterface.h` | Cosmetic/reactive `BlueprintNativeEvent` interface for spawned equipment actors (`OnEquipmentSlotted`, `OnEquipmentUnslotted`, `OnEquipmentEquipBegin`, `OnEquipmentEquipped`, `OnEquipmentUnequipBegin`, `OnEquipmentUnequipped`, `OnEquipmentEvent`). |
| `GAMEPLAYMODULAREQUIPMENT_API` | `UEquipmentReloadCoordinatorComponent`, `FEquipmentReloadHistory` | `EquipmentReloadCoordinatorComponent.h`, `EquipmentReloadHistory.h` | Optional pawn component for reload drivers, control, interaction RPCs, receipts and transition history. |
| `GAMEPLAYMODULAREQUIPMENT_API` | `FEquipmentComponent_ReloadInput`, `FEquipmentReloadEntryKey`, `FEquipmentReloadReceipt`, `UEquipmentReloadPhysicalSource` | `EquipmentReloadTypes.h`, `EquipmentReloadInteraction.h` | Stage conditions, input bindings, validation and receipts. |
| `GAMEPLAYMODULAREQUIPMENTXR_API` | `UEquipmentReloadTracking`, `FEquipmentReloadStroke` | `EquipmentReloadTracking.h` | Optional tracked controls and authority evidence. |
| `GAMEPLAYMODULAREQUIPMENT_API` | `UEquipmentResourceProviderInterface` / `FEquipmentResourceChangedPayload` / `FEquipmentResourceQuery` | `Source/GameplayModularEquipment/Public/EquipmentResourceTypes.h` | Reserve queries, exact shot debits, partial reloads, pickups and resource event payloads. |
| `GAMEPLAYMODULAREQUIPMENT_API` | `UEquipmentGlobalSystemRegistry` | `Source/GameplayModularEquipment/Public/EquipmentGlobalSystemRegistry.h` | `RegisterGlobalSystem` and `UnregisterGlobalSystem` control Global system candidates for future slots. `FindGlobalSystemFor` queries the current registry. Use `Instance->GetResolvedGlobalSystem(Index)` for a live slot. |
| `GAMEPLAYMODULAREQUIPMENT_API` | `UEquipmentInputRoutingPolicy` | `Source/GameplayModularEquipment/Public/EquipmentInputRoutingPolicy.h` | Ordered input tag + `OccupiedPointsQuery` rules compiled for routing. |
| `GAMEPLAYMODULAREQUIPMENT_API` | `UEquipmentLoadoutProvider` | `Source/GameplayModularEquipment/Public/EquipmentLoadoutProvider.h` | Async authority loadout provider contract (`RequestLoadout`, `FinishLoadoutRequest`). |
| `GAMEPLAYMODULAREQUIPMENT_API` | `FEquipmentLoadoutStatus`, `FEquipmentLoadoutApplyReport`, `FEquipmentLoadoutDiagnostic`, `EEquipmentLoadoutIssue` | `Source/GameplayModularEquipment/Public/EquipmentLoadoutTypes.h` | Replicated outcome and counts in the status. The authority keeps per-entry and per-state details in the report. |
| `GAMEPLAYMODULAREQUIPMENT_API` | `UEquipmentTransferHandler` | `Source/GameplayModularEquipment/Public/EquipmentTransferHandler.h` | Optional authority validation/notification hook for Add/Remove/Transfer. |
| `GAMEPLAYMODULAREQUIPMENT_API` | `FEquipmentTriggerScheduler`, `FEquipmentTriggerMode`, `UEquipmentGlobalSystem_TriggerMode` | `Source/GameplayModularEquipment/Public/Trigger/` | Drift-compensated RPM and catch-up, Instant and Safety strategies, `EquipmentAction.CycleTriggerMode` handling. `DispatchTrigger(Selector, Input, Out)` passes resolved `FEquipmentTriggerInput` values to the mode and returns an `FEquipmentTriggerOutput` event and deadlines. See [wielder tags](MAINTENANCE.md#reading-the-wielders-tags). |
| `GAMEPLAYMODULAREQUIPMENT_API` | `FGameplayDebuggerCategory_Equipment` | `Source/GameplayModularEquipment/Public/Debug/GameplayDebuggerCategory_Equipment.h` | Gameplay Debugger `"Equipment"` category (guarded by `#if WITH_GAMEPLAY_DEBUGGER`). |
| `GAMEPLAYMODULAREQUIPMENTEDITOR_API` | `FGameplayModularEquipmentEditorModule` | `Source/GameplayModularEquipmentEditor/Public/GameplayModularEquipmentEditorModule.h` | Exposes `"Equipment"` Content Browser category (`GetEquipmentAssetCategoryPath`, `GetEquipmentAssetCategory`). |
| `GAMEPLAYMODULAREQUIPMENTEDITOR_API` | `FEquipmentAssetSection`, `UAssetDefinition_EquipmentDataAsset`, `UEquipmentDataAssetFactory` | `Source/GameplayModularEquipmentEditor/Public/EquipmentDataAssetEditor.h` | Shared Equipment menu sections, asset type colors and direct creation. |
| `GAMEPLAYMODULAREQUIPMENTGAS_API` | `UEquipmentGlobalSystem_AbilitySet`, `UGameplayAbility_Equipment`, `UGameplayAbility_EquipmentTrigger`, `UGameplayAbility_EquipmentReload`, `UAbilityTask_EquipmentTriggerWait` | `Source/GameplayModularEquipmentGAS/Public/` | AbilitySet granting/revoking without InputIDs, equipment readiness + dual-wield cooldown isolation, trigger-mode ability driver with resource consumption, manual and automatic reloads with optional loops. |
| `GAMEPLAYMODULAREQUIPMENTGAS_API` | `UEquipmentAbilityGrantRegistry` | `EquipmentAbilityGrantRegistry.h` | Owner-only lookup of the live grant source by ASC and spec handle. |
| `GAMEPLAYMODULAREQUIPMENTGAS_API` | `FEquipmentGameplayEffects` | `Source/GameplayModularEquipmentGAS/Public/EquipmentGameplayEffects.h` | Authority action scope for one-shot cues, looping cues and removable GameplayEffects. |

For live state inspection use `GetReplicatedStateView(Index)`, `GetLocalStateView(Index)` or `FindStateForComponent<Component, State>(Occurrence)`. Treat views as temporary. Blueprint `Get Component State` copies a row. Use named operations such as `DispatchTrigger`, `TryDebitExact` and `BeginReload` for changes. Global hooks use `Context.GetReplicatedState<T>()` for read access and `Context.GetLocalState<T>()` for local state. On authority, check `Context.EditReplicatedState<T>()` and mark changes with `Context.MarkReplicatedStateDirty()`. Reacquire the binding after callbacks that could remove or replace the item. Never pass that context into component or Local code.

The actor interface receives an `FEquipmentActorPresentation` snapshot. **Break Equipment Actor Presentation** exposes **Instance Serial Id** (`int32`), **Slot Tag** and **Active Wielding Point** (both `FGameplayTag`). Transition events also receive **Instant** (`bool`). **On Equipment Event** receives a separate `FEquipmentEvent` with the tag and payload. Common clears the instigator for visual delivery. Keep payloads free of live equipment, manager and owner references.

---

## 2. Blueprint Surface & Delegates

### Blueprint Functions (`UFUNCTION`)

| Class / Interface | Function | Specifiers | Source |
| :--- | :--- | :--- | :--- |
| `UEquipmentManagerComponent` | `RequestEquipSlot`, `RequestUnequipSlot`, `RequestSwapToSlot` | `BlueprintCallable` | `EquipmentManagerComponent.h` |
| `UEquipmentManagerComponent` | `RegisterAttachTarget`, `UnregisterAttachTarget` | `BlueprintCallable` | `EquipmentManagerComponent.h` |
| `UEquipmentManagerComponent` | `FindAttachTarget`, `GetOccupiedWieldingPoints`, `GetSlotInstance`, `CaptureLoadoutSnapshot`, `GetEffectiveTriggerModeIndex` | `BlueprintPure` | `EquipmentManagerComponent.h` |
| `UEquipmentManagerComponent` | `ApplyLoadout`, `ResetAndReapplyLoadout`, `ApplyLoadoutSnapshot`, `AddEquipment`, `K2_RemoveEquipment` *(DisplayName: `Remove Equipment`)* | `BlueprintCallable`, `BlueprintAuthorityOnly` | `EquipmentManagerComponent.h` |
| `UEquipmentManagerComponent` | `CanAttachPart`, `AttachPartToEquipment`, `DetachPartFromEquipment`, `RequestSetActiveModule`, `RequestRemoveEquipment`, `HandleRawInput`, `RequestSetTriggerMode`, `RequestCycleTriggerMode`, `SetResourceProvider`, `ResolveResourceProvider`, `NotifyReserveChanged`, `GetLoadoutStatus` | `BlueprintCallable` / `BlueprintPure` | `EquipmentManagerComponent.h` |
| `UEquipmentManagerComponent` | `AddReserveResource`, `GetLastLoadoutApplyReport` | `BlueprintAuthorityOnly` | `EquipmentManagerComponent.h` |
| `UEquipmentReloadCoordinatorComponent` | `RequestReloadInteraction` | `BlueprintCallable` | `EquipmentReloadCoordinatorComponent.h` |
| `UEquipmentReloadBlueprintLibrary` | `TryGetReloadEventPayload`, `ShouldHoldReloadPose`, `ComputeReloadStagePlayRate`, `ComputeAnimSequenceReloadPlayRate`, `ComputeMontageSectionReloadPlayRate` | `BlueprintPure` | `EquipmentReloadBlueprintLibrary.h` |
| `UEquipmentReloadBlueprintLibrary` | `PlayReloadStageAnimationOnMesh` | `BlueprintCallable` | `EquipmentReloadBlueprintLibrary.h` |
| `UEquipmentInstance` | `GetDefinition`, `GetDefinitionId`, `GetSlotTag`, `GetSourceObject`, `GetReadinessState`, `IsClientReady`, `FindComponentIndexByType`, `IsReadyForUse`, `GetPrimaryVisualActor`, `QueryResourceInfo`, `QueryBalance`, `CanConsumeResource`, `CanReloadResource` | `BlueprintPure` | `EquipmentInstance.h` |
| `UEquipmentInstance` | `GetComponentState`, `BroadcastEquipmentEvent`, `CommitConsumeResource`, `TryDebitExact`, `RejectPredictedConsumeResource` | `BlueprintCallable` | `EquipmentInstance.h` |
| `UEquipmentInstance` | `SetShotPreviewSettings`, `QueryNextShot`, `QueryShotWithSettings`. Queries recompute without advancing the sequence and return `OutShot.bValid`. | `BlueprintCallable` | `EquipmentInstance.h`, `EquipmentShot.h` |
| `UEquipmentResourceProviderInterface` | `GetResourceAmount`, `HasInfiniteResource`, `TryConsumeResourceExact`, `TryConsumeResource`, `AddResource` | `BlueprintNativeEvent`, `BlueprintCallable` | `EquipmentResourceTypes.h` |
| `UEquipmentLoadoutProvider` | `K2_RequestLoadout` *(DisplayName: `Request Loadout`)* | `BlueprintImplementableEvent` | `EquipmentLoadoutProvider.h` |
| `UEquipmentLoadoutProvider` | `FinishLoadoutRequest` | `BlueprintCallable` | `EquipmentLoadoutProvider.h` |
| `UEquipmentLoadoutSaveGameInterface` | `GetEquipmentLoadout`, `SetEquipmentLoadout` | `BlueprintNativeEvent`, `BlueprintCallable` | `EquipmentLoadoutTypes.h` |
| `UEquipmentActorInterface` | `OnEquipmentSlotted`, `OnEquipmentUnslotted`, `OnEquipmentEquipBegin`, `OnEquipmentEquipped`, `OnEquipmentUnequipBegin`, `OnEquipmentUnequipped`, `OnEquipmentEvent` | `BlueprintNativeEvent`, `BlueprintCallable` | `EquipmentActorInterface.h` |
| `UEquipmentTransferHandler` | `CanAddEquipment`, `CanRemoveEquipment`, `OnEquipmentAdded`, `OnEquipmentRemoved` | `BlueprintNativeEvent` | `EquipmentTransferHandler.h` |
| `UGameplayAbility_Equipment` | `GetEquipmentInstance`, `GetEquipmentDefinition`, `GetEquipmentManager`, `GetActiveWieldingPoint` | `BlueprintPure` | `GameplayAbility_Equipment.h` |
| `UGameplayAbility_EquipmentTrigger` | `GetShotSettings` | `BlueprintPure` | `GameplayAbility_EquipmentTrigger.h` |
| `UGameplayAbility_EquipmentTrigger` | `ExecuteTrigger`, `ComputeTriggerAmount`, `CheckTriggerBlockingPrerequisites`, `CheckTriggerCostPrerequisites`, `CommitTriggerCost`, `CheckTriggerCadencePrerequisites`, `CompensateFailedLaunch` | `BlueprintNativeEvent` | `GameplayAbility_EquipmentTrigger.h` |
| `UGameplayAbility_EquipmentReload` | `OnReloadStarted`, `OnReloadStageEntered`, `OnReloadStageCompleted`, `OnReloadStageSkipped`, `OnReloadCompleted`, `OnReloadInterrupted` | `BlueprintNativeEvent` | `GameplayAbility_EquipmentReload.h` |
| `UAbilityTask_EquipmentTriggerWait` | `WaitUntilTime` | `BlueprintCallable` (`BlueprintInternalUseOnly`) | `AbilityTask_EquipmentTriggerWait.h` |

### Ability grants

Use an **Ability Set** on the granting node. For a direct C++ grant on authority, call `UEquipmentGlobalSystem_AbilitySet::GiveEquipmentAbility(ASC, Source, Spec, ComponentIndex)`. Pass the granting set's component index or omit it for the default `OnlyWhenActiveModule` filter. Check the returned spec handle. The helper installs the mapping before the ASC can run grant callbacks.

Wait for `UEquipmentAbilityGrantRegistry::ResolveLiveGrantedNode(ASC, Handle)` to return the expected node before activating on the owner. The spec's `SourceObject` is the slot root. A spec without a mapping cannot activate an equipment ability. With **Cancel On Remove** off, an ordinary active ability can finish cleanup using `GetEquipmentInstance()`. Removal blocks new starts. Trigger and reload actions stop when their execution partition changes.

### Revocable effects

For grants that follow the slot or wielding state, add **Ability Set** and choose **Grant Policy → While Slotted** or **While Equipped**. `UEquipmentGlobalSystem_AbilitySet` grants on authority and keeps the original ASC and handles for cleanup. Use **Class Defaults → Stacking → Stacking Type → No Stacking** on each **Gameplay Effects** entry. A stacking effect could share a handle with another grant. Validation flags the conflict and the runtime skips the grant.

For effects that follow one action, retain the shared pointer returned by `FEquipmentGameplayEffects::Begin(Source)` in the ability or another per-action owner. A detached source, client or missing ASC returns an empty pointer. Check it before use.

| Operation | Lifetime |
| --- | --- |
| `ExecuteCue(Tag, RawMagnitude, NormalizedMagnitude)` | One execution. |
| `StartLoop(Tag, RawMagnitude, NormalizedMagnitude)` | Removed at scope end. Use a distinct tag for each concurrent loop on the ASC. A tag already active there is refused. |
| `ApplyEffect(Class, Level, GrantedTags, bRemoveOnEnd)` | By default the scope removes its own handle and requires **No Stacking**. Pass `false` to let GAS manage the lifetime, including stacking. |

Call `End()` on completion, cancellation or ownership change. Repeated calls are safe. Unslotting the source or releasing the last reference also removes loops and revocable effects from the original ASC.

### Filtered input presses

C++ callers can use `UEquipmentManagerComponent::TryBeginInputPress(InputTag, Filter)` from `EquipmentManagerComponent.h`. Set `FEquipmentInputPressFilter` in `EquipmentInputTypes.h` to require a particular root, consumer or single target. The default refuses active routes and contextual reload actions. Setting `bFailIfRouteActive` to false permits a validated replacement. An existing contextual reload press always retains its identity.

The optional synchronous `OnBeforeDispatchPress` callback runs after cancellation and before the new press. Return false to veto. The router rechecks eligibility and refuses to overwrite a newer route. A zero result means no press was dispatched by this call. A successful dispatch may itself replace the route. Before sending Released or Canceled, compare the returned ID with the current route's `PressId` under the original tag.

### Shot costs and resource providers

Set **Class Defaults → Equipment → Payment** on the **trigger ability**. **Charge Ability Cost** defaults on. **Charge Equipment** defaults off. Enable either, both or neither. When charging equipment, set **Trigger Resource ID Tag** and **Trigger Amount** (default 1). Override **Compute Trigger Amount** with `NormalizedPower` (`float`) to compute a finite, nonnegative amount once per attempted shot. Trigger events can bypass cadence only.

Give each named pool a unique `ResourceIdTag`. Set **Equipment → Trigger → Trigger Lock Resource ID Tag** to the chamber whose reload can block even a free shot. Set **Reload Resource ID Tag** and the HUD's **Resource ID Tag** to that magazine when applicable. The payment pool can differ. Inventory uses a separate `ReserveResourceTag`.

| Operation | Empty ID | Explicit ID |
| --- | --- | --- |
| `QueryBalance`, `CanConsumeResource` and exact payment | Requires a single pool, which may be unnamed. Missing or ambiguous payment refuses the shot, including a zero-priced equipment debit. | Requires one matching pool. A refused debit leaves the GAS cost unapplied. |
| `QueryResourceInfo`, reload and fire lock | Uses the first matching component in definition order. Without one, queries and reload fail and there is no mechanical lock. | Selects the matching pool. Use distinct IDs and test the configured lock on the execution host. |

Use `TryDebitExact(ResourceId, Amount)` for a typed `EEquipmentPaymentResult`. `CommitConsumeResource(ResourceId, Amount)` returns true only for `Committed`. The native `TryDebitExactPredicted(ResourceId, Amount, Operation, OutPredictionId)` ties a debit to the same attempt as the shot. Separate queries and debits so that reading a HUD snapshot cannot change a balance.

Check **Trigger Selector** on the granting source. Set **Component Id** to select a named trigger. Leave it empty to select by zero-based **Occurrence**. Missing triggers disable that fire action, and missing compatible pools disable reload. Check explicit payment selectors on the execution host, especially for child grants with **Host Policy → Root Weapon**. An equipment-free action needs **Charge Equipment** off even when a pool is present.

**Query Resource Info** returns one `FEquipmentResourceQuery`. Read `bInfiniteBalance` for a directly unlimited supply and `bHasInfiniteReserve` for an unlimited reserve. The corresponding numeric amount is zero in either case. Use `bRequiresContinuousRefresh` when time alone changes the display.

For reloads, read `TotalReloadDuration` and `RemainingReloadDuration` as estimates. Use `ActiveStageStartServerTime`, `ActiveStageDuration` and `ReloadStageProgress` for the current clock. `ActiveReloadStageIndex` is an authored index, while `CompletedReloadStageCount` and `TotalReloadStages` count applicable stages. A loop counts once on exit. `CompletedLoopIterations` tracks successful inserts. An idle or paused step has no active index. Check `bReloadBlocksTrigger` independently of `bIsReloading`.

For pickups, call **Add Reserve Resource** on the authoritative manager with `ReserveResourceTag` and `Amount`. It returns the amount added and notifies listeners on a positive credit. **Set Resource Provider** refreshes all pools. For changes made directly by inventory code or received via replication, call **Notify Reserve Changed** on each affected local manager after updating its balance. Pass the reserve tag, or an empty tag for all pools. The notification is local. The inventory owns balance replication.

Finite `DirectFromProvider` shots require **Try Consume Resource Exact**. Its inputs are `ResourceTag` (`FGameplayTag`) and `Amount` (`float`). On authority, check and deduct the full amount in one operation. Return `true` only on success. Return `false` with the balance unchanged on refusal. The default returns `false`. Existing providers must implement this event or the native `TryConsumeResourceExact_Implementation` for direct shots. **Try Consume Resource** still returns the actual amount withdrawn for partial reloads.

The default commit checks GAS affordability, debits equipment exactly, then calls `ApplyCost` for enabled GAS costs. Move per-shot logic from `CommitAbilityCost` overrides to `CheckCost` and `ApplyCost` or coordinate both sources in `CommitTriggerCost`. Keep refusal checks before payment. Never debit the same cost again in `ExecuteTrigger`.

### Shot settings and execution

Configure the fire ability's **Equipment → Shot → Shot Settings** for muzzle selection, clearance, convergence and trace. For the selected reticle action, call **Set Shot Preview Settings** on its execution host with **Get Shot Settings**. Pass default settings to clear the selection. **Query Next Shot** uses the preview, while **Query Shot With Settings** accepts an explicit `FEquipmentShotSettings`. A custom `ResolveShot` binding takes precedence over the installed world solver. A miss can be a valid solution. Check `Shot.Hit.bBlockingHit` separately.

`CanExecuteResolvedShot` is the native preflight before payment. Reject an invalid solution there if the action needs one. `TryExecuteCommittedShot` normally calls `ExecuteTrigger` with the same shot. If a native launch can fail synchronously after payment, return false and implement `CompensateFailedLaunch(Params, DebitedEquipmentAmount)` for the game's refund policy. The default logs the failure. Only a successful execution publishes the shot.

For held fire, a server confirmation can reach the owner before the local timer fires. While that activation is open, the trigger advances past confirmed attempts for the same source and activation. It skips payment, execution and shot notification for those attempts and keeps listening for input release. Attempt zero closes the activation.

### Reload commits and HUD events

For the sample carbine, [configure the three reload stages](../../CommonEquipmentComponents/Docs/API_AND_CONFIG.md#reload-style) with the native tags `Equipment.ReloadStage.MagOut`, `Equipment.ReloadStage.MagIn` and `Equipment.ReloadStage.Chamber`. The `RemoveMagazine` commit removes magazine rounds while preserving chambered rounds. A following `FullMagazine` commit supplies the replacement. `OnlyWhenChamberEmpty` checks the resulting chamber state before entering the final step.

On the pawn Blueprint, choose **Components → Add** and search for **Equipment Reload Coordinator**. Add one beside **Equipment Manager** for timed, instant or interactive reloads. The coordinator replicates by default and connects to the manager on the same pawn. The manager never creates one automatically.

With no coordinator, `QueryResourceInfo` can still return balances and mechanical locks. `bCanReload` is false, `BeginReload` returns false, and the stock reload ability, interaction input and XR grips cannot start a reload. Ordinary resource use and passive refill still work.

Set **Class Defaults → Details → Equipment → Reload → Reload Resource ID Tag** to the execution host's pool. Empty selects its first pool. **Allow Trigger To Interrupt Reload** is off by default. Enabling it allows the first eligible shot from that same pool to request cancellation on authority. A dry press, Safety, blocked cadence, charging, refused cancellation or a mechanical lock prevents that shot from interrupting the reload. The lock also applies to free shots.

For [automatic reloads](../../CommonEquipmentComponents/Docs/API_AND_CONFIG.md#reload-style), enable **Charge Equipment** and match **Trigger Resource ID Tag** to the magazine. Grant one eligible `UGameplayAbility_EquipmentReload` for that pool on the same execution host. After the last round or a dry press at zero, the server ends fire and requests that grant. Manual input can still start a partial reload. Custom resource handlers opt in through `FEquipmentResourceQuery::bAutoReloadWhenEmpty` and report current eligibility through `bCanReload`.

Stowing normally cancels the reload. To continue or start while stowed, use **Ability Set → Grant Policy → While Slotted** and clear **Class Defaults → Details → Equipment → Ability → Require Equipment Ready**. A controller, source, slot, host or tagged reserve provider change ends the old activation. Earlier transfers remain paid.

#### Native drivers

Use `StartNativeReload(Source, ResourceId, bRootHost, bAllowStowed, OutHandle)` when a caller needs exact ownership. On success the output identifies the started run even if it completed synchronously or another run is now active. Failure clears the output. Compare the full handle before interrupting a live entry.

1. Check `QueryResourceInfo` on the execution host. On authority, resolve the coordinator and call `StartNativeReload` with the granting source. This registers a driver before startup, allocates the request, processes immediate steps and schedules the next wake. GAS uses the same coordinator and supplies its own timer task. `Source->ResolveReloadHost(false)` selects the nearest execution host. Use `true` for the slot root. `ResolveReloadHostBySerial` accepts only these two hosts and can return null after a tree change.

   ```cpp
   #include "EquipmentReloadCoordinatorComponent.h"
   #include "GameplayTagContainer.h"

   bool TryStartReload(UEquipmentManagerComponent* Manager, UEquipmentInstance* Source, FGameplayTag ResourceId)
   {
       auto* Reload{ UEquipmentReloadCoordinatorComponent::Find(Manager) };
       return Reload && Reload->StartNativeReload(Source, ResourceId);
   }
   ```

   Set the third argument `bRootHost` to use the root's pool. The fourth argument `bAllowStowed` permits a valid stowed source. Both default to false.
2. Custom integrations call `RegisterReloadDriver` on the coordinator with weak activation-scoped hooks. Call `BeginReload` once on the host instance and pass the result to the coordinator's `BindReloadDriver`. Call `ReleaseReloadDriver` on actual end, including startup failure. Use `QueryReloadStep` on the host to read the current entry. Only native drivers may call `ProcessReloadSignal(EntryKey, Signal, OutStep)` after validation. Check the disposition separately from activation status. A stale signal or denied attempt leaves the live run alone.
3. Call `InterruptReload(ResourceId, Step.Handle)` on the execution host to abort. `ReleaseReloadPrediction` retires local playback and `RejectReloadRequest` records a failed activation. `ResetReloadProgress` clears recovery without granting ammunition. Use `SyncReloadVisualState` for local refresh and `SyncAllReloadVisuals(Actor)` to initialize a new equipment actor.

#### Interaction input

In **Equipment Definition → Details → Equipment → Components → Reload Interaction Input → Reload → Bindings**, add one row per logical operation on the granting source. Set **Resource ID Tag** to the host's pool or leave it empty for the primary. Select **Root Host** for root-hosted grants. Use the exact **Interaction Tag** from the [reload stage](../../CommonEquipmentComponents/Docs/API_AND_CONFIG.md#reload-style). Enable **Logical**, **Physical** or **Authority AI** for each source you support. A stowed interaction also needs **Allow Stowed** on the row.

- For keyboard or gamepad, assign **Equipment Action Tag**. In **Equipment Input Config → Details → Input → Input Actions** map an input action to an input tag. In **Equipment Input Routing Policy → Details → Equipment → Input → Rules → Targets** select the wielding point and equipment action. Disable **Dispatch Held**. Keep activation on `EquipmentAction.Reload`. Use distinct presses for Insert, Finish and Cancel. The local-only consumer captures the live entry on press and submits through the coordinator. Only one reload destination can win a press.
- For widgets, use **Query Resource Info** on the host. When the prompt is actionable, capture **Reload Entry**. On the owning pawn, use **Get Component by Class** with **Component Class** set to **Equipment Reload Coordinator**. Check **Is Valid** and connect the returned component to the **Target** of **Request Reload Interaction**. Supply **Source** (`UEquipmentInstance*` granting the action), **Resource ID** (`FGameplayTag`), **Expected Entry** (`FEquipmentReloadEntryKey`) and **Action Tag** (`FGameplayTag`). **Submitted** (`bool`) reports local submission. Use the captured key even for delayed callbacks. Bind `Equipment.Interaction.Reload.Cancel` to interrupt. Finish exits a loop without another debit.
- Authority calls `SetReloadControl` on the coordinator in C++ to select Logical (default), PhysicalOnly, Mixed or AuthorityAI. Changing control ends active runs. For scripted AI call `RequestAIReload(Source, Entry, Action)` on that coordinator with the live key. PhysicalOnly rejects logical inserts. A bound Cancel remains available.

#### Tracked hands and controllers

Use the optional `GameplayModularEquipmentXR` module for a project-specific grip integration. It depends on Core and runs without an XR device runtime. Add **Equipment Reload Tracking** to the owning pawn, call the tracking component's `Connect(Manager)` on both peers and set **Off Hand Point** and **Dominant Point** to the two wielding points. Configure **Reload → Anchors** by exact action, optional weapon part tag and compatible object type. Give each anchor a weapon-relative transform with +X pointing inward. Position, travel, release, hysteresis and reach use centimetres. Angle uses degrees. On authority, tracking registers its physical source with the pawn's reload coordinator.

1. Authority calls `SetTracked` when tracking changes. On a verified grip, call `Grip` with the source, confirmed entry, action, loading hand, object type, authoritative prop or control, and weapon transform. The loading hand must be opposite the live weapon hand. Keep ownership and grip validation in the game's authority integration. Call `UpdateWeapon` as the weapon moves and `Drop` when the grip ends.
2. The owner reads `GetActiveToken()` and feeds `SubmitPose` with that token, hand tag, estimated server time in seconds, world position and unit quaternion. The adapter limits sends to 60 Hz, uses unreliable samples and rejects stale or reordered evidence. The server recognizes inward crossings, outward ejections and pull-return strokes. An early insert or seat must stay held and seated through the deadline. Lost evidence revokes the latch. Tracking loss interrupts required physical-only waits.
3. Bind `OnContact` to local preview, `OnPropResult` to authority prop recovery or retirement, and `OnConfirmedTransfer` to an owner haptic or sound. These are native delegates. The adapter provides no device-specific vibration waveform or hand animation. Reserve ownership remains with the resource provider.

#### Event consumers

Listen on the execution host's equipment event bus. **Try Get Reload Event Payload** accepts an `FEquipmentEvent` and returns a `bool` with an `FEquipmentReloadEventPayload` output. Match `ResourceComponentIndex` and `ResourceIdTag`. The payload includes a by-value `ResourceSnapshot` for the latest state. Use `Entry` and `Cause` for the immutable transition. `Sequence` orders events. `ResourceSnapshot.ReloadEntry` may already describe the next shell.

| Native tag under `Equipment.Event.Reload` | Meaning |
|---|---|
| `Started`, `StageEntered` | Begin or resume, then enter a step. The owner can predict these visuals. |
| `StageSkipped` | An unpaid loop exit. Use `Cause` for Finish, exhaustion, capacity or a zero grant. Keep the previous insert count. |
| `StageCompleted` | An authoritative step ended. Check `bCommittedResource` before treating it as an insert. |
| `Completed`, `Interrupted` | Confirmed success or interruption. Ending a GAS task alone proves neither. |
| `StateSync` | Apply current state, including idle. Avoid sounds, particles and other one-shot effects. |

The six `OnReload…` Blueprint events on the ability are authority hooks. On removal, clear local playback and prompts during unslot even if a final interruption never reaches that peer. Each receives a read-only `FEquipmentReloadEventPayload`. Use the instance bus for owner or proxy presentation, including results that arrive after GAS ends. Ignore `bHistorical` for effects. See [stage setup and animation](../../CommonEquipmentComponents/Docs/API_AND_CONFIG.md#reload-style).

For a custom resource Global system, include `EquipmentReloadHistory.h` to read the nullable row from `Host.FindReloadHistory(ComponentIndex)`. A history callback can precede or follow its snapshot. Inside `OnReloadHistoryChanged`, defer a recoverable gap only when `!bFinal` and `Coordinator->AwaitHistory(Host, ComponentIndex)` succeeds. Call `CancelHistoryWait` when the range closes. On timeout (`bFinal`), synchronize the current state once and advance the observed sequence. See [reload replication](ARCHITECTURE.md#reload-replication).

### Slot commands and conditional removal

The public equip, unequip, swap and remove commands still take a slot tag. The owner sends the current item with each request. If that item leaves the slot, issue a fresh request for the replacement. Client and server builds must agree on the [RPC signatures](ARCHITECTURE.md#5-threading-async--networking-summary).

For authority C++ work that spans callbacks, call `RemoveEquipmentIf(SlotTag, ExpectedInstance, RemoveReason, CanCommit, OutSnapshot, Instigator)`. Supply the original item and a synchronous, read-only predicate. The manager checks the condition before transfer approval and again just before removal. Use the output snapshot only on success. `RemoveEquipment` and **Remove Equipment** capture the current occupant on entry.

### Persistent component identity

In an equipment definition, expand the component under **Components** and set **Equipment → Identity → Component Id** (`FName`) when a component needs a stable name. Nonempty names must be unique within each exact type. A persistent component also needs a unique effective save key within that type. Save records store the effective key in `FEquipmentPersistentStateRecord::PersistenceId`. The default is the struct name unless the component overrides `GetPersistenceId()`. For example, name two instances of the same type `Primary` and `Secondary` and keep those names when rearranging the array. Validate the definition to catch collisions.

Use **Capture Loadout Snapshot** to save a loadout. Blueprints expose `SchemaVersion` as read-only metadata with a default value of 1. Custom providers should preserve the complete snapshot, including `DefinitionId` and each record's `ComponentType`, `PersistenceId`, `Scope` and typed `State`. The component array order has no effect on restore. When calling **Add Equipment** with **Has Initial State** enabled, a valid saved definition ID must match the requested definition.

### Attach targets

1. For a pawn default, configure **Equipment Manager > Details > Equipment > Attach > Default Attach Targets**. Each entry has a point tag, component reference, socket name and relative transform.
2. For a manual provider, call **Register Attach Target** on the manager. Connect **Point Tag** (`FGameplayTag`) and **Target** (`FEquipmentAttachTarget`). The target contains **Target Component** (`USceneComponent` reference), **Socket Name** (`FName`) and **Relative Offset** (`FTransform`). Set **Priority** (`int32`, default 0) and **Provider Id** (`FName`, default None). Save **Return Value** (`FEquipmentAttachTargetHandle`).
3. Pass that value to **Unregister Attach Target > Handle** on the same manager before destroying the provider. Duplicate active manual pairs of point and provider ID, including None, log an error and return an invalid handle. Removing a registration immediately re-evaluates the remaining candidates.

`FindAttachTarget` returns the highest-ranked live candidate for a point. The manager checks self-attachment, cycles and physical attachment success separately for each consumer. See [pawn-mounted meshes and actor providers](../../CommonEquipmentComponents/Docs/API_AND_CONFIG.md#attachment-visuals-and-cosmetics).

### Parts, modules and transfers

Author **Attachment Slots** in traversal order on each definition. Give each slot a distinct tag, a compatible part query, a parent socket and an offset. A required slot needs a default part. Use `RootOrStandalone` for the item, `HostModifier` for a part that belongs to its parent weapon and `IndependentSubEquipment` for a separately fired module.

On authority use `AttachPartToEquipment` or `DetachPartFromEquipment`. Replacement retains compatible mounted children. Detaching a required part restores its default. Pass the root and a path of slot tags to `RequestSetActiveModule`. An empty path selects the root. The owner predicts the change and the server checks that the expected serial still occupies the path. Keep the active module's own resource and trigger components on that module. Use `GetRootInstance()` and `GetInstanceSerialId()` at network boundaries. Resolve the serial on the receiving root with `FindCommittedNodeBySerialId` and check readiness before use.

Set **Overrides Host Component** on a modifier to participate in effective component queries. Higher override priority wins, then greater depth, earlier authored slot order and lower component index. `FEquipmentComponent_StatModifiers` applies add, multiply and override in canonical order. The default scope ends at an independent module. Choose `RootEquipment` to apply a weight or handling penalty to the whole weapon. For a 25 percent rate increase, multiply `Equipment.Stat.TriggerRate` by 1.25.

Custom C++ Global systems must implement the `GetActionInputRole(const FEquipmentGlobalContext&, FConstStructView, FGameplayTag, int32& OutInputPriority) const` signature and return the same role and priority on the owner and server. Choose `OnlyWhenActiveModule` for a module sharing the fire input, `OnlyWhenRootModuleActive` for a root-only action, or `AlwaysEligible` for a separate action. Set the ability's **Host Policy** to `RootWeapon` for an alternate trigger that draws from the root chamber and ammo pool. `FEquipmentTriggerParams::Instance` identifies the execution host. Refuse invalid shots in `CanExecuteResolvedShot` before committing costs.

Each snapshot entry stores `ActiveModuleSlotPath` and a flat `AttachedParts` array. `ParentIndex = INDEX_NONE` refers to the root. Other indices must precede their children. Preserve `bExplicitlyEmpty` to keep a removed default from returning. A transfer restores saved component state and allocates new runtime serials. Keep the primary assets resident for synchronous restoration. The provider path retains preload handles across successive passes for default parts.

### Blueprint loadout providers

Configure providers under **Equipment Manager Component → Details → Equipment → Loadout → Loadout Providers**. The **Request Loadout** event receives a **Manager** pin of type `Equipment Manager Component` object reference. Each invocation runs on a fresh transient copy of the configured provider. Its `Self` identifies that request, including after asynchronous work.

Call **Finish Loadout Request** once on that same **Self** with **Result** (`EEquipmentLoadoutResult`) and **Snapshot** (`FEquipmentLoadoutSnapshot`). If another object completes the work, pass it the request's **Self** as the callback target. Keep data that must survive multiple requests on the manager or a persistent service. The node pins are unchanged. Late and duplicate completions have no effect.

Native providers still override `RequestLoadout`. Capture the supplied `FOnEquipmentLoadoutResolved` separately for each operation, as the SaveGame provider does.

**Apply Loadout Snapshot** applies listed slots synchronously and supersedes pending loadout work. If a loadout is pending, a successful direct restore completes that cycle with source `DirectSnapshot` and fires **On Loadout Applied** once. Otherwise it updates the listed slots without starting a new status cycle. **Reset and Reapply Loadout** clears slots and restarts the configured providers.

### Loadout application reports

Use **Get Loadout Status** on either peer for the current resolution cycle. **On Loadout Applied** delivers `Applied` or `Partial` on authority. A deliberately empty snapshot completes as `Applied` with zero requested entries. A snapshot with skipped items, failed equips or discarded states completes as `Partial`, even if no entries could be used. Valid items remain in place. Provider failures and timeouts trigger **On Loadout Failed** and the configured fallback policy.

| Summary field | Meaning |
| --- | --- |
| `RequestedEntries` | Number of source entries, including unresolved defaults. |
| `AppliedEntries` | Items retained in their requested slots at the end of the equip pass. Subtract this count from requested entries to get the skipped count. |
| `FailedEquips` | Retained items that failed their requested equip, including an earlier item displaced by a later equip. |
| `SkippedStates` | Saved component records rejected during restore. |

On authority, **Get Last Loadout Apply Report** includes the summary and `Diagnostics`. Each diagnostic gives a typed `Reason`, original zero-based `EntryIndex`, slot and definition id, plus `StateIndex` or `EquipRejectReason` where applicable. Indices that do not apply are `-1`.

Standalone direct restores update the report while leaving the resolution cycle unchanged. A valid restore that takes over a pending cycle also publishes its summary with source `DirectSnapshot`. Read the report in the completion or failure callback to capture it before a fallback or subsequent application replaces it.

### Delegates

| Owner Class | Blueprint Delegate (`BlueprintAssignable`) | Native C++ Delegate | Signature / Purpose |
| :--- | :--- | :--- | :--- |
| `UEquipmentManagerComponent` | `OnLoadoutApplied` | `OnLoadoutAppliedNative` | `(const FEquipmentLoadoutStatus& Status)` |
| `UEquipmentManagerComponent` | `OnLoadoutFailed` | `OnLoadoutFailedNative` | `(const FEquipmentLoadoutStatus& Status)` |
| `UEquipmentManagerComponent` | *(C++ only)* | `OnReserveChangedNative` | `(FGameplayTag ReserveResourceTag)` invalidates matching reserve queries on this manager. An empty tag covers all pools. |
| `UEquipmentManagerComponent` | `OnEquipmentAdded` | `OnEquipmentAddedNative` | `(UEquipmentInstance* Instance, FGameplayTag SlotTag, AActor* Instigator)` |
| `UEquipmentManagerComponent` | `OnEquipmentRemoved` | `OnEquipmentRemovedNative` | `(const FEquipmentSnapshotEntry& Snapshot, FGameplayTag RemoveReason, AActor* Instigator)` |
| `UEquipmentManagerComponent` | *(C++ only)* | `OnTriggerModeChanging` | `(UEquipmentInstance&, int32 ComponentIdx, int32 OldIdx, int32 NewIdx, bool& bOutBlock)`. Setting the veto flag or removing the source item aborts the switch. |
| `UEquipmentInstance` | *(C++ only)* | `OnCheckTrigger` | `(const UEquipmentInstance& Root, bool& bBlocked)`. Bind on the root. Listeners may only set the veto flag to true. `IsTriggerInhibited()` consults the root for all attached sources. Core trigger dispatch and GAS trigger abilities honor the veto. Cancellation and result bookkeeping remain available. |
| `UEquipmentManagerComponent` | `OnTriggerModeChanged` | `OnTriggerModeChangedNative` | `(UEquipmentInstance* Instance, int32 ComponentIndex, int32 NewModeIndex)`. A predicted request is already queued when listeners run. If a native listener removes the item or changes the effective mode again, Blueprint skips the superseded notification. |
| `UEquipmentManagerComponent` | C++ | `OnAttachTargetsChangedNative` | Fires after the manager applies the resolved attachment graph. |
| `UEquipmentManagerComponent` | C++ | `OnManagerTickNative` | Conditional manager tick hook `(float DeltaTime)` |
| `UEquipmentReloadCoordinatorComponent` | *(C++ only)* | `OnReloadReceipt` | `(const FEquipmentReloadReceipt&)` reports the disposition of an interaction attempt. Read the host snapshot for the resulting balance. |
| `UEquipmentReloadCoordinatorComponent` | *(C++ only)* | `OnReloadInputChanged` | No arguments. Refresh the available controls after a control change. |
| `UEquipmentInstance` | `OnEquipmentEvent` | `OnEquipmentEventNative` | `(UEquipmentInstance* Instance, const FEquipmentEvent& Event)` |
| `UEquipmentInstance` | `OnShotResolved` | `OnShotResolved` | `(UEquipmentInstance* Instance, const FEquipmentShotSolution& Shot)` once per locally published shot with a valid solution, including misses. Local to each executing side. |
| `UEquipmentInstance` | *(C++ only)* | `OnShotFiredNative` (`FOnEquipmentShotFiredNative`) | `(UEquipmentInstance& Instance)` after the `ShotFired` Local stage. Custom drivers call `NotifyShotFired(Operation, &Shot)` once after success. The solution is optional. Listeners can read `GetCurrentShotOperation()` during that callback. |
| `UEquipmentInstance` | *(C++ only)* | `OnLocalSignal` | `(const FEquipmentLocalEvent&, const FEquipmentLocalSignal&)` for value signals delivered after a Local stage. |
| `UEquipmentInstance` | *(C++ only)* | `OnUnslottedNative` | No arguments. Releases action scopes when the item leaves the slot. |
| `UEquipmentInstance` | *(C++ only)* | `OnShotAttemptsResolved` | `(UEquipmentInstance& Instance, FEquipmentResourceOperation Through)` settles all attempts through a failed batch in the same source and activation. Attempt zero closes the activation, including pending predictions. |
| `UEquipmentInstance` | *(C++ only)* | `OnReplicatedStateChanged` (`FOnEquipmentReplicatedStateChanged`), `OnResourceStateChanged` (`FOnEquipmentResourceStateChanged`), `OnReadinessChanged` (`FOnEquipmentReadinessChanged`) | Replication (after Global system `OnReplicatedStateChanged`), post-reconciliation resource state, and client readiness notifications |
| `UAbilityTask_EquipmentTriggerWait` | `OnWaitElapsed` | *(via `FEquipmentTriggerWaitElapsedDelegate`)* | Broadcast when `TargetWaitUntilTime` expires |

---

## 3. Configuration, CVars & Native Gameplay Tags

### Project `.ini` Configuration & `UDeveloperSettings`
- `GameplayModularEquipment` has no `UDeveloperSettings` class. Its [packaging filter](../Config/FilterPlugin.ini) is separate from the host project's gameplay settings.
- Configure Asset Manager scanning in the host project's `Config/DefaultGame.ini`. The example below scans all project content under `/Game`. Set `Directories` to the content folders that contain your equipment definitions. With `CookRule=Unknown`, a definition needs a cook dependency or another explicit cook rule to ship. Run `AssetManager.DumpTypeSummary` in the console to check the registered types, paths and counts.
- For Iris on UE 5.9, enable the **Iris** plugin in the host `.uproject` and put the replication settings in `Config/DefaultEngine.ini`.

```ini
; Config/DefaultGame.ini
[/Script/Engine.AssetManagerSettings]
+PrimaryAssetTypesToScan=(PrimaryAssetType="EquipmentDefinition",AssetBaseClass="/Script/GameplayModularEquipment.EquipmentDefinition",bHasBlueprintClasses=False,bIsEditorOnly=False,Directories=((Path="/Game")),SpecificAssets=,Rules=(Priority=-1,ChunkId=-1,bApplyRecursively=True,CookRule=Unknown))
```

```ini
; Config/DefaultEngine.ini
[SystemSettings]
net.IsPushModelEnabled=1
net.SubObjects.DefaultUseSubObjectReplicationList=1
net.Iris.UseIrisReplication=1
InstancedStruct.MaxCachedReplicationStateDescriptors=32
```

Restart the editor after changing these settings. Actors and components read the registered subobject default during construction. The equipment manager registers one equipment subobject per occupied slot and any owner-only extensions. Keep the owning pawn on the registered list path as well. Check the startup log for `using replication model Iris` on the server and each client.

### Console Variables

| CVar | Type | Default | Behavior |
| :--- | :--- | :--- | :--- |
| `Equipment.Debug.LogTransitions` | `int32` | `0` | Logs slot lifecycle transitions in `Manager/EquipmentLifecycleDispatcher.cpp`. |
| `Equipment.Debug.LogInput` | `int32` | `0` | Logs input routing in `Manager/EquipmentInputRouter.cpp`. |
| `Equipment.Debug.GDT.MaxComponentInfoChars` | `int32` | `512` | Limits component info for Gameplay Debugger replication in `EquipmentManagerComponent.cpp`. |

### Native Gameplay Tags (`EquipmentTags::`, `EquipmentGameplayTags.h/.cpp`)

| Category | C++ Symbol (`EquipmentTags::`) | Gameplay Tag String |
| :--- | :--- | :--- |
| Category Filter Roots | `WieldingPoint`, `HolsterPoint`, `Slot`, `AttachSlot`, `Part`, `Resource`, `Muzzle`, `Event`, `Telemetry`, `ReloadStage`, `Interaction_Reload`, `ReloadObject`, `Stat`, `Stage`, `Action`, `Input` | `Equipment.WieldingPoint`, `Equipment.HolsterPoint`, `Equipment.Slot`, `AttachSlot`, `Equipment.Part`, `Equipment.Resource`, `Equipment.Muzzle`, `Equipment.Event`, `Equipment.Telemetry`, `Equipment.ReloadStage`, `Equipment.Interaction.Reload`, `Equipment.ReloadObject`, `Equipment.Stat`, `Equipment.Stage`, `EquipmentAction`, `Input` |
| Removal Reasons | `RemoveReason_Dropped`, `RemoveReason_ReturnedToInventory`, `RemoveReason_Consumed`, `RemoveReason_Replaced`, `RemoveReason_OwnerDestroyed`, `RemoveReason_LoadoutReset` | `Equipment.RemoveReason.*` (`Dropped`, `ReturnedToInventory`, `Consumed`, `Replaced`, `OwnerDestroyed`, `LoadoutReset`) |
| Rejection Reasons | `RejectReason_InvalidSlot`, `RejectReason_EmptySlot`, `RejectReason_NotWieldable`, `RejectReason_NoAvailablePoint`, `RejectReason_InvalidPoint`, `RejectReason_RateLimited`, `RejectReason_InvalidInstance`, `RejectReason_InvalidMode`, `RejectReason_Blocked` | `Equipment.RejectReason.*` (`InvalidSlot`, `EmptySlot`, `NotWieldable`, `NoAvailablePoint`, `InvalidPoint`, `RateLimited`, `InvalidInstance`, `InvalidMode`, `Blocked`) |
| Reload stage | `ReloadStage_Default` | `Equipment.ReloadStage.Default` |
| Reload events | `Event_Reload_Started`, `Event_Reload_StageEntered`, `Event_Reload_StageCompleted`, `Event_Reload_StageSkipped`, `Event_Reload_Completed`, `Event_Reload_Interrupted`, `Event_Reload_StateSync` | `Equipment.Event.Reload.<suffix>` |
| Core Input Action | `Action_CycleTriggerMode`, `Action_Reload` | `EquipmentAction.CycleTriggerMode`, `EquipmentAction.Reload` |

---

## 4. Editor Extensions, Gameplay Debugger & Asset References

### Editor Extensions (`GameplayModularEquipmentEditor`)
- **Content Browser `"Equipment"` Category:** Registered in `FGameplayModularEquipmentEditorModule::StartupModule()` via `IAssetTools::RegisterAdvancedAssetCategory` and exposed by `GetEquipmentAssetCategoryPath()`.
- In **Content Browser → Add → Equipment**, **Core** uses amber for **Equipment Definition** (`ED_New`) and **Equipment Local System Preset** (`ELSP_New`). **Input** uses blue for **Equipment Input Routing Policy** (`EIRP_New`). The factory suggests names using the uppercase letters in the asset class name. Assign the policy on **Equipment Manager → Details → Equipment → Input → Input Routing Policy**.
- [CommonEquipmentComponents](../../CommonEquipmentComponents/Docs/README.md#first-time-project-setup) adds **Equipment Input Config** to **Input**, **Cosmetics** for camo and skin assets, and **Weapon Tuning** for recoil and spread profiles.
- **Equipment Definition → Details → Equipment Systems** groups [Local steps](ARCHITECTURE.md#binding-and-ordering-local-systems) by stage in execution order. It shows component indices, missing optional inputs and skipped entries. Component rows show the next Global system selection, priority and replicated/local state types. `RequiresGlobalSystem() == false` permits **Data only**. Red identifies a missing required handler or an invalid entry.
- **Details Panel Filter Pill:** `PropertyModule.FindOrCreateSection(...)` registers an `"Equipment"` section pill on `UObject` (category `"Equipment"`) and `UEquipmentDefinition` (category `"Wielding"`).
- **Map Key/Value Tag Category Filters:** `FGameplayModularEquipmentEditorModule` binds `UGameplayTagsManager::OnGetCategoriesMetaFromPropertyHandle` to resolve `KeyCategories` / `ValueCategories` metadata on `TMap` properties, allowing `TMap<FGameplayTag, FGameplayTag>` fields such as `UGameplayAbility_Equipment::PointToCooldownTag` to filter keys (`Equipment.WieldingPoint`) without constraining cooldown value tags.

### Gameplay Debugger (`FGameplayDebuggerCategory_Equipment`)
- Component details show the Global system bound to the live slot. After a registration change this can differ from the editor's next-slot selection. **Data only** indicates an intentionally absent handler.
- Category name: `"Equipment"` (`EnabledInGameAndSimulate`).
- Supports **Server View** (replicated via `FEquipmentDebugRepData::Serialize`) and **Local View** (toggled interactively via category input bindings for component details, local view, slot filter, and attach targets; see `FGameplayDebuggerCategory_Equipment` in `GameplayDebuggerCategory_Equipment.cpp`).

### Hard/Soft Asset Path References in C++
- Zero `ConstructorHelpers` usages exist across the plugin.
- Asset & struct path references in C++:
  - `FEquipmentPersistentStateRecord::ComponentType` (`FSoftObjectPath` storing the component `UScriptStruct` path in `EquipmentAttachmentTypes.h`).
  - `FEquipmentSnapshotEntry::DefinitionId` stores an `FPrimaryAssetId`. Designer defaults use `FEquipmentDefaultLoadoutEntry::Definition` (`TSoftObjectPtr<UEquipmentDefinition>`).
  - The two editor asset definitions return `UEquipmentDefinition::StaticClass()` and `UEquipmentInputRoutingPolicy::StaticClass()` as `TSoftClassPtr<UObject>` from `GetAssetClass()`.
  - Client instances and provider snapshots preload registered `FPrimaryAssetId` definitions with `UAssetManager::PreloadPrimaryAssets`. Direct `ApplyLoadoutSnapshot` remains synchronous and requires resident definitions. Projects that need longer residency can retain their own asset handles independently.

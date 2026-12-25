# Public API & Configuration Reference

## 1. Exported C++ APIs (`*_API`)

In C++, `RegisterEquipmentWidget` is `[[nodiscard]]`. Zero means registration failed. Keep each valid ID for `UnregisterEquipmentWidget`. Check `RegisterShot` before assuming the server recorded a new authorization.

| Module & Export Macro | Class / Struct | Source Header | Responsibility |
| :--- | :--- | :--- | :--- |
| `COMMONEQUIPMENTCOMPONENTS_API` | `FEquipmentComponent_EquipmentActor`, `FComponentState_EquipmentActor` | `Source/CommonEquipmentComponents/Public/Components/EquipmentComponent_EquipmentActor.h` | Configures replicated actor (`MustImplement = EquipmentActorInterface`) and local attachment (`OnEquipBegin`, `OnEquipped`, `OnEventTag`). |
| `COMMONEQUIPMENTCOMPONENTS_API` | `UEquipmentGlobalSystem_EquipmentActor` | `Source/CommonEquipmentComponents/Public/GlobalSystems/EquipmentGlobalSystem_EquipmentActor.h` | Authoritative actor lifecycle, deterministic attachment, `GetVisualActor`, and `IEquipmentActorInterface` invocation. |
| `COMMONEQUIPMENTCOMPONENTS_API` | `UEquipmentHandInteractionComponent`, `FEquipmentComponent_HandInteraction`, `UEquipmentGlobalSystem_HandInteraction` | `Hands/EquipmentHandInteractionComponent.h`, `Components/EquipmentComponent_HandInteraction.h`, `GlobalSystems/EquipmentGlobalSystem_HandInteraction.h` | [Physical hand reservations and per-item holding modes](#hand-reservations-and-holding-modes). |
| `COMMONEQUIPMENTCOMPONENTS_API` | `FEquipmentComponent_Animation`, `UEquipmentGlobalSystem_Animation` | `Source/CommonEquipmentComponents/Public/Components/EquipmentComponent_Animation.h`, `GlobalSystems/EquipmentGlobalSystem_Animation.h` | Point-specific Anim Layer linking and duration-scaled transition montages. |
| `COMMONEQUIPMENTCOMPONENTS_API` | `FEquipmentComponent_Recoil`, `UEquipmentGlobalSystem_Recoil`, `UEquipmentRecoilProfile`, `FEquipmentRecoilAxis`, `FEquipmentRecoilRecovery`, `UE::Equipment::Recoil::FAxisMotion` | `Components/EquipmentComponent_Recoil.h`, `GlobalSystems/EquipmentGlobalSystem_Recoil.h`, `Recoil/EquipmentRecoilProfile.h`, `Recoil/EquipmentRecoilMotion.h` | Per-item camera and aim recoil, shot patterns, input compensation, shared/per-axis recovery, and shared axis-motion integrator. |
| `COMMONEQUIPMENTCOMPONENTS_API` | `FEquipmentComponent_Spread`, `UEquipmentGlobalSystem_Spread`, `UEquipmentSpreadProfile`, `UE::Equipment::Spread` (`RemainingRecoveryWeight`, `Advance`, `Angle`, `Direction`) | `Components/EquipmentComponent_Spread.h`, `GlobalSystems/EquipmentGlobalSystem_Spread.h`, `Spread/EquipmentSpreadProfile.h`, `Spread/EquipmentSpreadMath.h` | Optional dispersion, bloom, recovery, and shared spread math helpers. The module also registers the shot solver for items without Spread. |
| `COMMONEQUIPMENTCOMPONENTS_API` | `FEquipmentComponent_Muzzle` | `Components/EquipmentComponent_Muzzle.h` | Optional named socket, channel and fallback transform. |
| `COMMONEQUIPMENTCOMPONENTS_API` | `FEquipmentComponent_AttachmentMesh`, `UEquipmentGlobalSystem_AttachmentMesh` | `Components/EquipmentComponent_AttachmentMesh.h`, `GlobalSystems/EquipmentGlobalSystem_AttachmentMesh.h` | Local part mesh, material and parent attachment updates. |
| `COMMONEQUIPMENTCOMPONENTS_API` | `FEquipmentComponent_Cosmetics`, `UEquipmentGlobalSystem_Cosmetics` | `Components/EquipmentComponent_Cosmetics.h`, `GlobalSystems/EquipmentGlobalSystem_Cosmetics.h` | Replicated and saved appearance, parent inheritance and `SetCosmetics`. |
| `COMMONEQUIPMENTCOMPONENTS_API` | `FEquipmentComponent_Sound`, `FEquipmentLocalSystem_Sound`, `UEquipmentGlobalSystem_Sound` | `Components/EquipmentComponent_Sound.h`, `GlobalSystems/EquipmentGlobalSystem_Sound.h` | Optional sounds and delivery for selected stages. |
| `COMMONEQUIPMENTPROJECTILE_API` | `FEquipmentComponent_Projectile`, `UEquipmentGlobalSystem_Projectile`, `UCommonEquipmentProjectileWorldSubsystem` | `EquipmentComponent_Projectile.h`, `EquipmentGlobalSystem_Projectile.h`, `CommonEquipmentProjectileWorldSubsystem.h` | Projectile configuration, trace settings, authorization and fallback. |
| `COMMONEQUIPMENTPROJECTILEGAS_API` | `UGameplayAbility_EquipmentTriggerProjectile`, `FEquipmentComponent_ProjectileGAS` | `GameplayAbility_EquipmentTriggerProjectile.h` | Executes the launch and builds optional effect specs on authority. |
| `COMMONEQUIPMENTUI_API` | `UEquipmentReticleWidget`, `FEquipmentReticleStyle`, `EEquipmentReticleDotMode` | `HUD/EquipmentReticleWidget.h`, `HUD/EquipmentReticleStyle.h` | Native reticle with optional UI material and selectable dot behavior. |
| `COMMONEQUIPMENTUI_API` | `IEquipmentReticleProvider`, `FEquipmentReticleFeedback`, `EEquipmentReticleTarget` | `HUD/EquipmentReticleProvider.h` | Optional pawn feedback for aiming, dot tint and confirmed hits. |
| `COMMONEQUIPMENTCOMPONENTS_API` | `FEquipmentComponent_Resource`, `FComponentState_Resource`, `FComponentLocalState_Resource`, `UEquipmentGlobalSystem_Resource` | `Source/CommonEquipmentComponents/Public/Components/EquipmentComponent_Resource.h`, `GlobalSystems/EquipmentGlobalSystem_Resource.h` | Per-item/provider resource storage, `EvaluateLazyRegen`, `EvaluateEffectiveResource`, per-operation client prediction/reconciliation/rejection, manual reloads, overheat lockout, consumable removal. |
| `COMMONEQUIPMENTCOMPONENTS_API` | `FEquipmentComponent_Metadata`, `UEquipmentMetadataBlueprintLibrary` | `Source/CommonEquipmentComponents/Public/Components/EquipmentComponent_Metadata.h` | Descriptive metadata (`DisplayName`, `Description`, `Manufacturer`, `Icon`, `MetadataTags`) and Blueprint helpers (`GetEquipmentMetadataFromDefinition`, `GetEquipmentMetadataFromInstance`). |
| `COMMONEQUIPMENTCOMPONENTS_API` | `FTriggerMode_*` (7 modes) | `Source/CommonEquipmentComponents/Public/Trigger/TriggerMode_*.h` | `SemiAuto`, `Auto`, `AutoUnstoppable`, `Burst`, `Binary`, `ChargeAndWaitForRelease`, `ChargeAndAutoRelease`. |
| `COMMONEQUIPMENTCOMPONENTS_API` | `UEquipmentInputBinderComponent`, `UEquipmentInputConfig` | `Source/CommonEquipmentComponents/Public/Input/` | Manages one common IMC and forwards input to the manager. Unbinding or replacing a configuration cancels any presses still owned by those bindings. |
| `COMMONEQUIPMENTCOMPONENTS_API` | `UEquipmentLoadoutProvider_SaveGame` | `Source/CommonEquipmentComponents/Public/Loadout/EquipmentLoadoutProvider_SaveGame.h` | Async `UGameplayStatics` SaveGame loadout loader + `SaveLoadout` helper. |
| `COMMONEQUIPMENTCOMPONENTS_API` | `UAnimNotify_EquipmentEvent` | `Source/CommonEquipmentComponents/Public/Animation/AnimNotify_EquipmentEvent.h` | Emits `FEquipmentEvent` tags onto active equipment instances from animation montages. |
| `COMMONEQUIPMENTUI_API` | `FEquipmentComponent_HUD`, `UEquipmentGlobalSystem_HUD` | `Source/CommonEquipmentUI/Public/Components/EquipmentComponent_HUD.h`, `GlobalSystems/EquipmentGlobalSystem_HUD.h` | Configures widget classes, reticle style, optional hit message tag, resource selector, ViewModel subclass and mount priority. |
| `COMMONEQUIPMENTUI_API` | `EEquipmentHUDWidgetRole`, `FEquipmentHUDRegistration`, `UEquipmentHUDSubsystem` | `Source/CommonEquipmentUI/Public/HUD/EquipmentHUDTypes.h`, `HUD/EquipmentHUDSubsystem.h` | `ULocalPlayerSubsystem` managing active widget registrations and async soft-class loads. |
| `COMMONEQUIPMENTUI_API` | `UEquipmentHUDSlotWidget` | `Source/CommonEquipmentUI/Public/HUD/EquipmentHUDSlotWidget.h` | Reusable UMG container widget (`WidgetRole`, `bSingleActiveWidget`, `SlotContainer`) auto-binding MVVM ViewModels. |
| `COMMONEQUIPMENTUI_API` | `UEquipmentHUDViewModel` | `Source/CommonEquipmentUI/Public/ViewModels/EquipmentHUDViewModel.h` | `UMVVMViewModelBase` subclass exposing `FieldNotify` metadata, resource, trigger, and dual-wield properties. |

---

## 2. Blueprint & MVVM `FieldNotify` Surface

### `UEquipmentHUDViewModel` (`FieldNotify` Bindings)

| Category | Bindable Properties (`BlueprintReadOnly, FieldNotify`) | Computed `FieldNotify` Functions (`BlueprintPure, FieldNotify`) |
| :--- | :--- | :--- |
| **Identity & Slot** | `DisplayName`, `Description`, `Manufacturer`, `Icon`, `MetadataTags`, `SlotTag`, `ActiveWieldingPoint`, `ActivationState` | — |
| **Dual-Wielding** | `bIsDualWielding`, `EquippedItemCount`, `OccupiedWieldingPoints` | — |
| **Reload input** | `ReloadEntry`, `CompletionMode`, `InteractionTag`, `FinishLoopTag`, `bEntryConfirmed`, `bWaitingForReloadInteraction`, `bTimeSatisfied`, `bInteractionSatisfied`, `GateRevision`, `bHasReloadTimer`, `bReloadInteractionPending`, `bReloadDurationIsIndeterminate`, `ReloadPrompt`, `FinishPrompt`, `bCanSubmitReloadInteraction`, `bCanFinishReloadLoop`, `TotalReloadDuration`, `RemainingReloadDuration` | — |
| **Resource** | `bHasResource`, `CurrentResource`, `MaxResource`, `ReserveResource`, `bHasInfiniteReserve`, `bIsEmpty`, `bIsOverheated`, `bIsReloading`, `bCanReload`, `bHasSavedReloadProgress`, `bReloadBlocksTrigger`, `ActiveReloadStageTag`, `CompletedReloadStageCount`, `CompletedLoopIterations`, `TotalReloadStages`, `ReloadStageProgress` | `GetResourcePercent`, `GetCurrentResourceInt`, `GetMaxResourceInt`, `GetReserveResourceInt` |
| **Trigger Mode** | `TriggerModeIndex`, `TriggerModeName`, `TriggerChargeProgress` | — |
| **Reticle** | `SpreadAngle`, `NormalizedSpread`, `PredictedShotOffset`, `bHasPredictedShot`, `bIsMuzzleObstructed`, `ShotSequence`, `ReticleFeedback` | — |

Blueprint can call `Deinitialize`, `RefreshAllFields`, `RefreshDynamicFields`, `RefreshDualWieldState` and `RefreshReticle`, and read `NeedsContinuousRefresh` and `GetReticleStyle`. The player subsystem initializes the view model in C++. Bind widgets to the values above. For native lookups, call `UEquipmentHUDSubsystem::FindViewModel(Root)` or check `FEquipmentHUDRegistration::MatchesSource(Root)`.

### Other Blueprint Entry Points

| Class | Functions / Events | Specifiers | Source |
| :--- | :--- | :--- | :--- |
| `UEquipmentHUDSlotWidget` | `GetMountedWidgets` | `BlueprintPure` | `EquipmentHUDSlotWidget.h` |
| `UEquipmentHUDSlotWidget` | `OnEquipmentWidgetMounted`, `OnEquipmentWidgetUnmounted` | `BlueprintNativeEvent` | `EquipmentHUDSlotWidget.h` |
| `UEquipmentHUDSubsystem` | `GetLoadedRegistrationsForRole` | `BlueprintCallable` | `EquipmentHUDSubsystem.h` |
| `UEquipmentMetadataBlueprintLibrary` | `GetEquipmentMetadataFromDefinition`, `GetEquipmentMetadataFromInstance` | `BlueprintPure` | `EquipmentComponent_Metadata.h` |
| `UEquipmentInputBinderComponent` | `BindInputActions`, `UnbindInputActions`, `SetInputConfig` | `BlueprintCallable` | `EquipmentInputBinderComponent.h` |
| `UEquipmentHandInteractionComponent` | `RequestHands`, `ReleaseHands`, `SetControlHand` | `BlueprintCallable`, `BlueprintAuthorityOnly` | `EquipmentHandInteractionComponent.h` |
| `UEquipmentHandInteractionComponent` | `GetReservationStatus`, `GetControlHand`, `GetReservedHands`, `GetHoldingState` and `OnHandsChanged` | `BlueprintPure` queries and `BlueprintAssignable` event | `EquipmentHandInteractionComponent.h` |
| `UEquipmentLoadoutProvider_SaveGame` | `SaveLoadout` | `BlueprintCallable`, `BlueprintAuthorityOnly` | `EquipmentLoadoutProvider_SaveGame.h` |

---

## 3. Project Configuration, Validation & Soft Asset References

- The full distribution uses `ModelViewViewModel` for `CommonEquipmentUI`. A custom source distribution that omits the HUD can omit that dependency. Check the [module dependencies](ARCHITECTURE.md#dependency-matrix-uplugin--buildcs) against your plugin descriptor.
- Configure the plugin through `UEquipmentDefinition`, `UEquipmentRecoilProfile`, `UEquipmentSpreadProfile`, `UEquipmentInputConfig`, `UEquipmentLoadoutProvider_SaveGame` and `UEquipmentHUDSlotWidget`. No additional configuration files are required.
- **Content Browser → Add → Equipment** groups [eight asset types into four sections](README.md#first-time-project-setup). Each entry creates its asset directly. The suggested names for input configs, recoil profiles, spread profiles, skins and camos are `EIC_New`, `ERP_New`, `ESP_New`, `ESD_New` and `ECD_New`, respectively.
- **Editor validation** checks individual settings in `ValidateComponent`. Global systems use `ValidateBinding` for cross-component checks. Optional modules can register definition-level checks with `UEquipmentDefinition::OnValidateDefinition()`.
  - `FEquipmentComponent_EquipmentActor`: errors if non-null `ActorClass` does not implement `UEquipmentActorInterface`.
  - `FEquipmentComponent_Resource` rejects `PerItem` definitions with nonpositive capacity, an initial amount above capacity, nonpositive passive regeneration when enabled, or an invalid [reload path](#reload-style). It also rejects `DirectFromProvider` unless the pool has a reserve tag or infinite reserve.
  - `FEquipmentComponent_HUD` warns when both widget classes are unset. An unresolved named HUD pool produces a warning and disables the resource display.
  - `FEquipmentComponent_Recoil` reports duplicate entries as errors and warns if the definition lacks a Trigger Mode.
  - `FEquipmentComponent_Spread` rejects duplicate entries and profiles with a base angle above the maximum.
- **Asset References in C++:**
  - `FEquipmentComponent_EquipmentActor::ActorClass`: `TSubclassOf<AActor>` with `meta = (MustImplement = "/Script/GameplayModularEquipment.EquipmentActorInterface")`.
  - `FEquipmentComponent_Metadata::Icon`: `TSoftObjectPtr<UTexture2D>`.
  - `FEquipmentComponent_HUD::ReticleWidgetClass` & `ResourceBarWidgetClass`: `TSoftClassPtr<UUserWidget>` (async-loaded exclusively on local player clients via `UAssetManager::GetStreamableManager()`).

### Holding an input across weapon changes

To resume an action such as Aim as soon as the next weapon is ready, use a button action that emits `Triggered` every frame while held.

1. In **Equipment Input Config > Details > Input > Input Actions**, enable **Reacquire While Held** on that mapping. It defaults to off. When the outgoing weapon loses its input route, the binder can start a fresh press on the new weapon. Releasing the button during the draw stops the attempt.
2. For a gameplay ability that may arrive after the weapon is ready, enable **Dispatch Held** on the matching **Equipment Input Routing Policy > Details > Equipment > Input > Rules** entry. In **Equipment Definition > Details > Equipment > Components > Ability Set > Abilities**, set **Activation Policy** to **While Input Held**. The ability can then activate when its grant arrives without another button press.

### Hand reservations and holding modes

Add **Equipment Hand Interaction** beside **Equipment Manager** on the pawn before it equips any managed items. In each participating root **Equipment Definition → Components**, add **Equipment Hand Interaction**. Items without this entry keep their existing behavior and do not contribute to hand occupancy. Keep a stable logical **Wielding Rule → Preferred Wielding Point**. A temporary hand reservation leaves the slot and its **Additional Occupied Points** unchanged. Use the hand system for a grip that can be released temporarily.

Set **Hands → Control Hand Policy** to **Follow Owner** for an item that changes sides, or choose **Always Left** or **Always Right** for a fixed item. In **Hands → Holding Modes**, add uniquely named modes in preference order. Each hand use may appear once. Omit unsupported modes. The solver considers all participating roots, in equip order, and selects the first combination that fits.

| Example name | Hand Use | When control is right | When control is left |
| --- | --- | --- | --- |
| Ready | Two Handed | Right control, left support | Left control, right support |
| One Hand | Control Only | Right control | Left control |
| Carry | Support Only | Left support | Right support |
| Sling | Hands Free | Neither | Neither |

- In each mode, set **Left Control** and **Right Control** for the corresponding stance. For example, **Carry → Left Control → Attach Point** should resolve to a right-hand carry socket or an independent anchor. Set its **Attach Offset** to align the item. An empty point keeps the normal Equipment Actor attachment and offset. Register the targets on the manager. A missing provider follows the actor's usual unattached visibility policy.
- Under **Capabilities**, disable **Can Fire**, **Can Aim** and **Can Reload** for a carry mode that disallows them. All four flags default to enabled. The standard trigger and Common reload paths enforce fire and reload permissions. Read **Can Aim** and **Can Sprint** in game input or movement logic. A conflict or an active transition disables all four.
- **Enter Duration** is the server wait in seconds when changing mode or side. Initial equip uses the existing equipment transition. An optional **Enter Montage** plays on the skeletal mesh at the chosen target, falling back to the pawn's first skeletal mesh. Use a compatible montage slot. Zero duration is immediate. The timer can finish on a dedicated server with no animation instance.

On authority, call **Set Control Hand** with the physical control hand. A camera change alone leaves hand roles intact. A physical swap or new reservation is rejected during an active Common reload. To reserve a hand for a reload, request it before starting the reload and allow reloading in the selected mode.

1. Call **Request Hands** with an **Equipment Hand Request**. Choose **Left**, **Right** or **Both** and store the returned **Equipment Hand Reservation Handle**. Disable **Allow Grip Transition** to require an already free hand. Disable **Allow Carry** to exclude support-only and hands-free modes.
2. Call **Get Reservation Status** immediately and again on **On Hands Changed**. Start the action when **Granted**, wait while **Pending**, and cancel if **Invalid**. Only a strictly higher priority can preempt another request. An unsatisfiable request leaves existing grants intact. Equipment changes may invalidate incompatible grants.
3. Call **Release Hands** with the saved handle on completion and interruption. Release recomputes the grip from current equipment and stance. Possession changes clear the reservations.
4. On each peer, read **Get Holding State** with an **Equipment Instance** and break **Equipment Holding State**. Use **Control Hand** to choose the stance, **Left Hand** and **Right Hand** to drive grip IK, and **Transitioning** to blend. A **Free** hand has no grip on this item. **Get Reserved Hands** identifies hands claimed by other actions. Only the resulting state replicates. Keep request handles on authority and route player intent through the game's validated action path.

### Attachment visuals and cosmetics

The editor marks **Equipment Actor**, **Attachment Mesh**, **Spread**, **Recoil**, **Cosmetics**, **Animation**, **Metadata** and **HUD** as `[Singleton]`. Each definition can contain one record from each family, including derived types. You can place another record of that family on a separate child definition.

For weapon parts, add **Equipment Actor** on the receiver. On the part definition, choose **Equipment > Components > Attachment Mesh > Mesh > Host > Equipment Actor**. Assign a static or skeletal mesh in **Mesh**. A skeletal part can follow its parent pose or run its own animation class.

For worn gear, choose **Host > Pawn Attach Target** and set **Pawn Attach Point** to a point registered on the pawn. **Relative Offset** is composed with the provider's offset. In **Mesh > Hide Parent Bones**, list the bones to hide on the parent skeletal mesh. Two items can hide the same bone. Its original visibility returns after the last item releases it.

Add entries under **Attachment Mesh > Attach > Provided Targets** or **Equipment Actor > Attach > Provided Targets**. Each entry supplies **Point Tag**, **Socket Name**, **Relative Offset**, **Priority** and **Provider Id**. Use an actor provider for sockets required on a dedicated server. Mesh providers exist only where cosmetics load.

For example, give a chest rig and a leg holster the same holster tag. Set their priorities to 20 and 10 respectively. Removing the rig moves the weapon to the leg. Removing both reveals the pawn default. Equal priorities prefer equipment, then [manual providers](../../GameplayModularEquipment/Docs/API_AND_CONFIG.md#attach-targets), then pawn defaults. Equipment ties follow slot order, tree preorder, component index, provided entry index and lexical provider ID.

Create a skin or camo under **Content Browser > Add > Equipment**. A skin maps part definition IDs to replacement meshes. Unlisted parts keep their base mesh. Validate required socket names and the definition's child sockets. Add **Equipment Cosmetics** to the root and use **Set Cosmetics** on authority. Children inherit by default. To paint one independently, add its own cosmetics component and clear **Inherit Parent Cosmetics**. The replicated skin ID, camo ID, wear and pattern seed are included in loadout snapshots.

Configure the Asset Manager in the host project's `Config/DefaultGame.ini` alongside the [equipment definition scan](../../GameplayModularEquipment/Docs/README.md#first-time-project-setup). This example cooks all skin and camo definitions in `Content/Equipment/` so players can select them by ID. Replace each `/Game/Equipment` with the Unreal package path for that asset type in your project.

```ini
[/Script/Engine.AssetManagerSettings]
+PrimaryAssetTypesToScan=(PrimaryAssetType="EquipmentSkin",AssetBaseClass="/Script/CommonEquipmentComponents.EquipmentSkinDefinition",bHasBlueprintClasses=False,bIsEditorOnly=False,Directories=((Path="/Game/Equipment")),Rules=(Priority=-1,ChunkId=-1,bApplyRecursively=True,CookRule=AlwaysCook))
+PrimaryAssetTypesToScan=(PrimaryAssetType="EquipmentCamo",AssetBaseClass="/Script/CommonEquipmentComponents.EquipmentCamoDefinition",bHasBlueprintClasses=False,bIsEditorOnly=False,Directories=((Path="/Game/Equipment")),Rules=(Priority=-1,ChunkId=-1,bApplyRecursively=True,CookRule=AlwaysCook))
```

To verify the cook, choose a skin and a camo referenced only by primary asset ID. In a packaged build, apply both on authority and confirm the client displays the replacement mesh and tint. If either is missing, check the scan directory, primary asset type and cook rule for that definition.

A camo supplies six floats starting at **Equipment Camo → Details → Camo → Primitive Data Start** (default 0). The first four hold RGBA, followed by wear and the low 24 bits of the pattern seed. All sections on the primitive see these values. Read them only in materials that support painting.

To build a tint layer in your own Material Editor graph, use the following nodes.

1. Add a **Vector Parameter** named `CamoTint` and **Scalar Parameter** nodes named `Wear` and `PatternSeed`. On each, enable **Details → Custom Primitive Data → Use Custom Primitive Data**. Set **Primitive Data Index** in the same category to start, start + 4 and start + 5 respectively.
2. Connect the original base color (float3) to **LinearInterpolate → A**. Use **Multiply** to combine it with **CamoTint → RGB** (float3) and connect the result to **B**.
3. Multiply **CamoTint → A** (float) by a paint mask (a scalar texture channel or **Constant** of 1), then multiply by **OneMinus** of `Wear`. Feed the result through **Saturate** into **LinearInterpolate → Alpha** (float). Connect the blend (float3) to **Base Color**. Optionally use `PatternSeed` (float) to vary the mask.

For dynamic material instances, use the same parameter names with **Use Custom Primitive Data** disabled. Enable **Equipment Camo → Details → Camo → Use Material Instances** and list the exact slot names in **Equipment Definition → Details → Equipment → Components → Attachment Mesh → Mesh → Paintable Material Slot Names**. The runtime sets the three material parameters only on those slots.

### Muzzle clearance and projectile firing

For an authored muzzle, add **Equipment Muzzle** and match **Muzzle Channel Tag** to the selected action’s **Equipment → Shot → Shot Settings → Muzzle Channel Tag**. The deepest matching muzzle in the active execution partition wins. Use **Bake Muzzle Transform From Mesh** in an editor utility with the definition and zero-based component index. Validation reports socket drift without modifying the asset. Keep mesh and slot offsets consistent with the authored server transform.

The camera ray selects a target. A sweep from the clamped pawn anchor pulls the origin in front of cover. Convergence limits constrain the direction before the final trace. A conversion part can override the projectile config and therefore the radius and collision channel. Starting inside cover invalidates the shot. `BlockTrigger` also refuses an obstructed muzzle before costs.

1. Register the Mass config in **Project Settings > Projectile Net Config Registry**. On its **Projectile Core** trait enable **Require External Authorization** and set **Max Pellets Per Shot** between 1 and 64. Attach a replicated `UProjectileNetComponent` to the player controller.
2. Add `FEquipmentComponent_Projectile`, select the registered config and set the pellet count and cone half-angle. Grant `UGameplayAbility_EquipmentTriggerProjectile` and supply a trigger selector for the standard firing path. Spread, recoil, a visual actor and the GAS effects component are optional. Add a resource only when the action or a mechanical lock needs it. Multiple pellets can use their own cone even on an accurate weapon.
3. Optionally add `FEquipmentComponent_ProjectileGAS` to configure impact and detonation effects, base magnitude and the damage SetByCaller tag. Use the same tag in the effect modifiers. The execution host supplies the source object and evaluates `Equipment.Stat.Projectile.Speed` and `Equipment.Stat.Projectile.Damage`.
4. The action checks the effective projectile configuration, geometry and launch service before payment. The predicted path also needs a valid host serial and attempt token. A missing Projectile component refuses the launch before charging. A synchronous failure after payment calls **Compensate Failed Launch** with the fire params and equipment amount. The default logs a warning. Implement the game’s refund policy there. A failed launch emits no successful shot.
5. The owner predicts one block per attempt. Standalone, local authority and AI fire directly. A remote server replica authorizes the attempt once and spawns a fallback after 0.25 seconds if the client launch is missing. Retries and fallback do not charge again. Closing a semi-auto activation preserves its authorized attempts. Consumed and fallback records remain for 1.5 seconds from registration.

For a fire pool or poison gas, add [Projectile Area Effect](../../GameplayMassProjectile/Docs/API_AND_CONFIG.md#persistent-area-effects) to the projectile config. Set **Projectile GAS Effect → Effect Config → Area Pulse Effect Class** there. When the equipment has **Projectile GAS**, its configured magnitude and **Damage Set By Caller Tag** also populate the area pulse spec. Match that tag on the pulse effect to apply [area falloff](../../GameplayMassProjectileGAS/Docs/README.md#persistent-area-effects). Each terminating pellet can leave a separate area.

### Continuous laser beams

Use `UGameplayAbility_EquipmentTriggerBeam` from `GameplayAbility_EquipmentTriggerProjectile.h` for hold-to-fire weapons.

1. On the equipment definition set **Projectile → Config** to a config with **Projectile Core → Net Config → Require External Authorization** enabled and **Max Pellets Per Shot** at least 1. Set **Projectile → Pellet Count** to 1. Use the core range, radius and collision channel for beam contact. Use **Block Trigger** to refuse an obstructed muzzle before payment.
2. Set **Trigger Mode → Supported Modes** to **Full Auto**. At **RPM** 600 the trigger pays for ten pulses per second. Bind both press and release. For a steady beam, leave random spread and recoil off.
3. Grant a child of **Gameplay Ability Equipment Trigger Beam** through the equipment ability set. Set **Class Defaults → Equipment → Shot → Shot Settings** for muzzle and aiming, and **Equipment → Payment → Charge Equipment**, **Trigger Resource Id Tag** and **Trigger Amount** for the per-pulse cost. The trigger supplies the cadence. **Projectile → Beam → Beam Class** optionally selects a [custom visual](../../GameplayMassProjectile/Docs/API_AND_CONFIG.md#continuous-laser-beams).
4. For GAS damage, configure **Projectile GAS → Impact Effect Override**, **Base Damage Magnitude** and **Damage Set By Caller Tag** as for projectile impacts. Use an instant effect. Each successful payment allows one pulse, including misses. **Event Execute Trigger** remains available for feedback. Applying damage again there would double-count a hit.

The client predicts trigger costs. The server uses its own shot geometry and replicates the resulting beam. No projectile launch RPC, config registry entry or net component is needed solely for beams. Release, cancellation, a failed Full Auto step or automatic reload ends the beam.

### Continuous ballistic water streams

Follow the [Full Auto beam setup](#continuous-laser-beams) with **Pellet Count** set to 1. In your **Gameplay Ability Equipment Trigger Beam** child set **Class Defaults → Projectile → Beam → Beam Class** to **Projectile Water Stream** or a child. Tune [speed, gravity, drag and pressure](../../GameplayMassProjectile/Docs/API_AND_CONFIG.md#continuous-ballistic-water-streams) on the projectile config and stream class.

For a water tank, enable **Equipment → Payment → Charge Equipment** and select the tank's resource tag in **Trigger Resource Id Tag**. At 600 RPM and **Trigger Amount** 1, sustained fire consumes 10 units per second. Each payment sends one pulse with its own impact effect. The server applies it when that water arrives. Release or an empty tank closes the nozzle while previously fired water finishes its flight.

### Continuous cone sprays

Use the [Full Auto beam setup](#continuous-laser-beams) with **Projectile → Pellet Count** at 1. In a **Gameplay Ability Equipment Trigger Beam** child, set **Class Defaults → Projectile → Beam → Beam Class** to **Projectile Spray** or a child. Each successful trigger payment funds one cone pulse across all visible targets, including a pulse that misses. At 600 RPM and **Equipment → Payment → Trigger Amount** 1, a held trigger consumes 10 units per second.

Tune [cone angle, range, cover and target interval](../../GameplayMassProjectile/Docs/API_AND_CONFIG.md#continuous-cone-sprays) on the spray class and projectile config. For a flamethrower, select a damage effect under **Projectile GAS → Impact Effect Override**. For healing, use an effect that adds health and configure an ally filter. Keep **Point Damage Per Pulse** at 0 with GAS. Match the effect's SetByCaller tag to **Projectile GAS → Damage Set By Caller Tag**. The bridge scales the configured magnitude by the target's spray strength. [GAS setup](../../GameplayMassProjectileGAS/Docs/README.md#spray-damage-and-healing) covers falloff and target filtering.

### StateTree equipment nodes

Enable `StateTree` and `GameplayStateTree` and include `CommonEquipmentAI` in your build. Choose **StateTree AI Component** on an AIController or **StateTree Component** on the pawn. Both resolve the equipment manager on the pawn. Run action tasks on authority. The **Focus Equipment Target** task requires the controller schema.

| Node under **Equipment** | Configuration and result |
| --- | --- |
| **Equipment Slot Status** | Select **Slot Tag**, **Resource Id Tag** and **Trigger Selector**. Bind outputs for occupancy, readiness, wielding point, trigger mode, balance and reload state. **Forwarded Event Tags** forwards exact tags with the original payload and origin `EquipmentEvent`. |
| **Equipment Slot Ready** | Checks readiness with **Tolerance** in seconds and an optional **Required Wielding Point**. |
| **Equipment Resource Check** | Select an amount, ratio, empty, overheat or reload check. Missing pools fail before inversion. An infinite balance passes minimums and displays as 1. A finite zero capacity displays as 0. **Can Reload** also requires a coordinator. |
| **Equipment Trigger Mode** | Match an index on the selected trigger. Use its component ID or zero-based occurrence. |
| **Equipment Aim Aligned** | Bind **Target Actor** or set **Focal Point**. Gate the first press with **Max Angle Degrees** against the pawn's base aim. |
| **Equip Slot** | Select **Equip**, **Swap** or **Unequip**. Set **Preferred Point** when the hand matters. **Wait Until Ready** checks the original occupant and requested point until **Timeout Seconds**. |
| **Set Active Equipment Module** | Set the attachment slot path from root to child. An empty path selects the root. |
| **Set Equipment Trigger Mode** | Enable **Cycle** or specify **Target Mode Index**. |
| **Focus Equipment Target** | Bind the same target as the aim check. The task stays running. Use a parent state or a parallel task with **Any** completion. |
| **Pull Equipment Trigger** | Supply the routing policy's **Input Tag**. Use **Hold** for automatic fire, **Tap Once** for one press or **Tap Repeat** for repeated semi-auto. Normal completion releases the held press. The default abort sends Canceled so a charge cannot fire. |
| **Reload Equipment** | Set **Dispatch Mode** to **Input Routing** with the reload input tag, or **Native Coordinator** to start directly. Choose **Start Or Join**, **Start Only** or **Join Only**. Success requires completion of the tracked run, including chambering. |

**Target Scope** defaults to **Active Module**. **Slot Root** selects the base weapon. **Explicit Module Path** resolves a specific independent attachment. Set **Use Root Weapon Host** when the child acts on the root's magazine. The granting source owns the trigger and interaction bindings. The execution host owns the resource, history and reload events. An empty resource ID selects the first pool.

For firing, specify **Slot Tag** to check readiness and route identity. The default **Fail If Active** leaves a held route alone. **Replace Existing** cancels a matching prior press and rechecks the route. Contextual reload inputs stay protected. Allow multi-target routing only for an intentional group action.

For vertical aim, bind a pawn to **Target Actor** and leave **Use Target Offset Focal Point** off. The default AIController flattens pitch for non-pawns and points, including world-space offsets. Use **Ignore Pitch** for a yaw-only gate or implement controller pitch handling for elevated point targets. Use **Update Every Tick** for a moving offset or a changing target. **Clear Focus On Exit** only clears the task's own focus at its priority.

For interactive reloads, call `Coordinator->SetReloadControl(EEquipmentReloadControl::AuthorityAI)` on authority before starting a run. Set **Authority AI** on each matching **Reload Input → Bindings** entry on the granting source. Match its **Resource Id Tag**, **Root Host** and **Interaction Tag** to the stage. Configure a separate finish binding for early loop exit. Without it, the task waits for the insert window. Set the step delay, retry limit, cooldown and timeout on **Reload Equipment**. Mandatory interaction failure interrupts only the owned live run. **Timed Or Interaction** keeps its timer fallback. **Interrupt Owned Reload On Exit** defaults off. Joined runs remain under their original owner's control.

Call `StopLogic()` before clearing the controlled pawn when your controller owns the tree. This lets StateTree run normal task exits. A pawn-owned event listener also reconnects after a controller change while the tree sleeps.

### Choosing a resource pool

For a magazine, give the Resource component a unique **Resource ID Tag** and select that tag on the HUD and the fire and reload ability defaults. Use **Reserve Resource Tag** for the inventory supply. Two magazines may draw from the same reserve. Duplicate nonempty resource IDs on one item are errors even when the pools have different save keys.

Payment and display use different rules for an empty ID. `QueryBalance`, `CanConsumeResource` and exact debits require a single pool. An absent or ambiguous payment source refuses the charge. `QueryResourceInfo`, the HUD, reload and the mechanical fire lock use the first pool when unnamed. Assign explicit IDs with multiple pools. A reticle needs no pool. Reload needs a `PerItem` pool set to **Manual Reload** or **Manual And Passive**.

#### Pricing a fire action

On the `UGameplayAbility_EquipmentTrigger` subclass, set **Class Defaults → Equipment → Payment**. **Charge Ability Cost** defaults on and applies the GAS cost. **Charge Equipment** defaults off. Enable it for a magazine, choose **Trigger Resource ID Tag**, and set **Trigger Amount** in pool units. The default amount is 1. Both charges can be enabled or disabled independently. For variable pricing, override **Compute Trigger Amount** with a **Normalized Power** float input and a finite, nonnegative float result. This runs once per priced attempt.

Under **Equipment → Trigger**, choose **Trigger Selector** on the grant source and set **Trigger Lock Resource ID Tag** for the execution host’s mechanical lock. A free shot still checks the selected lock. An attachment can supply a trigger while its host supplies payment and shot geometry. Test these bindings with the assembled item.

The default action checks affordability and launch prerequisites before committing. An exact equipment debit precedes GAS cost application. A provider may refuse even after a successful query. Native callers can inspect `QueryBalance` and `TryDebitExact(Tag, Amount)` for a typed `EEquipmentPaymentResult`. See [shot costs and resource providers](../../GameplayModularEquipment/Docs/API_AND_CONFIG.md#shot-costs-and-resource-providers).

### Chambered weapons

Open **Equipment Definition → Details → Equipment → Components → Equipment Resource → Resource**. Use **Storage → Storage Mode → Per Item** and **Refill → Refill Mode → Manual Reload**. Use **None** for a fixed supply. Under **Chamber**, turn on **Enable Chamber**. It defaults off. Use whole rounds and a **Chamber Capacity** from 1 to 32.

| Setting | Rifle with an extra round | Break-action double barrel |
|---|---|---|
| Storage → Max Capacity | 30 | 0 |
| Storage → Initial Amount | 30 for 29 + 1, or 31 for 30 + 1 | 2 |
| Chamber → Chamber Capacity | 1 | 2 |
| Chamber → Chamber Tracking | Shared | Independent |
| Chamber → Start Chambered | On | Direct loading is automatic |
| Chamber → Auto Chamber After Shot | On | No magazine to feed from |
| Chamber → Retain Chambered Rounds On Reload | On | Each insert keeps the other shell |
| Refill → Reload Stages → transfer step | Full Magazine | Single Unit with Loop Until Full on |

**Initial Amount** counts all rounds on the weapon. With the [rifle stages](#reload-style), inserting a magazine from empty draws up to 30. Completing the final stage moves one round into the chamber, leaving 29 in the magazine. A tactical reload seats a fresh magazine under the retained round for 30 + 1.

For a top-up, use a `FullMagazine` stage without `RemoveMagazine`. With **Discard Remaining On Reload** off, only missing rounds come from reserve. Turning it on discards unused magazine rounds when the replacement succeeds. **Retain Chambered Rounds On Reload** keeps loaded chambers through replacement. Clearing it limits replacement to magazine capacity.

For the shotgun, clear **Discard Remaining On Reload**. Each successful insert fills one empty barrel. Both barrels use the same reserve tag. On the [fire ability](#pricing-a-fire-action), enable **Charge Equipment** and use **Trigger Amount** 1 for a single barrel or 2 to spend both shells together. A cost of 2 requires both barrels loaded. Configure projectile count, muzzle selection and effects in the firing ability. Query the next barrel before committing the shot if you need its index.

**Query Resource Info** returns the combined amount and maximum capacity. **Can Consume Resource** checks the rounds ready to fire. The following nodes under **Equipment → Chamber** take **Instance** (Equipment Instance object reference) and **Resource ID Tag** (Gameplay Tag). Leave the tag empty only when the item has one pool. Each returns a Boolean success flag.

| Blueprint node | Pins and behavior |
|---|---|
| **Query Equipment Chambers** | **Out Info** (Equipment Chamber Info) includes magazine and chamber counts and capacities (integers). In Independent mode **Loaded Chambers** is a Boolean array indexed from zero and **Next Chamber Index** is an integer. Shared mode gives an empty array. The next index is −1 for shared or empty chambers. The owning client sees predicted shots. |
| **Select Equipment Chamber** | On authority, pass **Chamber Index** (integer) to choose a loaded independent position. After discharge the next shot skips empty positions and wraps around. |
| **Cycle Equipment Chamber** | On authority, feed vacant chambers from the magazine. Call after the manual action when **Start Chambered** or **Auto Chamber After Shot** is off. An active reload or mandatory closing stage blocks this call. |

### Saving and transferring resource pools

Each `PerItem` pool uses its explicit `ComponentId`, then the name of its `ResourceIdTag`, then the resource struct name. One untagged default pool can coexist with tagged pools. Give additional pools distinct tags for gameplay lookup. Set **Component Id** explicitly to keep the save key independent of the gameplay tag. Duplicate keys fail definition validation and those pools are skipped on capture.

Use `UEquipmentLoadoutProvider_SaveGame::SaveLoadout` with a `USaveGame` implementing `IEquipmentLoadoutSaveGameInterface`. Preserve the complete snapshot under the selected loadout key. For an item transfer pass the entry returned by **Remove Equipment** to **Add Equipment** as **Initial State** and enable **Has Initial State**. Both paths preserve the evaluated balance, overheat and remaining regeneration delay. The owner of a `DirectFromProvider` reserve handles its own persistence.

Saved and transferred weapons preserve chamber occupancy and the next selected position. A manually cycled weapon can still need cycling after transfer.

### Consumable depletion

For finite `DirectFromProvider` uses, implement [Try Consume Resource Exact](../../GameplayModularEquipment/Docs/API_AND_CONFIG.md#shot-costs-and-resource-providers) on the provider. The default refuses the debit. A provider that only implements **Try Consume Resource** can still supply partial reloads. Infinite reserves need no withdrawal.

Use **Add Reserve Resource** on the authority's Equipment Manager for pickups. It credits the provider and refreshes every mounted view using that reserve tag. After an independent inventory change or a replicated balance update, call **Notify Reserve Changed** on the affected local manager with the external reserve tag. Leave the tag empty to refresh all pools. **Set Resource Provider** handles replacement automatically.

Bind reserve text to `GetReserveResourceInt` and branch on `bHasInfiniteReserve` for unlimited supplies. An untagged, manually reloadable magazine has unlimited internal spares. A finite `DirectFromProvider` pool displays the same value for current and reserve. Idle views rely on notifications. Custom Global systems should set `bRequiresContinuousRefresh` in [Query Resource Info](../../GameplayModularEquipment/Docs/API_AND_CONFIG.md#shot-costs-and-resource-providers) while the value can change with time.

With `DepletionPolicy = RemoveItemWhenEmpty`, the empty event describes the debit. A listener can replenish the pool or replace the item before automatic removal. Use **On Equipment Removed** with reason `RemoveReason_Consumed` to observe a completed automatic removal. A successful `CommitConsumeResource` confirms the use even when the item remains slotted.

### Predicted resource use

The default GAS fire ability supplies a shared `FEquipmentResourceOperation`. Custom C++ callers pass the same operation to `CommitConsumeResourcePredicted(Tag, OutPredictionId, Amount, Operation)` on both peers. For typed results use `TryDebitExactPredicted(Tag, Amount, Operation, OutPredictionId)`. Use a nonzero activation ID, one-based attempt number and source zero for generic calls. Keep the numbers unique within the pool while decisions remain in flight. Authority calls `ResolveResourceOperation` for a refused attempt or with attempt zero to close the activation.

Calls without a shared ID use a separate count for anonymous debits. Partial confirmations provisionally cover costs in submission order and leave local IDs available for a late rejection. Use shared IDs for mixed costs, reordered operations or confirmations that may arrive after expiry.

### Reload style

For `ManualReload` or `ManualAndPassive`, add [Equipment Reload Coordinator](../../GameplayModularEquipment/Docs/API_AND_CONFIG.md#reload-commits-and-hud-events) beside Equipment Manager on the pawn, including for a timed-only path. The Resource component defines the stages. The coordinator runs the drivers and handles input. Without it, `bCanReload` is false and a passive refill can still run.

Open **Equipment Definition → Details → Equipment → Components → Equipment Resource → Resource → Refill**. Use `PerItem` storage and `ManualReload` or `ManualAndPassive`. A new pool has one 2 s `Equipment.ReloadStage.Default` step that fills the magazine. Replace **Reload Stages** with an ordered list. Give each step a distinct registered **Stage Tag**. Keep tags stable across saves.

**Auto Reload When Empty** defaults on. With **Depletion Policy → Keep Empty**, the [GAS trigger](../../GameplayModularEquipment/Docs/API_AND_CONFIG.md#reload-commits-and-hud-events) requests the magazine's reload ability after the last round or a dry press on an empty weapon. The same stages, reserve limits and interaction prompts apply. Clear the checkbox to keep reloads manual. Passive regeneration and removal on depletion work independently.

| Example | Duration in seconds | Condition | Commit Mode | Loop Until Full | Blocks Trigger After Completion |
|---|---:|---|---|---|---|
| Rifle · MagOut | 0.45 | Always | RemoveMagazine | Off | Off |
| Rifle · MagIn | 0.60 | Always | FullMagazine | Off | On |
| Rifle · Chamber | 0.30 | OnlyWhenChamberEmpty | None | Off | Off |
| Shotgun · Open | 0.3 | Always | None | Off | On |
| Shotgun · Insert | 0.4 | Always | SingleUnit | On | Off |
| Shotgun · Close | 0.3 | Always | None | Off | Off |

Each weapon uses its own three rows. The sample `ED_Carbine` starts with 30 + 1. Its stage tags are `Equipment.ReloadStage.MagOut`, `Equipment.ReloadStage.MagIn` and `Equipment.ReloadStage.Chamber`. When MagOut completes, `RemoveMagazine` drops all rounds in the old magazine and leaves the chamber intact. An uninterrupted tactical reload takes 1.05 seconds.

MagOut leaves the trigger unlocked. If you interrupt the reload before MagIn completes, you can fire the one remaining chambered round. Auto-reload then resumes at MagIn and blocks firing while Chamber runs. If you keep the round and resume reloading, the rifle skips Chamber and finishes at 30 + 1.

`OnlyWhenChamberEmpty` checks the chamber after the insert. If empty, the rifle waits for Chamber, then feeds one round from the magazine without another reserve withdrawal. This path takes 1.35 seconds and leaves 29 + 1. `OnlyWhenEmpty` still checks the total at reload start. It can miss an empty chamber when the old magazine contained rounds.

A shotgun can fire after a non-blocking insert if the [reload grant allows interruption](../../GameplayModularEquipment/Docs/API_AND_CONFIG.md#reload-commits-and-hud-events). Make Insert blocking to require Close. Zero duration gives an immediate timed step. **Reference Anim Length** controls the nominal payload rate, with zero using the base duration.

#### Manual and hybrid steps

Under **Reload Stages → [index]**, keep **Stage Tag** as the stable operation identity. Set **Completion Mode** independently of **Commit Mode** and **Condition**.

| Completion mode | Duration and action | When the stage ends |
|---|---|---|
| Timed (default) | Seconds, no action | Deadline, including instant zero |
| Interaction | Zero seconds, exact **Interaction Tag** | One accepted action |
| Timed And Interaction | Seconds and action | Both satisfied, in either order |
| Timed Or Interaction | Seconds and action | First satisfied, deadline wins a tie |

On hybrids set **Earliest Interaction Fraction** to the first accepted fraction of the scaled timer. For example, 0.6 on a one-second step rejects a press at 0.4 s. A fresh press at 0.7 s finishes OR immediately and latches AND until 1 s. AND accepts fractions through 1. OR requires less than 1. Leave it at zero for the other modes. Zero-duration AND waits only for input and zero-duration OR finishes immediately.

For a manual shotgun keep Open and Close from the table. Set Insert to **Interaction**, 0 s, **Single Unit**, **Loop Until Full**. Use `Equipment.Interaction.Reload.InsertShell` and set **Finish Loop Tag** to `Equipment.Interaction.Reload.Finish`. Add [input bindings on the grant source](../../GameplayModularEquipment/Docs/API_AND_CONFIG.md#interaction-input). Starting at 2/6 with four spares, two inserts and Finish leave 4/6 and two spares. Four inserts enter Close automatically. Finish needs a distinct action and a non-transfer suffix on every applicable path. It cannot discard an accepted, pending insert.

For a manual rifle set MagOut to Interaction with `EjectMagazine`, MagIn to Timed And Interaction with `SeatMagazine` and 0.35 s, and Chamber to Interaction with `RackBolt` on the empty path. Use the same `Equipment.Interaction.Reload` prefix. An empty reload still needs Chamber when the magazine is full and reserve is empty. Give every required operation a valid source, including recovery after interruption. Only OR can fall back to time.

Every empty and tactical path needs a transfer. Only `SingleUnit` can loop. **Discard Remaining On Reload** requires a full replacement and cannot throw away a prior insert in the same path. Invalid tags, duplicate tags, negative or non-finite durations and reference lengths fail validation.

- **Reset Current Stage** restarts the current step and keeps completed work.
- **Preserve Partial Stage Time** also saves the elapsed fraction. Resuming at 70% runs the final 30% of the newly scaled duration. An elapsed AND retains the time condition. Every resumed interaction requires fresh input.
- **Reset All Stages** removes optional progress. Disabling **Persist Reload Progress** drops optional progress from saves and transfers. Neither option clears a required mechanical step or refunds earlier transfers.

### Reload events and animation notifies

In **Equipment Definition → Details → Equipment → Components → Equipment Animation → Animation → Reload**, pair each stage tag with a **Montage**, optional **Section Name** and **Blend Out Override**. Negative blend uses **Montage Blend Out On Stop**. **Empty Reload Stage Animations** overrides matching entries on the empty path. **Reload Resource ID Filter** accepts all pools when empty. Use positive montage rate scales. **Min Reload Stage Duration For Play Rate** skips short stages and **Max Reload Anim Play Rate** caps playback. Only a timed portion drives montage rate. Use **Should Hold Reload Pose** with the typed payload and its `bool` result to switch an animation graph to a waiting pose. Leave tracked hand poses under tracking control.

For an equipment actor Blueprint, connect **Event On Equipment Event → Event** (`FEquipmentEvent`) to **Try Get Reload Event Payload** → **Branch** on its `bool` → **Break Equipment Reload Event Payload** → **Switch on EEquipmentReloadEventType**. The separate **Presentation** pin (`FEquipmentActorPresentation`) carries the runtime serial, slot and wielding point. Match the pool and stage. Ignore historical effects. Use **State Sync** to set magazine or bolt visibility from the snapshot without replaying sounds. Honor **Suppress Playback** while a predicted shot is pending.

For a dedicated single-node weapon mesh, **Play Reload Stage Animation On Mesh** takes `USkeletalMeshComponent*`, `UAnimSequenceBase*`, the typed payload and rate limits. The helper returns `false` on Animation Blueprint meshes. Use the montage path for those. **Equipment Event** montage notifies remain available for cosmetic attachment timing. They never grant ammo.

Configure **Equipment HUD → HUD → Resource ID Tag** on the root. The local player subsystem mounts the view model automatically. When an independent module becomes active, its HUD settings can select a different pool. The root retains the widget mount. Bind `ReloadStageProgress` to a progress bar and `bIsReloading` to its visibility. A paused weapon can still show `bHasSavedReloadProgress` and `bReloadBlocksTrigger`. The view reads the snapshot on remount, correction and terminal events.

In the HUD view model defaults, map interaction tags to localized text in **Equipment → UI → Resource → Reload Prompts**. Bind `ReloadPrompt` and `FinishPrompt` on the controlling view. Use `bCanSubmitReloadInteraction` and `bCanFinishReloadLoop` for button availability, and `bReloadInteractionPending` for feedback. Capture `ReloadEntry` when the prompt becomes actionable and [submit the interaction](../../GameplayModularEquipment/Docs/API_AND_CONFIG.md#interaction-input) on the pawn's reload coordinator. Clear prompts on unslot, even if no terminal event arrives. Use `bHasReloadTimer` to show a countdown. When AND time elapses first, the bar stays full with a prompt. `TotalReloadDuration` and `RemainingReloadDuration` estimate timed work including the OR fallback. Hide finish-time estimates when `bReloadDurationIsIndeterminate` is true.

### Trigger and shot sounds

1. In **Equipment Definition → Equipment → Components**, add **Equipment sound** to the source item. Add an **Entries** map key for each desired stage and assign **Sound**. Common stage keys include `Equipment.Stage.TriggerPressed`, `Equipment.Stage.DryTrigger` and `Equipment.Stage.ShotFired`. These defaults work without a Local preset.
2. Optionally add named **Variants** to an entry. In a [Local system preset](../../GameplayModularEquipment/Docs/ARCHITECTURE.md#binding-and-ordering-local-systems), use **Adjust equipment sound** at that stage. Choose **Sound Selector > Scope** and select by name or occurrence. **Execution Host** reads the host. **Effective In Partition** follows the effective component. **Declaring Node** reads the preset's node. Choose **Suppress**, set **Variant Id**, or enable **Require Item Balance** and set **Resource Selector** and **Minimum Amount**. A missing balance mutes a gated request. An unknown variant falls back to the base sound.
3. Press and dry fire originate on the granting source. A shot originates on the execution host. To replace a rifle report, add a **Host Modifier** suppressor with **Overrides Host Component** enabled on **Equipment Sound** and only a `ShotFired` entry. The suppressor replaces the report and the rifle keeps its `DryTrigger` sound. Additive sounds remain audible. Independent modules have separate sound selections.
4. Leave **Spatial** off for immediate owner playback. Turn it on to play the selected variant from an authority multicast at the event origin or pawn location. The owner also waits for that confirmation. Delivery is unreliable and late joiners do not replay old sounds.

The GAS fire driver publishes press and dry events. A native action publishes the stages it wants on the source and calls `NotifyShotFired` once per executed shot on the host. No actor, HUD, Spread, resource pool or StateTree is needed for sound. A missing sound component skips just that step. Sound assets are hard references loaded with the definition. The Global system plays one-shots and skips playback on dedicated servers.

### Camera recoil

1. On a firing Equipment Definition, open **Details → Equipment → Components**, add an element and select **Equipment Recoil**. A single entry covers all trigger modes. Leaving **Profile** empty uses the built-in rifle defaults. Remove the component to disable recoil.
2. For different tuning, choose **Content Browser → Add → Equipment → Equipment Recoil Profile**. Assign that asset to **Equipment Recoil → Profile**. Each `FRuntimeFloatCurve` can store keys inline or use an external Curve Float.
3. Use a local player controller that views its possessed pawn and runs the normal camera modifier rotation pass. `UGameplayAbility_EquipmentTrigger` supplies the shot notification, even without a trigger event tag. Custom C++ fire drivers call `Instance.NotifyShotFired(Operation)` once per executed shot. Do not repeat it in an `ExecuteTrigger` override.

| Setting | Tuning |
| --- | --- |
| Recoil → Pitch / Yaw → Base Kick Degrees | Positive pitch moves up and positive yaw moves right. |
| Recoil → Pitch / Yaw → Variation Degrees by Shot | X is the consecutive shot index starting at 0. Y is the deviation in degrees on either side of the base kick. An empty curve or a negative value gives zero variation. One key holds a constant deviation. The rifle defaults to zero on pitch and ±0.078° on yaw. |
| Recoil → Pitch / Yaw → Strength by Shot | X uses the same shot index. Y multiplies both the base kick and the random deviation. Empty uses 1. Default pitch starts at 0.885° on shot one, 0.363° on shot two, and ~0.13–0.15° thereafter (matching `ERP_SampleRifle_ADS`). |
| Kick Duration, Kick Progress | Duration is in seconds. Key the fraction applied from (0, 0) to (1, 1) over normalized time. Overlapping kicks continue from their own curve positions. |
| Recoil → Recovery → Separate Vertical and Horizontal Recovery | Disabled by default so both axes share one **Recovery** block. Enable to show and tune **Vertical Recovery (Pitch)** and **Horizontal Recovery (Yaw)** independently. |
| Recovery → Recovery Ratio, Recovery Speed, Recovery Delay | Ratio 0 leaves all kick in the aim. Ratio 1 makes the entire kick eligible for automatic return. Speed is in degrees per second. Delay adds seconds after the axis reaches its latest peak before recovery starts (a new shot restarts the wait). Pulling down always reduces remaining upward recovery. |
| Recovery → Recovery Ratio By Shot | X uses the same zero-based shot index as Strength By Shot. Y sets the fraction of that shot's kick eligible for return, clamped to 0–1. Each shot keeps its own fraction. An empty curve uses Recovery Ratio. |
| Recovery → Recovery Progress (advanced) | Empty gives constant speed. A custom curve maps normalized return time to fraction returned. Use increasing values from 0 to 1. |
| Recoil → Horizontal Counter-Input | Disabled by default. Turning against horizontal recoil reduces the remaining yaw recovery. When disabled, the profile keeps the full configured yaw return while tracking a moving target. Horizontal look input moves the view in either mode. |
| Timing → Pattern Reset Delay | After this many seconds between shots the next shot uses index 0, preserving the current aim. |

Existing profiles load saved **Variation Degrees** values as a single key at index 0. In C++, read `Axis.GetShotKick(ShotIndex).VariationDegrees` for the deviation before strength. In Blueprints, connect **Break Equipment Recoil Axis → Variation Degrees by Shot** (Runtime Float Curve) to **Get Runtime Float Curve Value → Curve**. Pass the zero-based shot index to **In Time** (Float), leave **In Default Value** at 0 and clamp **Return Value** (Float) to a minimum of 0.

#### Recoil Preview

Open a profile to edit **Details** on the left and inspect **Recoil Preview** on the right. The toolbar button toggles the preview tab. Editing a referenced Curve Float refreshes the preview, including when you delete a key.

- Set **Fire Rate (RPM)** to match your target equipment first, then adjust **Distance (m)**, **Shots**, and **Seed** for the preview only (none are saved on the profile). Enable **Mean** to remove random variation from the displayed path. **Upper Body** shows a head and torso for scale.
- Enable **Burst Density** to see where impacts cluster across 4,096 simulated bursts. Brighter blue means more hits. The cloud fills in progressively and stays the same when you switch **Mean** or change **Seed**. During playback it shows only shots fired so far. Impacts that always land in the same spot, including the first shot, add no shading. Burst Density is off by default.
- Choose **Fit Pattern** to frame the trajectory and any visible density cloud. **Target Fixed** centers the pattern. **FPS Reticle Fixed** keeps the reticle centered and allows room for earlier impacts as the aim moves. **Auto Zoom** refits the pattern when you change distance.
- **Play Sequence** uses the runtime `FAxisMotion` solver without player input or item stat modifiers. The preview fires all requested shots, then simulates up to 30 seconds after the last shot. If motion continues at that limit, the readout reports unfinished recovery and the green settle diamond stays hidden.

#### ADS rifle sample

The full plugin includes two recoil profiles. If your distribution omits content, create profiles with the settings below. Otherwise, enable **Content Browser → Settings → Show Plugin Content** and find `/CommonEquipmentComponents/Samples/Recoil/ERP_SampleRifle_ADS`. On the Equipment Definition, set **Details → Equipment → Components → Equipment Recoil → Recoil → Profile** to this asset.

To try the profile, aim down sights at a wall about 5 m away and compare taps with sustained fire at about 700 RPM. Pitch rises 0.885° on shot one, 0.363° on shot two and roughly 0.13–0.15° per shot thereafter. Yaw adds 0.086° ± 0.078° to the right per shot. The trigger controls fire rate. The profile applies whenever assigned, including outside ADS.

Open **Details → Recoil → Recovery → Vertical Recovery (Pitch)** or **Horizontal Recovery (Yaw) → Recovery Ratio By Shot** (with **Separate Vertical and Horizontal Recovery** enabled). The sample uses linear interpolation between these keys and holds the last value.

| Axis | Keys (shot index, fraction) | Automatic return without counter-input or camera clipping |
| --- | --- | --- |
| Pitch | (0, 0.85), (2, 0.85), (31, 0) | Returns 85% of the first three kicks. Later kicks add progressively less return, so the total levels off near 2.76°. This recovers about 48% of the climb after 35 shots and 42% after 41. |
| Yaw | (0, 1), (2, 0.66) | Fully returns the first kick, then returns 83% of the second and 66% of each subsequent kick. |

#### ADS shotgun sample

Assign `/CommonEquipmentComponents/Samples/Recoil/ERP_SampleShotgun_ADS` under **Equipment Definition → Details → Equipment → Components → Equipment Recoil → Recoil → Profile**. The sample models a seven-shell string at roughly two shots per second. Each shell triggers one kick regardless of pellet count. The profile controls camera recoil only.

In **Details → Recoil → Pitch**, **Strength by Shot** raises the mean kick from 1.26° to 2.07° on shells 2 and 6 (indices 1 and 5). **Variation Degrees by Shot** starts at ±0.04° before that multiplier. Under **Details → Recoil → Recovery → Vertical Recovery (Pitch)**, **Recovery Ratio By Shot** returns 48% on those shells and 15% on the others. Both settle about 1.07° higher without counter-input. Yaw kicks 1.95° ± 0.08° right over 67 ms and returns 40.5%. **Recoil → Timing → Pattern Reset Delay** restarts the pattern after a gap of 0.60 s.

### Spread and reticle

1. Open a firing **Equipment Definition → Details → Equipment → Components**. Leave **Equipment Spread** absent for zero dispersion or add it once for a tunable cone. **Equipment Recoil** independently controls camera kick. Clearance, obstruction and convergence apply either way.
2. An empty **Profile** uses the rifle settings below. To tune another gun, choose **Content Browser → Add → Equipment → Equipment Spread Profile**, then assign it to **Equipment Spread → Profile**.
3. On the selected fire ability, open **Class Defaults → Equipment → Shot → Shot Settings**. **Muzzle Socket** defaults to `Muzzle` and can name a socket or scene component on the visual actor or pawn. If neither an authored muzzle nor a socket resolves, hitscan uses the camera and projectiles use the safe anchor. **Trace Range** defaults to 10,000 cm and **Trace Channel** to Visibility. Both traces ignore the pawn and its primary equipment actor. On action selection, pass **Get Shot Settings** to **Set Shot Preview Settings** on the execution host so the reticle uses the same `FEquipmentShotSettings`. Reapply after an owner change.
4. Add or open **Equipment HUD** on the definition. Choose **Reticle Widget Class → Equipment Reticle**. Set **Reticle Style → Dot Mode** to **Predicted Shot** to follow the next shot's spread in hip fire and ADS. **Fixed Center** pins the dot to the aim center and **Hidden** removes it. **Arms Only When Aiming** controls the bars and inner indicators independently. The native widget receives the ViewModel automatically.
5. In the player HUD Designer, place **Equipment HUD Slot** with **Widget Role → Reticle** and **Single Active Widget** enabled. Use full-stretch canvas anchors, zero offsets and the default overlay. The slot must cover the owning player's view. Optionally [assign an idle reticle](#idle-and-equipment-reticles) for the player. The resource bar can keep its own slot.
6. For a hitscan weapon, use **Event Execute Trigger → Break Equipment Trigger Params → Shot → Break Equipment Shot Solution**. Branch on **Valid** (Boolean), then use **Hit** (Hit Result) and **Break Hit Result → Blocking Hit** (Boolean) for impacts. Use **Origin**, **Direction** and **End Point** (Vectors) for tracers. Apply gameplay effects on authority. A second random spread roll will disagree with the dot.

**Bind Event to On Shot Resolved** on the Equipment Instance gives cosmetic listeners the firing instance and the same shot structure. **Query Next Shot** uses the selected preview settings or their defaults. **Query Shot With Settings** takes explicit settings. Neither query advances shot state. A valid solution can miss. The base ability supplies the trace and delegates damage and projectile spawning to the firing implementation. Projectile travel, gravity and future target motion are outside this hitscan preview.

For a custom predicted driver, give both peers the same `FEquipmentResourceOperation` with a nonzero activation id, a one-based attempt number and a stable source id. Count failed attempts too. Process them in order within each activation. Publish each successful result with `Instance.NotifyShotFired(Operation, &Shot)`. On authority, call `Instance.ResolveShotAttempts(Through)` for the last failed attempt in a batch and use attempt zero at activation end. Resolve any separate payment decisions on the original pool. Call `NotifyShotFired()` without an id only when count-based correction is sufficient. See [spread prediction](ARCHITECTURE.md#f-shot-spread-and-reticle).

| Profile control | Rifle default and behavior |
| --- | --- |
| Base Spread Angle / Max Spread Angle | 0° / 0.33° cone half-angle before modifiers. The maximum radius is about 5.8 cm at 10 m from the view origin. |
| Spread Per Shot / Spread By Shot | Add 0.11° times the curve value after each successful shot. The zero-based keys are (0, 0), (1, 1), (2, 1), (3, 0.06). The last multiplier holds, adding 0.0066° per shot until the cap. An empty curve uses 1. |
| Recovery Delay / Recovery Duration | Hold for 0.10 s then recover over 0.25 s. A shot during recovery adds to the remaining spread. Full recovery restarts the burst curve. |
| Recovery Progress | Optional normalized time to fraction recovered. Empty gives linear recovery. |
| Movement Multiplier / ADS Multiplier | Scale the current angle by 1.5 while moving horizontally and 1.0 while aiming. Configure **Equipment Spread → Aiming Tag** on the definition and expose the tag through the pawn or a pawn component implementing `IGameplayTagAssetInterface`. |

#### Spread Preview

Open a spread profile to edit **Details** on the left and inspect **Spread Preview** on the right. The toolbar button toggles the preview tab. Editing a referenced Curve Float refreshes the preview, including when you delete a key.

Assign your profile under **Equipment Definition → Details → Equipment → Components → Equipment Spread → Spread → Profile**. The screen offset depends on the camera. For example, with a 54° horizontal field of view at 16:9 and a fixed vertical field of view, the default 0.33° cap corresponds to about 12 pixels at 1920 × 1200.

To check the rifle defaults, select **ADS**, leave **Moving** off and set **Distance (m)** to **10**, **Shots** to **30** and **Fire Rate (RPM)** to **700**. The first two shots follow the aim direction. The half-angle reaches 0.11° on shot 3, 0.22° on shot 4 and 0.33° on shot 21. The preview excludes camera recoil.

- Set **Fire Rate (RPM)** to match your target equipment first, then adjust **Distance (m)**, **Shots**, **Seed**, **Moving**, and **ADS** for the preview only (none are saved on the profile). **Upper Body** shows a head and torso for scale. **Base/Max Cones** shows the limits for the selected stance, up to the runtime half-angle limit of 89°. The HUD warns if **Base Spread Angle** exceeds **Max Spread Angle**.
- **Fit Cone** frames the peak spread and all hits. It includes the maximum reference cone only when **Base/Max Cones** is visible. Toggling that overlay updates the fit until you pan or zoom manually. **Auto Zoom** refits when you change distance.
- **Play Sequence** uses the runtime spread math without item stat modifiers. Each impact uses the spread just before the shot. At the shot timestamp, including time zero, the live cone and reticle show the resulting bloom. The timeline tracks spread through firing and up to 30 seconds of recovery after the last shot.

#### Idle and equipment reticles

To share one idle reticle across weapons, select **Equipment HUD Slot → Details → Equipment → HUD → Idle Reticle Widget Class** in the player HUD. Choose a **User Widget** class with the artwork centered in its own layout. For a slot created in Blueprint, set **Create Widget → Class** to **Equipment HUD Slot**, connect **Owning Player** (Player Controller object reference) and set **Idle Reticle Widget Class** (User Widget class reference). Refresh the node if the pin is missing.

The idle widget also appears while unarmed or waiting for the equipment widget to load. It needs no equipment ViewModel. Keep the default Overlay or use an Overlay named `SlotContainer` in a slot subclass so the idle widget and equipment widget can stay mounted together.

Set **Equipment Definition → Details → Equipment → Components → Equipment HUD → Reticle Style → Visibility** for each weapon. The slot uses the active module's style for both native and custom reticle widgets.

| Visibility | At rest or hip firing | Aiming |
| --- | --- | --- |
| Automatic (default) | Idle widget if assigned, otherwise equipment | Equipment |
| Always Visible | Equipment | Equipment |
| Only When Aiming | Idle widget if assigned, otherwise clear | Equipment |
| Hidden | Idle widget if assigned, otherwise clear | Idle widget if assigned, otherwise clear |

For a clear view at rest, leave **Idle Reticle Widget Class** empty and choose **Only When Aiming**. For **Crosshair**, keep **Dot Mode** set to **Predicted Shot** or **Fixed Center** to see the dot when aiming. The native **Equipment Reticle** can still show a confirmed hit over the idle view.

#### Reticle appearance and feedback

The default arms have a 34–43 px inner radius, 21 px length and 2 px thickness at a 1200 px view height. The pulse adds 2 px for 0.025 s. The default dot diameter matches the 2 px thickness. **Reticle Style** controls the native marks, including a gray **Shadow Tint**. Set the shadow alpha to zero to hide it. A missing projection falls back to center.

In **Equipment Definition → Details → Equipment → Components → Equipment HUD → Reticle Style**, choose **Crosshair** (default) or **Split Ring** for **Shape**. The ring replaces the arms, inner indicators and center dot with four arcs separated at the cardinal axes. **Minimum Gap** and **Maximum Gap** control its radius, **Arm Thickness** sets its width and **Shot Pulse Amount** adds to the radius. **Dot Mode** still selects the target feedback source. **Hidden** leaves the ring at its normal tint.

**Ammo Display** defaults to **None**. Set **Equipment HUD → Resource Id Tag** to the magazine pool, then choose **Lower Right Arc** for a continuous fraction or **Bottom Dots** for one dot per loaded round. A full magazine spans 90°. Slots keep their positions as rounds are consumed or reloaded. If the dots would overlap, the widget draws a continuous lower arc. The display uses current and maximum amounts from the active module, ignores reserve ammo and hides when the pool is unavailable. **Ammo Radius** sets a fixed distance from the aim center. **Ammo Tint** controls the fill and **Shadow Tint** controls the track and outlines.

Enable **Equipment HUD → Reticle Style → Show Reload Reticle** on a weapon to replace its sights or the player's idle widget with a clockwise progress ring during an active reload. **Reload Tint** sets the sweep and arrow color. The native widget reads **Reload Stage Progress** for the selected resource, so the sweep restarts on each insert for a looping reload. Ammo marks follow the usual aiming policy. The ring can appear at the hip with **Only When Aiming**. **Hidden** suppresses it. The ring disappears on completion or interruption, including when the weapon saves partial progress.

**Optional pawn feedback.** In the pawn Blueprint, open **Class Settings → Interfaces → Implemented Interfaces → Add → Equipment Reticle Provider**. Implement **Get Equipment Reticle Feedback**. It takes **Shot** (Equipment Shot Solution) and **Dot Mode** (Equipment Reticle Dot Mode). Connect **Make Equipment Reticle Feedback** to **Return Value**.

- **Aiming** (Boolean) drives the [idle reticle swap](#idle-and-equipment-reticles). Supply the pawn's current aim state even when the shot is invalid. Without feedback the slot treats the player as idle. **Equipment HUD → Reticle Style → Arms Only When Aiming** separately gates the arms and inner indicators or the ring while the equipment reticle is visible.
- **Target** (Equipment Reticle Target) selects **None**, **Hostile** or **Friendly**. Classify the hit for the selected dot mode in game code. A spread prediction can differ from the center ray. Hostile and friendly default to red and green. **None** uses the normal tint or the obstruction tint when blocked.
- With **Hit Confirm Message** empty, **Hit Marker Opacity** (Float, 0–1) and **Critical Hit** (Boolean) let the pawn drive a centered X directly. Leave opacity at zero for no marker. A shot preview or trigger press never confirms a hit.

**Optional hit messages.** In **Equipment Definition → Details → Equipment → Components → Equipment HUD → Hit Confirm Message**, pick a Gameplay Tag that your game publishes for confirmed hits. This selects a channel per item. Clear it to remove the listener. With a channel selected, the HUD owns the fade and ignores the two direct hit fields. **Reticle Style → Hit Marker Duration** controls the fade in seconds (default 0.22, zero hides the marker). The X can appear while aiming or firing from the hip. A critical hit takes precedence over normal hits during the same frame.

Implement `IEquipmentReticleProvider::ListenForEquipmentHits(FGameplayTag Channel, FOnEquipmentHitConfirmed Callback) const` in native pawn code to bind your project's message system. Filter for the owning shooter, then call `Callback.ExecuteIfBound(bCritical)` on the game thread. Return a `TUniquePtr<FEquipmentHitSubscription>` whose destructor removes the listener. The HUD releases it on a channel change, module switch or unmount. The default implementation returns null. The plugin has no dependency on a particular team or messaging system.

**Optional material.** Create a Material Instance of `/CommonEquipmentComponents/UI/M_EquipmentReticle` and assign it under **Equipment HUD → Reticle Style → Material**. The widget uses native drawing while the material loads or when the field is empty. In **Details → Parameter Groups**, edit **01 Shape → LineWidth** and keep **DotScale** at 1 for equal widths. **MinimumPixels** sets a lower bound at small resolutions. Set it to zero for strict scaling. Use **02 Colors** for the dot and bars and **03 Hit marker → HitColor**, **CriticalColor** and **CriticalScale** for the two marker styles. The widget draws the ring and ammo in Slate with or without a material. For **Split Ring**, the material draws only hit markers with both `ReticleArms` and `ReticleDot` set to zero.

**Material shadow.** In **Details → Parameter Groups → 04 Shadow**, enable the checkboxes beside the values you want to override. **ShadowOffsetX** moves the shadow right and **ShadowDrop** moves it down. Both default to +1.5 reference pixels for a bottom-right shadow. Negative values move left or up. Set both to zero for a centered outline. **ShadowColor**, **ShadowWidth** and **ShadowOpacity** control the tint, thickness and visibility. Set **ShadowOpacity** to zero to hide the layer.

In **M_EquipmentReticle → Material Graph**, the **ShadowOffsetX** and **ShadowDrop** Scalar Parameter outputs (float) feed the matching inputs on **Equipment reticle** (Custom). The node uses them as a float2 offset for the shadow under the dot, arms, inner indicators and hit marker. The foreground and predicted shot position stay unchanged.

For a replacement **User Interface** domain material, the widget supplies these parameters per instance. The supplied material connects **TextureCoordinate** (float2), **ReticleWindow** (Vector Parameter, RGBA float4), color parameters (RGB float3) and scalar controls (float) to **Equipment reticle** (Custom, float4). Two **ComponentMask** nodes route RGB to **Final Color** and A to **Opacity** with **Blend Mode → Translucent**.

| Runtime parameter | Meaning |
| --- | --- |
| `ReticleWindow` | RG give the drawing width and height in reference pixels. BA give the projected dot offset. The quad is centered halfway between the aim point and dot, with 96 px margin on each side. |
| `ReticleArms` | 1 shows the four bars and inner indicators, 0 hides both. |
| `ReticleDot` | 0 hidden, 1 normal, 2 hostile, 3 friendly, 4 obstructed. |
| `ReticleSpread`, `ReticlePulse`, `ReticleHit` | Normalized spread, shot pulse and hit opacity, each in [0, 1]. |
| `ReticleCritical` | 0 selects the white normal marker and 1 selects the larger gold marker with the default material. |

In **Predicted Shot** mode the dot stays centered within a radius of 2 reference pixels and follows the exact projection outside it. The native widget scales [`UE::Equipment::Reticle::DotDeadZoneRadius`](../Source/CommonEquipmentUI/Private/HUD/EquipmentReticleLayout.h) by the widget height divided by 1200. The shot and the raw `PredictedShotOffset` stay unchanged.

For a custom widget, when `bHasPredictedShot` is true, add `PredictedShotOffset` to the widget center once. Pass **Center** and **Projected Point** (Vector2D) and **Hud Scale** (Double) to **Resolve Predicted Dot**. Draw the dot at its Vector2D return value.

For a pistol, start with a flat strength multiplier of 1, a 0.12 s pitch kick, a 0.08 s yaw kick, full recovery and zero extra delay. A 2.6° pitch kick at 20°/s then returns in 0.13 s without player input.

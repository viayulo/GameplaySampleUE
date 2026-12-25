# Range 01

Open `/Game/_Game/Maps/L_TPSRange` and press **Play** with one local player. The range uses World Partition and One File Per Actor. Both startup maps point here under **Project Settings > Project > Maps & Modes > Default Maps**. The game mode override belongs to this level.

The character registers hand and back targets in `ARangeCharacter::BeginPlay`. It keeps the returned handles and releases them in `EndPlay`. Run `.\Tools\RunEquipmentTests.ps1 -Suite Range` from the project root or select `GameplaySample.Range` in the Automation window. The tests exercise movement, sprinting, aiming, shoulder changes, firing, mode selection, reloading and weapon switching in standalone and two-client dedicated PIE. They check each weapon's mount and measure the final player view, including recoil. The network test checks sprint speed on both peers and verifies that the dedicated server skips camera evaluation. The standalone run also checks the opening sightline, rear wall clearance and recovery.

## At the firing line

Move with **WASD**, look with the mouse and jump with **Space**. Hold **Left Shift** while moving forward on the ground to sprint. Hold **RMB** to aim. Aiming interrupts a sprint, which resumes if you keep holding forward and Shift when you release aim.

Keep **RMB** held while switching slots with **1** or **2**, or replacing a weapon at the wall with **F**. You automatically aim as soon as the new weapon is ready. Release **RMB** during the draw to stay at hip fire.

Tap **Left Shift** while aiming to switch shoulders. Releasing **RMB** returns the camera to the right shoulder, where the next aim starts. If you keep **Left Shift** held after a swap, release it and press it again to sprint.

Fire with **LMB** and cycle modes on the starting weapons with **B**. Press **R** to reload early. The range provides unlimited reserves and automatic reloads on empty. If you switch away during a reload and come back to an empty weapon, pressing **LMB** starts the reload again.

| Select | Weapon | Modes in order | Reload | Projectile |
| --- | --- | --- | --- | --- |
| **1** | Carbine | Auto, three-round burst, semi | 30 rounds in 1.35 s | One teal round at 700 m/s with 0.02 gravity scale and 0.0005 drag coefficient |
| **2** | Scattergun | Semi, auto | Six shells, 0.46 s per shell | Nine orange pellets at 400 m/s with a 3.25° half-angle and 0.2 gravity scale |

- The ten white-ringed plates sit at 10, 20 and 40 m. The two yellow-ringed plates move across the 30 m rails. A hit on a raised plate knocks it down for 1.6 s. Each knockdown scores once, even if multiple pellets land. Direct shots must hit the plate itself. Sprays and lingering effects can reach the whole target, including the stand.
- Turn left or right toward a **GROUP 15 M** board. Fire both weapons at the same point to compare their spread on the 25 cm grid. Carbine marks are mint, scattergun marks are orange. Both clear five seconds after the last impact. Each color starts a new set after 90 marks.
- **Shots** counts server-confirmed rounds, shells, canisters and continuous fire pulses. **Plates** counts successful knockdowns. A shell can knock down more than one plate.

## Equipment wall

Turn around at spawn and walk to the rack below **LIVE FIRE**. Choose **1** or **2** to hold the slot you want to replace. Stand within about 3 m of a bay, center it in the camera and press **F** when the bracket lights up. You receive a loaded weapon. The stowed weapon keeps its magazine, and other players keep their own loadouts.

The six middle weapons fit either slot. The left end restores the carbine to slot **1** and the right end restores the scattergun to slot **2**. **SWITCH SLOT** means you need the other slot. **EQUIPPED** keeps your current weapon and remaining ammo.

| Weapon | Capacity | Try it with LMB |
| --- | ---: | --- |
| Laser rifle | 60 | Hold to sweep a straight beam across raised plates. |
| Water gun | 60 | Hold to fire an arcing stream. Aim higher for more distance. |
| Flamethrower | 50 | Hold to spray a 14° half-angle cone out to 11.1 m. |
| Healing spray | 60 | Hold to raise a fallen plate early in an 18° half-angle cone out to 11.2 m. Repairs award no points. |
| Fire pool | 5 | Tap once near a stand. The pool starts at a 2.25 m radius and shrinks over 5 s. |
| Poison gas | 4 | Tap once near a stand. The cloud grows from a 1.7 m radius to about 3.3 m over 7 s. |

For a repair drill, take the flamethrower in **1** and healing spray in **2**. Knock down a 10 m plate, tap **2** and spray the stand before the plate resets. For an area drill, fire a canister at the floor near a 10 m plate and switch weapons. The effect keeps pulsing every 0.5 s and can knock the plate down again after it rises.

The **EquipmentWall** and **EquipmentWallDedicatedServer** tests under `GameplaySample.Range.Controls` hold **RMB** through a wall replacement, aim and fire all six wall weapons, then restore both starting slots. **Standalone** and **DedicatedServer** check the starting weapons' Aim grants, camera framing and both holding and releasing **RMB** during a switch. To run the range under both replication drivers, use `.\Tools\RunEquipmentTests.ps1 -Suite Range -Replication Both`.

## Reticle

Hold **RMB** to aim. Both weapons hide the reticle and its ammo display at rest. The carbine dot and scattergun ring turn red for an enemy, green for a friendly, white for ordinary scenery and orange for a blocked muzzle.

- **Carbine** keeps the four bars centered on the aim direction. The aqua quarter circle at the lower right shows the loaded fraction of the 30-round magazine. The track stays fixed as the arms expand. Hold **LMB** in auto to see the dot follow the projected next shot. After firing stops, it settles back to center on a clear sightline. The [two-pixel dead zone](../Plugins/CommonEquipmentComponents/Docs/API_AND_CONFIG.md#reticle-appearance-and-feedback) scales with view height.
- **Scattergun** uses a ring with gaps at the top, bottom, left and right. The center stays clear. Each aqua dot on the lower arc represents one loaded shell. Six dots mean a full tube. Firing removes one dot, regardless of the number of pellets. Reloading restores one dot per completed insert.

During automatic and manual reloads, an amber arrow sweeps clockwise around the center once per carbine magazine or scattergun shell. While aiming, the ammo arc or dots stay visible around it. At the hip, the ring appears on its own. Completing or interrupting the reload restores the current aiming or idle view. In either definition, open **Details > Equipment > Components > Equipment HUD > Reticle Style** to change **Show Reload Reticle** or **Reload Tint**.

The shooter sees a **white X** on a normal hit or a **larger gold X** on a critical hit. Both fade over 0.22 s, including during hip fire. A strike within 15 cm of the center of a raised plate counts as critical. Change **placed BP_Plate > Details > Range > Critical Radius** or set it to zero to disable critical hits. The radius is measured in the plane of the plate. Critical hits score the same as normal hits. Other operators give normal markers. Stands, lowered plates and pattern boards give no marker.

The range compares **BP_RangeOperator > Class Defaults > Range > Team** with the other operator or **placed BP_Plate > Details > Range > Team**. Operators default to **Operators**, plates to **Targets**. Equal teams are friendly. This setting affects identification only. The predicted hit determines the team color for both weapons.

- In **Equipment > ED_Carbine** or **ED_Scattergun > Details > Equipment > Components > Equipment HUD**, the **Reticle Widget Class** is **Equipment Reticle**. Under **Reticle Style**, **Visibility** is **Only When Aiming** and **Dot Mode** is **Predicted Shot**. The ring uses the prediction for target color and keeps the center clear. In **Player/BP_RangeHUD > Event Graph > Create Widget**, **Idle Reticle Widget Class** is unset.
- In **Equipment HUD > Reticle Style**, the carbine uses **Shape > Crosshair** and **Ammo Display > Lower Right Arc** with **Ammo Radius** 72. The scattergun uses **Split Ring** and **Bottom Dots** with **Ammo Radius** 58. **Ammo Tint** and **Shadow Tint** control the readout. Both weapons bind **Equipment HUD > Resource Id Tag** to `Equipment.Resource.Magazine`.
- Set **Equipment HUD > Hit Confirm Message** to the Gameplay Tag to listen for. Both weapons select `Message.Range.HitConfirmed`. Clear the tag to disable hit markers for that weapon. **Reticle Style > Hit Marker Duration** sets the fade in seconds.
- Both definitions use **Materials/MI_RangeReticle** for hit markers. It also draws the carbine crosshair. The widget draws the scattergun ring and both ammo displays. In **Details > Parameter Groups > 01 Shape**, **LineWidth** is 3 at 1200 px and **DotScale** is 1. **MinimumPixels** keeps the marks legible in small windows. Edit **02 Colors** for the palette and **03 Hit marker > HitColor**, **CriticalColor** and **CriticalScale** (1.3 by default) for confirmations. Assign a separate instance under **Reticle Style > Material** for a weapon-specific appearance.
- In **MI_RangeReticle > Details > Parameter Groups > 04 Shadow**, **ShadowOffsetX** and **ShadowDrop** default to 1.5 pixels right and down at a 1200 px view height. Use negative values for left or up. Set **ShadowOpacity** to zero to hide the shadow.

The server confirms terminal projectile hits through the shooter's `ClientConfirmHit` RPC. On that client the game queues an `FRangeHitMessage` with **Shooter** (Pawn object reference) and **Critical** (Boolean) on `Message.Range.HitConfirmed`. To use another channel, publish the same payload on that tag. The range pawn listens at `TG_PostUpdateWork` and filters by local shooter.

The project enables UE 5.9's experimental `AsyncMessageSystem`. The game module handles both team comparisons and message delivery through the [Equipment HUD interface](../Plugins/CommonEquipmentComponents/Docs/API_AND_CONFIG.md#reticle-appearance-and-feedback).

Run **GameplaySample.Range.Controls.Reticle** to check the mounted HUD, a bullseye, automatic fire and spread recovery, an outer-ring hit, the fade and a friendly operator. Add `-RangeReticleScreenshots` to a rendered automation run to capture the idle, aiming, critical, spread, normal hit and friendly states. **GameplaySample.Range.Controls.DedicatedServer** injects a terminal impact on the server and checks both clients' HUDs for shooter-only confirmation.

## Shoulder camera

The single-player start lines up with the 10 m bullseye. Hold **RMB** to move the camera 70 cm forward and 20 cm down along the boom's local axes. Most of the movement happens in the first 0.10 s, then the view settles by 0.30 s. Tap **Left Shift** to slide between shoulders in 0.30 s at a constant height and pitch. Release **RMB** to pull back and return to the right shoulder over 0.40 s.

| View | Max ground speed | Horizontal FOV at 16:9 | Unobstructed arm length |
| --- | ---: | ---: | ---: |
| Ready and normal movement | 480 cm/s | 72° | 230 cm |
| Sprint (Running View) | 680 cm/s | 78° | 230 cm |
| Aiming | 230 cm/s | 54° | 160 cm |

The camera follows movement and turning immediately. Sprint widens the lens over 0.16 s and takes the same time to return to the ready view. Mouse sensitivity follows the current FOV. The vertical field of view stays consistent across aspect ratios.

The server grants `URangeSprintAbility` at spawn. The owning client predicts activation. The ability's `State.Range.Sprinting` tag controls the speed increase on both peers and selects **Running View** locally.

All eight weapons grant `GA_Equipment_Aim` while slotted. Switching weapons ends the outgoing weapon's Aim ability. If **RMB** is still down when the new weapon is ready, the input binder starts a fresh press for that weapon. The active ability's `State.Aiming` tag sets movement speed on the owning client and server and drives the local shoulder camera and reticle. You can fire and reload while aiming.

The camera sits 35 cm to the right or 45 cm to the left to clear the stowed weapon. When you start aiming, stop aiming or switch shoulders, the camera samples the distance under the reticle once. It adjusts pitch for the drop and yaw for the sideways movement to keep the same spot in view. The correction is capped for objects closer than 5 m. You can still look around during the transition.

Other players can pass behind you without pushing the camera forward. At a rear wall the arm shortens along the sightline when space allows, then extends smoothly as the obstruction clears.

### Gameplay Cameras

The owning player activates the operator's **Gameplay Camera** component on possession. It runs `Camera/CA_RangeOperator` in standalone mode. The camera asset's **Single Camera Director** selects `Camera/CR_RangeShoulder`. The player camera manager still handles equipment recoil.

During world shutdown, `ARangeController` skips the switch back to the controller for remote players. This prevents a late `ClientSetViewTarget` call after Iris has stopped replicating the controller. The dedicated-server test checks for this switch during teardown.

In **CR_RangeShoulder > Camera Nodes**, **Root Node** connects to **Array**. Each **Children** pin takes a `UCameraNode` object reference. The rig evaluates the following children in order.

| Child | Node | Input and behavior |
| --- | --- | --- |
| 0 | Boom Arm | The `BoomOffset` getter feeds **Boom Offset** (`FVector3dCameraParameter`, cm). Leave **Input Slot** empty to use control rotation and **Boom Length Interpolator** empty for immediate follow. |
| 1 | Range Camera Collision Node | **Details > Collision > Probe Radius** is 12 cm. **Recovery Time** is 0.18 s. The node checks sideways clearance before sweeping back along the sightline. |
| 2 | Field Of View | The `FieldOfView` getter feeds **Field Of View** (`FFloatCameraParameter`, degrees). |
| 3 | Filmback | **Details > Filmback** uses a 36 × 20.25 mm sensor, **Constrain Aspect Ratio** off and **Override Aspect Ratio Axis Constraint** on with **Maintain Y-Axis FOV**. |

Both getters are exposed through the camera asset under their rig parameter names. `ARangeCharacter::UpdateRangeCamera` supplies the current player's offset and FOV each frame. Tune the three views on the operator's class defaults.

## Where to edit

Assets below are relative to `/Game/_Game/Range`. The gameplay classes live in [Source/GameplaySample/Private/Range](../Source/GameplaySample/Private/Range).

| Editor path | Setting |
| --- | --- |
| World Settings > GameMode > GameMode Override | `Player/BP_RangeGameMode` uses `BP_RangeOperator`, `RangeController` and `BP_RangeHUD`. |
| Meshes/SM_FloorSlab, SM_Summit and SM_EntryWall > Static Mesh Editor > Details > Nanite Settings | Keep **Enable Nanite Support** on. The decks, ridges and covered entrance can overflow the non-Nanite marking queue for Virtual Shadow Maps. Set **Generate Fallback Mesh** to **Enabled**, **Fallback Target** to **Percent Triangles** and **Fallback Triangle Percent** to **100** to preserve the original geometry for collision and fallback rendering. |
| Materials/M_RangeFinish > Material Editor > Details > Usage | Enable **Used with Nanite** on the parent so the range keeps its material instances in standalone play. |
| Player/BP_RangeOperator > Components > Torso, Arms, LeftLeg, RightLeg > Details > Static Mesh | `Meshes/SM_Operator`, `SM_OperatorArms` and the shared `SM_OperatorLeg` form a 160 cm figure from the soles to the top of the helmet. All components use unit scale. |
| Player/BP_RangeOperator > Components > LeftLeg or RightLeg > Details > Transform > Location | The left and right hip pivots are at **(0, −9.75, 3)** and **(0, 9.75, 3)** cm, respectively. Both are 83 cm above the soles. |
| Player/BP_RangeOperator > Components > Capsule Component > Details > Shape | **Capsule Half Height** is 80 cm. **Capsule Radius** remains 38 cm. |
| Player/BP_RangeOperator > Components > GameplayCamera > Details > Transform > Location | **Z** is 75 cm to keep the 10 m sightline. **Class Defaults > Details > Camera > Base Eye Height** is 67.15 cm at the visor. |
| Player/BP_RangeOperator > Components > GameplayCamera > Details > Camera | Set **Camera Asset** to `Camera/CA_RangeOperator` and enable **Run Standalone Camera System**. Under **Activation**, leave **Auto Activate** off and **Default Player** disabled. |
| Camera/CA_RangeOperator > Single Camera Director > Details > Common > Camera Rig | `Camera/CR_RangeShoulder` runs for all views. |
| Player/BP_RangeOperator > Class Defaults > Details > Range > Camera | Expand **Ready View**, **Running View** or **Aiming View** to set **Field Of View** and **Arm Length**. **Aim Drop** lowers the aiming view in cm. **Shoulder Offset** sets the right-side distance shared by all views. The left side adds 10 cm. |
| Player/BP_RangeOperator > Components > Equipment > Details > Equipment | **Slots > Slot Configs** declares the two slots. **Loadout > Default Loadout** equips the carbine on spawn. **Input > Input Routing Policy** selects `EIRP_Range`. |
| Equipment/EIRP_Range > Details > Equipment > Input > Rules | `ARangeCharacter::ConfigureInput` maps **RMB** to `Input.Equipment.Aim` with [Reacquire While Held](../Plugins/CommonEquipmentComponents/Docs/API_AND_CONFIG.md#holding-an-input-across-weapon-changes) enabled. Enable **Dispatch Held** on the Aim rule. Under **Targets**, set **Wielding Point Tag** to `Equipment.WieldingPoint.Hand` and **Equipment Action Tag** to `EquipmentAction.Aim`. |
| `Equipment/ED_*` > Details > Equipment > Components > Ability Set > Abilities | Set **Ability Class** to `GA_Equipment_Aim`, **Action Tag** to `EquipmentAction.Aim` and **Activation Policy** to **While Input Held**. Enable **Cancel On Remove**. Keep **Grant Policy** at **While Slotted**. |
| Equipment/GA_Equipment_Aim > Class Defaults | **Tags > Activation Owned Tags** contains `State.Aiming`. **Equipment > Ability > Require Equipment Ready** is enabled. **Advanced > Net Execution Policy** is **Local Predicted**. |
| Equipment/ED_Carbine > Details > Equipment > Components > Equipment Spread > Spread | **Aiming Tag** reads `State.Aiming`. The spread multiplier in `ESP_Carbine` stays at 1.0 while aiming, preserving the hip-fire spread angle. |
| Level Outliner > Equipment wall > Details > Range > Weapons | Eight equipment definition references run left to right. Match their order to `Meshes/SM_EquipmentWall`. The player selects a bay with the shoulder camera. The server checks the requested bay, sightline, distance, active instance and allowed slot before replacing it. |
| Equipment/GA_LaserRifle, GA_WaterGun, GA_Flamethrower or GA_HealingSpray > Class Defaults > Projectile > Beam > Beam Class | The beam classes are `ProjectileBeam`, `ProjectileWaterStream`, `BP_FlameJet` and `BP_HealingMist`, respectively. The water gun uses `Projectiles/P_WaterStream` for speed and gravity. |
| Equipment/BP_FlameJet or BP_HealingMist > Class Defaults > Projectile > Spray | **Spray Range** is in cm. **Half Angle Deg** sets the angle from the centerline. Keep **Projectile > Beam > Beam Width** at zero for the custom visuals. |
| Projectiles/P_FirePoolRound or P_PoisonGasRound > Config > Traits > Projectile Area Effect > Projectile > Area > Area Config | **Area Class** points to `FX/BP_RangePool` or `FX/BP_RangeGas`. **Settings** controls shape, radius, duration, pulse interval and end scale. **Native Visual** is off for both. |
| Equipment/ED_Carbine or ED_Scattergun > Details > Equipment > Components | Expand **Trigger Mode > Trigger > Supported Modes** or **Equipment Resource > Resource > Storage > Max Capacity**. Under **Equipment Resource > Resource > Refill**, clear **Auto Reload When Empty** for manual reloads only or edit **Reload Stages** to change timing. The projectile component holds **Config**, **Pellet Count** and **Pellet Spread Half Angle Deg**. |
| Equipment/GA_RangeFire > Class Defaults > Equipment | **Payment > Trigger Resource Id Tag** and **Trigger > Trigger Lock Resource Id Tag** use `Equipment.Resource.Magazine`. **GA_RangeReload > Class Defaults > Equipment > Reload > Reload Resource Id Tag** uses the same tag. |
| Projectiles/P_CarbineRound or P_ScattergunRound > Config > Traits | **Projectile Core > Core Config** sets speed and sweep radius. **Projectile FX** uses an instanced static mesh for the body. The scattergun also uses **Projectile Ballistics**. |
| Project Settings > Game > Projectile Net Config Registry > Projectile > Net > Registered Configs | Keep the two starting rounds in their original order. The wall temporarily appends the two canister configs in bay order on each peer. The last range world to close removes the entries the wall added. |
| Level Outliner > 03 Plates > placed BP_Plate > Details > Range | **Travel** is the half-width in cm. Zero fixes the plate in place. **Period** is in seconds and **Phase** is a fraction of a cycle. |
| Targets/BP_PatternBoard > Components > CarbineMarks or ScattergunMarks > Details > Materials > Element 0 | Changes mark color. The two non-colliding instance components reuse `SM_Tracer` flattened against the hit surface. |

## Recoil

Each starting weapon uses the same recoil profile whether you aim or fire from the hip. Each successful shot kicks the camera once, including a nine-pellet shell. Moving the mouse against the kick reduces the remaining automatic return. The arm animation moves the weapon separately.

### Match Recoil Preview to the range

Open the profile under `/Game/_Game/Range/Equipment`. Set **Shots** and **Fire Rate (RPM)** for the selected trigger mode. The preview starts at **700 RPM** and does not read the weapon's trigger settings. Use **Mean** to remove random variation and **Distance (m)** of **15** for the pattern boards. Compare the camera path in **Play Sequence** with the view while aiming and firing with the mouse still. The preview marks aim just before each kick and excludes pellet spread.

| Profile | Auto | Burst | Semi | Pattern reset gap |
| --- | --- | --- | --- | --- |
| `ERP_Carbine` | 30 shots at **700 RPM** (default mode) | 3 shots at 780 RPM | Up to 420 RPM | 400 ms |
| `ERP_Scattergun` | 6 shells at **300 RPM** | — | Up to 180 RPM (default mode) | 600 ms |

**Carbine.** In auto, shots arrive about 86 ms apart. Pitch takes 85 ms to peak and waits another 25 ms before returning, so there’s no time for automatic return between shots. In a three-round burst, shots arrive about 77 ms apart, so the kicks overlap.

Compare **30 shots at 700 RPM** with **30 at 420 RPM** in **Mean**. At the semi-auto limit, the 143 ms between shots leaves about 33 ms for pitch to recover. With no mouse input, pitch peaks near 5.00° in auto and 2.26° in semi. Both settle about 2.25° above the starting aim.

**Scattergun.** Compare **6 shots at 300 RPM** in auto with **6 at 180 RPM** in semi. Both keep the gaps below 600 ms, so shells 2 and 6 kick about 2.07° upward in **Mean**, compared with 1.26° for the others. Pause for at least 600 ms to restart the pattern.

In auto, the next shell arrives after 200 ms, while the camera is still returning from the rightward kick. At the semi-auto limit, the 333 ms gap lets both axes finish their automatic return. Because yaw returns only 40.5% of each kick, the camera still drifts right in both modes.

### Profile settings

| Axis | Kick per shot | Time to peak | Automatic return | Return speed |
| --- | --- | --- | --- | --- |
| Carbine pitch | 0.885° on shot 1, 0.363° on shot 2, then about 0.13–0.14° | 85 ms | 85% for shots 1–3, tapering to 0% at shot 32 | 10°/s |
| Carbine yaw | 0.086° ± 0.078° right | 78 ms | 100% on shot 1, 83% on shot 2, then 66% | 6.65°/s |
| Scattergun pitch | 1.26° ± 0.04°, multiplied by 1.64 on shots 2 and 6 | 100 ms | 15% normally, 48% on shots 2 and 6 | 7.65°/s |
| Scattergun yaw | 1.95° ± 0.08° right | 67 ms | 40.5% | 5.25°/s |

The table counts shots from 1. Curve keys start at 0. Each axis waits **25 ms** on the carbine or **17 ms** on the scattergun after reaching its peak. A new shot restarts that wait and keeps any outstanding return. A pattern reset restarts the curve index and preserves the current aim.

- In `ED_Carbine` or `ED_Scattergun`, open **Details > Equipment > Components > Equipment Recoil > Recoil > Profile** for the assignment and **Trigger Mode > Trigger > Supported Modes** for fire rates.
- In the profile, open **Details > Recoil > Pitch** or **Yaw**. **Pattern > Strength By Shot** scales the kick. **Recovery > Recovery Ratio By Shot** sets how much of each kick can return. An empty curve uses **Recovery Ratio**, as on scattergun yaw. **Recoil > Timing** holds **Recovery Delay** and **Pattern Reset Delay**.

## Projectile tracers

Each carbine round and scattergun pellet leaves a brief gold streak. GameplayMassProjectile starts one shared `NS_RangeTracers` system per world when either weapon first writes a trail segment. No Niagara actor needs to be placed in the level.

Open **Projectiles > P_CarbineRound** or **P_ScattergunRound**, then **Details > Entity Config > Config > Traits > Projectile FX > Projectile > FX**. **Trail NDC** points to `FX/NDC_RangeTracers` and **Trail NDC System** points to `FX/NS_RangeTracers`. Clear both fields to turn off that weapon's streaks while keeping its mesh and impacts. **Trail Points Per Frame Max** is 1 because a single sprite spans the whole segment, including the last step to a hit.

In **FX/NS_RangeTracers > User Parameters > Events** (Data Channel Read), **Channel** selects `NDC_RangeTracers`. **Auto Link to Spawning NDC** and **Read Current Frame** are off. The system reads the previous frame to include late writes.

In **NS_RangeTracers > RangeTracers** the CPU emitter uses the same additive `M_RangeGlow` material as the muzzle flash.

- **Emitter Update > NM_CountRangeTracers** passes **Num** (Integer) through **OnePerSegment** to **Emitter.RangeSpawn** (Spawn Info).
- **Particle Spawn > NM_InitRangeTracer** connects **SegmentIndex > Row** to **Read > Index** (Integer). **PrevLocation** and **Location** (Position) feed **TracerSegment > StartWS** and **EndWS**. **Success** (Boolean) feeds **ValidRead**. The channel also carries **TrailId** (Integer) and **Age** (Float). Each row has both endpoints, so the graph needs no history per projectile.
- In the **TracerSegment** Custom HLSL node, **Midpoint** (Position) sets **Particles.Position** and **Direction** (Vector) sets **Particles.Velocity** for the **Velocity Aligned** sprite renderer. Adjust **Extent** (Vector2D, width of 1.8 cm and segment length), **Tint** (Linear Color) and **Duration** (Float, 0.045 s) here.
- **Particle Update > Particle State** handles lifetime. **NM_FadeRangeTracer > FadeTracer** uses **Particles.NormalizedAge** (Float) to fade **Particles.Color** (Linear Color) in place.

## Muzzle flash and impacts

Both effects use `FX/NDC_RangeBursts`. In **Details > Data Channel**, the channel type is **Gameplay Burst** and **Default System To Spawn** is `NS_RangeBursts`. Niagara groups nearby events into 25 m cells. Each active cell shares a CPU emitter. **User Parameters > Events** in the system is a **Data Channel Read** interface with **Auto Link to Spawning NDC** on. It reads the previous frame so late projectile writes reach the renderer.

| Channel field | Type | Muzzle flash | Projectile impact |
| --- | --- | --- | --- |
| `Location` | Position | Resolved shot origin | Contact point |
| `Normal` | Vector | Shot direction | Surface normal |
| `SurfaceVariant` | Integer | −1 | Surface index from 0 to 255 |
| `Scale` | Float | Carbine 1.0, scattergun 1.36 | Carbine 1.0, pellet 0.64 |
| `bAuthoritative` | Boolean | False for local cosmetic writes | Supplied by the projectile system |

**Equipment > GA_RangeFire > Event Graph** sends one flash per successful launch. Dry fire skips this event. The scattergun sends one flash for the whole shell.

- **Event Execute Trigger > Then** (Exec) runs **Is Locally Controlled**. **True** (Exec) runs **Make Instanced Struct**, then **Write To Niagara Data Channel** with **Visible to Niagara CPU** enabled.
- **Params** (Equipment Trigger Params) feeds **Break Equipment Trigger Params**. Its **Shot** feeds **Break Equipment Shot Solution**. **Origin** and **Direction** (Vectors) feed **Location** and **Normal**. **Origin** also feeds **Make NDC Access Context Gameplay Burst > Location** with **Override Location** (Boolean) enabled. Its output goes through **Make Instanced Struct > Value**, then **Make NDC Access Context Inst > Access Context** to the writer.
- **Instance** (Equipment Instance object reference) feeds **Get Slot Tag**. **Matches Tag** checks `Equipment.Slot.Secondary` with **Exact Match** enabled. Its Boolean selects the **Scale** with **Select Float**.

For impacts, open **Projectiles > P_CarbineRound** or **P_ScattergunRound > Config > Traits > Projectile FX > Projectile > FX**. **Impact NDC** selects the channel and **Impact Scale** sizes each contact. The existing ISM flying bodies and pattern-board marks are independent of these bursts.

In **NS_RangeBursts > RangeBursts**, **Emitter Update > NM_CountRangeBursts** converts the channel's **Num** (Integer) to **Emitter.RangeSpawn** (Spawn Info). **Particle Spawn > NM_InitRangeBurst** uses **Read > Index** (Integer) to fetch one row per eight sprites. The **FlashAndSparks** Custom HLSL node sets the core, halo and six streaks. If changing the count, update both the spawn multiplier and **RangeEventIndex**. **Particle Update > Particle State** handles lifetime and **NM_FadeRangeBurst** moves and fades the sprites. **Sprite Renderer > Alignment** is **Velocity Aligned**.

**FX > M_RangeGlow > Material Graph** uses **Particle Color > RGB** (float3) for **Emissive Color**. **Texture Coordinate** (float2) flows through **Subtract** (0.5), **Dot Product** with itself, **Multiply** (4), **OneMinus** and **Saturate**. Two **Multiply** nodes square this mask and apply **Particle Color > A** (float) to **Opacity**. The material is unlit and additive.

## Weapon sounds

The seven mono one-shots in `Audio` are procedural MetaSound Sources. Both weapons play them locally in 2D. In **Equipment > ED_Carbine** or **ED_Scattergun**, open **Details > Equipment > Components > Equipment sound > Sound > Entries**. Each gameplay tag maps to an Equipment Sound Entry with a Sound Base object reference and **Spatial** off.

| Equipment stage | MetaSound |
| --- | --- |
| `Equipment.Stage.TriggerPressed` | `MS_Trigger` plays a short mechanical click. |
| `Equipment.Stage.ShotFired` | `MS_CarbineShot` or `MS_ScattergunShot` plays once per shot, including automatic and burst fire. |
| `Equipment.Stage.DryTrigger` | `MS_DryTrigger` adds a second, hollow clack. |

**Equipment > GA_RangeReload > Event Graph** routes `On Reload Started`, `On Reload Stage Completed` and `On Reload Completed` to `MS_ReloadOpen`, `MS_ReloadInsert` and `MS_ReloadClose` respectively. The stage event follows each magazine or shell insert. Only successful completion plays the closing sound.

Each event's **Then** (Exec) runs **Is Locally Controlled**. Its **True** output (Exec) drives **Play Sound 2D > Execute** (Exec). The matching MetaSound is assigned to **Sound** (Sound Base object reference) with **Is UI Sound** (Boolean) off.

To change the level of a whole cue, open its MetaSound and choose **Source > Details > Sound > Volume** (Float, linear multiplier). The trigger and reload cues are shared by both weapons.

To change the timbre, edit the graph. **Noise** feeds **State Variable Filter** (Audio). **Random (Float) > Value** varies **Cutoff Frequency** (Float). **AD Envelope (Audio) > Out Envelope** gates each layer through **Multiply (Audio)**. Adjust **Attack Time** and **Decay Time** (Time), or the mono mixer's **Gain** pins (Float). The two shot graphs also use **Sine > Modulation** (Audio) for the low impact. The longest envelope's **On Done** drives **On Finished** (Trigger).

## Blueprint and material graphs

**Equipment/GA_Equipment_Aim > Gameplay Ability Graph** connects **Event ActivateAbility → CommitAbility → Branch** (Exec). **Return Value** feeds **Condition** (Boolean). **True** runs **Wait Input Release** with **Test Already Released** (Boolean) enabled. **On Release** runs **End Ability** (Exec). **False** runs **CancelAbility** (Exec).

**Player/BP_RangeHUD > Event Graph > Draw Text > Text** (String) contains the three control hints, including the wall location and **F** binding. The key itself is bound on **Started** in `ARangeCharacter::SetupPlayerInputComponent`.

**Equipment/BP_FlameJet** and **BP_HealingMist > Event Graph** connect **Event Spray Updated → Clear Instances → For Each Loop → Add Instance** (Exec). **Tips** (Vector array) feeds **Array**. **Get Actor Location** and **Array Element** (Vectors) feed **Find Look at Rotation** and **Distance (Vector)**. The Rotator and the distance converted to a uniform Vector feed **Make Transform > Rotation** and **Scale**. Connect **Return Value** (Transform) to **Instance Transform** with **World Space** off. **SprayRays** (Instanced Static Mesh Component object reference) is the target for both instance operations. Each spoke ends at its own clipped tip.

**FX/BP_RangePool** and **BP_RangeGas > Event Graph** connect **Event Area Updated → Set World Scale 3D** (Exec). **Half Extent** (Vector) feeds **New Scale** (Vector). **Volume** (Static Mesh Component object reference) feeds **Target**. The mesh follows the area actor and scales with each scan's footprint. In **Materials/M_RangePool**, **M_RangeGas**, **M_RangeFlameJet** and **M_RangeHealingMist**, the **Custom** node reads UV channels 0 and 1 and **Time**. The spray shaders also use **PerInstanceRandom**. RGB drives **Emissive Color** and alpha goes through **Depth Fade** to **Opacity**.

**Player/BP_RangeHUD > Event Graph** runs **Event BeginPlay → Create Widget → Set ReticleSlot → Add to Player Screen** (Exec). **Class** is **Equipment HUD Slot**. **Get Owning Player Controller** feeds **Owning Player** (Player Controller object reference). **Return Value** feeds **ReticleSlot** (Equipment HUD Slot object reference), whose output feeds **Target**. **Event EndPlay → Remove from Parent** takes **Get ReticleSlot** as **Target**. The slot fills the player's view and mounts the equipped weapon's [native reticle](../Plugins/CommonEquipmentComponents/Docs/API_AND_CONFIG.md#spread-and-reticle).

`Event Receive Draw HUD` takes `SizeX` and `SizeY` (Integer). `Get Owning Pawn` returns a Pawn object reference wired to `Cast To RangeCharacter > Object`. The successful execution pin and the RangeCharacter reference feed `Read Range State`. Two `Sequence` nodes split execution into totals, controls and the active magazine.

- `Weapon` and `Mode` are Strings. `Rounds`, `Capacity`, `Shots` and `Plates` are Integers. `Build String (Integer)` formats counts for `Draw Text > Text` (String).
- `Reloading` (Boolean) drives `Select Float` between `Reload Progress` (Float) and the ammunition fraction from `Safe Divide`. `Select Color` supplies a Linear Color to `Draw Rect > Rect Color`. The legacy `Confirmed Hit` Boolean remains available to other callers.
- `Draw Rect` takes Float pins for `Screen X`, `Screen Y`, `Screen W` and `Screen H`. `Draw Text` uses Float coordinates and `Scale`, plus a Linear Color for `Text Color`. A clamped minimum of the two viewport scale factors keeps the layout proportional.

**Materials/M_RangeFinish > Material Graph** connects `Paint` (Vector Parameter, RGB float3) to **Base Color** and `Multiply > A`. `Light` (Scalar Parameter, float) feeds `Multiply > B`. The float3 product feeds **Emissive Color**. A `Constant` of 0.57 feeds **Roughness**. The mesh colors are material instances of this master.

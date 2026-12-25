#include "EquipmentGameplayTags.h"

namespace EquipmentTags
{
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(WieldingPoint, "Equipment.WieldingPoint", "Root tag for equipment wielding points.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(HolsterPoint, "Equipment.HolsterPoint", "Root tag for equipment holster and stow points.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Slot, "Equipment.Slot", "Root tag for pawn equipment loadout slots.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(AttachSlot, "AttachSlot", "Root tag for equipment attachment slots.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Part, "Equipment.Part", "Root tag for attachment part classification tags.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Resource, "Equipment.Resource", "Root tag for per-item equipment resource pool IDs.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Muzzle, "Equipment.Muzzle", "Root tag for authored muzzle channels.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Event, "Equipment.Event", "Root tag for equipment event bus tags.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Telemetry, "Equipment.Telemetry", "Root tag for equipment telemetry tags.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(ReloadStage, "Equipment.ReloadStage", "Root tag for equipment reload stage identifiers.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Interaction_Reload, "Equipment.Interaction.Reload", "Root tag for interactive reload actions.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(ReloadObject, "Equipment.ReloadObject", "Root tag for tracked physical reload object types.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Stat, "Equipment.Stat", "Root tag for equipment stat modifier tags.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Action, "EquipmentAction", "Root tag for logical equipment action tags.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Input, "Input", "Root tag for physical input tags routed into the equipment manager.");

	UE_DEFINE_GAMEPLAY_TAG(Stage, "Equipment.Stage");
	UE_DEFINE_GAMEPLAY_TAG(Stage_Slotted, "Equipment.Stage.Slotted");
	UE_DEFINE_GAMEPLAY_TAG(Stage_Equipped, "Equipment.Stage.Equipped");
	UE_DEFINE_GAMEPLAY_TAG(Stage_PrepareTrigger, "Equipment.Stage.PrepareTrigger");
	UE_DEFINE_GAMEPLAY_TAG(Stage_TriggerPressed, "Equipment.Stage.TriggerPressed");
	UE_DEFINE_GAMEPLAY_TAG(Stage_DryTrigger, "Equipment.Stage.DryTrigger");
	UE_DEFINE_GAMEPLAY_TAG(Stage_ShotFired, "Equipment.Stage.ShotFired");
	UE_DEFINE_GAMEPLAY_TAG(Stage_Unequipped, "Equipment.Stage.Unequipped");
	UE_DEFINE_GAMEPLAY_TAG(Stage_Unslotted, "Equipment.Stage.Unslotted");
	UE_DEFINE_GAMEPLAY_TAG(Signal_Sound, "Equipment.Sound");

	UE_DEFINE_GAMEPLAY_TAG(Event_Reload_StageSkipped, "Equipment.Event.Reload.StageSkipped");
	UE_DEFINE_GAMEPLAY_TAG(Interaction_Reload_InsertShell, "Equipment.Interaction.Reload.InsertShell");
	UE_DEFINE_GAMEPLAY_TAG(Interaction_Reload_Finish, "Equipment.Interaction.Reload.Finish");
	UE_DEFINE_GAMEPLAY_TAG(Interaction_Reload_EjectMagazine, "Equipment.Interaction.Reload.EjectMagazine");
	UE_DEFINE_GAMEPLAY_TAG(Interaction_Reload_SeatMagazine, "Equipment.Interaction.Reload.SeatMagazine");
	UE_DEFINE_GAMEPLAY_TAG(Interaction_Reload_RackBolt, "Equipment.Interaction.Reload.RackBolt");
	UE_DEFINE_GAMEPLAY_TAG(Interaction_Reload_Cancel, "Equipment.Interaction.Reload.Cancel");
	UE_DEFINE_GAMEPLAY_TAG(Event_Reload_Started, "Equipment.Event.Reload.Started");
	UE_DEFINE_GAMEPLAY_TAG(Event_Reload_StageEntered, "Equipment.Event.Reload.StageEntered");
	UE_DEFINE_GAMEPLAY_TAG(Event_Reload_StageCompleted, "Equipment.Event.Reload.StageCompleted");
	UE_DEFINE_GAMEPLAY_TAG(Event_Reload_Completed, "Equipment.Event.Reload.Completed");
	UE_DEFINE_GAMEPLAY_TAG(Event_Reload_Interrupted, "Equipment.Event.Reload.Interrupted");
	UE_DEFINE_GAMEPLAY_TAG(Event_Reload_StateSync, "Equipment.Event.Reload.StateSync");
	UE_DEFINE_GAMEPLAY_TAG(ReloadStage_Default, "Equipment.ReloadStage.Default");
	UE_DEFINE_GAMEPLAY_TAG(ReloadStage_MagOut, "Equipment.ReloadStage.MagOut");
	UE_DEFINE_GAMEPLAY_TAG(ReloadStage_MagIn, "Equipment.ReloadStage.MagIn");
	UE_DEFINE_GAMEPLAY_TAG(ReloadStage_Chamber, "Equipment.ReloadStage.Chamber");

	UE_DEFINE_GAMEPLAY_TAG(Stat_TriggerRate, "Equipment.Stat.TriggerRate");
	UE_DEFINE_GAMEPLAY_TAG(Stat_ChargeRate, "Equipment.Stat.ChargeRate");
	UE_DEFINE_GAMEPLAY_TAG(Stat_EquipDuration, "Equipment.Stat.EquipDuration");
	UE_DEFINE_GAMEPLAY_TAG(Stat_UnequipDuration, "Equipment.Stat.UnequipDuration");
	UE_DEFINE_GAMEPLAY_TAG(Stat_ReloadDuration, "Equipment.Stat.ReloadDuration");
	UE_DEFINE_GAMEPLAY_TAG(Stat_Spread_Base, "Equipment.Stat.Spread.Base");
	UE_DEFINE_GAMEPLAY_TAG(Stat_Spread_Max, "Equipment.Stat.Spread.Max");
	UE_DEFINE_GAMEPLAY_TAG(Stat_Spread_ADS, "Equipment.Stat.Spread.ADS");
	UE_DEFINE_GAMEPLAY_TAG(Stat_Recoil_Vertical, "Equipment.Stat.Recoil.Vertical");
	UE_DEFINE_GAMEPLAY_TAG(Stat_Recoil_Horizontal, "Equipment.Stat.Recoil.Horizontal");
	UE_DEFINE_GAMEPLAY_TAG(Stat_Projectile_Speed, "Equipment.Stat.Projectile.Speed");
	UE_DEFINE_GAMEPLAY_TAG(Stat_Projectile_Damage, "Equipment.Stat.Projectile.Damage");
	UE_DEFINE_GAMEPLAY_TAG(AttachSlot_Barrel, "AttachSlot.Barrel");
	UE_DEFINE_GAMEPLAY_TAG(AttachSlot_Muzzle, "AttachSlot.Muzzle");
	UE_DEFINE_GAMEPLAY_TAG(AttachSlot_Optic, "AttachSlot.Optic");
	UE_DEFINE_GAMEPLAY_TAG(AttachSlot_Underbarrel, "AttachSlot.Underbarrel");
	UE_DEFINE_GAMEPLAY_TAG(AttachSlot_ReceiverMod, "AttachSlot.ReceiverMod");
	UE_DEFINE_GAMEPLAY_TAG(AttachSlot_Magazine, "AttachSlot.Magazine");
	UE_DEFINE_GAMEPLAY_TAG(AttachSlot_Stock, "AttachSlot.Stock");

	UE_DEFINE_GAMEPLAY_TAG_COMMENT(RemoveReason_Dropped, TEXT("Equipment.RemoveReason.Dropped"), "Equipment was dropped from the pawn.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(RemoveReason_ReturnedToInventory, TEXT("Equipment.RemoveReason.ReturnedToInventory"), "Equipment was returned to an inventory.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(RemoveReason_Consumed, TEXT("Equipment.RemoveReason.Consumed"), "Equipment was consumed.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(RemoveReason_Replaced, TEXT("Equipment.RemoveReason.Replaced"), "Equipment was replaced by another item in the same slot.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(RemoveReason_OwnerDestroyed, TEXT("Equipment.RemoveReason.OwnerDestroyed"), "Equipment was torn down because the owning pawn ended play.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(RemoveReason_LoadoutReset, TEXT("Equipment.RemoveReason.LoadoutReset"), "Equipment was removed due to a loadout reset.");

	UE_DEFINE_GAMEPLAY_TAG_COMMENT(RejectReason_InvalidSlot, TEXT("Equipment.RejectReason.InvalidSlot"), "Requested slot does not exist on manager.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(RejectReason_EmptySlot, TEXT("Equipment.RejectReason.EmptySlot"), "Requested slot is empty.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(RejectReason_NotWieldable, TEXT("Equipment.RejectReason.NotWieldable"), "Equipment definition is not wieldable.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(RejectReason_NoAvailablePoint, TEXT("Equipment.RejectReason.NoAvailablePoint"), "No allowed wielding point is available.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(RejectReason_InvalidPoint, TEXT("Equipment.RejectReason.InvalidPoint"), "Requested wielding point is invalid for this equipment.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(RejectReason_RateLimited, TEXT("Equipment.RejectReason.RateLimited"), "Request rejected by server rate limiter.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(RejectReason_InvalidInstance, TEXT("Equipment.RejectReason.InvalidInstance"), "Target equipment instance is invalid or not owned by manager.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(RejectReason_InvalidMode, TEXT("Equipment.RejectReason.InvalidMode"), "Requested trigger mode index is invalid.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(RejectReason_Blocked, TEXT("Equipment.RejectReason.Blocked"), "Operation blocked by gameplay listener or veto.");

	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Action_CycleTriggerMode, TEXT("EquipmentAction.CycleTriggerMode"), "Core action tag handled by UEquipmentGlobalSystem_TriggerMode.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Action_Reload, TEXT("EquipmentAction.Reload"), "Core action tag for equipment reload abilities.");
} // namespace EquipmentTags

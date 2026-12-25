#include "Debug/GameplayDebuggerCategory_Equipment.h"

#if WITH_GAMEPLAY_DEBUGGER

#include "Components/SceneComponent.h"
#include "Debug/EquipmentDebugTypes.h"
#include "DrawDebugHelpers.h"
#include "Engine/World.h"
#include "EquipmentComponent.h"
#include "EquipmentGlobalSystem.h"
#include "EquipmentDefinition.h"
#include "EquipmentInputTypes.h"
#include "EquipmentInstance.h"
#include "EquipmentLoadoutTypes.h"
#include "EquipmentManagerComponent.h"
#include "EquipmentSlotTypes.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"

namespace UE::Equipment::Debug::Private
{
	[[nodiscard]] static FString ActivationStateToString(const EEquipmentSlotActivation State)
	{
		switch (State)
		{
			case EEquipmentSlotActivation::Empty:       return TEXT("Empty");
			case EEquipmentSlotActivation::Slotted:     return TEXT("Slotted");
			case EEquipmentSlotActivation::Equipping:   return TEXT("Equipping");
			case EEquipmentSlotActivation::Equipped:    return TEXT("Equipped");
			case EEquipmentSlotActivation::Unequipping: return TEXT("Unequipping");
			default:                                    return TEXT("Unknown");
		}
	}

	[[nodiscard]] static const TCHAR* ActivationStateToColor(const EEquipmentSlotActivation State)
	{
		switch (State)
		{
			case EEquipmentSlotActivation::Empty:       return TEXT("{grey}");
			case EEquipmentSlotActivation::Slotted:     return TEXT("{white}");
			case EEquipmentSlotActivation::Equipping:   return TEXT("{yellow}");
			case EEquipmentSlotActivation::Unequipping: return TEXT("{yellow}");
			case EEquipmentSlotActivation::Equipped:    return TEXT("{green}");
			default:                                    return TEXT("{white}");
		}
	}

	[[nodiscard]] static FString ReadinessStateToMissingString(const EEquipmentReadinessState State)
	{
		switch (State)
		{
			case EEquipmentReadinessState::WaitingForInstance:   return TEXT("Instance");
			case EEquipmentReadinessState::WaitingForDefinition: return TEXT("Definition");
			case EEquipmentReadinessState::DefinitionLoadFailed: return TEXT("Definition (Load Failed)");
			case EEquipmentReadinessState::WaitingForStates:     return TEXT("States");
			default:                                             return TEXT("Ready");
		}
	}

	[[nodiscard]] static FString NetRoleToString(const ENetRole Role)
	{
		switch (Role)
		{
			case ROLE_None:            return TEXT("None");
			case ROLE_SimulatedProxy:  return TEXT("SimProxy");
			case ROLE_AutonomousProxy: return TEXT("AutoProxy");
			case ROLE_Authority:       return TEXT("Authority");
			default:                   return TEXT("Unknown");
		}
	}

	[[nodiscard]] static FString BuildProgressBar(const float Ratio)
	{
		constexpr int32 Width = 10;
		const int32 Filled = FMath::Clamp(FMath::RoundToInt(Ratio * Width), 0, Width);
		FString Bar;
		Bar.Reserve(Width);
		for (int32 i = 0; i < Width; ++i)
		{
			Bar.AppendChar(i < Filled ? TEXT('#') : TEXT('-'));
		}
		return Bar;
	}

	[[nodiscard]] static FString TruncateComponentInfo(const FString& Input, const int32 MaxChars)
	{
		if (MaxChars > 0 && Input.Len() > MaxChars)
		{
			return Input.Left(MaxChars) + TEXT("{grey}…");
		}
		return Input;
	}
} // namespace UE::Equipment::Debug::Private

void FEquipmentComponentDebugData::Serialize(FArchive& Ar)
{
	Ar << ComponentIndex;
	Ar << ComponentStructName;
	Ar << GlobalSystemClassName;
	Ar << GlobalSystemPriority;
	Ar << bHasGlobalSystem;
	Ar << bRequiresGlobalSystem;
	Ar << RepStateTypeName;
	Ar << LocalStateTypeName;
	Ar << ComponentInfo;
}

void FEquipmentSlotDebugData::Serialize(FArchive& Ar)
{
	Ar << SlotTag;
	uint8 ActVal = static_cast<uint8>(ActivationState);
	Ar << ActVal;
	if (Ar.IsLoading())
	{
		ActivationState = static_cast<EEquipmentSlotActivation>(ActVal);
	}
	Ar << bHasInstance;
	Ar << bReadinessGateOpen;
	uint8 ReadyVal = static_cast<uint8>(ReadinessState);
	Ar << ReadyVal;
	if (Ar.IsLoading())
	{
		ReadinessState = static_cast<EEquipmentReadinessState>(ReadyVal);
	}
	Ar << DefinitionName;
	Ar << DefinitionPrimaryAssetId;
	Ar << InstanceName;
	Ar << ActiveWieldingPoint;
	Ar << HolsterPoint;
	Ar << AdditionalOccupiedPoints;
	Ar << TransitionElapsed;
	Ar << TransitionDuration;
	Ar << bReadyForUse;
	Ar << PrimaryVisualActorName;
	Ar << SourceObjectName;
	Ar << PredictedRequestId;

	int32 NumComps = Components.Num();
	Ar << NumComps;
	if (Ar.IsLoading())
	{
		Components.SetNum(NumComps);
	}
	for (int32 Idx = 0; Idx < NumComps; ++Idx)
	{
		Components[Idx].Serialize(Ar);
	}
}

void FEquipmentDebugRepData::Serialize(FArchive& Ar)
{
	Ar << bHasManager;
	Ar << MissingManagerActorName;
	Ar << HeaderLines;
	Ar << bShowComponentDetails;
	Ar << SlotFilterIndex;
	Ar << TotalConfiguredSlots;

	int32 NumSlots = Slots.Num();
	Ar << NumSlots;
	if (Ar.IsLoading())
	{
		Slots.SetNum(NumSlots);
	}
	for (int32 Idx = 0; Idx < NumSlots; ++Idx)
	{
		Slots[Idx].Serialize(Ar);
	}
}

FGameplayDebuggerCategory_Equipment::FGameplayDebuggerCategory_Equipment()
{
	bShowOnlyWithDebugActor = true;
	CollectDataInterval = 0.1f;

	SetDataPackReplication<FEquipmentDebugRepData>(&DataPack);

	const FGameplayDebuggerInputHandlerConfig DetailsConfig(
		TEXT("ToggleComponentDetails"), FName(TEXT("D")), FGameplayDebuggerInputModifier::Shift);
	const FGameplayDebuggerInputHandlerConfig LocalViewConfig(
		TEXT("ToggleLocalView"), FName(TEXT("L")), FGameplayDebuggerInputModifier::Shift);
	const FGameplayDebuggerInputHandlerConfig SlotFilterConfig(
		TEXT("CycleSlotFilter"), FName(TEXT("S")), FGameplayDebuggerInputModifier::Shift);
	const FGameplayDebuggerInputHandlerConfig AttachTargetsConfig(
		TEXT("ToggleAttachTargets"), FName(TEXT("A")), FGameplayDebuggerInputModifier::Shift);

	BindKeyPress(DetailsConfig, this, &FGameplayDebuggerCategory_Equipment::OnToggleComponentDetails, EGameplayDebuggerInputMode::Replicated);
	BindKeyPress(LocalViewConfig, this, &FGameplayDebuggerCategory_Equipment::OnToggleLocalView, EGameplayDebuggerInputMode::Local);
	BindKeyPress(SlotFilterConfig, this, &FGameplayDebuggerCategory_Equipment::OnCycleSlotFilter, EGameplayDebuggerInputMode::Replicated);
	BindKeyPress(AttachTargetsConfig, this, &FGameplayDebuggerCategory_Equipment::OnToggleAttachTargets, EGameplayDebuggerInputMode::Local);
}

TSharedRef<FGameplayDebuggerCategory> FGameplayDebuggerCategory_Equipment::MakeInstance()
{
	return MakeShareable(new FGameplayDebuggerCategory_Equipment());
}

void FGameplayDebuggerCategory_Equipment::OnToggleComponentDetails()
{
	bShowComponentDetails = !bShowComponentDetails;
	ForceImmediateCollect();
}

void FGameplayDebuggerCategory_Equipment::OnToggleLocalView()
{
	bShowLocalView = !bShowLocalView;
}

void FGameplayDebuggerCategory_Equipment::OnCycleSlotFilter()
{
	const int32 TotalSlots = DataPack.TotalConfiguredSlots;
	if (TotalSlots <= 0)
	{
		SlotFilterIndex = INDEX_NONE;
		return;
	}

	if (SlotFilterIndex == INDEX_NONE)
	{
		SlotFilterIndex = 0;
	}
	else if (SlotFilterIndex + 1 < TotalSlots)
	{
		++SlotFilterIndex;
	}
	else
	{
		SlotFilterIndex = INDEX_NONE;
	}

	ForceImmediateCollect();
}

void FGameplayDebuggerCategory_Equipment::OnToggleAttachTargets()
{
	bShowAttachTargets = !bShowAttachTargets;
}

void FGameplayDebuggerCategory_Equipment::CollectData(APlayerController* OwnerPC, AActor* DebugActor)
{
	const UEquipmentManagerComponent* Manager = DebugActor
		? DebugActor->FindComponentByClass<UEquipmentManagerComponent>()
		: nullptr;

	FEquipmentDebugOptions Options;
	Options.bShowComponentDetails = bShowComponentDetails;
	Options.SlotFilterIndex = SlotFilterIndex;
	Options.MaxComponentInfoChars = UEquipmentManagerComponent::GetMaxComponentInfoCharsCVar();

	BuildEquipmentDebugData(Manager, DebugActor, /*bIsServerView=*/true, Options, DataPack);
}

void FGameplayDebuggerCategory_Equipment::DrawData(APlayerController* OwnerPC, FGameplayDebuggerCanvasContext& CanvasContext)
{
	const FEquipmentDebugRepData* DataToDraw = &DataPack;
	FEquipmentDebugRepData LocalData;
	const UEquipmentManagerComponent* LocalManager = nullptr;

	const AActor* LocalDebugActor = FindLocalDebugActor();
	if (LocalDebugActor)
	{
		LocalManager = LocalDebugActor->FindComponentByClass<UEquipmentManagerComponent>();
	}

	if (bShowLocalView)
	{
		FEquipmentDebugOptions Options;
		Options.bShowComponentDetails = DataPack.bHasManager ? DataPack.bShowComponentDetails : bShowComponentDetails;
		Options.SlotFilterIndex = DataPack.bHasManager ? DataPack.SlotFilterIndex : SlotFilterIndex;
		Options.MaxComponentInfoChars = UEquipmentManagerComponent::GetMaxComponentInfoCharsCVar();

		BuildEquipmentDebugData(LocalManager, LocalDebugActor, /*bIsServerView=*/false, Options, LocalData);
		DataToDraw = &LocalData;
	}

	// Legend line listing key bindings via GetInputHandlerDescription
	CanvasContext.Printf(
		TEXT("{grey}Bindings: Details [%s%s{grey}]  View [%s%s{grey}]  Filter [%s%s{grey}]  AttachTargets [%s%s{grey}]"),
		DataToDraw->bShowComponentDetails ? TEXT("{green}") : TEXT("{grey}"), *GetInputHandlerDescription(0),
		bShowLocalView ? TEXT("{cyan}") : TEXT("{white}"), *GetInputHandlerDescription(1),
		(DataToDraw->SlotFilterIndex != INDEX_NONE) ? TEXT("{yellow}") : TEXT("{grey}"), *GetInputHandlerDescription(2),
		bShowAttachTargets ? TEXT("{green}") : TEXT("{grey}"), *GetInputHandlerDescription(3));

	DrawDebugDataLines(CanvasContext, *DataToDraw);

	if (bShowAttachTargets && LocalManager)
	{
		DrawLocalAttachTargets(CanvasContext, LocalManager);
	}
}

void FGameplayDebuggerCategory_Equipment::DrawDebugDataLines(
	FGameplayDebuggerCanvasContext& CanvasContext,
	const FEquipmentDebugRepData& Data) const
{
	if (!Data.bHasManager)
	{
		CanvasContext.Printf(TEXT("{red}No UEquipmentManagerComponent on %s"), *Data.MissingManagerActorName);
		return;
	}

	for (const FString& Line : Data.HeaderLines)
	{
		CanvasContext.Print(Line);
	}

	for (const FEquipmentSlotDebugData& Slot : Data.Slots)
	{
		const TCHAR* StateColor = UE::Equipment::Debug::Private::ActivationStateToColor(Slot.ActivationState);
		const FString StateName = UE::Equipment::Debug::Private::ActivationStateToString(Slot.ActivationState);

		if (!Slot.bHasInstance)
		{
			CanvasContext.Printf(TEXT("{white}%s  %s%s"), *Slot.SlotTag.ToString(), StateColor, *StateName);
			continue;
		}

		if (!Slot.bReadinessGateOpen)
		{
			CanvasContext.Printf(
				TEXT("{white}%s  %s%s  {red}Waiting for replication: %s  {grey}Instance: {white}%s"),
				*Slot.SlotTag.ToString(),
				StateColor,
				*StateName,
				*UE::Equipment::Debug::Private::ReadinessStateToMissingString(Slot.ReadinessState),
				*Slot.InstanceName);
			continue;
		}

		CanvasContext.Printf(
			TEXT("{white}%s  %s%s  {grey}Def: {white}%s {grey}(%s)  {grey}Instance: {white}%s"),
			*Slot.SlotTag.ToString(),
			StateColor,
			*StateName,
			*Slot.DefinitionName,
			*Slot.DefinitionPrimaryAssetId,
			*Slot.InstanceName);

		CanvasContext.Printf(
			TEXT("    {grey}Point: {white}%s {grey}Holster: {white}%s {grey}Also: {white}%s"),
			*Slot.ActiveWieldingPoint,
			*Slot.HolsterPoint,
			*Slot.AdditionalOccupiedPoints);

		if (Slot.ActivationState == EEquipmentSlotActivation::Equipping
			|| Slot.ActivationState == EEquipmentSlotActivation::Unequipping)
		{
			const float Ratio = (Slot.TransitionDuration > KINDA_SMALL_NUMBER)
				? FMath::Clamp(Slot.TransitionElapsed / Slot.TransitionDuration, 0.0f, 1.0f)
				: 1.0f;
			const FString Bar = UE::Equipment::Debug::Private::BuildProgressBar(Ratio);
			CanvasContext.Printf(
				TEXT("    {grey}Transition: {white}%.2f/%.2fs [%s]   {grey}Ready: %s   {grey}Visual: {white}%s"),
				Slot.TransitionElapsed,
				Slot.TransitionDuration,
				*Bar,
				Slot.bReadyForUse ? TEXT("{green}yes") : TEXT("{red}no"),
				*Slot.PrimaryVisualActorName);
		}

		const FString PredictedStr = (Slot.PredictedRequestId != 0)
			? FString::Printf(TEXT("   {yellow}<PREDICTED (req %u)>"), Slot.PredictedRequestId)
			: FString();

		CanvasContext.Printf(
			TEXT("    {grey}Source: {white}%s%s"),
			*Slot.SourceObjectName,
			*PredictedStr);

		if (Data.bShowComponentDetails)
		{
			for (const FEquipmentComponentDebugData& Comp : Slot.Components)
			{
				const FString ProcPart = Comp.bHasGlobalSystem
					? FString::Printf(TEXT("{white}%s {grey}(prio %d)"), *Comp.GlobalSystemClassName, Comp.GlobalSystemPriority)
					: (Comp.bRequiresGlobalSystem ? TEXT("{red}<no global system>") : TEXT("{grey}Data only"));

				CanvasContext.Printf(
					TEXT("    [%d] {cyan}%s {grey}-> %s  {grey}Rep: {white}%s  {grey}Local: {white}%s"),
					Comp.ComponentIndex,
					*Comp.ComponentStructName,
					*ProcPart,
					*Comp.RepStateTypeName,
					*Comp.LocalStateTypeName);

				if (!Comp.ComponentInfo.IsEmpty())
				{
					TArray<FString> InfoLines;
					Comp.ComponentInfo.ParseIntoArrayLines(InfoLines, /*CullEmpty=*/false);
					for (const FString& InfoLine : InfoLines)
					{
						CanvasContext.Printf(TEXT("        %s"), *InfoLine);
					}
				}
			}
		}
	}
}

void FGameplayDebuggerCategory_Equipment::DrawLocalAttachTargets(
	FGameplayDebuggerCanvasContext& CanvasContext,
	const UEquipmentManagerComponent* LocalManager) const
{
	UWorld* World = CanvasContext.GetWorld();
	if (!World || !LocalManager)
	{
		return;
	}

	for (const TPair<FGameplayTag, FEquipmentAttachTarget>& Pair : LocalManager->GetAttachTargets())
	{
		const USceneComponent* SceneComp = Pair.Value.TargetComponent.Get();
		if (!SceneComp)
		{
			continue;
		}

		const FTransform BaseTransform = (Pair.Value.SocketName != NAME_None && SceneComp->DoesSocketExist(Pair.Value.SocketName))
			? SceneComp->GetSocketTransform(Pair.Value.SocketName, RTS_World)
			: SceneComp->GetComponentTransform();
		const FTransform WorldTransform = Pair.Value.RelativeOffset * BaseTransform;
		const FVector Location = WorldTransform.GetLocation();

#if ENABLE_DRAW_DEBUG
		DrawDebugCoordinateSystem(World, Location, WorldTransform.Rotator(), 15.0f, /*bPersistentLines=*/false, /*LifeTime=*/0.0f, /*DepthPriority=*/0, /*Thickness=*/1.5f);
#endif

		if (CanvasContext.IsLocationVisible(Location))
		{
			const FVector2D ScreenPos = CanvasContext.ProjectLocation(Location);
			CanvasContext.PrintfAt(ScreenPos.X, ScreenPos.Y, FColor::Cyan, TEXT("%s"), *Pair.Key.ToString());
		}
	}
}

void FGameplayDebuggerCategory_Equipment::BuildEquipmentDebugData(
	const UEquipmentManagerComponent* Manager,
	const AActor* DebugActor,
	const bool bIsServerView,
	const FEquipmentDebugOptions& Options,
	FEquipmentDebugRepData& OutData)
{
	OutData = FEquipmentDebugRepData();
	OutData.bShowComponentDetails = Options.bShowComponentDetails;
	OutData.SlotFilterIndex = Options.SlotFilterIndex;

	if (!Manager)
	{
		OutData.bHasManager = false;
		OutData.MissingManagerActorName = GetNameSafe(DebugActor);
		return;
	}

	OutData.bHasManager = true;
	const AActor* OwnerActor = Manager->GetOwner();
	const TArray<FEquipmentSlotConfig>& SlotConfigs = Manager->GetSlotConfigs();
	OutData.TotalConfiguredSlots = SlotConfigs.Num();

	const FString PawnName = GetNameSafe(OwnerActor);
	const FString LocalRoleStr = OwnerActor ? UE::Equipment::Debug::Private::NetRoleToString(OwnerActor->GetLocalRole()) : TEXT("None");
	const FString RemoteRoleStr = OwnerActor ? UE::Equipment::Debug::Private::NetRoleToString(OwnerActor->GetRemoteRole()) : TEXT("None");

	OutData.HeaderLines.Add(FString::Printf(
		TEXT("{white}%s {grey}[%s] Role:%s/%s"),
		*PawnName,
		bIsServerView ? TEXT("Server") : TEXT("Local"),
		*LocalRoleStr,
		*RemoteRoleStr));

	const FEquipmentLoadoutStatus& LoadoutStatus = Manager->GetLoadoutStatus();
	FString LoadoutLine;
	switch (LoadoutStatus.Phase)
	{
		case EEquipmentLoadoutPhase::Applied:
			LoadoutLine = FString::Printf(TEXT("{grey}Loadout: {green}Applied (%s)"), *LoadoutStatus.Source.ToString());
			break;
		case EEquipmentLoadoutPhase::Partial:
			LoadoutLine = FString::Printf(TEXT("{grey}Loadout: {yellow}Partial (%s)"), *LoadoutStatus.Source.ToString());
			break;
		case EEquipmentLoadoutPhase::Failed:
			LoadoutLine = (LoadoutStatus.Source != NAME_None)
				? FString::Printf(TEXT("{grey}Loadout: {red}Failed (%s)"), *LoadoutStatus.Source.ToString())
				: TEXT("{grey}Loadout: {red}Failed");
			break;
		case EEquipmentLoadoutPhase::Pending:
		default:
			LoadoutLine = TEXT("{grey}Loadout: {yellow}Pending");
			break;
	}
	if (LoadoutStatus.Phase == EEquipmentLoadoutPhase::Applied || LoadoutStatus.Phase == EEquipmentLoadoutPhase::Partial)
	{
		LoadoutLine += FString::Printf(TEXT("  %d/%d slotted, %d failed equips, %d skipped states"),
			LoadoutStatus.AppliedEntries, LoadoutStatus.RequestedEntries, LoadoutStatus.FailedEquips,
			LoadoutStatus.SkippedStates);
	}
	OutData.HeaderLines.Add(MoveTemp(LoadoutLine));

	const FString SwapPolicyStr = (Manager->GetSwapPolicy() == EEquipmentSwapPolicy::Sequential) ? TEXT("Sequential") : TEXT("Concurrent");
	const FGameplayTagContainer OccupiedPoints = Manager->GetOccupiedWieldingPoints();
	const FString OccupiedStr = OccupiedPoints.IsEmpty() ? TEXT("None") : OccupiedPoints.ToStringSimple();

	OutData.HeaderLines.Add(FString::Printf(
		TEXT("{grey}SwapPolicy: {white}%s  {grey}Occupied: {white}%s"),
		*SwapPolicyStr,
		*OccupiedStr));

	FString PredictionLine = FString::Printf(TEXT("{grey}LastAckedRequestId: {white}%u"), Manager->GetLastAckedRequestId());
	if (!bIsServerView)
	{
		const TMap<FGameplayTag, FEquipmentPredictedSlotEntry>& Overlay = Manager->GetPredictedOverlay();
		PredictionLine += FString::Printf(TEXT("  {grey}PendingPredicted: {yellow}%d"), Overlay.Num());
	}
	if (const TOptional<FEquipmentRejectionInfo>& LastReject = Manager->GetLastRejection(); LastReject.IsSet())
	{
		PredictionLine += FString::Printf(
			TEXT("  {red}LastReject: req %u (%s)"),
			LastReject->RequestId,
			*LastReject->ReasonTag.ToString());
	}
	OutData.HeaderLines.Add(MoveTemp(PredictionLine));

	FString LatchedStr;
	const TMap<FGameplayTag, FEquipmentActiveInputRoute>& ActiveRoutes = Manager->GetActiveInputRoutes();
	for (const TPair<FGameplayTag, FEquipmentActiveInputRoute>& RoutePair : ActiveRoutes)
	{
		for (const FEquipmentLatchedInputTarget& Target : RoutePair.Value.Targets)
		{
			if (!LatchedStr.IsEmpty())
			{
				LatchedStr += TEXT(", ");
			}

			const UEquipmentInstance* TargetInst = Target.RootInstance.Get();
			LatchedStr += FString::Printf(
				TEXT("%s->%s:%s"),
				*RoutePair.Key.ToString(),
				TargetInst ? *TargetInst->GetName() : TEXT("<stale>"),
				*Target.ActionTag.ToString());
		}
	}
	if (LatchedStr.IsEmpty())
	{
		LatchedStr = TEXT("None");
	}

	OutData.HeaderLines.Add(FString::Printf(
		TEXT("{grey}LatchedRoutes: {white}%s  {grey}TickEnabled: %s"),
		*LatchedStr,
		Manager->IsComponentTickEnabled() ? TEXT("{green}true") : TEXT("{grey}false")));

	if (Options.SlotFilterIndex != INDEX_NONE && SlotConfigs.IsValidIndex(Options.SlotFilterIndex))
	{
		OutData.HeaderLines.Add(FString::Printf(
			TEXT("{yellow}SlotFilter: %s"),
			*SlotConfigs[Options.SlotFilterIndex].SlotTag.ToString()));
	}

	const double ServerWorldTime = Manager->GetServerWorldTimeSeconds();

	for (int32 SlotIdx = 0; SlotIdx < SlotConfigs.Num(); ++SlotIdx)
	{
		if (Options.SlotFilterIndex != INDEX_NONE && Options.SlotFilterIndex != SlotIdx)
		{
			continue;
		}

		const FGameplayTag SlotTag = SlotConfigs[SlotIdx].SlotTag;
		FEquipmentSlotDebugData SlotData;
		SlotData.SlotTag = SlotTag;

		FEquipmentSlotStateSnapshot EffectiveSnap;
		uint16 PredictedReqId = 0;
		// Show configured slots even when they have no live entry.
		(void)Manager->GetEffectiveSlotState(
			SlotTag,
			EffectiveSnap,
			bIsServerView ? nullptr : &PredictedReqId);

		SlotData.ActivationState = EffectiveSnap.ActivationState;
		SlotData.PredictedRequestId = bIsServerView ? 0 : PredictedReqId;

		const UEquipmentInstance* Instance = EffectiveSnap.Instance.Get();
		SlotData.bHasInstance = (Instance != nullptr);
		if (!Instance)
		{
			OutData.Slots.Add(MoveTemp(SlotData));
			continue;
		}

		SlotData.InstanceName = Instance->GetName();
		SlotData.ReadinessState = Instance->GetReadinessState();
		SlotData.bReadinessGateOpen = Instance->IsClientReady();
		if (!SlotData.bReadinessGateOpen)
		{
			OutData.Slots.Add(MoveTemp(SlotData));
			continue;
		}

		const UEquipmentDefinition* Def = Instance->GetDefinition();
		SlotData.DefinitionName = GetNameSafe(Def);
		Instance->ForEachTreeNodeCanonical([&](UEquipmentInstance& Node, int32 Depth)
		{
			if (Depth)
			{
				SlotData.DefinitionName += FString::Printf(TEXT("\n%*s%s: %s (#%d)"), Depth * 2, TEXT(""),
					*Node.GetAttachedSlotTag().ToString(), *GetNameSafe(Node.GetDefinition()), Node.GetInstanceSerialId());
			}
		});
		SlotData.DefinitionPrimaryAssetId = Instance->GetDefinitionId().ToString();
		SlotData.ActiveWieldingPoint = EffectiveSnap.ActiveWieldingPoint.IsValid()
			? EffectiveSnap.ActiveWieldingPoint.ToString()
			: TEXT("None");

		const FGameplayTag HolsterTag = Manager->ResolveHolsterPoint(SlotTag, Instance);
		SlotData.HolsterPoint = HolsterTag.IsValid() ? HolsterTag.ToString() : TEXT("None");

		SlotData.AdditionalOccupiedPoints = (Def && !Def->WieldingRule.AdditionalOccupiedPoints.IsEmpty())
			? Def->WieldingRule.AdditionalOccupiedPoints.ToStringSimple()
			: TEXT("None");

		SlotData.TransitionDuration = EffectiveSnap.TransitionDuration;
		SlotData.TransitionElapsed = (EffectiveSnap.TransitionDuration > 0.0f)
			? FMath::Clamp(static_cast<float>(ServerWorldTime - EffectiveSnap.TransitionStartTime), 0.0f, EffectiveSnap.TransitionDuration)
			: 0.0f;

		const float ReadyTolerance = bIsServerView ? Manager->GetServerEquipReadyTolerance() : 0.0f;
		SlotData.bReadyForUse = Instance->IsReadyForUse(ReadyTolerance);
		SlotData.PrimaryVisualActorName = GetNameSafe(Instance->GetPrimaryVisualActor());
		SlotData.SourceObjectName = Instance->GetSourceObject() ? GetNameSafe(Instance->GetSourceObject()) : TEXT("None");

		if (Options.bShowComponentDetails && Def)
		{
			const int32 NumComponents = Def->GetNumComponents();
			SlotData.Components.Reserve(NumComponents);

			for (int32 CompIdx = 0; CompIdx < NumComponents; ++CompIdx)
			{
				const TConstStructView<FEquipmentComponent> CompView = Def->GetComponentAt(CompIdx);
				const FEquipmentComponent* Comp = CompView.GetPtr();

				FEquipmentComponentDebugData CompData;
				CompData.ComponentIndex = CompIdx;
				CompData.ComponentStructName = CompView.IsValid() ? CompView.GetScriptStruct()->GetName() : TEXT("<Invalid>");

				CompData.bRequiresGlobalSystem = !Comp || Comp->RequiresGlobalSystem();
				if (const UEquipmentGlobalSystem* GlobalSystem{ Instance->GetResolvedGlobalSystem(CompIdx) })
				{
					CompData.bHasGlobalSystem = true;
					CompData.GlobalSystemClassName = GlobalSystem->GetClass()->GetName();
					CompData.GlobalSystemPriority = GlobalSystem->GetPriority();
				}

				const UScriptStruct* RepType = Comp ? Comp->GetReplicatedStateType() : nullptr;
				const UScriptStruct* LocalType = Comp ? Comp->GetLocalStateType() : nullptr;
				CompData.RepStateTypeName = RepType ? RepType->GetName() : TEXT("none");
				CompData.LocalStateTypeName = LocalType ? LocalType->GetName() : TEXT("none");

				if (Comp)
				{
					FEquipmentGlobalDebugContext DebugCtx(*Instance, Manager);
					DebugCtx.ComponentIndex = CompIdx;
					DebugCtx.SlotTag = SlotTag;
					DebugCtx.ActivationState = EffectiveSnap.ActivationState;
					DebugCtx.ReplicatedState = Instance->GetReplicatedStateView(CompIdx);
					DebugCtx.LocalState = Instance->GetLocalStateView(CompIdx);
					DebugCtx.ServerWorldTime = ServerWorldTime;
					DebugCtx.bIsServerView = bIsServerView;

					const auto* System{ Instance->GetResolvedGlobalSystem(CompIdx) };
					FString Info{ System ? System->DescribeIntegration(DebugCtx, CompView) : FString{} };
					if (Info.IsEmpty()) { Info = Comp->GetGameplayDebuggerInfo(DebugCtx); }
					CompData.ComponentInfo = UE::Equipment::Debug::Private::TruncateComponentInfo(
						Info,
						Options.MaxComponentInfoChars);
				}

				SlotData.Components.Add(MoveTemp(CompData));
			}
		}

		OutData.Slots.Add(MoveTemp(SlotData));
	}
}

#endif // WITH_GAMEPLAY_DEBUGGER

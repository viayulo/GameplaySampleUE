#if WITH_DEV_AUTOMATION_TESTS

#include "Tests/EquipmentTestAccess.h"
#include "Tests/EquipmentTestWorld.h"
#include "AssetRegistry/AssetBundleData.h"
#include "Components/EquipmentComponent_AttachmentMesh.h"
#include "Components/EquipmentComponent_EquipmentActor.h"
#include "Components/StaticMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/AssetManager.h"
#include "Engine/AssetManagerTypes.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshSocket.h"
#include "MaterialDomain.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/DataValidation.h"
#include "GlobalSystems/EquipmentGlobalSystem_AttachmentMesh.h"
#include "Templates/Casts.h"
#include "UObject/SoftObjectPath.h"
#include "Components/BoxComponent.h"
#include "Components/SceneComponent.h"
#include "Curves/KeyHandle.h"
#include "Curves/RichCurve.h"
#include "Engine/EngineTypes.h"
#include "Engine/World.h"
#include "EquipmentComponent.h"
#include "EquipmentDefinition.h"
#include "EquipmentGameplayTags.h"
#include "EquipmentInstance.h"
#include "EquipmentLoadoutTypes.h"
#include "EquipmentManagerComponent.h"
#include "EquipmentResourceTypes.h"
#include "EquipmentShot.h"
#include "EquipmentSlotTypes.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameplayTagContainer.h"
#include "Math/Rotator.h"
#include "Math/Vector.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "StructUtils/InstancedStruct.h"
#include "UObject/UObjectGlobals.h"

#include "Components/EquipmentComponent_Cosmetics.h"
#include "Components/EquipmentComponent_Muzzle.h"
#include "Components/CapsuleComponent.h"
#include "EquipmentAttachmentTypes.h"
#include "EquipmentCamoDefinition.h"
#include "EquipmentSkinDefinition.h"
#include "GlobalSystems/EquipmentGlobalSystem_Cosmetics.h"
#include "UObject/PrimaryAssetId.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEquipmentCosmeticTest, "Equipment.Common.ModularVisualsAndCosmetics",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEquipmentCosmeticTest::RunTest(const FString&)
{
	using namespace EquipmentTags;
	auto* Manager{ NewObject<UEquipmentManagerComponent>(NewObject<APawn>()) };
	Manager->SetSlotConfigsForTest({ { RemoveReason_Dropped, {} } });
	auto* Root{ NewObject<UEquipmentDefinition>() };
	Root->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_Cosmetics>();
	Manager->RegisterDefinitionForTest(Root);
	for (const auto& Tag : { AttachSlot_Barrel.GetTag(), AttachSlot_Optic.GetTag() })
	{
		auto* Def{ NewObject<UEquipmentDefinition>() };
		Manager->RegisterDefinitionForTest(Def);
		Def->PartRole = EEquipmentPartRole::HostModifier;
		Def->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_Cosmetics>().bInheritParentCosmetics = Tag != AttachSlot_Optic;
		auto& Mount{ Root->AttachmentSlots.AddDefaulted_GetRef() };
		Mount.SlotTag = Tag;
		Mount.DefaultPart = Def;
	}
	auto* Item{ Manager->AddEquipment({ Root, RemoveReason_Dropped, false }) };
	if (!TestNotNull(TEXT("Item"), Item)) return false;
	FComponentState_Cosmetics Paint;
	Paint.CamoId = NewObject<UEquipmentCamoDefinition>()->GetPrimaryAssetId();
	Paint.SkinId = NewObject<UEquipmentSkinDefinition>()->GetPrimaryAssetId();
	Paint.PatternSeed = 93;
	Paint.Wear = .6f;
	auto* Barrel{ Item->FindAttachedPart(AttachSlot_Barrel) };
	if (!TestNotNull(TEXT("Cosmetic child"), Barrel)) return false;
	int32 AppearanceChanges{};
	const auto Handle{ Barrel->OnAppearanceChanged.AddLambda([&]() { ++AppearanceChanges; }) };
	TestTrue(TEXT("Paint applied"), UEquipmentGlobalSystem_Cosmetics::SetCosmetics(Item, Paint));
	Barrel->OnAppearanceChanged.Remove(Handle);
	TestEqual(TEXT("Appearance reaches the attached subtree once"), AppearanceChanges, 1);
	TestTrue(TEXT("Camo inherited"), UEquipmentGlobalSystem_Cosmetics::Resolve(*Item->FindAttachedPart(AttachSlot_Barrel)).CamoId == Paint.CamoId);
	TestFalse(TEXT("Opt-out"), UEquipmentGlobalSystem_Cosmetics::Resolve(*Item->FindAttachedPart(AttachSlot_Optic)).CamoId.IsValid());
	const auto Snapshot{ Manager->CaptureLoadoutSnapshot() };
	Manager->ApplyLoadoutSnapshot(Snapshot);
	auto* Restored{ Manager->GetSlotInstance(RemoveReason_Dropped) };
	if (!TestNotNull(TEXT("Restored"), Restored)) return false;
	const auto State{ UEquipmentGlobalSystem_Cosmetics::Resolve(*Restored) };
	TestTrue(TEXT("Persistent IDs"), State.SkinId == Paint.SkinId && State.CamoId == Paint.CamoId);
	TestEqual(TEXT("Seed restored"), State.PatternSeed, 93);
	TestEqual(TEXT("Wear restored"), State.Wear, .6f);
	return true;
}

#if WITH_EDITOR
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEquipmentDynamicTargetTest, "Equipment.Common.DynamicTargets",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEquipmentDynamicTargetTest::RunTest(const FString&)
{
	using namespace EquipmentTags;
	UE::Equipment::Tests::FScopedTestWorld FixtureWorld;
	UWorld* const World{ FixtureWorld.World };
	if (!TestNotNull(TEXT("Test world"), World)) { return false; }
	auto* Pawn{ World->SpawnActor<APawn>() };
	auto* Body{ NewObject<USceneComponent>(Pawn) };
	Pawn->SetRootComponent(Body);
	Body->RegisterComponent();
	auto* Manager{ NewObject<UEquipmentManagerComponent>(Pawn) };
	Manager->SetSlotConfigsForTest({ { RemoveReason_Dropped, {} }, { RemoveReason_Consumed, {} } });
	Manager->RegisterComponent();
	Pawn->DispatchBeginPlay();
	Manager->ApplyLoadout();
	auto* A{ Manager->AddEquipment({ NewObject<UEquipmentDefinition>(), RemoveReason_Dropped, false }) };
	auto* B{ Manager->AddEquipment({ NewObject<UEquipmentDefinition>(), RemoveReason_Consumed, false }) };
	if (!TestNotNull(TEXT("Gear A"), A) || !TestNotNull(TEXT("Gear B"), B)) { return false; }
	const auto MakeScene{ [&]()
	{
		auto* Scene{ NewObject<USceneComponent>(Pawn) };
		Scene->RegisterComponent();
		return Scene;
	} };
	auto* Chest{ MakeScene() };
	auto* Leg{ MakeScene() };
	const auto PointA{ AttachSlot_Stock.GetTag() };
	const auto PointB{ AttachSlot_Muzzle.GetTag() };
	const auto Base{ Manager->RegisterAttachTarget(PointA, { Body, NAME_None, FTransform{ FVector{ 0, 0, 9 } } }) };
	AddExpectedMessagePlain(TEXT("Duplicate manual attach provider"), ELogVerbosity::Error);
	TestFalse(TEXT("Reject duplicate manual identity"), Manager->RegisterAttachTarget(PointA, { Chest }).IsValid());
	Manager->SetAttachConsumer(*A, 0, Chest, PointA);
	Manager->SetAttachConsumer(*B, 0, Leg, PointB);
	TestTrue(TEXT("Preserved manual offset"), Chest->GetRelativeLocation().Equals(FVector(0, 0, 9)));
	FEquipmentProvidedAttachTarget ProvideA;
	ProvideA.PointTag = PointA;
	ProvideA.Priority = 5;
	auto ProvideB{ ProvideA };
	ProvideB.PointTag = PointB;
	for (bool bReverse : { false, true })
	{
		FEquipmentAttachTargetHandle FromA;
		FEquipmentAttachTargetHandle FromB;
		if (bReverse) { FromB = Manager->RegisterProvidedTarget(*B, 0, *Leg, ProvideA, 0); }
		FromA = Manager->RegisterProvidedTarget(*A, 0, *Chest, ProvideB, 0);
		if (!bReverse)
		{
			TestTrue(TEXT("Old physical edge exists"), Leg->GetAttachParent() == Chest);
			FromB = Manager->RegisterProvidedTarget(*B, 0, *Leg, ProvideA, 0);
		}
		TestTrue(TEXT("Canonical A to B and B to pawn"), Chest->GetAttachParent() == Leg && Leg->GetAttachParent() == Body);
		const auto Self{ Manager->RegisterProvidedTarget(*A, 0, *Chest, ProvideA, 1) };
		TestTrue(TEXT("Self provider is ineligible"), Chest->GetAttachParent() == Leg);
		Manager->UnregisterAttachTarget(Self);
		Manager->UnregisterAttachTarget(FromB);
		TestTrue(TEXT("Synchronous fallback and reversal"), Chest->GetAttachParent() == Body && Leg->GetAttachParent() == Chest);
		Manager->UnregisterAttachTarget(FromA);
	}
	auto* Extra{ MakeScene() };
	const auto Low{ Manager->RegisterAttachTarget(PointA, { Extra }, 4, TEXT("LegHolster")) };
	const auto High{ Manager->RegisterAttachTarget(PointA, { Leg }, 8, TEXT("ChestRig")) };
	TestTrue(TEXT("Highest priority"), Chest->GetAttachParent() == Leg);
	Manager->UnregisterAttachTarget(High);
	TestTrue(TEXT("Remaining target"), Chest->GetAttachParent() == Extra);
	// An actor root cannot attach to another component of its own actor.
	auto* GearActor{ World->SpawnActor<AActor>() };
	auto* GearRoot{ NewObject<USceneComponent>(GearActor) };
	GearActor->SetRootComponent(GearRoot);
	GearRoot->RegisterComponent();
	auto* InvalidParent{ NewObject<USceneComponent>(GearActor) };
	InvalidParent->RegisterComponent();
	const auto Invalid{ Manager->RegisterAttachTarget(PointA, { InvalidParent }, 99, TEXT("InvalidParent")) };
	Manager->SetAttachConsumer(*A, 0, GearRoot, PointA);
	TestTrue(TEXT("Runtime rejection falls through to the next provider"), GearRoot->GetAttachParent() == Extra);
	Manager->UnregisterAttachTarget(Invalid);
	Manager->UnregisterAttachTarget(Low);
	Manager->UnregisterAttachTarget(Base);
	TestTrue(TEXT("Final fallback"), GearRoot->GetAttachParent() == Body);
	TestTrue(TEXT("Remove A"), Manager->RemoveEquipment(RemoveReason_Dropped, RemoveReason_Consumed));
	TestTrue(TEXT("Remove B"), Manager->RemoveEquipment(RemoveReason_Consumed, RemoveReason_Consumed));

	auto* Skeleton{ NewObject<USkeletalMeshComponent>(Pawn) };
	Skeleton->RegisterComponent();
	const auto Parent{ Manager->RegisterAttachTarget(PointA, { Skeleton }) };
	const FName Bone{ TEXT("spine") };
	auto* Rig{ NewObject<UEquipmentDefinition>() };
	auto& Mesh{ Rig->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_AttachmentMesh>() };
	Mesh.Host = EEquipmentMeshHost::PawnAttachTarget;
	Mesh.PawnAttachPoint = PointA;
	Mesh.Mesh.StaticMesh = NewObject<UStaticMesh>();
	Mesh.Mesh.HideParentBones.Add(Bone);
	Mesh.ProvidedTargets.Add(ProvideB);
	auto* First{ Manager->AddEquipment({ Rig, RemoveReason_Dropped, false }) };
	FEquipmentAttachTarget Winner;
	if (!First || !Manager->FindAttachTarget(PointB, Winner)) { AddError(TEXT("Missing first provider")); return false; }
	const auto FirstMesh{ Winner.TargetComponent };
	auto* Second{ Manager->AddEquipment({ Rig, RemoveReason_Consumed, false }) };
	if (!Second) { AddError(TEXT("Missing second provider")); return false; }
	TestEqual(TEXT("Shared hidden bone"), Manager->GetBoneHideCountForTest(*Skeleton, Bone), 2);
	TestTrue(TEXT("First slot wins equal priority"), Manager->FindAttachTarget(PointB, Winner) && Winner.TargetComponent == FirstMesh);
	UEquipmentGlobalSystem_AttachmentMesh::Refresh(*First);
	TestTrue(TEXT("Replaced first mesh"), Manager->FindAttachTarget(PointB, Winner) && Winner.TargetComponent != FirstMesh);
	const auto NewFirstMesh{ Winner.TargetComponent };
	TestTrue(TEXT("Gear removal"), Manager->RemoveEquipment(RemoveReason_Dropped, RemoveReason_Consumed));
	TestEqual(TEXT("Second item keeps bone hidden"), Manager->GetBoneHideCountForTest(*Skeleton, Bone), 1);
	TestTrue(TEXT("Late mesh completion preserves slot order until removal"), Manager->FindAttachTarget(PointB, Winner)
		&& Winner.TargetComponent != NewFirstMesh);
	TestTrue(TEXT("Last removal"), Manager->RemoveEquipment(RemoveReason_Consumed, RemoveReason_Consumed));
	TestEqual(TEXT("No hidden bone left"), Manager->GetBoneHideCountForTest(*Skeleton, Bone), 0);
	TestFalse(TEXT("Providers removed"), Manager->FindAttachTarget(PointB, Winner));
	Manager->UnregisterAttachTarget(Parent);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEquipmentMeshSwapTest, "Equipment.Common.AttachmentMeshSwap",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEquipmentMeshSwapTest::RunTest(const FString&)
{
	using namespace EquipmentTags;
	UE::Equipment::Tests::FScopedTestWorld FixtureWorld;
	UWorld* const World{ FixtureWorld.World };
	if (!TestNotNull(TEXT("Test world"), World)) { return false; }
	auto* Pawn{ World->SpawnActor<APawn>() };
	auto* Manager{ NewObject<UEquipmentManagerComponent>(Pawn) };
	Manager->SetSlotConfigsForTest({ { RemoveReason_Dropped, {} } });
	Manager->RegisterComponent();
	Pawn->DispatchBeginPlay();
	Manager->ApplyLoadout();
	const FName SocketName{ TEXT("Thread") };
	const auto MakeMesh{ [SocketName](double Offset)
	{
		auto* Mesh{ NewObject<UStaticMesh>() };
		auto* Material{ UMaterial::GetDefaultMaterial(MD_Surface) };
		Mesh->GetStaticMaterials().Emplace(Material, TEXT("Metal"));
		Mesh->GetStaticMaterials().Emplace(Material, TEXT("Glass"));
		auto* Socket{ NewObject<UStaticMeshSocket>(Mesh) };
		Socket->SocketName = SocketName;
		Socket->RelativeLocation = FVector(Offset, 0., 0.);
		Mesh->AddSocket(Socket);
		return Mesh;
	} };
	auto* Root{ NewObject<UEquipmentDefinition>() };
	Root->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_EquipmentActor>();
	Root->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_Cosmetics>();
	Manager->RegisterDefinitionForTest(Root);
	auto* TipMesh{ MakeMesh(0.) };
	const auto MakePart{ [Manager](UStaticMesh* Mesh)
	{
		auto* Def{ NewObject<UEquipmentDefinition>() };
		Def->PartRole = EEquipmentPartRole::HostModifier;
		Def->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_AttachmentMesh>().Mesh.StaticMesh = Mesh;
		Manager->RegisterDefinitionForTest(Def);
		return Def;
	} };
	auto* Standard{ MakePart(MakeMesh(20.)) };
	auto* LongMesh{ MakeMesh(60.) };
	auto* Long{ MakePart(LongMesh) };
	auto* TipDef{ MakePart(TipMesh) };
	auto& Mount{ Root->AttachmentSlots.AddDefaulted_GetRef() };
	Mount.SlotTag = AttachSlot_Barrel;
	Mount.DefaultPart = Standard;
	for (auto* Def : { Standard, Long })
	{
		auto& Thread{ Def->AttachmentSlots.AddDefaulted_GetRef() };
		Thread.SlotTag = AttachSlot_Muzzle;
		Thread.DefaultPart = TipDef;
		Thread.ParentSocketName = SocketName;
	}
	auto* Item{ Manager->AddEquipment({ Root, RemoveReason_Dropped, false }) };
	if (!TestNotNull(TEXT("Receiver"), Item)) return false;
	auto* Receiver{ World->SpawnActor<AActor>() };
	Receiver->SetRootComponent(NewObject<USceneComponent>(Receiver));
	Receiver->GetRootComponent()->RegisterComponent();
	FEquipmentTestAccess::Replicated(*Item, 0).GetPtr<FComponentState_EquipmentActor>()->SpawnedActor = Receiver;
	auto* Barrel{ Item->FindAttachedPart(AttachSlot_Barrel) };
	auto* Tip{ Barrel ? Barrel->FindAttachedPart(AttachSlot_Muzzle) : nullptr };
	if (!TestNotNull(TEXT("Nested suppressor"), Tip)) return false;
	const auto FindMounted{ [Receiver](const UStaticMesh* Asset) -> UStaticMeshComponent*
	{
		for (auto* Mesh : TInlineComponentArray<UStaticMeshComponent*>{ Receiver })
		{
			if (IsValid(Mesh) && Mesh->IsRegistered() && Mesh->GetStaticMesh().Get() == Asset)
			{
				return Mesh;
			}
		}
		return nullptr;
	} };
	using FVisuals = UEquipmentGlobalSystem_AttachmentMesh;
	Item->OnVisualActorChanged.Broadcast();
	auto* Mounted{ FindMounted(TipMesh) };
	if (!TestNotNull(TEXT("Local suppressor"), Mounted)) return false;
	TestTrue(TEXT("Standard thread"), FMath::IsNearlyEqual(Mounted->GetComponentLocation().X, 20.));
	FEquipmentAttachPartParams Swap;
	Swap.ParentInstance = Item;
	Swap.AttachSlotTag = AttachSlot_Barrel;
	Swap.Definition = Long;
	auto* Replacement{ Manager->AttachPartToEquipment(Swap) };
	if (!TestNotNull(TEXT("Long barrel"), Replacement)) return false;
	Mounted = FindMounted(TipMesh);
	TestTrue(TEXT("Reparented to long thread"), Mounted && Mounted->GetAttachParent() == FindMounted(LongMesh)
		&& FMath::IsNearlyEqual(Mounted->GetComponentLocation().X, 60.) && !Mounted->GetIsReplicated());

	auto* Skin{ NewObject<UEquipmentSkinDefinition>() };
	auto& SkinPart{ Skin->Parts.AddDefaulted_GetRef() };
	SkinPart.PartDefinition = Replacement->GetDefinitionId();
	SkinPart.Replacement.StaticMesh = MakeMesh(65.);
	SkinPart.Replacement.PaintableMaterialSlotNames.Add(TEXT("Metal"));
	SkinPart.RequiredSockets.Add(TEXT("MissingThread"));
	FDataValidationContext Validation;
	TestTrue(TEXT("Missing socket invalidates skin"), Skin->IsDataValid(Validation) == EDataValidationResult::Invalid);
	SkinPart.RequiredSockets = { SocketName };
	auto* Camo{ NewObject<UEquipmentCamoDefinition>() };
	Camo->bUseMaterialInstances = true;
	auto& Assets{ UAssetManager::Get() };
	const FPrimaryAssetType TestType{ TEXT("EquipmentMeshSwapFixture") };
	FPrimaryAssetTypeInfo Existing;
	if (Assets.GetPrimaryAssetTypeInfo(TestType, Existing)) return false;
	ON_SCOPE_EXIT { Assets.RemovePrimaryAssetType(TestType); };
	auto Register{ [&](UObject* Object)
	{
		const FPrimaryAssetId Id{ TestType, Object->GetFName() };
		const FSoftObjectPath Path{ Object };
		FAssetBundleData Bundle;
		Bundle.AddBundleAsset(TEXT("Visual"), Path.GetAssetPath());
		TestTrue(TEXT("Register resident fixture"), Assets.AddDynamicAsset(Id, Path, Bundle));
		return Id;
	} };
	auto* Paint{ FEquipmentTestAccess::Replicated(*Item, 1).GetPtr<FComponentState_Cosmetics>() };
	Paint->SkinId = Register(Skin);
	Paint->CamoId = Register(Camo);
	Replacement->OnAppearanceChanged.Broadcast();
	auto* Painted{ FindMounted(SkinPart.Replacement.StaticMesh.Get()) };
	if (!TestNotNull(TEXT("Replacement mesh"), Painted)) return false;
	FVector Location;
	TestTrue(TEXT("Socket lookup exposes the mounted position"), GetDefault<FVisuals>()->TryGetSocketLocation(*Replacement, SocketName, Location)
		&& FMath::IsNearlyEqual(Location.X, 65.));
	TestFalse(TEXT("Unset socket has no mounted position"), GetDefault<FVisuals>()->TryGetSocketLocation(*Replacement, NAME_None, Location));
	TestTrue(TEXT("Only metal receives a MID"), Cast<UMaterialInstanceDynamic>(Painted->GetMaterial(0))
		&& !Cast<UMaterialInstanceDynamic>(Painted->GetMaterial(1)));
	TestTrue(TEXT("Socket follows skin"), Mounted && Mounted->GetAttachParent() == Painted
		&& FMath::IsNearlyEqual(Mounted->GetComponentLocation().X, 65.));
	Tip->OnAppearanceChanged.Broadcast();
	auto* Unlisted{ FindMounted(TipMesh) };
	TestTrue(TEXT("Partial skin preserves unlisted mesh"), Unlisted && Unlisted->GetStaticMesh() == TipMesh);
	return true;
}
#endif

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEquipmentSafeMuzzleTest, "Equipment.Common.SafeMuzzleResolution",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEquipmentSafeMuzzleTest::RunTest(const FString&)
{
	using namespace EquipmentTags;
	UE::Equipment::Tests::FScopedTestWorld FixtureWorld;
	UWorld* const World{ FixtureWorld.World };
	if (!TestNotNull(TEXT("Test world"), World)) { return false; }
	auto* Pawn{ World->SpawnActor<APawn>() };
	auto* Capsule{ NewObject<UCapsuleComponent>(Pawn) };
	Capsule->InitCapsuleSize(20.f, 50.f);
	Pawn->SetRootComponent(Capsule);
	Capsule->RegisterComponent();
	Pawn->BaseEyeHeight = 120.f;
	auto* Manager{ NewObject<UEquipmentManagerComponent>(Pawn) };
	const FGameplayTag TestSlot{ RemoveReason_Dropped };
	Manager->SetSlotConfigsForTest({ { TestSlot, {} } });
	Manager->RegisterComponent();
	Pawn->DispatchBeginPlay();
	Manager->ApplyLoadout();
	auto* Rifle{ NewObject<UEquipmentDefinition>() };
	Rifle->WieldingRule.PreferredWieldingPoint = RejectReason_InvalidSlot;
	Rifle->WieldingRule.EquipDuration = 0.f;
	FEquipmentShotSettings Settings;
	Settings.ClearanceRadiusCm = 4.f;
	const auto Mount{ [](UEquipmentDefinition* Parent, FGameplayTag Tag, double X, bool bIndependent)
	{
		auto* PartDef{ NewObject<UEquipmentDefinition>() };
		PartDef->PartRole = bIndependent ? EEquipmentPartRole::IndependentSubEquipment : EEquipmentPartRole::HostModifier;
		auto& MuzzleComp{ PartDef->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_Muzzle>() };
		MuzzleComp.AuthoredRelativeTransform.SetLocation(FVector(X, 0., 46.));
		auto& Socket{ Parent->AttachmentSlots.AddDefaulted_GetRef() };
		Socket.SlotTag = Tag;
		Socket.DefaultPart = PartDef;
		return PartDef;
	} };
	Mount(Rifle, AttachSlot_Underbarrel, 99., true);
	auto* Barrel{ Mount(Rifle, AttachSlot_Barrel, 52., false) };
	Barrel->Components.AddDefaulted_GetRef().InitializeAs<FEquipmentComponent_AttachmentMesh>().RelativeOffset.SetLocation(FVector(3., 0., 0.));
	Mount(Barrel, AttachSlot_Muzzle, 75., false);
	Barrel->AttachmentSlots[0].AttachOffset.SetLocation(FVector(5., 0., 0.));
	auto* Item{ Manager->AddEquipment({ Rifle, TestSlot, false }) };
	if (!TestNotNull(TEXT("Tree"), Item)) return false;
	Manager->RequestEquipSlot(TestSlot);
	FEquipmentShotSolution Shot;
	const uint32 Walks{ FEquipmentTestAccess::TreeWalks(*Item) };
	TestTrue(TEXT("Valid muzzle"), Item->QueryShotWithSettings(Settings, Shot));
	FEquipmentShotSolution Preview;
	TestTrue(TEXT("Next shot uses authored candidates too"), Item->QueryNextShot(Preview) && Preview.Origin.Equals(Shot.Origin));
	TestEqual(TEXT("Repeated live solves do not traverse the partition"), FEquipmentTestAccess::TreeWalks(*Item), Walks);
	TestEqual(TEXT("Muzzle geometry needs no Spread"), Shot.SpreadAngle, 0.f);
	TestTrue(TEXT("Deepest host socket"), Shot.bHasMuzzle && FMath::IsNearlyEqual(Shot.Origin.X, 83.));
	TestTrue(TEXT("Eye clamped to inset capsule"), Shot.SafeAnchor.Z <= 46.01);
	auto* Wall{ World->SpawnActor<AActor>() };
	auto* Box{ NewObject<UBoxComponent>(Wall) };
	Wall->SetRootComponent(Box);
	Box->InitBoxExtent(FVector(1., 10., 15.));
	Box->SetWorldLocation(FVector(40., 0., 46.));
	Box->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	Box->SetCollisionResponseToAllChannels(ECR_Block);
	Box->RegisterComponent();
	TestTrue(TEXT("Shot starts outside cover"), Item->QueryShotWithSettings(Settings, Shot));
	TestTrue(TEXT("Thin wall pulls back muzzle"), Shot.bWasPulledBackFromObstruction && Shot.bIsMuzzleObstructed && Shot.Origin.X < 40.);
	Box->SetWorldLocation(FVector(40., 12., 46.));
	TestTrue(TEXT("Shot starts outside cover"), Item->QueryShotWithSettings(Settings, Shot));
	TestTrue(TEXT("Radius catches adjacent cover"), Shot.bWasPulledBackFromObstruction);
	Box->SetWorldLocation(Shot.SafeAnchor);
	TestFalse(TEXT("No valid shot inside cover"), Item->QueryShotWithSettings(Settings, Shot));
	TestTrue(TEXT("Start penetration blocks launch"), Shot.Hit.bStartPenetrating && !Shot.bValid);
	return true;
}
#endif

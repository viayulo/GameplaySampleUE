#include "RangeEquipmentWall.h"

#include "CollisionQueryParams.h"
#include "Components/BoxComponent.h"
#include "Components/EquipmentComponent_Metadata.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Engine/CollisionProfile.h"
#include "Engine/EngineTypes.h"
#include "Engine/World.h"
#include "EquipmentComponent_Projectile.h"
#include "EquipmentDefinition.h"
#include "EquipmentInstance.h"
#include "GameFramework/Controller.h"
#include "GameFramework/Pawn.h"
#include "GameplayTagContainer.h"
#include "Internationalization/Text.h"
#include "MassEntityConfigAsset.h"
#include "Math/Color.h"
#include "Math/Rotator.h"
#include "Math/Transform.h"
#include "Math/UnrealMathUtility.h"
#include "Math/Vector.h"
#include "ProjectileAreaEffectTrait.h"
#include "ProjectileNetConfigRegistry.h"
#include "UObject/SoftObjectPtr.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(RangeEquipmentWall)

namespace
{
	// SM_EquipmentWall faces +X. The first bay is on the viewer's left (+Y).
	constexpr double BayWidth{ 134. };
	constexpr double Face{ 24. };
	constexpr double Reach{ 320. };

	// The net registry is process-wide, including PIE worlds sharing an editor.
	int32 ActiveWalls{};
	TArray<TSoftObjectPtr<UMassEntityConfigAsset>> AddedRounds;

	[[nodiscard]] bool FitsSlot(const UEquipmentDefinition& Weapon, const UEquipmentInstance& Current)
	{
		return Weapon.AllowedSlotTags.IsEmpty() || Weapon.AllowedSlotTags.HasTag(Current.GetSlotTag());
	}
}

ARangeEquipmentWall::ARangeEquipmentWall()
{
	Collision = CreateDefaultSubobject<UBoxComponent>(TEXT("Collision"));
	SetRootComponent(Collision);
	Collision->SetMobility(EComponentMobility::Static);
	Collision->InitBoxExtent(FVector{ Face, 548., 126. });
	Collision->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);

	Display = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Display"));
	Display->SetupAttachment(Collision);
	Display->SetMobility(EComponentMobility::Static);
	Display->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	Highlight = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Highlight"));
	Highlight->SetupAttachment(Collision);
	Highlight->SetMobility(EComponentMobility::Movable);
	Highlight->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Highlight->SetCastShadow(false);
	Highlight->SetVisibility(false);

	Prompt = CreateDefaultSubobject<UTextRenderComponent>(TEXT("Prompt"));
	Prompt->SetupAttachment(Highlight);
	Prompt->SetMobility(EComponentMobility::Movable);
	Prompt->SetRelativeLocation(FVector{ 1., 0., 55. });
	Prompt->SetHorizontalAlignment(EHTA_Center);
	Prompt->SetVerticalAlignment(EVRTA_TextCenter);
	Prompt->SetWorldSize(13.f);
	Prompt->SetTextRenderColor(FColor::White);
	Prompt->SetVisibility(false);
}

void ARangeEquipmentWall::BeginPlay()
{
	Super::BeginPlay();

	// Both peers load this always-resident wall in the same order. Append its two canisters
	// after the project's rounds without renumbering existing entries or saving settings.
	++ActiveWalls;
	auto& Configs{ UProjectileNetConfigRegistry::GetMutableDefaultRegistry()->RegisteredConfigs };
	for (const auto& Weapon : Weapons)
	{
		const auto* Round{ Weapon ? Weapon->FindComponent<FEquipmentComponent_Projectile>() : nullptr };
		if (Round && Round->Config && Round->Config->FindTrait(UProjectileAreaEffectTrait::StaticClass()))
		{
			const TSoftObjectPtr<UMassEntityConfigAsset> Config{ Round->Config.Get() };
			if (!Configs.Contains(Config))
			{
				Configs.Add(Config);
				AddedRounds.Add(Config);
			}
		}
	}
}

void ARangeEquipmentWall::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (--ActiveWalls == 0)
	{
		// Remove only our own suffix. Never shift the index of another registered round.
		auto& Configs{ UProjectileNetConfigRegistry::GetMutableDefaultRegistry()->RegisteredConfigs };
		while (!AddedRounds.IsEmpty() && !Configs.IsEmpty() && Configs.Last() == AddedRounds.Last())
		{
			Configs.Pop();
			AddedRounds.Pop();
		}
		AddedRounds.Reset();
	}
	Super::EndPlay(EndPlayReason);
}

double ARangeEquipmentWall::BayCenter(int32 Bay) const
{
	return ((Weapons.Num() - 1) * .5 - Bay) * BayWidth;
}

bool ARangeEquipmentWall::CanReach(const APawn& Operator, int32 Bay) const
{
	if (!Weapons.IsValidIndex(Bay) || !Weapons[Bay] || Operator.GetWorld() != GetWorld()) return false;

	const FVector Local{ GetActorTransform().InverseTransformPosition(Operator.GetActorLocation()) };
	const FVector Target{ Face + 1., BayCenter(Bay), 0. };
	if (Local.X <= Face || FVector::DistSquared(Local, Target) > FMath::Square(Reach)) return false;

	// The server uses control rotation. Allow the lateral camera offset while requiring a clear sightline.
	const FVector Point{ GetActorTransform().TransformPosition(Target) };
	const FVector Eye{ Operator.GetPawnViewLocation() };
	const FVector Aim{ Operator.GetBaseAimRotation().Vector() };
	const FVector ToBay{ Point - Eye };
	constexpr double ShoulderAllowance{ 55. };
	if (FVector::DotProduct(Aim, GetActorForwardVector()) > -.2 || FVector::DotProduct(ToBay, Aim) < 0.
		|| FMath::Abs(FVector::CrossProduct(ToBay, Aim.GetSafeNormal2D()).Z) > BayWidth * .5 + ShoulderAllowance)
	{
		return false;
	}
	return !GetWorld()->LineTraceTestByChannel(Eye, Point, ECC_Visibility,
		FCollisionQueryParams{ SCENE_QUERY_STAT(RangeEquipmentWall), false, &Operator });
}

int32 ARangeEquipmentWall::FindBay(const APawn& Operator) const
{
	const auto* Controller{ Operator.GetController() };
	if (!Controller) return INDEX_NONE;
	const FTransform& Frame{ GetActorTransform() };
	const FVector Local{ Frame.InverseTransformPosition(Operator.GetActorLocation()) };
	if (Local.X <= Face || Local.X > Face + Reach || FMath::Abs(Local.Y) > Weapons.Num() * BayWidth * .5 + Reach)
	{
		return INDEX_NONE;
	}

	FVector Eye;
	FRotator View;
	Controller->GetPlayerViewPoint(Eye, View);
	const FVector Start{ Frame.InverseTransformPosition(Eye) };
	const FVector Ray{ Frame.InverseTransformVector(View.Vector()) };
	if (Start.X <= Face || Ray.X >= -.2) return INDEX_NONE;
	const FVector Point{ Start + Ray * ((Face - Start.X) / Ray.X) };
	if (FMath::Abs(Point.Z) > 115.) return INDEX_NONE;
	const int32 Bay{ FMath::FloorToInt32(Weapons.Num() * .5 - Point.Y / BayWidth) };
	return CanReach(Operator, Bay) ? Bay : INDEX_NONE;
}

const UEquipmentDefinition* ARangeEquipmentWall::GetReplacement(const APawn& Operator, int32 Bay,
	const UEquipmentInstance& Current) const
{
	if (!CanReach(Operator, Bay)) return nullptr;
	const auto* Weapon{ Weapons[Bay].Get() };
	return Weapon != Current.GetDefinition() && FitsSlot(*Weapon, Current) ? Weapon : nullptr;
}

void ARangeEquipmentWall::ShowSelection(int32 Bay, const UEquipmentInstance* Current)
{
	if (Bay == HighlightedBay && Current == HighlightedItem.Get()) return;
	HighlightedBay = Bay;
	HighlightedItem = Current;
	const bool bVisible{ Current && Weapons.IsValidIndex(Bay) && Weapons[Bay] };
	Highlight->SetVisibility(bVisible, true);
	if (!bVisible) return;

	Highlight->SetRelativeLocation(FVector{ Face + .5, BayCenter(Bay), 0. });
	const auto& Weapon{ *Weapons[Bay] };
	Prompt->SetXScale(1.f);
	if (&Weapon == Current->GetDefinition())
	{
		Prompt->SetText(NSLOCTEXT("Range", "Equipped", "EQUIPPED"));
	}
	else if (!FitsSlot(Weapon, *Current))
	{
		Prompt->SetText(NSLOCTEXT("Range", "OtherSlot", "SWITCH SLOT"));
	}
	else
	{
		// The operator can obscure the lower nameplate in the shoulder view.
		const auto* Meta{ Weapon.FindComponent<FEquipmentComponent_Metadata>() };
		Prompt->SetText(Meta ? FText::Format(NSLOCTEXT("Range", "SwapWeapon", "[F]  {0}"), Meta->DisplayName)
			: NSLOCTEXT("Range", "Swap", "[F]  SWAP"));
		const double Width{ Prompt->GetTextLocalSize().Y };
		if (Width > 110.) Prompt->SetXScale(static_cast<float>(110. / Width));
	}
}

#if WITH_DEV_AUTOMATION_TESTS

#include "EquipmentReloadTracking.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEquipmentXRReloadCrossing, "Equipment.XR.Reload.Crossing",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEquipmentXRReloadCrossing::RunTest(const FString&)
{
	FEquipmentReloadAnchor Anchor;
	FEquipmentReloadStroke Stroke;
	FEquipmentReloadPose Pose;
	auto Move = [&](double X, double Y = 0)
	{
		Pose.Position = FVector{ X, Y, 0 };
		Pose.ServerTime += 0.03;
		return Stroke.Observe(Anchor, Pose, FTransform::Identity, FVector::ZeroVector, Pose.ServerTime);
	};
	TestFalse(TEXT("Held inside"), Move(7));
	TestFalse(TEXT("Reverse"), Move(-3));
	TestFalse(TEXT("Jitter"), Move(-1));
	TestFalse(TEXT("Short"), Move(5.5));
	TestTrue(TEXT("Cross"), Move(6));
	TestFalse(TEXT("Persistent overlap"), Move(6));
	TestFalse(TEXT("Withdraw"), Move(-3));
	TestFalse(TEXT("Spent stroke"), Move(6));
	Stroke = {};
	TestFalse(TEXT("Outside radius"), Move(-3, 10));
	TestFalse(TEXT("No preload"), Move(7));
	TestFalse(TEXT("Arm"), Move(-3));
	Pose.ServerTime -= 0.06;
	TestFalse(TEXT("Reordered"), Move(7));
	Pose.ServerTime += 0.09;
	TestFalse(TEXT("Stale"), Stroke.Observe(Anchor, Pose, FTransform::Identity, FVector::ZeroVector, Pose.ServerTime + 1));
	TestFalse(TEXT("Out of reach"), Move(150));
	TestFalse(TEXT("Jumps disarm"), Move(7));
	Stroke = {};
	Pose.Orientation = FQuat{ FVector::UpVector, UE_DOUBLE_PI };
	TestFalse(TEXT("Misaligned"), Move(-3));
	Pose.Orientation = FQuat::Identity;
	TestFalse(TEXT("No aligned preload"), Move(6));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEquipmentXRReloadControls, "Equipment.XR.Reload.MechanicalControls",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEquipmentXRReloadControls::RunTest(const FString&)
{
	for (auto Motion : { EEquipmentReloadMotion::PullReturn, EEquipmentReloadMotion::Eject,
		EEquipmentReloadMotion::Close, EEquipmentReloadMotion::Seat })
	{
		FEquipmentReloadAnchor Anchor;
		Anchor.Motion = Motion;
		FEquipmentReloadStroke Stroke;
		FEquipmentReloadPose Pose;
		const bool bPull{ Motion == EEquipmentReloadMotion::PullReturn };
		const bool bOutward{ bPull || Motion == EEquipmentReloadMotion::Eject };
		const FTransform Weapon{ FQuat{ FVector::UpVector, 0.5 }, FVector{ 10, 20, 5 } };
		auto Move = [&](double X)
		{
			Pose.Position = Weapon.TransformPosition(FVector{ X, 0, 0 });
			Pose.Orientation = Weapon.GetRotation();
			Pose.ServerTime += 0.02;
			return Stroke.Observe(Anchor, Pose, Weapon, FVector::ZeroVector, Pose.ServerTime);
		};
		TestFalse(TEXT("Preload"), Move(bOutward ? 0 : -3));
		TestFalse(TEXT("Insufficient"), Move(bOutward ? -4 : 4));
		TestEqual(TEXT("Threshold"), Move(bOutward ? -7 : 7), !bPull);
		TestEqual(TEXT("Return"), Move(0), bPull);
		TestFalse(TEXT("No repeat"), Move(0));
	}
	return true;
}

#endif

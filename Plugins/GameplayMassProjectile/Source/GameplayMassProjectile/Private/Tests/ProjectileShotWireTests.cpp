#include "ProjectileNetTypes.h"

#if WITH_AUTOMATION_TESTS
#include "CoreTypes.h"
#include "Misc/AutomationTest.h"
#include "ProjectileTypes.h"
#include "UObject/CoreNet.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FProjectileShotWireTest, "GameplayMassProjectile.Net.ShotWire",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FProjectileShotWireTest::RunTest(const FString& Parameters)
{
	const auto RoundTrip{ [this](auto& In, auto& Out, bool bExpectValid = true)
	{
		FNetBitWriter Writer{ nullptr, 2048 };
		bool bSuccess{};
		In.NetSerialize(Writer, nullptr, bSuccess);
		TestEqual(TEXT("Write validation"), bSuccess && !Writer.IsError(), bExpectValid);
		FNetBitReader Reader{ nullptr, Writer.GetData(), Writer.GetNumBits() };
		Out.NetSerialize(Reader, nullptr, bSuccess);
		TestEqual(TEXT("Read validation"), bSuccess && !Reader.IsError(), bExpectValid);
		TestTrue(TEXT("Entire record consumed"), Reader.AtEnd());
		return Writer.GetNumBits();
	} };

	FProjectileNetLaunch Launch;
	FProjectileNetLaunch Copy;
	Launch.PredictionId = 51;
	const int64 LegacyBits{ RoundTrip(Launch, Copy) };
	Launch.Token = { 9, 38, MAX_uint16, 64 };
	TestEqual(TEXT("Only the token adds bits"), RoundTrip(Launch, Copy) - LegacyBits, int64{ 88 });
	TestTrue(TEXT("Bound token round trip"), Copy.Token == Launch.Token);
	Launch.Token.PelletCount = 0;
	RoundTrip(Launch, Copy, false);
	Launch.Token.PelletCount = 65;
	RoundTrip(Launch, Copy, false);
	Launch.Token.PelletCount = 64;
	Launch.PredictionId = MAX_uint32 - 62;
	RoundTrip(Launch, Copy, false);
	Launch.PredictionId = MAX_uint32 - 63;
	RoundTrip(Launch, Copy);
	Launch.Token = {};
	TestEqual(TEXT("Unbound wire size"), RoundTrip(Launch, Copy), LegacyBits);
	TestFalse(TEXT("Unbound resets prior token"), Copy.Token.IsBound());
	Launch.NetworkId = 99;
	Launch.PelletCount = 64;
	Launch.PelletSpreadHalfAngleQ = 775;
	RoundTrip(Launch, Copy);
	TestEqual(TEXT("Multicast count"), Copy.PelletCount, Launch.PelletCount);
	TestEqual(TEXT("Multicast cone"), Copy.PelletSpreadHalfAngleQ, Launch.PelletSpreadHalfAngleQ);

	FProjectilePredictionAck Ack;
	FProjectilePredictionAck Reply;
	Ack.PredictionId = 51;
	Ack.NetworkId = 99;
	Ack.PelletCount = 64;
	Ack.bAccepted = true;
	Ack.ServerSpeedOverrideQ = 301;
	Ack.ServerSpreadSeed = 987654;
	Ack.ServerPelletSpreadHalfAngleQ = 1250;
	RoundTrip(Ack, Reply);
	TestEqual(TEXT("Count"), Reply.PelletCount, Ack.PelletCount);
	TestEqual(TEXT("Cone"), Reply.ServerPelletSpreadHalfAngleQ, Ack.ServerPelletSpreadHalfAngleQ);
	TestEqual(TEXT("Speed"), Reply.ServerSpeedOverrideQ, Ack.ServerSpeedOverrideQ);
	TestEqual(TEXT("Seed"), Reply.ServerSpreadSeed, Ack.ServerSpreadSeed);
	Ack.PelletCount = 65;
	RoundTrip(Ack, Reply, false);
	Ack.bAccepted = false;
	Ack.NetworkId = 0;
	TestEqual(TEXT("Rejected block only sends IDs and decision"), RoundTrip(Ack, Reply), int64{ 65 });
	TestEqual(TEXT("Rejected reset"), Reply.ServerSpreadSeed, 0u);

	FProjectileNetTerminalEvent Terminal;
	FProjectileNetTerminalEvent Outcome;
	Terminal.NetworkId = 99;
	Terminal.OwnerPlayerIndex = 7;
	Terminal.OwnerPredictionId = 51;
	const int64 OwnerBits{ RoundTrip(Terminal, Outcome) };
	TestEqual(TEXT("Owner prediction"), Outcome.OwnerPredictionId, 51u);
	Terminal.OwnerPredictionId = 0;
	TestEqual(TEXT("Optional ID"), OwnerBits - RoundTrip(Terminal, Outcome), int64{ 32 });
	TestEqual(TEXT("Optional ID cleared"), Outcome.OwnerPredictionId, 0u);
	return true;
}
#endif

// Automated tests and shot lists, run from the command line. Ports of the Godot project's
// tests/smoke_test.gd, freecam_test.gd, grades_test.gd and shot_list.gd.
//
//   -test=smoke     loads the data, builds every batch and steps the timeline (no frames needed)
//   -test=freecam   starts flying, moves with W, V lands on the ground, Esc gives the overview
//   -test=grades    ground between existing and design grade during Rough Grade, ground clicks,
//                   walking on the part-graded ground, design grade after grading
//   -shotlist=<list.json> -out=<folder>   renders a list of views in one run (needs a renderer)
//
// The tests print "  ok    ..." / "  FAIL  ..." lines and "<NAME> TEST PASSED" or "... FAILED" to
// the log and quit with exit code 0 or 1. They run headless with -nullrhi; Scripts\test.bat runs
// all three with a fixed 60 fps time step (-UseFixedTimeStep -FPS=60) so frame counts match Godot's.

#include "Game/Habersham4DGameMode.h"
#include "Habersham4D.h"
#include "Data/HabershamCoords.h"
#include "View/ElementsActor.h"
#include "View/WeatherActor.h"
#include "Sim/SiteGround.h"
#include "Pawns/OrbitPawn.h"
#include "Pawns/WalkPawn.h"
#include "Game/HabershamPlayerController.h"
#include "Pawns/CartPawn.h"
#include "Engine/OverlapResult.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"
#include "Engine/Texture2D.h"
#include "Framework/Application/SlateApplication.h"
#include "Widgets/SViewport.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "GameFramework/PlayerInput.h"
#include "InputKeyEventArgs.h"
#include "GenericPlatform/GenericPlatformInputDeviceMapper.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformTime.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"
#include "ShaderCompiler.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "ProceduralMeshComponent.h"

namespace
{
	FString TestStr(const TSharedPtr<FJsonObject>& O, const TCHAR* Key)
	{
		const TSharedPtr<FJsonValue> V = O->TryGetField(Key);
		if (!V.IsValid() || V->IsNull()) { return FString(); }
		if (V->Type == EJson::Number) { return FString::SanitizeFloat(V->AsNumber(), 0); }
		FString S;
		V->TryGetString(S);
		return S;
	}

	FVector Vec3(const TSharedPtr<FJsonObject>& O, const TCHAR* Key)
	{
		const TArray<TSharedPtr<FJsonValue>>* A = nullptr;
		if (O->TryGetArrayField(Key, A) && A->Num() >= 3)
		{
			return FVector((*A)[0]->AsNumber(), (*A)[1]->AsNumber(), (*A)[2]->AsNumber());
		}
		return FVector::ZeroVector;
	}

	/** Even-odd point in polygon (Godot's Geometry2D.is_point_in_polygon). */
	bool InPolygon(const TArray<FVector2D>& Poly, const FVector2D& P)
	{
		bool bIn = false;
		for (int32 I = 0, J = Poly.Num() - 1; I < Poly.Num(); J = I++)
		{
			if (((Poly[I].Y > P.Y) != (Poly[J].Y > P.Y))
				&& (P.X < (Poly[J].X - Poly[I].X) * (P.Y - Poly[I].Y) / (Poly[J].Y - Poly[I].Y) + Poly[I].X))
			{
				bIn = !bIn;
			}
		}
		return bIn;
	}
}

void AHabersham4DGameMode::ReadTestArgs()
{
	const TCHAR* Cmd = FCommandLine::Get();
	FParse::Value(Cmd, TEXT("test="), TestName);
	TestName = TestName.ToLower();
	if (FParse::Value(Cmd, TEXT("shotlist="), ShotListPath))
	{
		ShotListPath = FPaths::ConvertRelativePathToFull(FPaths::LaunchDir(), ShotListPath);
		FParse::Value(Cmd, TEXT("out="), ShotListOut);
		ShotListOut = ShotListOut.IsEmpty() ? FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("shots"))
			: FPaths::ConvertRelativePathToFull(FPaths::LaunchDir(), ShotListOut);
	}
	if (!TestName.IsEmpty())
	{
		UE_LOG(LogHabersham, Display, TEXT("Running the %s test"), *TestName);
	}
}

void AHabersham4DGameMode::ExitWithCode(int32 Code)
{
	// A clean exit always returns 0 from the editor binary, so a failure ends the process with
	// its code once the log is flushed (Scripts\test.bat reads it).
	if (Code == 0)
	{
		FPlatformMisc::RequestExit(false);
		return;
	}
	if (GLog) { GLog->Flush(); }
	FPlatformMisc::RequestExitWithStatus(true, (uint8)Code);
}

void AHabersham4DGameMode::Check(bool bOk, const FString& What)
{
	UE_LOG(LogHabersham, Display, TEXT("%s%s"), bOk ? TEXT("  ok    ") : TEXT("  FAIL  "), *What);
	if (!bOk) { ++TestFailures; }
}

void AHabersham4DGameMode::EndTest(bool bOk)
{
	const FString Name = TestName.ToUpper();
	if (bOk)
	{
		UE_LOG(LogHabersham, Display, TEXT("%s TEST PASSED"), *Name);
	}
	else
	{
		UE_LOG(LogHabersham, Error, TEXT("%s TEST FAILED (%d)"), *Name, FMath::Max(1, TestFailures));
	}
	TestName.Empty();
	ExitWithCode(bOk ? 0 : 1);
}

void AHabersham4DGameMode::TestKey(const FKey& Key, bool bDown)
{
	AHabershamPlayerController* PC = Controller();
	if (PC == nullptr) { return; }
	FViewport* VP = GEngine && GEngine->GameViewport ? GEngine->GameViewport->Viewport : nullptr;
	const FInputDeviceId Device = IPlatformInputDeviceMapper::Get().GetDefaultInputDevice();
	PC->InputKey(FInputKeyEventArgs(VP, Device, Key, bDown ? IE_Pressed : IE_Released, FPlatformTime::Cycles64()));
}

void AHabersham4DGameMode::TestTap(const FKey& Key)
{
	TestKey(Key, true);
	TestRelease.Add(Key);
}

void AHabersham4DGameMode::TickTests()
{
	// A tapped key goes up on the next frame, after the pawn has seen it go down.
	for (const FKey& K : TestReleaseNow) { TestKey(K, false); }
	TestReleaseNow = MoveTemp(TestRelease);
	TestRelease.Reset();
	if (TestWait > 0)
	{
		--TestWait;
		return;
	}
	if (TestName == TEXT("smoke")) { TestSmoke(); }
	else if (TestName == TEXT("freecam")) { TestFreecam(); }
	else if (TestName == TEXT("grades")) { TestGrades(); }
	else if (TestName == TEXT("header")) { TestHeader(); }
	else if (TestName == TEXT("day")) { TestDay(); }
	else if (TestName == TEXT("doors")) { TestDoors(); }
	else if (TestName == TEXT("patio")) { TestPatioDoors(); }
	else if (TestName == TEXT("walk")) { TestWalk(); }
	else if (TestName == TEXT("lights")) { TestLights(); }
	else if (TestName == TEXT("weather")) { TestWeather(); }
	else if (TestName == TEXT("mirrors")) { TestMirrors(); }
	else if (TestName == TEXT("colors")) { TestColors(); }
	else if (TestName == TEXT("takeoff")) { TestTakeoff(); }
	else if (TestName == TEXT("cameras")) { TestCameras(); }
	else if (TestName == TEXT("bugnote")) { TestBugNote(); }
	else if (TestName == TEXT("bugstatus")) { TestBugStatus(); }
	else if (TestName == TEXT("reload")) { TestReload(); }
	else if (TestName == TEXT("carts")) { TestCarts(); }
	else if (TestName == TEXT("cartroom")) { TestCartRoom(); }
	else if (TestName == TEXT("carthits")) { TestCartHits(); }
	else if (TestName == TEXT("cartshots")) { TestCartShots(); }
	else if (TestName == TEXT("steps")) { TestSteps(); }
	else if (TestName == TEXT("radios")) { TestRadios(); }
	else if (TestName == TEXT("plans")) { TestPlans(); }
	else if (TestName == TEXT("plannotes")) { TestPlanNotes(); }
	else if (TestName == TEXT("bodycam")) { TestBodycam(); }
	else if (TestName == TEXT("zombies") || TestName == TEXT("zombiedoors")) { TestZombies(); }
	else if (TestName == TEXT("weapons")) { TestWeapons(); }
	else if (TestName == TEXT("shapes")) { TestShapes(); }
	else if (TestName == TEXT("guns")) { TestGuns(); }
	else if (TestName == TEXT("rounds")) { TestRounds(); }
	else if (TestName == TEXT("crowd")) { TestCrowd(); }
	else if (TestName == TEXT("breach")) { TestBreach(); }
	else if (TestName == TEXT("boards")) { TestBoards(); }
	else if (TestName == TEXT("furniture")) { TestFurniture(); }
	else if (TestName == TEXT("floors")) { TestFloors(); }
	else if (TestName == TEXT("windows")) { TestWindows(); }
	else if (TestName == TEXT("voices")) { TestVoices(); }
	else if (TestName == TEXT("move")) { TestMoves(); }
	else if (!TestName.IsEmpty())
	{
		UE_LOG(LogHabersham, Error, TEXT("Unknown test '%s' (smoke, freecam or grades)"), *TestName);
		EndTest(false);
	}
	else if (!ShotListPath.IsEmpty()) { TickShotList(); }
}

// ---------------------------------------------------------------- smoke (smoke_test.gd)

void AHabersham4DGameMode::TestSmoke()
{
	Check(LoadError.IsEmpty(), LoadError.IsEmpty() ? FString(TEXT("schedule and registry load")) : LoadError);
	if (!LoadError.IsEmpty()) { EndTest(false); return; }
	Check(Store.Activities.Num() > 1000, FString::Printf(TEXT("activities loaded: %d"), Store.Activities.Num()));
	Check(Reg->Num() > 20000, FString::Printf(TEXT("elements: %d (%d fixture models, %d v2)"), Reg->Num(), Reg->ModelsLoaded, Reg->ModelsV2));
	int32 Linked = 0;
	for (int32 I = 0; I < Reg->Num(); ++I) { Linked += Engine.IsLinked(I) ? 1 : 0; }
	UE_LOG(LogHabersham, Display, TEXT("  elements with a build link: %d of %d (the rest are core categories the schedule does not cover)"), Linked, Reg->Num());
	Check(Linked > Reg->Num() * 0.98, TEXT("at least 98% of elements are linked"));
	FHabershamOptions O;
	int32 LastBuilt = -1;
	bool bMonotonic = true;
	const double Step = (Store.RangeFinish - Store.RangeStart) / 12.0;
	for (int32 K = 0; K < 13; ++K)
	{
		const double Tt = Store.RangeStart + Step * K;
		const double Clock = FPlatformTime::Seconds();
		const FHabershamStats S = Engine.Apply(Tt, O);
		UE_LOG(LogHabersham, Display, TEXT("  %s  built %5d  in progress %4d  not started %5d  behind %3d   (%d ms)"),
			*FScheduleStore::DateText(Tt), S.Built, S.InProgress, S.NotStarted, S.Behind, (int32)((FPlatformTime::Seconds() - Clock) * 1000.0));
		if (S.Built < LastBuilt) { bMonotonic = false; }
		LastBuilt = S.Built;
	}
	Check(bMonotonic, TEXT("built count never drops as time moves forward"));
	const FHabershamStats End = Engine.Apply(Store.RangeFinish + FScheduleStore::Day, O);
	Check(End.NotStarted == 0 && End.InProgress == 0, TEXT("everything is built after the last finish"));
	// Apartments: one record per apartment floor, each with light fixtures and a place to stand.
	Check(Apartments.Num() == 108, FString::Printf(TEXT("apartment floors for walk mode: %d (9 buildings of 12)"), Apartments.Num()));
	TMap<FString, int32> LightCount;
	int32 Signs = 0;
	for (const TSharedPtr<FJsonObject>& R : Reg->Records)
	{
		if (R->HasField(TEXT("light")) && R->HasField(TEXT("unit")))
		{
			LightCount.FindOrAdd(TestStr(R, TEXT("building")) + TEXT("|") + TestStr(R, TEXT("level")) + TEXT("|") + TestStr(R, TEXT("unit")))++;
		}
		if (TestStr(R, TEXT("category")) == TEXT("unit_signage") && TestStr(R, TEXT("sign")) != TEXT("building")) { ++Signs; }
	}
	int32 Dark = 0;
	int32 Inside = 0;
	for (const TSharedPtr<FJsonObject>& A : Apartments)
	{
		if (!LightCount.Contains(TestStr(A, TEXT("building")) + TEXT("|") + TestStr(A, TEXT("level")) + TEXT("|") + TestStr(A, TEXT("unit")))) { ++Dark; }
		TArray<FVector2D> Poly;
		const TArray<TSharedPtr<FJsonValue>>* Corners = nullptr;
		if (A->TryGetArrayField(TEXT("corners_m"), Corners))
		{
			for (const TSharedPtr<FJsonValue>& C : *Corners) { Poly.Add(FVector2D(C->AsArray()[0]->AsNumber(), C->AsArray()[1]->AsNumber())); }
		}
		const FVector Sp = Vec3(A, TEXT("spawn_m"));
		if (InPolygon(Poly, FVector2D(Sp.X, Sp.Z))) { ++Inside; }
	}
	Check(Dark == 0, FString::Printf(TEXT("every apartment floor has light fixtures (%d without)"), Dark));
	UE_LOG(LogHabersham, Display, TEXT("  unit entry signs: %d"), Signs);
	Check(Signs >= 80, TEXT("unit entry signs placed"));
	Check(Inside >= Apartments.Num() * 0.9, FString::Printf(TEXT("walk start points inside their apartment: %d of %d"), Inside, Apartments.Num()));
	Check(Ground && Ground->IsBuilt(), TEXT("terrain grid present"));
	bDirty = true;
	EndTest(TestFailures == 0);
}

// ---------------------------------------------------------------- free cam (freecam_test.gd)

void AHabersham4DGameMode::TestFreecam()
{
	switch (TestStep++)
	{
	case 0:
		TestWait = 5;
		break;
	case 1:
		UE_LOG(LogHabersham, Display, TEXT("  roaming=%d flying=%d"), bRoaming, Walker->bFlying);
		Check(bRoaming && Walker->bFlying, TEXT("starts in free cam, flying"));
		TestP0 = Walker->FeetPosition();
		TestKey(EKeys::W, true);
		TestWait = 30;
		break;
	case 2:
	{
		TestKey(EKeys::W, false);
		const double Moved = FVector::Dist(Walker->FeetPosition(), TestP0);
		Check(Moved > 1.0, FString::Printf(TEXT("W flies forward: %.1f m"), Moved));
		Walker->SetFeetPosition(FVector(10.0, 20.0, 5.0));   // the green between the two lots
		TestTap(EKeys::V);
		TestWait = 20;
		break;
	}
	case 3:
	{
		const double Gy = Ground->HeightAt(10.0, 5.0);
		const double Y = Walker->FeetPosition().Y;
		Check(!Walker->bFlying && FMath::Abs(Y - Gy) < 0.6, FString::Printf(TEXT("V lands on the ground: flying=%d y=%.2f ground=%.2f"), Walker->bFlying, Y, Gy));
		TestTap(EKeys::V);
		TestTap(EKeys::T);
		TestWait = 3;
		break;
	}
	case 4:
		Check(Walker->bFlying, TEXT("V again flies"));
		Check(!bShowFps, TEXT("T hides the FPS counter"));
		TestEsc = 0;
		[[fallthrough]];   // on to the Esc presses
	case 5:
		// First Esc frees the mouse (when captured), the next leaves free cam; allow one extra.
		if (bRoaming && TestEsc < 3)
		{
			++TestEsc;
			TestTap(EKeys::Escape);
			TestWait = 4;
			TestStep = 5;
			break;
		}
		{
			AHabershamPlayerController* PC = Controller();
			const bool bOrbit = PC && PC->GetPawn() == OrbitPawn();
			UE_LOG(LogHabersham, Display, TEXT("  overview: roaming=%d orbit camera=%d"), bRoaming, bOrbit);
			Check(!bRoaming && bOrbit, TEXT("Esc gives the orbit overview"));
		}
		EndTest(TestFailures == 0);
		break;
	default:
		break;
	}
}

// ---------------------------------------------------------------- grades (grades_test.gd)

void AHabersham4DGameMode::TestGrades()
{
	switch (TestStep++)
	{
	case 0:
		TestWait = 5;
		break;
	case 1:
	{
		T = FScheduleStore::ToUnix(TEXT("2026-11-13"));
		bGrades = true;
		Refresh();
		UE_LOG(LogHabersham, Display, TEXT("  blend during Rough Grade: %.2f"), Ground->Blend);
		Check(Ground->Blend > 0.05 && Ground->Blend < 0.85, TEXT("ground part way to design grade during Rough Grade"));
		// the point with the most cut
		double Most = 0.0;
		TestBest = FVector2D::ZeroVector;
		for (int32 X = -200; X < 220; X += 4)
		{
			for (int32 Z = -58; Z < 58; Z += 4)
			{
				const double D = Ground->ExistingAt(X, Z) - Ground->DesignAt(X, Z);
				if (D > Most) { Most = D; TestBest = FVector2D(X, Z); }
			}
		}
		const double Ft = HabershamCoords::Ft;
		const double Ex = Ground->ExistingAt(TestBest.X, TestBest.Y) / Ft + Ground->DatumFt;
		const double De = Ground->DesignAt(TestBest.X, TestBest.Y) / Ft + Ground->DatumFt;
		const double Now = Ground->HeightAt(TestBest.X, TestBest.Y) / Ft + Ground->DatumFt;
		UE_LOG(LogHabersham, Display, TEXT("  most cut at (%.0f, %.0f): existing %.1f, design %.1f, now %.1f ft"), TestBest.X, TestBest.Y, Ex, De, Now);
		Check(Ex > Now && Now > De, TEXT("existing > on this date > design where the most cut is"));
		const FVector From(TestBest.X, 80.0, TestBest.Y + 30.0);
		const FVector To(TestBest.X, Ground->HeightAt(TestBest.X, TestBest.Y), TestBest.Y);
		FVector Hit;
		const bool bHit = Ground->RayHit(From, (To - From).GetSafeNormal(), 1000.0, Hit);
		UE_LOG(LogHabersham, Display, TEXT("  ray hit (%.2f, %.2f, %.2f), ground there %.2f"), Hit.X, Hit.Y, Hit.Z, To.Y);
		Check(bHit && FMath::Abs(Hit.Y - Ground->HeightAt(Hit.X, Hit.Z)) < 0.05, TEXT("a ray meets the current ground"));
		ShowGround(Hit);
		Check(InfoText.Contains(TEXT("Design (finished) grade")), TEXT("a ground click reports the grades"));
		TArray<FString> InfoLines;
		InfoText.ParseIntoArray(InfoLines, TEXT("\n"));
		if (InfoLines.Num() > 3) { UE_LOG(LogHabersham, Display, TEXT("  %s"), *InfoLines[3]); }
		EnterFree(false);
		TestWait = 2;
		break;
	}
	case 2:
		Walker->SetFeetPosition(FVector(TestBest.X, Ground->HeightAt(TestBest.X, TestBest.Y) + 4.0, TestBest.Y));
		TestTap(EKeys::V);
		TestWait = 25;
		break;
	case 3:
	{
		const FVector F = Walker->FeetPosition();
		const double Gy = Ground->HeightAt(F.X, F.Z);
		UE_LOG(LogHabersham, Display, TEXT("  walking at y %.2f, ground %.2f"), F.Y, Gy);
		Check(!Walker->bFlying && FMath::Abs(F.Y - Gy) < 0.6, TEXT("walking lands on the part-graded ground"));
		T = FScheduleStore::ToUnix(TEXT("2027-06-01"));
		Refresh();
		UE_LOG(LogHabersham, Display, TEXT("  blend after grading: %.2f"), Ground->Blend);
		Check(FMath::IsNearlyEqual(Ground->Blend, 1.0), TEXT("ground at design grade after grading"));
		EndTest(TestFailures == 0);
		break;
	}
	default:
		break;
	}
}

// ---------------------------------------------------------------- live header

void AHabersham4DGameMode::TestHeader()
{
	if (TestStep++ == 0) { EnterFree(false); TestWait = 2; return; }
	int32 Right = 0;
	for (int32 I = 0; I < Apartments.Num(); ++I)
	{
		const FVector S = Vec3(Apartments[I], TEXT("spawn_m"));
		const FHabershamWhere W = WhereIs(S + FVector(0.0, AHabershamWalkPawn::Eye, 0.0));
		if (W.Apartment == I) { ++Right; }
		else { UE_LOG(LogHabersham, Display, TEXT("  %s: header says %d"), *ApartmentLabels[I], W.Apartment); }
	}
	// Two start points can sit just outside the drawn outline (the smoke test allows the same).
	Check(Right >= Apartments.Num() * 0.9, FString::Printf(TEXT("header names the apartment at its start point: %d of %d"), Right, Apartments.Num()));
	const FString Before = WalkLabel;
	Walker->SetFeetPosition(Vec3(Apartments[0], TEXT("spawn_m")));
	UpdateHeader();
	const FString First = WalkLabel;
	Check(First.Contains(TestStr(Apartments[0], TEXT("unit"))) && First != Before, TEXT("header changes on moving into an apartment: ") + First);
	Walker->SetFeetPosition(Vec3(Apartments.Last(), TEXT("spawn_m")));
	UpdateHeader();
	Check(WalkLabel.Contains(TestStr(Apartments.Last(), TEXT("unit"))), TEXT("and follows into another building: ") + WalkLabel);
	Walker->SetFeetPosition(FVector(-13.0, 3.0, 70.0));
	UpdateHeader();
	Check(WalkLabel.StartsWith(TEXT("Site")), TEXT("outside it gives the nearest building: ") + WalkLabel);
	UE_LOG(LogHabersham, Display, TEXT("  %s"), *WalkDetail);
	EndTest(TestFailures == 0);
}

// ---------------------------------------------------------------- time of day

void AHabersham4DGameMode::TestDay()
{
	switch (TestStep++)
	{
	case 0:
		TestWait = 3;
		break;
	case 1:
	{
		// Geometry that must hold at latitude 32.43 N whatever the source: noon heights at the
		// solstices (90 - lat +/- 23.44), about 14 h 15 m and 10 h 3 m of daylight.
		const double Jun = FScheduleStore::ToUnix(TEXT("2026-06-21"));
		const double Dec = FScheduleStore::ToUnix(TEXT("2026-12-21"));
		const FHabershamSun J = SunAt(Jun, 12.0), D = SunAt(Dec, 12.0);
		const FHabershamSun Jn = SunAt(Jun, (J.Sunrise + J.Sunset) * 0.5), Dn = SunAt(Dec, (D.Sunrise + D.Sunset) * 0.5);
		Check(FMath::Abs(Jn.Elevation - 81.01) < 0.3 && FMath::Abs(Dn.Elevation - 34.13) < 0.3, FString::Printf(TEXT("noon sun %.1f deg in June, %.1f in December"), Jn.Elevation, Dn.Elevation));
		Check(FMath::Abs(Dn.Azimuth - 180.0) < 1.0 && Dn.ToSun.Z > 0.5, TEXT("December noon sun is due south"));
		Check(FMath::Abs(J.Sunset - J.Sunrise - 14.28) < 0.1 && FMath::Abs(D.Sunset - D.Sunrise - 10.05) < 0.1,
			FString::Printf(TEXT("June 21 %s to %s, December 21 %s to %s"), *ClockText(J.Sunrise), *ClockText(J.Sunset), *ClockText(D.Sunrise), *ClockText(D.Sunset)));
		const FHabershamSun M = SunAt(Jun, J.Sunrise + 1.0);
		Check(M.ToSun.X > 0.5, TEXT("the sun rises in the east"));
		Check(J.bDaylightTime && !D.bDaylightTime, TEXT("daylight time in June, standard time in December"));
		Check(!bSunClock, TEXT("starts in the standard daylight"));
		SetHour(0.0);
		ApplyLighting();
		Check(DayK == 0.0f && SkyK < 0.01f, TEXT("no sun or sky light at midnight"));
		SetHour(12.0);
		ApplyLighting();
		Check(DayK > 0.99f, TEXT("full sun at noon"));
		TestP0.X = Hour;
		T = FMath::Clamp(FScheduleStore::ToUnix(TEXT("2027-03-01")), T0, T1);
		SetPlaying(true);
		TestWait = 60;
		break;
	}
	case 2:
		SetPlaying(false);
		Check(FMath::Abs(Hour - TestP0.X - 24.0 / DayLength) < 0.15, FString::Printf(TEXT("one second of timelapse moves the clock %.2f h"), Hour - TestP0.X));
		EndTest(TestFailures == 0);
		break;
	default:
		break;
	}
}

// ---------------------------------------------------------------- doors

void AHabersham4DGameMode::TestDoors()
{
	// A front door: the walker stands in front of it, opens and closes it, and walks at it.
	static int32 Front = -1;
	static FVector Out;
	switch (TestStep++)
	{
	case 0:
	{
		Check(Doors.Num() > 650, FString::Printf(TEXT("doors that open and close: %d (%d stay as drawn)"), Doors.Num(), DoorsFixed));
		T = T1;
		EnterFree(false);
		Refresh();
		SetAllDoors(false);
		TestWait = 240;
		break;
	}
	case 1:
	{
		int32 InFrame = 0, Swing = 0;
		for (const FDoor& D : Doors)
		{
			if (D.bGarage) { continue; }
			++Swing;
			const FBox B = Reg->Boxes[D.Record];
			// Closed, the leaf sits inside its frame's outline.
			if (D.Open == 0.0 && FVector::Dist2D(FVector(B.GetCenter().X, B.GetCenter().Z, 0), FVector(D.Opening.GetCenter().X, D.Opening.GetCenter().Z, 0)) < 0.03
				&& D.Opening.ExpandBy(0.03).IsInside(FVector(B.Min.X, D.Opening.GetCenter().Y, B.Min.Z)) && D.Opening.ExpandBy(0.03).IsInside(FVector(B.Max.X, D.Opening.GetCenter().Y, B.Max.Z)))
			{
				++InFrame;
			}
		}
		Check(InFrame >= Swing - 5, FString::Printf(TEXT("closed leaves sit in their frames: %d of %d"), InFrame, Swing));
		for (int32 I = 0; I < Doors.Num() && Front < 0; ++I)
		{
			if (TestStr(Reg->Records[Doors[I].Record], TEXT("category")) == TEXT("ext_unit_doors") && TestStr(Reg->Records[Doors[I].Record], TEXT("level")) == TEXT("L1")) { Front = I; }
		}
		if (Front < 0) { Check(false, TEXT("a front door was found")); EndTest(false); return; }
		const FDoor& D = Doors[Front];
		const double R = FMath::DegreesToRadians(D.ClosedRot);
		Out = FVector(FMath::Sin(R), 0.0, FMath::Cos(R));
		if (FVector::DotProduct(Out, D.OpenAt - D.ClosedAt) > 0.0) { Out = -Out; }   // the side the leaf does not swing to
		Walker->SetFeetPosition(D.ClosedAt + Out * 1.2 - FVector(0.0, 0.95, 0.0));
		TestTap(EKeys::V);
		Walker->Yaw = FMath::Atan2(Out.X, Out.Z);
		Walker->TurnTo(FMath::RadiansToDegrees(Walker->Yaw), 0.0);
		TestWait = 20;
		break;
	}
	case 2:
		Check(DoorAimed == Front && DoorHint.Contains(TEXT("open")), TEXT("the crosshair offers to open the front door"));
		TestKey(EKeys::W, true);
		TestWait = 90;
		break;
	case 3:
	{
		TestKey(EKeys::W, false);
		const double Side = FVector::DotProduct(Walker->FeetPosition() - Doors[Front].ClosedAt, Out);
		Check(Side > 0.1, FString::Printf(TEXT("a closed door stops the walker (%.2f m in front)"), Side));
		TestTap(EKeys::O);
		TestWait = 60;
		break;
	}
	case 4:
		Check(Doors[Front].Open == 1.0, TEXT("O opens it"));
		TestKey(EKeys::W, true);
		TestWait = 90;
		break;
	case 5:
	{
		TestKey(EKeys::W, false);
		const double Side = FVector::DotProduct(Walker->FeetPosition() - Doors[Front].ClosedAt, Out);
		Check(Side < -0.2, FString::Printf(TEXT("and the walker goes through (%.2f m past)"), -Side));
		EndTest(TestFailures == 0);
		break;
	}
	default:
		break;
	}
}

// ---------------------------------------------------------------- walking in every apartment

void AHabersham4DGameMode::TestWalk()
{
	// In every apartment at the end of the job: the walker stays at its start point, then walks with W
	// in four directions. A trapped walker is thrown out of the start point or moves nowhere.
	static int32 Unit = 0, Turn = 0, Thrown = 0, Stuck = 0;
	static double Far = 0.0;
	static FVector Spawn;
	const int32 Phase = TestStep;
	static int32 Flight = 0, Climbed = 0;
	static TArray<TPair<FVector, FVector>> Flights;   // feet before the first tread, top tread
	if (Phase == 10)   // up every flight of stairs
	{
		if (Flight == 0 && Flights.Num() == 0)
		{
			TArray<FVector> Run;
			auto Close = [&]() { if (Run.Num() > 5) { const FVector D = ((Run.Last() - Run[0]) * FVector(1, 0, 1)).GetSafeNormal(); Flights.Emplace(Run[0] - D * 0.7, Run.Last()); } Run.Reset(); };
			for (int32 I = 0; I < Reg->Num(); ++I)
			{
				if (TestStr(Reg->Records[I], TEXT("category")) != TEXT("stairs") || Reg->SizeOf(I).Y > 0.06) { continue; }   // treads only, not risers or stringers
				const FVector C = Reg->CenterOf(I);
				if (Run.Num() > 0 && (C.Y < Run.Last().Y || FVector::Dist(C, Run.Last()) > 0.6)) { Close(); }
				Run.Add(C);
			}
			Close();
		}
		if (Flight >= Flights.Num())
		{
			Check(Flights.Num() >= 18 && Climbed == Flights.Num(), FString::Printf(TEXT("climbs the stairs: %d of %d flights"), Climbed, Flights.Num()));
			EndTest(TestFailures == 0);
			return;
		}
		const FVector D = Flights[Flight].Value - Flights[Flight].Key;
		Walker->SetFeetPosition(Flights[Flight].Key + FVector(0.0, 0.1, 0.0));
		Walker->TurnTo(FMath::RadiansToDegrees(FMath::Atan2(-D.X, -D.Z)), 0.0);
		TestKey(EKeys::W, true);
		TestStep = 11;
		TestWait = 200;
		return;
	}
	if (Phase == 11)
	{
		TestKey(EKeys::W, false);
		const double Up = Flights[Flight].Value.Y - Walker->FeetPosition().Y;
		if (Up < 0.35) { ++Climbed; }
		else { UE_LOG(LogHabersham, Display, TEXT("  stuck on stairs %d: %.2f m below the top, at %s, top tread %s"), Flight, Up, *Walker->FeetPosition().ToString(), *Flights[Flight].Value.ToString()); }
		++Flight;
		TestStep = 10;
		return;
	}
	if (Phase == 0)
	{
		if (Unit >= Apartments.Num())
		{
			Check(Thrown == 0, FString::Printf(TEXT("the walker stays at the start point: %d of %d"), Unit - Thrown, Unit));
			Check(Stuck == 0, FString::Printf(TEXT("and can walk away from it: %d of %d"), Unit - Stuck, Unit));
			TestStep = 10;
			return;
		}
		T = T1;
		EnterWalk(Unit, false);
		Spawn = Walker->FeetPosition();
		Turn = 0;
		Far = 0.0;
		TestStep = 1;
		TestWait = 8;
		return;
	}
	if (Phase == 1)
	{
		if (FVector::Dist2D(FVector(Walker->FeetPosition().X, Walker->FeetPosition().Z, 0), FVector(Spawn.X, Spawn.Z, 0)) > 0.05 || FMath::Abs(Walker->FeetPosition().Y - Spawn.Y) > 0.3) { ++Thrown; UE_LOG(LogHabersham, Display, TEXT("  thrown: %s from %s to %s"), *TestStr(Apartments[Unit], TEXT("unit")), *Spawn.ToString(), *Walker->FeetPosition().ToString()); }
		TestStep = 2;
		return;
	}
	if (Phase == 2)
	{
		Walker->SetFeetPosition(Spawn);
		Walker->TurnTo(90.0 * Turn + 20.0, 0.0);
		TestKey(EKeys::W, true);
		TestStep = 3;
		TestWait = 40;
		return;
	}
	TestKey(EKeys::W, false);
	Far += FMath::Min(FVector::Dist(Walker->FeetPosition(), Spawn), 1.0) / 4.0;
	TestStep = 2;
	if (++Turn == 4)
	{
		if (Far < 0.6) { ++Stuck; UE_LOG(LogHabersham, Display, TEXT("  stuck: %s, %.2f m on average"), *TestStr(Apartments[Unit], TEXT("unit")), Far); }
		++Unit;
		TestStep = 0;
	}
}

// ---------------------------------------------------------------- light fixtures

void AHabersham4DGameMode::TestLights()
{
	switch (TestStep++)
	{
	case 0:
	{
		Check(LightTypes.Num() == 9 && !Profiles.Contains(nullptr), FString::Printf(TEXT("fixture types with a light profile: %d"), LightTypes.Num()));
		// The table's own lumens, summed over the sphere, must be the submitted lumens.
		for (const FLightType& Ty : LightTypes)
		{
			double Lm = 0.0;
			for (double V = 0.5; V < 180.0; V += 1.0)
			{
				for (double H = 2.5; H < 180.0; H += 5.0) { Lm += Ty.Candela(V, H) * FMath::Sin(FMath::DegreesToRadians(V)) * FMath::DegreesToRadians(1.0) * FMath::DegreesToRadians(5.0) * 2.0; }
			}
			Check(FMath::Abs(Lm / Ty.Lumens - 1.0) < 0.02, FString::Printf(TEXT("%-2s %6.0f lm of %6.0f listed  (%s)"), *Ty.Name, Lm, Ty.Lumens, *Ty.What));
		}
		int32 Outside = 0, Packs = 0;
		for (const FFixture& F : Fixtures) { Outside += F.bOutside ? 1 : 0; Packs += LightTypes[F.Type].Name == TEXT("WP1") ? 1 : 0; }
		// Outside: 216 type A on the apartments + 2 on the maintenance buildings (E2.20), 20 Q, 81 WP1, 18 WP,
		// 12 type M over the golf cart stalls (6 at Structure D, 3 each at buildings 12 and 13).
		// No light profile: the 27 type X emergency heads.
		Check(Outside == 218 + 20 + 81 + 18 + 12 && Packs == 81 && FansNoLight == 27, FString::Printf(TEXT("outside fixtures %d (%d of them breezeway wall packs WP1), emergency heads %d"), Outside, Packs, FansNoLight));
		T = T1;
		EnterFree(false);
		Refresh();
		SetHour(12.0);
		TestWait = 5;
		break;
	}
	case 1:
		Check(!OutsideLightsOn(), TEXT("the photocell has the outside lights off at noon"));
		SetHour(22.0);
		TestWait = 5;
		break;
	case 2:
	{
		Check(OutsideLightsOn() && LightsLit >= 80, FString::Printf(TEXT("and on at 10 PM: %d lights lit"), LightsLit));
		FcMap = 1;
		TestWait = 5;
		break;
	}
	case 3:
		Check(FcAverage > 0.05 && !FcLine.IsEmpty(), FcLine);
		T = T0;
		bDirty = true;
		TestWait = 5;
		break;
	case 4:
		Check(LightsLit == 0, TEXT("no light before any fixture is installed"));
		EndTest(TestFailures == 0);
		break;
	default:
		break;
	}
}

// ---------------------------------------------------------------- shot list (shot_list.gd)

void AHabersham4DGameMode::TickShotList()
{
	if (ShotIndex < 0)   // first call: read the list
	{
		FString Text;
		TArray<TSharedPtr<FJsonValue>> List;
		if (!FFileHelper::LoadFileToString(Text, *ShotListPath) || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), List))
		{
			UE_LOG(LogHabersham, Error, TEXT("Shot list not read: %s"), *ShotListPath);
			ShotListPath.Empty();
			ExitWithCode(1);
			return;
		}
		for (const TSharedPtr<FJsonValue>& V : List)
		{
			if (V->AsObject().IsValid()) { ShotList.Add(V->AsObject()); }
		}
		IFileManager::Get().MakeDirectory(*ShotListOut, true);
		bLeftPanel = false;
		bRightPanel = false;
		ShotIndex = 0;
		ShotPhase = 0;
		TestWait = 6;
		UE_LOG(LogHabersham, Display, TEXT("Shot list: %d views into %s"), ShotList.Num(), *ShotListOut);
		return;
	}
	if (ShotIndex >= ShotList.Num())
	{
		UE_LOG(LogHabersham, Display, TEXT("SHOT LIST DONE (%d views)"), ShotList.Num());
		ShotListPath.Empty();
		ExitWithCode(ShotListFailures == 0 ? 0 : 1);
		return;
	}
	const TSharedPtr<FJsonObject>& S = ShotList[ShotIndex];
	const FString Name = TestStr(S, TEXT("name"));
	const FString Png = FPaths::Combine(ShotListOut, Name + TEXT(".png"));
	const FVector E = Vec3(S, TEXT("eye"));
	double Yaw = 0.0, Pitch = -10.0;
	S->TryGetNumberField(TEXT("yaw"), Yaw);
	S->TryGetNumberField(TEXT("pitch"), Pitch);
	switch (ShotPhase)
	{
	case 0:   // go there
	{
		const FString When = TestStr(S, TEXT("date"));
		if (!When.IsEmpty()) { T = FMath::Clamp(FScheduleStore::ToUnix(When + TEXT("T12:00:00")), T0, T1); }
		if (S->HasField(TEXT("doors"))) { SetAllDoors(TestStr(S, TEXT("doors")) == TEXT("open")); }
		double At = 0.0;
		SetZombieMode(false);
		if (S->TryGetNumberField(TEXT("time"), At)) { SetHour(At); }
		const FString WalkTo = TestStr(S, TEXT("walk"));
		bool bWalk = false;
		if (!WalkTo.IsEmpty())
		{
			FString Unit = WalkTo, Level;
			WalkTo.Split(TEXT("@"), &Unit, &Level);
			for (int32 I = 0; I < Apartments.Num(); ++I)
			{
				if (TestStr(Apartments[I], TEXT("unit")) == Unit && (Level.IsEmpty() || TestStr(Apartments[I], TEXT("level")) == Level))
				{
					EnterWalk(I, false);
					bWalk = true;
					break;
				}
			}
			if (!bWalk) { UE_LOG(LogHabersham, Warning, TEXT("Shot %s: no apartment %s, flying instead"), *Name, *WalkTo); }
		}
		if (!bWalk)
		{
			EnterFree(false);
			Walker->StartFly(E, FVector(0, 0, -1), false);
			Walker->TurnTo(Yaw, Pitch);
		}
		S->TryGetNumberField(TEXT("footcandles"), FcMap);
		Opts.bHideGround = false;
		S->TryGetBoolField(TEXT("no_ground"), Opts.bHideGround);
		bLeftPanel = false;
		bRightPanel = false;
		S->TryGetBoolField(TEXT("panels"), bRightPanel);
		bDirty = true;
		ShotPhase = bWalk ? 1 : 4;
		TestWait = 2;
		break;
	}
	case 1:   // walking: stand at the eye position (the feet, as in Godot's list)
		Walker->SetFeetPosition(E);
		Walker->TurnTo(Yaw, Pitch);
		bDirty = true;
		ShotPhase = 4;
		break;
	case 4:   // the weather asked for, run ahead to the moment of the shot
	{
		Weather->Reset();
		Refresh();
		double V = 0.0, More = 0.0;
		Weather->bDepthMap = false;
		S->TryGetBoolField(TEXT("depth_map"), Weather->bDepthMap);
		const TArray<TSharedPtr<FJsonValue>>* A = nullptr;
		if (S->TryGetNumberField(TEXT("rain"), V)) { Weather->SetRain(V); More = 60.0; S->TryGetNumberField(TEXT("rain_minutes"), More); Weather->SkipRain(More); }
		if (S->TryGetNumberField(TEXT("wind"), V)) { Weather->SetWind(V); for (int32 K = 0; K < 40; ++K) { Weather->SkipWind(); } }
		if (S->TryGetNumberField(TEXT("tornado"), V) && S->TryGetArrayField(TEXT("through"), A))
		{
			More = 18.0;
			S->TryGetNumberField(TEXT("tornado_seconds"), More);
			Weather->StartTornado((int32)V, FVector((*A)[0]->AsNumber(), 0.0, (*A)[1]->AsNumber()));
			Weather->SkipTornado(More);
		}
		if (S->TryGetArrayField(TEXT("fire"), A))
		{
			const FVector P((*A)[0]->AsNumber(), (*A)[1]->AsNumber(), (*A)[2]->AsNumber());
			int32 Near = -1;
			double Best = 1e9;
			for (int32 I = 0; I < Reg->Num(); ++I) { if (Reg->IsVisibleRecord(I) && Reg->SizeOf(I).GetMax() < 5.0 && FVector::DistSquared(Reg->CenterOf(I), P) < Best) { Best = FVector::DistSquared(Reg->CenterOf(I), P); Near = I; } }
			if (!Weather->StartFire(Near)) { UE_LOG(LogHabersham, Warning, TEXT("Shot %s: nothing to burn there"), *Name); }
			More = 10.0;
			S->TryGetNumberField(TEXT("fire_minutes"), More);
			Weather->SkipFire(More);
		}
		// "zombies": true turns the mode on; "zombie": [meters ahead, meters to the right, moment], "zombie_does": "run".
		bool bZ = false;
		S->TryGetBoolField(TEXT("zombies"), bZ);
		SetZombieMode(false);
		PoseMoves(S);
		if (bZ) { Walker->TurnTo(Yaw, Pitch); SetZombieMode(true); PoseZombie(S); PoseHoles(S); PoseFloors(S); PoseBoards(S); PoseFurniture(S); }
		// "cart": one of the golf carts. "cart_view": "seat" or "chase" is the view while driving it; else "cart_eye" and
		// "cart_look" are points [ahead, right, up] of it in cm. "cart_move": [ahead, right] moves it out of its stall first.
		double CartNo = 0.0;
		if (S->TryGetNumberField(TEXT("cart"), CartNo) && Cart((int32)CartNo))
		{
			AHabershamCartPawn* Ca = Cart((int32)CartNo);
			auto Rel = [&S, Ca](const TCHAR* Key)
			{
				const FVector P = Vec3(S, Key);
				return Ca->GetActorLocation() + FRotator(0.0, Ca->Yaw, 0.0).RotateVector(P);
			};
			if (S->TryGetArrayField(TEXT("cart_move"), A))
			{
				Ca->SetActorLocation(Ca->GetActorLocation() + FRotator(0.0, Ca->Yaw, 0.0).RotateVector(FVector((*A)[0]->AsNumber(), (*A)[1]->AsNumber(), 0.0)));
				Ca->Settle();
			}
			double Turn = 0.0, Rolled = 0.0;   // "cart_steer": front wheels, degrees to the right; "cart_roll": all wheels
			S->TryGetNumberField(TEXT("cart_steer"), Turn);
			S->TryGetNumberField(TEXT("cart_roll"), Rolled);
			Ca->PoseWheels(Turn, Rolled);
			const FString View = TestStr(S, TEXT("cart_view"));
			if (!View.IsEmpty())
			{
				Ca->bDriverView = View == TEXT("seat");
				EnterCart((int32)CartNo);
			}
			else
			{
				const FVector From = HabershamCoords::FromUE(Rel(TEXT("cart_eye")));
				const FVector D = HabershamCoords::FromUE(Rel(TEXT("cart_look"))) - From;
				Walker->StartFly(From, D.GetSafeNormal(), false);
				Walker->TurnTo(FMath::RadiansToDegrees(FMath::Atan2(-D.X, -D.Z)), FMath::RadiansToDegrees(FMath::Atan2(D.Y, FMath::Sqrt(D.X * D.X + D.Z * D.Z))));
			}
		}
		ToastText.Empty();
		ShotPhase = 2;
		break;
	}
	case 2:   // let Lumen and the sky settle and the shaders compile, then shoot
		if (ShotAfter > 0.0 && ShotFramesWaited >= 90) { ShotAfter -= GetWorld()->GetDeltaSeconds(); break; }
		if (++ShotFramesWaited < 90 || (GShaderCompilingManager && GShaderCompilingManager->IsCompiling() && ShotFramesWaited < 3000)) { break; }
		if (bZombies && ShotAfter < 0.0 && ShotIndex != ShotDied) { ShotDied = ShotIndex; PoseDeaths(S); PoseBoom(S); PoseFall(S); if (ShotAfter > 0.0) { break; } }
		if (bZombies) { UE_LOG(LogHabersham, Display, TEXT("shot %s: %s"), *Name, *ZombieLine()); }
		IFileManager::Get().Delete(*Png, false, true, true);
		FScreenshotRequest::RequestScreenshot(Png, true, false);
		ShotPhase = 3;
		ShotFramesWaited = 0;
		break;
	case 3:   // wait for the file
		if (IFileManager::Get().FileExists(*Png) || ++ShotFramesWaited > 600)
		{
			if (IFileManager::Get().FileExists(*Png)) { UE_LOG(LogHabersham, Display, TEXT("shot %s"), *Name); }
			else { UE_LOG(LogHabersham, Error, TEXT("shot %s was not written"), *Name); ++ShotListFailures; }
			++ShotIndex;
			ShotPhase = 0;
			ShotFramesWaited = 0;
		}
		break;
	default:
		break;
	}
}

void AHabersham4DGameMode::TestWeather()
{
	AHabershamWeather* W = Weather;
	auto Visible = [this](const TCHAR* C)
	{
		int32 N = 0;
		for (int32 I = 0; I < Reg->Num(); ++I) { if (Reg->IsVisibleRecord(I) && TestStr(Reg->Records[I], TEXT("category")) == C) { ++N; } }
		return N;
	};
	switch (TestStep++)
	{
	case 0:   // an hour of the 100-year rain on the finished site
	{
		T = T1;
		EnterFree(false);
		Refresh();
		TestWeatherCount = 0;
		for (int32 I = 0; I < Reg->Num(); ++I) { TestWeatherCount += Reg->IsVisibleRecord(I) ? 1 : 0; }
		W->SetRain(4.29);
		const double T00 = FPlatformTime::Seconds();
		W->SkipRain(60.0);
		const FRunoff& R = W->Water();
		UE_LOG(LogHabersham, Display, TEXT("an hour of storm took %.1f s to work out"), FPlatformTime::Seconds() - T00);
		const double Sum = R.SoakedM3 + R.DrainedM3 + R.LeftM3 + R.StoredM3();
		Check(FMath::Abs(Sum / R.RainM3 - 1.0) < 0.02, FString::Printf(TEXT("water is accounted for: %.0f m3 fell; soaked %.0f, pond outlet %.0f, off the site %.0f, standing %.0f"), R.RainM3, R.SoakedM3, R.DrainedM3, R.LeftM3, R.StoredM3()));
		const double Full = 4.29 * 0.0254 * R.Nx * R.Nz * R.Cell * R.Cell;
		Check(FMath::Abs(R.RainM3 / Full - 1.0) < 0.05, FString::Printf(TEXT("rain on the site %.0f m3, %.0f by area times depth"), R.RainM3, Full));
		FString Took;
		int32 Working = 0;
		for (const FRunoff::FInlet& I : R.Inlets) { Took += FString::Printf(TEXT(" %s %.0f%s;"), *I.Name, I.TakenM3, I.FullSeconds > 60.0 ? *FString::Printf(TEXT(" (pipe full %.0f min)"), I.FullSeconds / 60.0) : TEXT("")); Working += I.TakenM3 > 5.0 ? 1 : 0; }
		double WorstRim = 0.0;
		for (const FRunoff::FInlet& I : R.Inlets)   // the finished grade meets each curb inlet's gutter, 4 in over its lip
		{
			if (I.CapM3s <= 0.0 || I.Openings[0].Cells.Num() == 0) { continue; }
			const FVector2D P3 = R.PosOf(I.Openings[0].Cells[0]);
			WorstRim = FMath::Max(WorstRim, FMath::Abs((Ground->DesignAt(P3.X, P3.Y) - I.Openings[0].Sill) / 0.3048));
		}
		Check(WorstRim < 0.35, FString::Printf(TEXT("ground at the new grate inlets within %.2f ft of their tops on C300"), WorstRim));
		Check(Working >= 10, FString::Printf(TEXT("inlets working %d of %d (m3):%s"), Working, R.Inlets.Num(), *Took));
		UE_LOG(LogHabersham, Display, TEXT("drives: deepest %.1f in at x %.1f z %.1f, %.1f%% under an inch"), W->MaxDriveDepth * 39.37, W->MaxDriveAt.X, W->MaxDriveAt.Z, W->DriveWetShare * 100.0);
		for (int32 K = 0; K < R.Depth.Num(); ++K)   // where the drives hold water: the deep spots
		{
			const int32 I = K % R.Nx, J = K / R.Nx;
			if (R.Paved[K] != 1 || R.Depth[K] < 0.10f) { continue; }
			bool bTop = true;
			for (int32 Dj = -4; Dj <= 4; ++Dj) { for (int32 Di = -4; Di <= 4; ++Di) { const int32 M = (J + Dj) * R.Nx + I + Di; if (M >= 0 && M < R.Depth.Num() && R.Paved[M] == 1 && R.Depth[M] > R.Depth[K]) { bTop = false; } } }
			if (bTop) { const FVector2D P2 = R.PosOf(K); UE_LOG(LogHabersham, Display, TEXT("  ponds %.1f in at x %.1f z %.1f, grade %.1f ft"), R.Depth[K] * 39.37, P2.X, P2.Y, R.Ground[K] / 0.3048 + 310.0); }
		}
		Check(W->MaxDriveDepth < 0.25, TEXT("no drive holds 10 inches of water"));
		TestWait = 30;
		break;
	}
	case 1:
		Check(!W->RainLine.IsEmpty() && !W->DrainLine.IsEmpty(), W->RainLine + TEXT(" | ") + W->DrainLine);
		W->Reset();
		TestWait = 5;
		break;
	case 2:   // wind
	{
		Check(W->Water().StoredM3() == 0.0, TEXT("reset dries the site"));
		const int32 Frames = Visible(TEXT("wall_framing"));
		W->SetWind(60.0);
		for (int32 K = 0; K < 40; ++K) { W->SkipWind(); }
		const int32 At60 = W->WindLost, Trees60 = W->TreesDown;
		Check(Trees60 == 0, FString::Printf(TEXT("60 mph: %d pieces lost, %d trees down"), At60, Trees60));
		W->SetWind(120.0);
		for (int32 K = 0; K < 60; ++K) { W->SkipWind(); }
		Check(W->WindLost > At60 && Visible(TEXT("wall_framing")) == Frames, FString::Printf(TEXT("120 mph (design): %d pieces lost, %d trees and poles down, %d wall frames standing"), W->WindLost, W->TreesDown, Visible(TEXT("wall_framing"))));
		const int32 At120 = W->WindLost;
		W->SetWind(170.0);
		for (int32 K = 0; K < 80; ++K) { W->SkipWind(); }
		Check(W->WindLost > At120 * 2 && Visible(TEXT("roofing")) == 0, FString::Printf(TEXT("170 mph: %d pieces lost, roofs left %d, wall frames %d"), W->WindLost, Visible(TEXT("roofing")), Visible(TEXT("wall_framing"))));
		W->Reset();
		TestWait = 5;
		break;
	}
	case 3:   // an EF3 through building 7
	{
		int32 N = 0;
		for (int32 I = 0; I < Reg->Num(); ++I) { N += Reg->IsVisibleRecord(I) ? 1 : 0; }
		Check(N == TestWeatherCount, FString::Printf(TEXT("reset puts everything back: %d of %d"), N, TestWeatherCount));
		W->StartTornado(3, FVector(-155.6, 0.0, 19.3));
		W->SkipTornado(37.0);
		TMap<int32, int32> Lost;
		for (int32 I = 0; I < Reg->Num(); ++I) { if (Reg->IsLost(I)) { ++Lost.FindOrAdd(Reg->BuildingId[I]); } }
		const int32 L7 = Lost.FindRef(Reg->BuildingIdOf(TEXT("7"))), L10 = Lost.FindRef(Reg->BuildingIdOf(TEXT("15")));
		Check(L7 > 500 && L7 > L10 * 3, FString::Printf(TEXT("EF3 through building 7: it lost %d pieces, building 15 %d, in all %d and %d trees and poles"), L7, L10, W->WindLost, W->TreesDown));
		TestWait = 90;
		break;
	}
	case 4:
		Check(!W->bTornado || W->TornadoLine.Len() > 0, W->TornadoLine);
		W->Reset();
		TestWait = 5;
		break;
	case 5:   // fire in a finished, sprinklered apartment, then in bare framing
	case 6:
	{
		const bool bFrame = TestStep == 7;
		T = bFrame ? FScheduleStore::ToUnix(TEXT("2027-03-16T12:00:00")) : T1;
		Refresh();
		int32 From = -1;
		for (int32 I = 0; I < Reg->Num() && From < 0; ++I)
		{
			if (Reg->IsVisibleRecord(I) && Reg->BuildingNames[Reg->BuildingId[I]] == TEXT("12") && TestStr(Reg->Records[I], TEXT("category")) == (bFrame ? TEXT("wall_framing") : TEXT("carpet"))) { From = I; }
		}
		Check(W->StartFire(From), bFrame ? TEXT("a wall frame in building 12 lit during framing") : TEXT("the carpet in building 12 lit at the end of the job"));
		const double T00 = FPlatformTime::Seconds();
		W->SkipFire(45.0);
		UE_LOG(LogHabersham, Display, TEXT("45 minutes of fire took %.1f s to work out"), FPlatformTime::Seconds() - T00);
		if (bFrame) { Check(W->HeadsOpen == 0 && W->Burnt + W->Burning() > 200, FString::Printf(TEXT("no sprinklers: %d burnt, %d alight after 45 min"), W->Burnt, W->Burning())); }
		else if (!Reg->Records.ContainsByPredicate([](const TSharedPtr<FJsonObject>& R) { return TestStr(R, TEXT("category")) == TEXT("sprinkler_heads"); })) { UE_LOG(LogHabersham, Display, TEXT("no sprinkler heads in the model (no drawings yet): %d burnt after 45 min"), W->Burnt); }
		else { Check(W->HeadsOpen >= 1 && W->Burnt < 60 && W->Burning() == 0, FString::Printf(TEXT("sprinklers: %d heads opened, %d pieces burnt, %d alight after 45 min"), W->HeadsOpen, W->Burnt, W->Burning())); }
		TestWait = 5;
		if (!bFrame) { W->Reset(); }
		break;
	}
	case 7:
		Check(!W->FireLine.IsEmpty(), W->FireLine);
		W->Reset();
		TestWait = 5;
		break;
	case 8:
		Check(Reg->NumLost == 0 && !W->bSetBack, TEXT("reset clears the fire"));
		EndTest(TestFailures == 0);
		break;
	default:
		break;
	}
}

// ---------------------------------------------------------------- mirrors, colors, quantities, cameras

void AHabersham4DGameMode::TestMirrors()
{
	// Standing in front of a bath mirror at the end of the job turns its reflection on; walking away turns it off.
	static int32 M = -1;
	switch (TestStep++)
	{
	case 0:
		Check(MirrorRecords.Num() >= 100, FString::Printf(TEXT("bath mirrors: %d"), MirrorRecords.Num()));
		Check(Reflection != nullptr, TEXT("the planar reflection is made"));
		if (MirrorRecords.Num() == 0 || !Reflection) { EndTest(false); return; }
		T = T1;
		EnterFree(false);
		Refresh();
		TestWait = 30;
		break;
	case 1:
	{
		M = MirrorRecords[MirrorRecords.Num() / 2];
		const double R = FMath::DegreesToRadians(Reg->RotOf(M));
		const FVector N(FMath::Sin(R), 0.0, FMath::Cos(R));
		Walker->SetFeetPosition(Reg->CenterOf(M) + N * 1.2 - FVector(0.0, AHabershamWalkPawn::Eye, 0.0));
		Walker->TurnTo(FMath::RadiansToDegrees(FMath::Atan2(N.X, N.Z)), 0.0);   // facing the glass
		TestWait = 20;
		break;
	}
	case 2:
		Check(MirrorActive == M, FString::Printf(TEXT("the mirror in front reflects (active %d, expected %d)"), MirrorActive, M));
		Walker->SetFeetPosition(Walker->FeetPosition() + FVector(0.0, 30.0, 0.0));
		TestWait = 20;
		break;
	case 3:
		Check(MirrorActive < 0, TEXT("away from the mirrors, no reflection is drawn"));
		EndTest(TestFailures == 0);
		break;
	}
}

void AHabersham4DGameMode::TestColors()
{
	// Paint the drywall of one apartment, save, load back, then go back to the plans' color.
	static FString Saved;
	static bool bHadFile = false;
	switch (TestStep++)
	{
	case 0:
	{
		bHadFile = FFileHelper::LoadFileToString(Saved, *UserColorsPath());
		T = T1;
		Refresh();
		int32 Wall = -1;
		for (int32 I = 0; I < Reg->Num() && Wall < 0; ++I)
		{
			if (TestStr(Reg->Records[I], TEXT("category")) == TEXT("drywall") && !TestStr(Reg->Records[I], TEXT("unit")).IsEmpty()) { Wall = I; }
		}
		if (Wall < 0) { Check(false, TEXT("an apartment wall to paint")); EndTest(false); return; }
		OpenColorFor(Wall);
		Check(bColorOpen && ColorRecord == Wall, TEXT("the color window opens on the wall"));
		SetColorScope(1);
		Check(ColorTargets > 5, FString::Printf(TEXT("walls like it in the apartment: %d"), ColorTargets));
		const int32 Apt = ColorTargets;
		SetColorScope(2);
		Check(ColorTargets > Apt, FString::Printf(TEXT("more in the building (%d) than the apartment (%d)"), ColorTargets, Apt));
		SetColorScope(1);
		const FLinearColor Red = FLinearColor(FColor::FromHex(TEXT("B03A2E")));
		ApplyColor(Red, Red.LinearRGBToHSV());
		Refresh();
		int32 Painted = 0;
		for (const TPair<int32, FLinearColor>& KV : Engine.UserColors) { Painted += KV.Value.Equals(Red, 0.01f) ? 1 : 0; }
		Check(Painted == Apt, FString::Printf(TEXT("painted %d of %d"), Painted, Apt));
		Check(SaveUserColors(), TEXT("user_colors.json saved"));
		const int32 Before = Engine.UserColors.Num();
		Check(LoadUserColors() == Before, FString::Printf(TEXT("loaded back: %d of %d"), Engine.UserColors.Num(), Before));
		ResetColor();
		Check(Engine.UserColors.Num() == Before - Apt, TEXT("Back to the plans' color removes them"));
		CloseColor();
		Check(!bColorOpen, TEXT("Done closes the window"));
		// Leave the job data as it was.
		if (bHadFile) { FFileHelper::SaveStringToFile(Saved, *UserColorsPath()); } else { IFileManager::Get().Delete(*UserColorsPath(), false, true, true); }
		LoadUserColors();
		EndTest(TestFailures == 0);
		break;
	}
	}
}

void AHabersham4DGameMode::TestTakeoff()
{
	// Quantities for one apartment, its building and the site; export writes a .csv.
	if (Apartments.Num() == 0) { Check(false, TEXT("apartments in the data")); EndTest(false); return; }
	auto Find = [this](const TCHAR* Cat) -> const FTakeoffRow* { return TakeoffRows.FindByPredicate([Cat](const FTakeoffRow& R) { return R.Category == Cat; }); };
	TakeoffUnit = TestStr(Apartments[0], TEXT("unit"));
	TakeoffBuilding = TestStr(Apartments[0], TEXT("building"));
	bTakeoffBuiltOnly = false;
	SetTakeoffScope(0);
	const FTakeoffRow* Dw = Find(TEXT("drywall"));
	const FTakeoffRow* Pl = Find(TEXT("electrical_trim"));
	Check(TakeoffRows.Num() > 15, FString::Printf(TEXT("apartment %s: %d categories"), *TakeoffUnit, TakeoffRows.Num()));
	Check(Dw && Dw->Unit == TEXT("sf") && Dw->Amount > 500.0, FString::Printf(TEXT("drywall in square feet: %.0f"), Dw ? Dw->Amount : 0.0));
	Check(Pl && Pl->Count > 20, FString::Printf(TEXT("outlets, switches and plates counted: %d"), Pl ? Pl->Count : 0));
	const double AptDw = Dw ? Dw->Amount : 0.0;
	SetTakeoffScope(1);
	Dw = Find(TEXT("drywall"));
	Check(Dw && Dw->Amount > AptDw * 5.0, FString::Printf(TEXT("building %s drywall: %.0f sf"), *TakeoffBuilding, Dw ? Dw->Amount : 0.0));
	const FTakeoffRow* Bb = Find(TEXT("baseboard"));
	Check(Bb && Bb->Unit == TEXT("lf"), FString::Printf(TEXT("baseboard in linear feet: %.0f"), Bb ? Bb->Amount : 0.0));
	T = T0;
	SetTakeoffBuiltOnly(true);
	Check(Find(TEXT("drywall")) == nullptr, TEXT("nothing is built on the first day"));
	SetTakeoffBuiltOnly(false);
	SetTakeoffScope(2);
	const FString Path = ExportTakeoff();
	Check(!Path.IsEmpty() && IFileManager::Get().FileSize(*Path) > 500, TEXT("Export writes the spreadsheet: ") + Path);
	if (!Path.IsEmpty()) { IFileManager::Get().Delete(*Path, false, true, true); }
	EndTest(TestFailures == 0);
}

void AHabersham4DGameMode::TestCameras()
{
	switch (TestStep++)
	{
	case 0:
		Check(NumCameras() == 4, FString::Printf(TEXT("security cameras: %d"), NumCameras()));
		if (NumCameras() == 0 || !CamActor) { EndTest(false); return; }
		T = T1;
		Refresh();
		NextCamera();
		TestWait = 5;
		break;
	case 1:
	{
		const AHabershamPlayerController* PC = Controller();
		Check(CamViewing == 0 && PC && PC->GetViewTarget() == CamActor, TEXT("Z looks through the first camera"));
		Check(FMath::IsNearlyEqual(CamActor->GetCameraComponent()->FieldOfView, (float)CamHFov, 0.5f), TEXT("its view is 102 degrees wide"));
		Check(CamLabel.Contains(TEXT("Camera 1 of 4")), TEXT("label: ") + CamLabel);
		for (int32 K = 0; K < NumCameras(); ++K) { NextCamera(); }
		Check(CamViewing == -1 && PC && PC->GetViewTarget() != CamActor, TEXT("after the last camera, Z goes back to your own view"));
		SetCamCoverage(true);
		TestWait = 5;
		break;
	}
	case 2:
		Check(CamMesh != nullptr && CamMesh->GetNumSections() > 0, TEXT("coverage is drawn on the ground"));
		SetCamCoverage(false);
		EndTest(TestFailures == 0);
		break;
	}
}

namespace
{
	int32 CountShots()
	{
		TArray<FString> Found;
		IFileManager::Get().FindFiles(Found, *FPaths::Combine(FPaths::ProjectDir(), TEXT("bug_reports"), TEXT("shot_*.json")), true, false);
		return Found.Num();
	}

	TSharedPtr<FJsonObject> ReadJson(const FString& Path)
	{
		FString S;
		TSharedPtr<FJsonObject> O;
		if (FFileHelper::LoadFileToString(S, *Path)) { FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(S), O); }
		return O;
	}

	void DeleteShot(const FString& Base)
	{
		for (const TCHAR* Ext : { TEXT(".json"), TEXT(".png"), TEXT(".json.tmp"), TEXT(".status.json") }) { IFileManager::Get().Delete(*(Base + Ext), false, true, true); }
	}
}

void AHabersham4DGameMode::TestBugNote()
{
	// Shift+I opens the note box; keys do nothing while it is open; the note lands in the .json as typed.
	static FString First, Second;
	static int32 Shots = 0;
	static bool bPanels = false;
	switch (TestStep++)
	{
	case 0:
		Shots = CountShots();
		SaveBugShot();
		First = NoteBase;
		Check(bNoteOpen && !First.IsEmpty(), TEXT("Shift+I opens the note box"));
		Check(CountShots() == Shots + 1, TEXT("the shot is saved before the note"));
		Check(ReadJson(First + TEXT(".json")).IsValid() && !ReadJson(First + TEXT(".json"))->HasField(TEXT("note")), TEXT("and has no note yet, so Claude leaves it alone"));
		bPanels = bLeftPanel;
		TestKey(EKeys::LeftShift, true);
		TestTap(EKeys::I);
		TestTap(EKeys::H);
		TestTap(EKeys::L);
		TestWait = 3;
		break;
	case 1:
	{
		TestKey(EKeys::LeftShift, false);
		Check(CountShots() == Shots + 1 && NoteBase == First, TEXT("Shift+I while typing saves no second shot"));
		Check(bLeftPanel == bPanels && !bTakeoffOpen, TEXT("H and L while typing do nothing"));
		const FString Note = TEXT("He said \"move it\"\nback 2 in. \u00E9 \u2713");
		SubmitBugNote(TEXT("  ") + Note + TEXT("  "));
		Check(!bNoteOpen, TEXT("Send closes the box"));
		const TSharedPtr<FJsonObject> J = ReadJson(First + TEXT(".json"));
		FString Got, Image;
		Check(J.IsValid() && J->TryGetStringField(TEXT("note"), Got) && Got == Note, TEXT("the note is in the .json as typed (quotes, new line, accents): ") + Got);
		Check(J.IsValid() && J->TryGetStringField(TEXT("image"), Image) && Image == FPaths::GetCleanFilename(First) + TEXT(".png"), TEXT("the rest of the shot is kept"));
		Check(!FPaths::FileExists(First + TEXT(".json.tmp")), TEXT("no temporary file is left"));
		Check(BugRows.Num() == 1 && BugRows[0].Base == First && BugRows[0].Note == Note && BugRows[0].State.IsEmpty(), TEXT("the note is listed"));
		// Cancel, and an empty note, keep the shot without a note.
		SaveBugShot();
		Second = NoteBase;
		CancelBugNote();
		Check(!bNoteOpen && !ReadJson(Second + TEXT(".json"))->HasField(TEXT("note")), TEXT("Just keep the shot: saved, no note"));
		DeleteShot(Second);
		SaveBugShot();
		Second = NoteBase;
		SubmitBugNote(TEXT("   "));
		Check(!bNoteOpen && !ReadJson(Second + TEXT(".json"))->HasField(TEXT("note")) && BugRows.Num() == 1, TEXT("an empty note sends nothing"));
		DeleteShot(Second);
		DeleteShot(First);
		ClearBugRows();
		EndTest(TestFailures == 0);
		break;
	}
	}
}

void AHabersham4DGameMode::TestBugStatus()
{
	// The corner list follows the status file the helper writes.
	const FString Dir = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("bugtest"));
	IFileManager::Get().MakeDirectory(*Dir, true);
	const FString Base = FPaths::Combine(Dir, TEXT("shot_test"));
	const FString Status = Base + TEXT(".status.json");
	auto Write = [&Status](const FString& Text) { FFileHelper::SaveStringToFile(Text, *Status, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM); };
	IFileManager::Get().Delete(*Status, false, true, true);
	ClearBugRows();
	TickBugStatus(5.f);   // no rows: nothing to read
	FBugRow Row;
	Row.Base = Base;
	Row.Note = TEXT("test");
	BugRows.Add(Row);
	PollBugStatus();
	Check(BugRows[0].State.IsEmpty() && BugStateLabel(BugRows[0].State).Contains(TEXT("bugwatch.bat")), TEXT("before the helper answers: ") + BugStateLabel(BugRows[0].State));
	Write(TEXT("{\"state\": \"working\", \"summary\": \"Claude is on it\", \"updated\": \"2026-12-17T10:00:00\"}"));
	int32 Serial = BugSerial;
	PollBugStatus();
	Check(BugRows[0].State == TEXT("working") && BugSerial > Serial, TEXT("working shows"));
	Write(TEXT("{\"state\": \"wor"));   // half written
	PollBugStatus();
	Check(BugRows[0].State == TEXT("working"), TEXT("a half-written status file is skipped"));
	Write(TEXT("{\"state\": \"fixed\", \"summary\": \"Moved the outlet \\u00E9\", \"updated\": \"2026-12-17T10:05:00\"}"));
	PollBugStatus();
	Check(BugRows[0].State == TEXT("fixed") && BugRows[0].Summary == TEXT("Moved the outlet \u00E9"), TEXT("fixed shows with Claude's summary: ") + BugRows[0].Summary);
	Check(ToastText.Contains(TEXT("Moved the outlet")), TEXT("and pops up: ") + ToastText);
	Check(BugStateLabel(TEXT("fixed")).Contains(TEXT("F5")) && BugStateLabel(TEXT("fixed_restart")).Contains(TEXT("build.bat")), TEXT("the labels say what to do"));
	Write(TEXT("{\"state\": \"working\", \"summary\": \"\", \"updated\": \"2026-12-17T10:06:00\"}"));
	PollBugStatus();
	Check(BugRows[0].State == TEXT("fixed"), TEXT("a finished note is not read again"));
	IFileManager::Get().Delete(*Status, false, true, true);
	ClearBugRows();
	Check(BugRows.Num() == 0, TEXT("Clear empties the list"));
	EndTest(TestFailures == 0);
}

void AHabersham4DGameMode::TestReload()
{
	// F5 reopens the level with the view and date on screen; the launch arguments that set a view or
	// start a test are replaced. (Reopening the level itself ends a test run, so it is tried by hand.)
	const FString Got = ReloadCommandLine(
		TEXT("\"C:\\My Projects\\Habersham 4D.uproject\" -game -date=2026-01-05 -fly=1,2,3,4,5 -test=reload -level=L2 -no-skin -overview -baseline -building=7 -atlas=1"),
		TEXT(" -date=2026-03-02 -orbit=1,2,3,40,30,25 "));
	const FString Want = TEXT("\"C:\\My Projects\\Habersham 4D.uproject\" -game -no-skin -atlas=1 -date=2026-03-02 -orbit=1,2,3,40,30,25");
	Check(Got == Want, TEXT("reload command line: ") + Got);
	Check(ReloadCommandLine(TEXT("-game"), TEXT("")) == TEXT("-game"), TEXT("nothing to add"));
	bNoteOpen = true;
	ReloadScene();   // ignored while the note box is open (it would end this test otherwise)
	bNoteOpen = false;
	Check(bReady, TEXT("F5 waits while the note box is open"));
	EndTest(TestFailures == 0);
}

/** Where the cart fits: every stall and the way out of it, then the whole site, against the size of the drawn cart before it. */
void AHabersham4DGameMode::TestCartRoom()
{
	if (TestStep++ == 0)
	{
		T = T1;
		Refresh();
		EnterWalk(0, false);
		TestWait = 5;
		return;
	}
	using FCart = AHabershamCartPawn;
	const auto Hits = [this](const FVector& At, double Yaw, double L, double W, double H, FString* What) -> bool
	{
		const double Lift = FCart::MaxStep + 5.0;
		FCollisionQueryParams Q(SCENE_QUERY_STAT(CartRoom), false);
		TArray<FOverlapResult> O;
		if (!GetWorld()->OverlapMultiByChannel(O, At + FVector(0, 0, Lift + (H - Lift) / 2.0), FRotator(0.0, Yaw, 0.0).Quaternion(), ECC_Pawn, FCollisionShape::MakeBox(FVector(L, W, H - Lift) / 2.0), Q)) { return false; }
		bool bBlock = false;
		for (const FOverlapResult& R : O) { if (R.bBlockingHit) { bBlock = true; if (What && R.GetComponent()) { *What = R.GetComponent()->GetName(); } } }
		return bBlock;
	};
	int32 Worse = 0;
	for (int32 K = 0; K < NumCarts(); ++K)
	{
		const FCart* C = Cart(K);
		int32 Old = -1, New = -1;
		FString What;
		const FVector F = FRotator(0.0, C->Yaw, 0.0).Vector();
		for (int32 D = 0; D <= 60; ++D)   // straight back 6 m, every 10 cm
		{
			FVector P = C->GetActorLocation() - F * (D * 10.0);
			P.Z = FMath::Max(P.Z - 40.0, C->PavedZ(P));
			if (Old < 0 && Hits(P + F * ((FCart::Length - FCart::DrawnLength) / 2.0), C->Yaw, FCart::DrawnLength, FCart::DrawnWidth, FCart::DrawnHeight, nullptr)) { Old = D * 10; }
			if (New < 0 && Hits(P, C->Yaw, FCart::Length, FCart::Width, FCart::Height, &What)) { New = D * 10; }
		}
		Worse += New >= 0 && Old < 0 ? 1 : 0;
		UE_LOG(LogHabersham, Display, TEXT("  stall %d: old size touches at %d cm, new size at %d cm %s (-1: never)"), K, Old, New, *What);
	}
	Check(Worse == 0, FString::Printf(TEXT("stalls the old size could leave and the new one cannot: %d"), Worse));
	// The site, every 1.5 m, facing two ways: places the old height fits and the new one does not, at the new length and width.
	const FBox Site = Reg->Bounds();
	int32 Free = 0, Low = 0, Side = 0;
	for (double X = Site.Min.X; X < Site.Max.X; X += 1.5)
	{
		for (double Z = Site.Min.Z; Z < Site.Max.Z; Z += 1.5)
		{
			if (!Ground->Inside(X, Z)) { continue; }
			FVector P = HabershamCoords::ToUE(X, 0.0, Z);
			P.Z = Cart(0)->PavedZ(HabershamCoords::ToUE(X, Ground->HeightAt(X, Z), Z));
			for (const double Yaw : { 0.0, 90.0 })
			{
				// Only what hangs between the two roof heights matters here, so that thin layer is asked about first.
				++Free;
				FCollisionQueryParams Q(SCENE_QUERY_STAT(CartRoom), false);
				if (!GetWorld()->OverlapBlockingTestByChannel(P + FVector(0, 0, (FCart::DrawnHeight + FCart::Height) / 2.0), FRotator(0.0, Yaw, 0.0).Quaternion(), ECC_Pawn,
					FCollisionShape::MakeBox(FVector(FCart::Length, FCart::Width, FCart::Height - FCart::DrawnHeight) / 2.0), Q)) { continue; }
				if (Hits(P, Yaw, FCart::DrawnLength, FCart::DrawnWidth, FCart::DrawnHeight, nullptr)) { continue; }
				FString What;
				if (!Hits(P, Yaw, FCart::Length, FCart::Width, FCart::Height, &What)) { continue; }
				if (Hits(P, Yaw, FCart::Length, FCart::Width, FCart::DrawnHeight, nullptr)) { ++Side; continue; }
				if (++Low <= 60) { UE_LOG(LogHabersham, Display, TEXT("  too low for the new roof: %.1f, %.1f facing %.0f, %s, %s"), X, Z, Yaw, *What, *Reg->GetName()); }
			}
		}
	}
	UE_LOG(LogHabersham, Display, TEXT("  site: %d spots searched; %d lost to the 9 cm of length and 2 cm of width, %d to the height"), Free, Side, Low);
	Check(Free > 1000, TEXT("the site was searched"));
	EndTest(TestFailures == 0);
}

// The lowest point of a cart: its tires, or the whole model when they are part of it.
static double CartLow(const AHabershamCartPawn* C)
{
	double Z = C->Body->Bounds.GetBox().Min.Z;
	for (const UStaticMeshComponent* W : C->Wheels) { if (W->GetStaticMesh()) { Z = FMath::Min(Z, W->Bounds.GetBox().Min.Z); } }
	return Z;
}

void AHabersham4DGameMode::TestCarts()
{
	// A cart in each of the 12 stalls; get in, back out, turn, brake, get out; a wall stops it.
	static FVector Start;
	static double StartYaw = 0.0, WallD = 0.0;
	static FVector WallN, WallC;
	static double Roll0 = 0.0, Roll2 = 0.0;
	AHabershamCartPawn* C = Cart(6);   // building 12's first bay
	switch (TestStep++)
	{
	case 0:
		Check(NumCarts() == 12, FString::Printf(TEXT("golf carts in the stalls: %d"), NumCarts()));
		if (NumCarts() < 7 || Apartments.Num() == 0) { EndTest(false); return; }
		T = T1;
		Refresh();
		{
			double Worst = 0.0;   // from the air, before any walking collision is built
			for (int32 K = 0; K < NumCarts(); ++K)
			{
				const FVector L = Cart(K)->GetActorLocation();
				Worst = FMath::Max(Worst, FMath::Abs(CartLow(Cart(K)) - Cart(K)->PavedZ(L)));
			}
			Check(Worst < 6.0, FString::Printf(TEXT("from the air, tires on the paving: within %.1f cm"), Worst));
		}
		EnterWalk(0, false);   // walking: the collision is built and the carts settle on it
		TestWait = 5;
		break;
	case 1:
	{
		int32 Shown = 0;
		for (int32 K = 0; K < NumCarts(); ++K) { Shown += Cart(K)->IsHidden() ? 0 : 1; }
		Check(Shown == NumCarts(), FString::Printf(TEXT("all shown once built: %d"), Shown));
		double WorstTire = 0.0;   // the model's lowest point against the floor under the cart, cm
		for (int32 K = 0; K < NumCarts(); ++K)
		{
			const FVector L = Cart(K)->GetActorLocation();
			FHitResult Under;
			FCollisionQueryParams Q(SCENE_QUERY_STAT(CartTest), false, Cart(K));
			const bool bFloor = GetWorld()->LineTraceSingleByChannel(Under, L + FVector(0, 0, 90.0), L - FVector(0, 0, 400.0), ECC_Pawn, Q);
			const double Bottom = CartLow(Cart(K));
			WorstTire = FMath::Max(WorstTire, bFloor ? FMath::Abs(Bottom - FMath::Max(Under.ImpactPoint.Z, Cart(K)->PavedZ(L))) : 999.0);
		}
		Check(WorstTire < 6.0, FString::Printf(TEXT("tires on the floor: within %.1f cm"), WorstTire));
		T = T0;
		TickCarts(0.f);
		Check(Cart(0)->IsHidden(), TEXT("hidden before the stalls are built"));
		T = T1;
		TickCarts(0.f);
		EnterCart(6);
		Check(Driving == 6 && Controller() && Controller()->GetPawn() == C, TEXT("E gets in"));
		C->bReadKeys = false;
		C->Throttle = -1.0;
		Start = C->GetActorLocation();
		StartYaw = C->Yaw;
		Roll0 = C->WheelTurn(2);
		TestWait = 90;
		break;
	}
	case 2:
	{
		// Wheels: rolled back by the distance over the tire's radius, still straight; the parked carts' wheels did not move.
		{
			const double Want = -FMath::RadiansToDegrees(FVector::Dist2D(C->GetActorLocation(), Start) / AHabershamCartPawn::TireRadius), Got = C->WheelTurn(2) - Roll0;
			Check(C->Wheels[0]->GetStaticMesh() && C->SteerWheel->GetStaticMesh(), TEXT("the wheels and the steering wheel are separate parts"));
			Check(Got < -30.0 && FMath::Abs(Got - Want) < FMath::Abs(Want) * 0.03 + 5.0, FString::Printf(TEXT("the wheels roll backward in reverse: %.0f degrees, %.0f for the distance"), Got, Want));
			Check(FMath::Abs(C->WheelSteer(0)) < 0.1 && FMath::Abs(C->WheelSteer(1)) < 0.1, TEXT("front wheels straight without steering"));
			Check(Cart(5)->WheelTurn(0) == 0.0 && !Cart(5)->IsActorTickEnabled() && C->IsActorTickEnabled(), TEXT("a parked cart's wheels stand still and it does nothing per frame"));
			Roll2 = C->WheelTurn(2);
		}
		const double Moved = FVector::Dist2D(C->GetActorLocation(), Start);
		Check(Moved > 100.0, FString::Printf(TEXT("backs out of the stall: %.0f cm"), Moved));
		Check(FMath::Abs(C->GetActorLocation().Z - Start.Z) < 100.0, FString::Printf(TEXT("stays on the ground: %.0f cm up or down"), C->GetActorLocation().Z - Start.Z));
		C->Throttle = 1.0;
		C->Steering = 1.0;
		TestWait = 120;
		break;
	}
	case 3:
		Check(FMath::Abs(FRotator::NormalizeAxis(C->Yaw - StartYaw)) > 20.0, FString::Printf(TEXT("steers: turned %.0f degrees"), FRotator::NormalizeAxis(C->Yaw - StartYaw)));
		Check(C->WheelTurn(2) > Roll2 + 30.0, FString::Printf(TEXT("the wheels roll forward: %.0f degrees"), C->WheelTurn(2) - Roll2));
		Check(C->WheelSteer(0) > 10.0 && C->WheelSteer(1) > C->WheelSteer(0) && C->WheelSteer(1) < 38.0 && C->WheelSteer(2) == 0.0 && C->WheelSteer(3) == 0.0,
			FString::Printf(TEXT("the front wheels turn right, the inner one more: %.1f and %.1f degrees"), C->WheelSteer(0), C->WheelSteer(1)));
		Check(FMath::Abs(FRotator::NormalizeAxis(C->Wheels[0]->GetRelativeRotation().Yaw + 90.0)) > 5.0 || FMath::Abs(C->Wheels[0]->GetRelativeRotation().Pitch) > 5.0, TEXT("and the drawn wheels turn with it"));
		C->Throttle = 0.0;
		C->Steering = 0.0;
		C->bBrake = true;
		TestWait = 120;
		break;
	case 4:
	{
		Check(FMath::Abs(C->Speed) < 1.0, FString::Printf(TEXT("Space stops it: %.1f cm/s"), C->Speed));
		Check(FMath::Abs(C->WheelSteer(0)) < 0.1 && FMath::Abs(C->WheelSteer(1)) < 0.1, TEXT("the front wheels straighten when the key is let go"));
		{
			const double Was = C->WheelTurn(2);
			C->Tick(0.1f);
			Check(FMath::Abs(C->WheelTurn(2) - Was) < 0.01, TEXT("the wheels stop when the cart does"));
		}
		const FVector Parked = C->GetActorLocation();
		ExitCart();
		Check(Driving == -1 && Controller() && Controller()->GetPawn() == Walker && Walker->bActive && !Walker->bFlying, TEXT("E gets out, walking"));
		Check(C->GetActorLocation().Equals(Parked, 1.0), TEXT("the cart stays where it was left"));
		Check(FVector::Dist(HabershamCoords::ToUE(Walker->FeetPosition()), Parked) < 300.0, TEXT("out beside it"));
		// A long first-floor wall of building 12: put the cart 4 m from it, facing it, and drive.
		int32 Wall = -1;
		for (int32 I = 0; I < Reg->Num(); ++I)
		{
			const TSharedPtr<FJsonObject>& R = Reg->Records[I];
			if (TestStr(R, TEXT("category")) != TEXT("wall_framing") || TestStr(R, TEXT("building")) != TEXT("12") || TestStr(R, TEXT("level")) != TEXT("L1")) { continue; }
			if (!Reg->IsVisibleRecord(I) || Reg->SizeOf(I).Z > 0.3 || Reg->SizeOf(I).X < 2.0) { continue; }
			if (Wall < 0 || Reg->SizeOf(I).X > Reg->SizeOf(Wall).X) { Wall = I; }
		}
		if (Wall < 0) { Check(false, TEXT("a wall to drive into")); EndTest(false); return; }
		const double Rot = FMath::DegreesToRadians(Reg->RotOf(Wall));
		WallN = HabershamCoords::DirToUE(FVector(FMath::Sin(Rot), 0.0, FMath::Cos(Rot)));
		WallC = HabershamCoords::ToUE(Reg->CenterOf(Wall));
		WallD = Reg->SizeOf(Wall).Z * 50.0;   // half its thickness, cm
		// The side with ground about at the wall's foot.
		const double Foot = WallC.Z - Reg->SizeOf(Wall).Y * 50.0;
		FVector Spot = WallC + WallN * 400.0;
		for (const double Sg : { 1.0, -1.0 })
		{
			FHitResult H;
			const FVector P = WallC + WallN * (Sg * 400.0);
			FCollisionQueryParams Q;
			Q.AddIgnoredActor(C);
			if (GetWorld()->LineTraceSingleByChannel(H, FVector(P.X, P.Y, Foot + 150.0), FVector(P.X, P.Y, Foot - 300.0), ECC_Pawn, Q) && H.ImpactPoint.Z < Foot + 60.0)
			{
				Spot = FVector(P.X, P.Y, H.ImpactPoint.Z);
				if (Sg < 0) { WallN = -WallN; }
				break;
			}
		}
		C->SetActorLocation(Spot);
		C->Yaw = (-WallN).Rotation().Yaw;
		EnterCart(6);
		C->bReadKeys = false;
		C->Throttle = 1.0;
		TestWait = 240;
		break;
	}
	case 5:
	{
		// How far the cart's nose is in front of the wall's face (negative: through it).
		const double Front = FVector::DotProduct(C->GetActorLocation() - WallC, WallN) - WallD - AHabershamCartPawn::Length / 2.0;
		Check(Front > -10.0, FString::Printf(TEXT("a wall stops it: nose %.0f cm in front of the wall"), Front));
		Check(Front < 300.0, FString::Printf(TEXT("and it drove up to it: %.0f cm left"), Front));
		ExitCart();
		// Zombie mode with a cart: turning it on gets you out, the cart can still be driven, and it stays where it is left.
		C->SetActorLocation(Start);
		C->Yaw = StartYaw;
		C->Settle();
		EnterCart(6);
		Check(Driving == 6, TEXT("in the cart before zombie mode"));
		SetZombieMode(true);
		Check(bZombies && Driving == -1 && Controller() && Controller()->GetPawn() == Walker && !Walker->bFlying, TEXT("zombie mode gets you out, on foot"));
		TestWait = 30;
		break;
	}
	case 6:
		EnterCart(6);
		Check(Driving == 6 && Controller() && Controller()->GetPawn() == C, TEXT("E gets in with zombies about"));
		C->bReadKeys = false;
		C->Throttle = -1.0;
		Start = C->GetActorLocation();
		TestWait = 90;
		break;
	case 7:
	{
		Check(FVector::Dist2D(C->GetActorLocation(), Start) > 100.0, FString::Printf(TEXT("drives in zombie mode: %.0f cm"), FVector::Dist2D(C->GetActorLocation(), Start)));
		ExitCart();
		Check(Driving == -1 && Controller() && Controller()->GetPawn() == Walker, TEXT("and gets out again"));
		C->bReadKeys = true;
		SetZombieMode(false);
		// The view from the seat: the driver's eyes are inside the cart, under its roof.
		const FBox B = C->Body->Bounds.GetBox();
		Check(B.Max.Z - C->GetActorLocation().Z > 160.0, FString::Printf(TEXT("the roof is above the driver's eyes: %.0f cm"), B.Max.Z - C->GetActorLocation().Z));
		EndTest(TestFailures == 0);
		break;
	}
	}
}

// ---------------------------------------------------------------- plans on the clipboard

namespace
{
	/** Every shown widget of a type inside another, in order. */
	void FindWidgets(const TSharedRef<SWidget>& In, const FName Type, TArray<TSharedRef<SWidget>>& Out)
	{
		if (!In->GetVisibility().IsVisible()) { return; }
		if (In->GetType() == Type) { Out.Add(In); }
		FChildren* C = In->GetChildren();
		for (int32 I = 0; C && I < C->Num(); ++I) { FindWidgets(C->GetChildAt(I), Type, Out); }
	}

	/** Sends Slate a mouse event at a place on the screen; the real mouse stays where it is. */
	void TestMouse(const TCHAR* What, const FVector2D& At, const FVector2D& From, float Wheel = 0.f)
	{
		FSlateApplication& App = FSlateApplication::Get();
		FString W = What;
		const FKey L = W.RemoveFromStart(TEXT("right ")) ? EKeys::RightMouseButton : EKeys::LeftMouseButton;
		TSet<FKey> Held;
		if (W == TEXT("down") || W == TEXT("move")) { Held.Add(L); }
		const FPointerEvent E(0, At, From, Held, W == TEXT("down") || W == TEXT("up") ? L : FKey(EKeys::Invalid), Wheel, FModifierKeysState());
		if (W == TEXT("down")) { App.ProcessMouseButtonDownEvent(nullptr, E); }
		else if (W == TEXT("up")) { App.ProcessMouseButtonUpEvent(E); }
		else if (W == TEXT("move") || W == TEXT("hover")) { App.ProcessMouseMoveEvent(E); }
		else { App.ProcessMouseWheelOrGestureEvent(E, nullptr); }
	}

	void TestClick(const TSharedRef<SWidget>& On)
	{
		const FVector2D At(On->GetCachedGeometry().GetAbsolutePositionAtCoordinates(FVector2f(0.5f, 0.5f)));
		TestMouse(TEXT("hover"), At, At - FVector2D(3, 0));   // a button must be hovered to be clicked
		TestMouse(TEXT("down"), At, At);
		TestMouse(TEXT("up"), At, At);
	}
}

void AHabersham4DGameMode::TestPlans()
{
	// Every element has sheets, of its own building and floor; Tab holds them up, the arrows turn them, the
	// walker stands still meanwhile, and Esc puts them away without leaving the walk.
	static int32 Waited = 0;
	static double Began = 0.0;
	auto Names = [this](const TArray<int32>& L)
	{
		FString S;
		for (const int32 I : L) { S += PlanSheets[I].Number + TEXT("|") + PlanSheets[I].Set + TEXT(" "); }
		return S;
	};
	switch (TestStep++)
	{
	case 0:
		TestWait = 5;
		break;
	case 1:
	{
		if (PlanSheets.Num() == 0)
		{
			UE_LOG(LogHabersham, Display, TEXT("  no PlanSheets folder: Tab must only say so"));
			Engine.Selected = 0;
			OpenPlans();
			Check(!bPlansOpen && ToastText.Contains(TEXT("not on this computer")), TEXT("without the sheets Tab says they are missing"));
			Check(PlansLine().IsEmpty(), TEXT("and the info panel does not offer them"));
			EndTest(TestFailures == 0);
			return;
		}
		int32 NoFile = 0, None = 0, Foreign = 0, WrongFloor = 0;
		for (const FPlanSheet& S : PlanSheets) { NoFile += FPaths::FileExists(FPaths::Combine(PlanDir, S.File)) ? 0 : 1; }
		Check(NoFile == 0, FString::Printf(TEXT("a picture for each of the %d sheets (%d missing)"), PlanSheets.Num(), NoFile));
		TSet<FString> Bare;
		for (int32 I = 0; I < Reg->Num(); ++I)
		{
			const TArray<int32> L = PlansFor(I, Reg->CenterOf(I));
			if (L.Num() == 0) { ++None; Bare.Add(TestStr(Reg->Records[I], TEXT("category"))); }
			const FString B = TestStr(Reg->Records[I], TEXT("building")), Lv = TestStr(Reg->Records[I], TEXT("level"));
			for (const int32 K : L)
			{
				const FPlanSheet& S = PlanSheets[K];
				if (B.IsNumeric() && S.Set != B && S.Set != TEXT("SITE")) { ++Foreign; }
				const bool bUp = Lv == TEXT("L2") || Lv == TEXT("L3");
				if (bUp && (S.Number == TEXT("A1.1") || S.Number == TEXT("A6.1") || S.Number == TEXT("E2.2"))) { ++WrongFloor; }
				if (Lv == TEXT("L1") && (S.Number == TEXT("A1.2") || S.Number == TEXT("A6.2") || S.Number == TEXT("E2.3"))) { ++WrongFloor; }
			}
		}
		Check(None == 0, FString::Printf(TEXT("every element has sheets (%d without: %s)"), None, *FString::Join(Bare.Array(), TEXT(", "))));
		Check(Foreign == 0, FString::Printf(TEXT("all from the element's own building or the site (%d not)"), Foreign));
		Check(WrongFloor == 0, FString::Printf(TEXT("and its own floor (%d not)"), WrongFloor));
		int32 Window = -1, ToiletA = -1, West = -1, East = -1;
		for (int32 I = 0; I < Reg->Num(); ++I)
		{
			const TSharedPtr<FJsonObject>& R = Reg->Records[I];
			const FString C = TestStr(R, TEXT("category")), B = TestStr(R, TEXT("building"));
			if (C == TEXT("windows") && B == TEXT("14") && TestStr(R, TEXT("level")) == TEXT("L2")) { Window = I; }
			if (C == TEXT("toilets") && PlanTypeA.Contains(B + TEXT("|") + TestStr(R, TEXT("unit")))) { ToiletA = I; }
			if (C == TEXT("wheel_stops")) { (Reg->CenterOf(I).X < 0.0 ? West : East) = I; }
		}
		if (Window < 0 || ToiletA < 0 || West < 0 || East < 0) { Check(false, TEXT("a window, a Type A toilet and wheel stops to try")); EndTest(false); return; }
		const FString Wn = Names(PlansFor(Window, Reg->CenterOf(Window))), Tn = Names(PlansFor(ToiletA, Reg->CenterOf(ToiletA)));
		Check(Wn.StartsWith(TEXT("A5.4|14 ")) && Wn.Contains(TEXT("A2.1|14 ")) && Wn.Contains(TEXT("A1.2|14 ")), TEXT("a 2nd floor window of building 14: ") + Wn);
		Check(Tn.Contains(TEXT("A6.0|")) && Tn.Contains(TEXT("P1.1|")), TEXT("a toilet in a Type A apartment: ") + Tn);
		const FString Ws = Names(PlansFor(West, Reg->CenterOf(West))), Es = Names(PlansFor(East, Reg->CenterOf(East)));
		Check(Ws.Contains(TEXT("C200|SITE C201|SITE")) && Es.Contains(TEXT("C201|SITE C200|SITE")), TEXT("site work: its own half of the site first"));
		T = T1;
		Refresh();
		EnterWalk(0, true);
		TestWait = 10;
		break;
	}
	case 2:
		TestTap(EKeys::I);
		TestWait = 3;
		break;
	case 3:
		Check(HasInspected() && InfoText.Contains(TEXT("plan sheets")), TEXT("inspecting offers the plans: ") + InfoText.Right(70));
		TestTap(EKeys::Tab);
		Began = FPlatformTime::Seconds();
		TestWait = 2;
		break;
	case 4:
		Check(bPlansOpen && PlanAt == 0 && PlanList.Num() > 1, TEXT("Tab holds up the clipboard: ") + PlanSubject + TEXT(" - ") + PlanCaption());
		Check(!Controller()->IsLookCaptured(), TEXT("and frees the mouse for it"));
		TestP0 = Walker->FeetPosition();
		TestKey(EKeys::W, true);
		TestTap(EKeys::V);
		TestTap(EKeys::Right);
		TestWait = 30;
		break;
	case 5:
		TestKey(EKeys::W, false);
		Check(PlanAt == 1, TEXT("Right turns to the next sheet: ") + PlanCaption());
		Check(!Walker->bFlying && FVector::Dist(TestP0, Walker->FeetPosition()) < 0.05, TEXT("the walker stands still and V does nothing"));
		TestTap(EKeys::Left);
		TestWait = 2;
		break;
	case 6:
		TestTap(EKeys::Left);
		TestWait = 2;
		break;
	case 7:
		Check(PlanAt == PlanList.Num() - 1, TEXT("Left twice goes round to the last sheet: ") + PlanCaption());
		Waited = 0;
		break;
	case 8:
		if (PlanTexture() == nullptr && !PlanFailed() && ++Waited < 20000) { FPlatformProcess::Sleep(0.001f); --TestStep; break; }
		Check(PlanTexture() && PlanTexture()->GetSizeX() > 4000, FString::Printf(TEXT("the sheet's picture is there (%d wide, %.1f s after Tab)"), PlanTexture() ? PlanTexture()->GetSizeX() : 0, FPlatformTime::Seconds() - Began));
		for (int32 K = 0; K < 12; ++K) { StepPlan(1); }   // leafing fast
		TestWait = 60;
		break;
	case 9:
		if ((PlanTexture() == nullptr || PlanPictures.Num() > 0) && Waited < 20000) { ++Waited; FPlatformProcess::Sleep(0.001f); --TestStep; break; }
		Check(PlanTexture() != nullptr && PlanTextures.Num() <= 4, FString::Printf(TEXT("leafing fast ends on a sheet, with %d in memory"), PlanTextures.Num()));
		TestTap(EKeys::Escape);
		TestWait = 5;
		break;
	case 10:
		if (bPlansOpen) { Check(false, TEXT("Esc closes the clipboard")); EndTest(false); return; }
		Check(!bPlansOpen && PlanTextures.Num() == 0, TEXT("Esc puts it away"));
		Check(Walking >= 0 && Walker->bActive && Controller()->IsLookCaptured(), TEXT("still walking, with the mouse looking again"));
		TestTap(EKeys::V);
		TestWait = 5;
		break;
	case 11:
		Check(Walker->bFlying, TEXT("the keys work the walker again"));
		LeaveWalk();
		ShowGround(FVector(-100.0, 0.0, 0.0));
		Engine.Selected = -1;
		TestTap(EKeys::Tab);
		TestWait = 5;
		break;
	case 12:
		Check(bPlansOpen && PlanShown() && PlanShown()->Number == TEXT("C300"), TEXT("the ground, in the overview: ") + PlanCaption());
		TestWait = 30;   // the board has come up
		break;
	case 13:
	{
		// The mouse, through Slate: Next, a sheet's own button, the wheel, dragging.
		TArray<TSharedRef<SWidget>> Buttons, Paper;
		const TSharedPtr<SViewport> View = GEngine->GameViewport->GetGameViewportWidget();
		TArray<TSharedRef<SWidget>> Clipboards;
		if (View.IsValid()) { FindWidgets(View.ToSharedRef(), TEXT("SHabershamClipboard"), Clipboards); }
		if (Clipboards.Num() == 1) { FindWidgets(Clipboards[0], TEXT("SButton"), Buttons); FindWidgets(Clipboards[0], TEXT("SPlanPaper"), Paper); }
		if (!FApp::CanEverRender())
		{
			UE_LOG(LogHabersham, Display, TEXT("  no renderer: the clipboard is not drawn, so its buttons are not tried (run the test without -nullrhi for them)"));
			TestTap(EKeys::Tab);
			TestWait = 5;
			TestStep = 18;
			break;
		}
		if (Buttons.Num() != PlanList.Num() + 5 || Paper.Num() != 1)
		{
			Check(false, FString::Printf(TEXT("the clipboard's widgets: %d boards, %d buttons"), Clipboards.Num(), Buttons.Num()));
			EndTest(false);
			return;
		}
		TestClick(Buttons[4]);   // after Add a note, All notes and Put away: Back, Next, the sheets
		Check(PlanAt == 1, TEXT("the Next button turns to the next sheet: ") + PlanCaption());
		TestClick(Buttons[3]);
		Check(PlanAt == 0, TEXT("the Back button turns back"));
		TestClick(Buttons[5 + 2]);
		Check(PlanAt == 2, TEXT("a sheet's button goes straight to it: ") + PlanCaption());
		TestWait = 3;
		break;
	}
	case 14:
	case 16:
	{
		TArray<TSharedRef<SWidget>> Paper;
		FindWidgets(GEngine->GameViewport->GetGameViewportWidget().ToSharedRef(), TEXT("SPlanPaper"), Paper);
		const FVector2D At(Paper[0]->GetCachedGeometry().GetAbsolutePositionAtCoordinates(FVector2f(0.5f, 0.5f)));
		if (TestStep == 15) { for (int32 K = 0; K < 5; ++K) { TestMouse(TEXT("wheel"), At, At, 1.f); } }
		else
		{
			TestMouse(TEXT("down"), At, At);
			TestMouse(TEXT("move"), At + FVector2D(40, 25), At);
			TestMouse(TEXT("up"), At + FVector2D(40, 25), At + FVector2D(40, 25));
		}
		TestWait = 3;
		break;
	}
	case 15:
		TestP0 = PlanView;
		Check(PlanView.X > 2.5 && PlanView.Y < -100.0, FString::Printf(TEXT("the wheel zooms about the mouse: %.2f x, corner %.0f, %.0f"), PlanView.X, PlanView.Y, PlanView.Z));
		break;
	case 17:
		Check(PlanView.Y > TestP0.Y + 10.0 && PlanView.Z > TestP0.Z + 5.0 && PlanView.X == TestP0.X, FString::Printf(TEXT("dragging moves the sheet: corner %.0f, %.0f"), PlanView.Y, PlanView.Z));
		TestTap(EKeys::Tab);
		TestWait = 5;
		break;
	case 18:
		Check(!bPlansOpen, TEXT("Tab again puts it away"));
		EndTest(TestFailures == 0);
		break;
	default:
		break;
	}
}

void AHabersham4DGameMode::TestPlanNotes()
{
	// A note is typed on a sheet, comes back from the file, is listed by N, opened, changed and deleted. The keys do
	// nothing else meanwhile, and a damaged file is set aside. In a window the box and the list are tried too.
	const FString Path = PlanNotesPath();
	static FString Id;
	static TSet<FString> Shots;
	// In a window: a picture of the step in Saved, a few frames before the step goes on.
	auto Shot = [this](const TCHAR* Name)
	{
		if (!FApp::CanEverRender() || Shots.Contains(Name)) { return false; }
		Shots.Add(Name);
		FScreenshotRequest::RequestScreenshot(FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectSavedDir(), FString(TEXT("plannotes_")) + Name + TEXT(".png"))), true, false);
		--TestStep;
		TestWait = 20;
		return true;
	};
	switch (TestStep++)
	{
	case 0:
		Check(Path.Contains(TEXT("plan_notes_test")), TEXT("the test has its own file: ") + Path);
		if (!Path.Contains(TEXT("plan_notes_test")) || PlanSheets.Num() == 0) { Check(PlanSheets.Num() > 0, TEXT("plan sheets to write on")); EndTest(false); return; }
		IFileManager::Get().Delete(*Path, false, true, true);
		Check(LoadPlanNotes() && PlanNotes.Num() == 0, TEXT("no notes at first"));
		Engine.Selected = 0;
		TestTap(EKeys::Tab);
		TestWait = 40;
		break;
	case 1:
		if (!bPlansOpen || PlanList.Num() < 2) { Check(false, TEXT("Tab opens the sheets")); EndTest(false); return; }
		ShowPlan(1);
		BeginPlanNote(FVector2D(0.25, 0.75));
		TestWait = 5;
		break;
	case 2:
		TestTap(EKeys::Right);
		TestTap(EKeys::N);
		TestWait = 3;
		break;
	case 3:
	{
		Check(bPlanNoteOpen && PlanAt == 1 && !bNoteListOpen, TEXT("while typing, the arrows and N do not turn the sheet or open the list"));
		if (FApp::CanEverRender())
		{
			for (const TCHAR C : FString(TEXT("Check this, 2'-6\" clear"))) { FSlateApplication::Get().ProcessKeyCharEvent(FCharacterEvent(C, FModifierKeysState(), 0, false)); }
			Check(PlanDraft == TEXT("Check this, 2'-6\" clear"), TEXT("typing goes in the box: ") + PlanDraft);
		}
		PlanDraft = TEXT("Check this, 2'-6\" clear\nsecond line \u00E9");
		Check(CommitPlanNote() && !bPlanNoteOpen && PlanNotes.Num() == 1, TEXT("saved"));
		PlanNotes.Reset();
		Check(LoadPlanNotes() && PlanNotes.Num() == 1 && PlanNotes[0].Text == TEXT("Check this, 2'-6\" clear\nsecond line \u00E9")
			&& FVector2D::Distance(PlanNotes[0].At, FVector2D(0.25, 0.75)) < 1e-6 && SheetOfNote(PlanNotes[0]) == PlanList[1],
			TEXT("read back from the file: the same words, spot and sheet"));
		if (PlanNotes.Num() != 1) { EndTest(false); return; }
		Id = PlanNotes[0].Id;
		ShowPlan(0);
		BeginPlanNote(FVector2D(0.5, 0.5));
		PlanDraft = TEXT("Kept when the sheet is turned");
		StepPlan(1);
		Check(PlanNotes.Num() == 2 && !bPlanNoteOpen, TEXT("turning the sheet keeps what was typed"));
		BeginPlanNote(FVector2D(0.5, 0.5));
		Check(CommitPlanNote() && PlanNotes.Num() == 2, TEXT("an empty note is not kept"));
		TestTap(EKeys::Tab);
		TestWait = 5;
		break;
	}
	case 4:
		Check(!bPlansOpen, TEXT("Tab puts the clipboard away"));
		TestTap(EKeys::N);
		TestWait = 5;
		break;
	case 5:
		if (Shot(TEXT("list"))) { break; }
		Check(bNoteListOpen && bPlansOpen, TEXT("N lists the notes from the simulator: ") + PlanNotePlace(PlanNotes[0]));
		TestTap(EKeys::N);
		TestWait = 5;
		break;
	case 6:
		Check(!bNoteListOpen && !bPlansOpen, TEXT("N again goes back"));
		TestTap(EKeys::N);
		TestWait = 5;
		break;
	case 7:
		GoToPlanNote(Id);
		Check(!bNoteListOpen && bPlansOpen && PlanList.Num() == 2 && NotesOnSheet().Num() == 1 && PlanNotes[NotesOnSheet()[0]].Id == Id, TEXT("a note in the list opens its sheet: ") + PlanCaption());
		TestWait = 40;
		break;
	case 8:
		if (Shot(TEXT("sheet"))) { break; }
		if (FApp::CanEverRender()) { Check(PlanView.X > 2.0, FString::Printf(TEXT("zoomed in on it: %.1f x"), PlanView.X)); }
		EditPlanNote(Id);
		TestWait = 5;
		break;
	case 9:
		if (Shot(TEXT("edit"))) { break; }
		Check(bPlanNoteOpen && PlanDraft.StartsWith(TEXT("Check this")), TEXT("it opens with its words"));
		PlanDraft = TEXT("Changed");
		CommitPlanNote();
		LoadPlanNotes();
		Check(PlanNotes.Num() == 2 && PlanNotes.ContainsByPredicate([](const FPlanNote& N) { return N.Id == Id && N.Text == TEXT("Changed") && !N.Changed.IsEmpty(); }), TEXT("changed, not doubled"));
		EditPlanNote(Id);
		DeletePlanNote();
		LoadPlanNotes();
		Check(PlanNotes.Num() == 1 && PlanNotes[0].Id != Id, TEXT("deleted, and the other one is still there"));
		{
			FFileHelper::SaveStringToFile(TEXT("{ half a fi"), *Path);
			Check(LoadPlanNotes() && PlanNotes.Num() == 0, TEXT("a damaged file does not stop the simulator"));
			TArray<FString> Aside;
			const FString Pattern = FPaths::GetBaseFilename(Path, false) + TEXT("_unreadable_*.json");
			IFileManager::Get().FindFiles(Aside, *Pattern, true, false);
			Check(Aside.Num() > 0, TEXT("and is set aside, not lost"));
			for (const FString& A : Aside) { IFileManager::Get().Delete(*FPaths::Combine(FPaths::GetPath(Path), A)); }
		}
		TestTap(EKeys::Escape);
		TestWait = 5;
		break;
	case 10:
		Check(!bPlansOpen, TEXT("Esc puts it all away"));
		IFileManager::Get().Delete(*Path, false, true, true);
		LoadPlanNotes();
		if (!FApp::CanEverRender()) { EndTest(TestFailures == 0); return; }
		TestTap(EKeys::Tab);
		TestWait = 60;
		break;
	// The mouse and the keys through Slate, as when played.
	case 11:
	case 13:
	case 15:
	{
		if (PlanTexture() == nullptr && !PlanFailed()) { FPlatformProcess::Sleep(0.001f); --TestStep; break; }
		TArray<TSharedRef<SWidget>> Paper;
		FindWidgets(GEngine->GameViewport->GetGameViewportWidget().ToSharedRef(), TEXT("SPlanPaper"), Paper);
		if (Paper.Num() != 1) { Check(false, TEXT("the sheet is on the board")); EndTest(false); return; }
		const FGeometry& G = Paper[0]->GetCachedGeometry();
		const FVector2D At(G.GetAbsolutePositionAtCoordinates(FVector2f(0.4f, 0.4f)));
		if (TestStep == 12)
		{
			TestMouse(TEXT("right down"), At, At);
			TestMouse(TEXT("right up"), At, At);
			Check(bPlanNoteOpen && PlanNoteId.IsEmpty() && FVector2D::Distance(PlanNoteAt, FVector2D(0.4, 0.4)) < 0.005, TEXT("a right click starts a note at that spot"));
		}
		else if (TestStep == 14)
		{
			const FVector2D On = At + FVector2D(12, -8) * G.Scale;
			TestMouse(TEXT("down"), On, On);
			TestMouse(TEXT("up"), On, On);
			Check(bPlanNoteOpen && PlanNotes.Num() == 1 && PlanNoteId == PlanNotes[0].Id, TEXT("a click on its label opens it"));
		}
		else
		{
			Check(bPlansOpen && !bPlanNoteOpen, TEXT("Esc closed only the note, not the clipboard"));
			const FVector2D On(G.GetAbsolutePositionAtCoordinates(FVector2f(0.7f, 0.2f)));
			bPlanPlacing = true;   // as Add a note does
			TestMouse(TEXT("down"), On, On);
			TestMouse(TEXT("up"), On, On);
			Check(bPlanNoteOpen && !bPlanPlacing && FVector2D::Distance(PlanNoteAt, FVector2D(0.7, 0.2)) < 0.005, TEXT("Add a note, then a click, starts one there"));
			CancelPlanNote();
			IFileManager::Get().Delete(*Path, false, true, true);
			EndTest(TestFailures == 0);
			return;
		}
		TestWait = 5;
		break;
	}
	case 12:
	case 14:
	{
		const bool bEnter = TestStep == 13;
		FSlateApplication& App = FSlateApplication::Get();
		if (bEnter) { for (const TCHAR C : FString(TEXT("By mouse"))) { App.ProcessKeyCharEvent(FCharacterEvent(C, FModifierKeysState(), 0, false)); } }
		const FKeyEvent K(bEnter ? EKeys::Enter : EKeys::Escape, FModifierKeysState(), 0, false, 0, 0);
		App.ProcessKeyDownEvent(K);
		App.ProcessKeyUpEvent(K);
		if (bEnter) { Check(!bPlanNoteOpen && PlanNotes.Num() == 1 && PlanNotes[0].Text == TEXT("By mouse"), TEXT("typed, and Enter saves it")); }
		TestWait = 5;
		break;
	}
	default:
		break;
	}
}

// Workers' radios: while a floor is under construction one of its apartments has a radio playing. You hear it through
// the walls and floors that are up on that date, and it fades out as you leave the building. The songs are the
// owner's licensed files, not in the GitHub repository (Content/WorkerRadio, made by Scripts/make_music.bat from Music_src):
// without them there is no music and nothing else changes.
#include "Game/Habersham4DGameMode.h"
#include "Habersham4D.h"
#include "Data/HabershamCoords.h"
#include "View/ElementsActor.h"
#include "Pawns/WalkPawn.h"
#include "AudioDevice.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/AudioComponent.h"
#include "Engine/ObjectLibrary.h"
#include "Engine/World.h"
#include "Game/HabershamPlayerController.h"
#include "ISubmixBufferListener.h"
#include "Misc/CommandLine.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/Parse.h"
#include "Sound/SoundSubmix.h"
#include "Sound/SoundWave.h"
#include <atomic>

namespace
{
	/** How much each thing in the way muffles, in layers of drywall. */
	const TMap<FString, float> Muffles = {
		{ TEXT("drywall"), 1.0f }, { TEXT("gypcrete"), 1.5f }, { TEXT("floor_framing"), 1.5f }, { TEXT("siding"), 1.0f }, { TEXT("stucco"), 1.0f },
		{ TEXT("windows"), 1.5f }, { TEXT("patio_doors"), 1.5f }, { TEXT("ext_unit_doors"), 1.5f }, { TEXT("interior_doors"), 1.0f } };
	/** What a radio can not stand in. */
	const TSet<FString> InTheWay = { TEXT("drywall"), TEXT("wall_framing"), TEXT("cabinets"), TEXT("appliances"), TEXT("plumbing_fixtures"),
		TEXT("tubs_showers"), TEXT("toilets"), TEXT("hvac_equipment"), TEXT("water_heaters"), TEXT("interior_doors"), TEXT("ext_unit_doors") };

	constexpr float RadioVolume = 1.2f;
	constexpr float OpenHz = 16000.0f;       // nothing in the way
	constexpr double FadeOutM = 18.0;        // from the building's outline to silence
	constexpr float Inaudible = 0.004f;

	FString RStr(const TSharedPtr<FJsonObject>& R, const TCHAR* Key)
	{
		FString S;
		R->TryGetStringField(Key, S);
		return S;
	}

	/** Distance on plan from P to a record's (turned) outline, 0 inside. */
	double PlanDistance(const AHabershamElements* Reg, int32 I, const FVector& P)
	{
		const FQuat Turn(FVector(0.0, 1.0, 0.0), FMath::DegreesToRadians(Reg->RotOf(I)));
		const FVector L = Turn.UnrotateVector(P - Reg->CenterOf(I));
		return FVector2D(FMath::Max(0.0, FMath::Abs(L.X) - Reg->SizeOf(I).X * 0.5), FMath::Max(0.0, FMath::Abs(L.Z) - Reg->SizeOf(I).Z * 0.5)).Size();
	}

	bool Crosses(const AHabershamElements* Reg, int32 I, const FVector& From, const FVector& To)
	{
		FVector Hit, Normal;
		float Time = 0.f;
		if (!FMath::LineExtentBoxIntersection(Reg->Boxes[I], From, To, FVector::ZeroVector, Hit, Normal, Time)) { return false; }
		const FQuat Turn(FVector(0.0, 1.0, 0.0), FMath::DegreesToRadians(Reg->RotOf(I)));
		const FVector Half = Reg->SizeOf(I) * 0.5;
		return FMath::LineExtentBoxIntersection(FBox(-Half, Half), Turn.UnrotateVector(From - Reg->CenterOf(I)), Turn.UnrotateVector(To - Reg->CenterOf(I)), FVector::ZeroVector, Hit, Normal, Time);
	}

	/** Measures what the speakers would get, for the test. */
	class FRadioMeter : public ISubmixBufferListener
	{
	public:
		virtual void OnNewSubmixBuffer(const USoundSubmix*, float* Data, int32 Num, int32, const int32, double) override
		{
			double S = 0.0;
			for (int32 K = 0; K < Num; ++K) { S += (double)Data[K] * Data[K]; }
			Sum = Sum + S;
			Count += Num;
			FMemory::Memzero(Data, Num * sizeof(float));   // measured, not played
		}
		double TakeRms() { const double R = Count > 0 ? FMath::Sqrt(Sum / Count) : 0.0; Sum = 0.0; Count = 0; return R; }
		std::atomic<double> Sum { 0.0 };
		std::atomic<int64> Count { 0 };
	};
}

void AHabersham4DGameMode::BuildRadios()
{
	GConfig->GetBool(TEXT("Habersham4D"), TEXT("Radios"), bRadios, GGameUserSettingsIni);
	UObjectLibrary* Library = UObjectLibrary::CreateLibrary(USoundWave::StaticClass(), false, false);
	Library->LoadAssetsFromPath(TEXT("/Game/WorkerRadio"));
	TArray<USoundWave*> Found;
	Library->GetObjects(Found);
	Found.Sort([](const USoundWave& A, const USoundWave& B) { return A.GetName() < B.GetName(); });
	RadioLength = 0.0;
	for (USoundWave* S : Found)
	{
		Songs.Add(S);
		RadioLength += S->Duration;
	}
	UE_LOG(LogHabersham, Log, TEXT("Workers' radios: %d songs%s"), Songs.Num(), Songs.Num() == 0 ? TEXT(" (not installed, no music)") : TEXT(""));
	if (Songs.Num() == 0 && !IsTesting()) { return; }
	RadioClock = IsTesting() ? 0.0 : FMath::FRand() * RadioLength;   // a different song each time you start
	RadioRealTime = FPlatformTime::Seconds();

	for (int32 I = 0; I < Reg->Num(); ++I)
	{
		const FString Cat = RStr(Reg->Records[I], TEXT("category"));
		const FString B = RStr(Reg->Records[I], TEXT("building"));
		if (Cat == TEXT("slab")) { RadioSlabs.FindOrAdd(B).Add(I); }
		const float* M = Muffles.Find(Cat);
		if (M == nullptr || Reg->DoorOf.Contains(I)) { continue; }      // a patio door counts once
		// Of the floor framing only the decks: the open joists let sound through.
		if (Cat == TEXT("floor_framing") && Reg->SizeOf(I).Y > 0.05) { continue; }
		RadioWalls.FindOrAdd(B).Add(TPair<int32, float>(I, *M));
	}
	// One radio per floor with apartments, from the floor's first task to its last.
	for (int32 A = 0; A < Places.Num(); ++A)
	{
		const FPlace& P = Places[A];
		FRadio* R = Radios.FindByPredicate([&P](const FRadio& X) { return X.Building == P.Building && X.Level == P.Level; });
		if (R == nullptr)
		{
			R = &Radios.AddDefaulted_GetRef();
			R->Building = P.Building;
			R->Level = P.Level;
			R->Floor = P.Level.RightChop(1);
			R->Station = RadioStations.AddUnique(P.Building);
		}
		R->Units.Add(A);
		double& Top = RadioTops.FindOrAdd(P.Building, P.CeilingM);
		Top = FMath::Max(Top, P.CeilingM);
	}
	for (FRadio& R : Radios)
	{
		for (int32 M = 0; M < 2; ++M) { R.Work[M] = FVector2D(TNumericLimits<double>::Max(), TNumericLimits<double>::Lowest()); }
		for (const TPair<int32, FHabershamActivity>& KV : Store.Activities)
		{
			const FHabershamActivity& A = KV.Value;
			if (A.Building != R.Building || A.Floor != R.Floor || A.Zone != TEXT("FLOOR") || (A.TaskType != TEXT("construct") && A.TaskType != TEXT("finish"))) { continue; }
			const FVector2D Spans[2] = { A.Actual, A.Baseline };
			for (int32 M = 0; M < 2; ++M)
			{
				R.Work[M].X = FMath::Min(R.Work[M].X, Spans[M].X);
				R.Work[M].Y = FMath::Max(R.Work[M].Y, Spans[M].Y);
			}
		}
	}
	RadioVoices.SetNum(Radios.Num());
}

void AHabersham4DGameMode::SetRadios(bool bOn)
{
	bRadios = bOn;
	if (IsTesting()) { return; }   // a test must not change the player's setting
	GConfig->SetBool(TEXT("Habersham4D"), TEXT("Radios"), bOn, GGameUserSettingsIni);
	GConfig->Flush(false, GGameUserSettingsIni);
}

int32 AHabersham4DGameMode::RadioUnit(const FRadio& R) const
{
	const FVector2D& W = R.Work[(int32)Opts.Mode];
	if (R.Units.Num() == 0 || T < W.X || T > W.Y) { return -1; }
	// The crew moves to another apartment each week, and the floors over and under it are in different ones.
	const int64 Week = FMath::FloorToInt64(T / (7.0 * FScheduleStore::Day));
	return R.Units[(Week + 2 * FCString::Atoi(*R.Floor) + R.Station) % R.Units.Num()];
}

FVector AHabersham4DGameMode::RadioSpot(int32 Unit)
{
	if (const FVector* Known = RadioSpots.Find(Unit)) { return *Known; }
	// The clear spot nearest the middle of the apartment, 0.9 m up (on a sawhorse or a counter).
	const FPlace& P = Places[Unit];
	FVector2D Mid = FVector2D::ZeroVector;
	for (const FVector2D& C : P.Poly) { Mid += C / P.Poly.Num(); }
	TArray<int32> Near;
	for (int32 I = 0; I < Reg->Num(); ++I)
	{
		const FBox& B = Reg->Boxes[I];
		if (B.Min.Y < P.FloorM + 1.2 && B.Max.Y > P.FloorM + 0.3 && B.ComputeSquaredDistanceToPoint(FVector(Mid.X, P.FloorM + 0.9, Mid.Y)) < 25.0
			&& InTheWay.Contains(RStr(Reg->Records[I], TEXT("category")))) { Near.Add(I); }
	}
	FVector Best(Mid.X, P.FloorM + 0.9, Mid.Y);
	double Score = TNumericLimits<double>::Lowest();
	for (int32 K = 0; K < 200; ++K)
	{
		const double Away = 0.25 * FMath::Sqrt((double)K), Turn = 2.39996 * K;   // a spiral out to 3.5 m
		const FVector S(Mid.X + Away * FMath::Cos(Turn), P.FloorM + 0.9, Mid.Y + Away * FMath::Sin(Turn));
		double Clear = 0.6;
		for (const int32 I : Near) { Clear = FMath::Min(Clear, PlanDistance(Reg, I, S)); }
		const double V = Clear * 10.0 - Away;
		if (V > Score) { Score = V; Best = S; }
	}
	return RadioSpots.Add(Unit, Best);
}

float AHabersham4DGameMode::HearRadio(const FRadio& R, const FVector& At, const FVector& Ear, float& OutHz) const
{
	OutHz = OpenHz;
	// Outside the building, or over its roof, everything fades to nothing.
	double Out = TNumericLimits<double>::Max();
	if (const TArray<int32>* Slabs = RadioSlabs.Find(R.Building))
	{
		for (const int32 I : *Slabs) { Out = FMath::Min(Out, PlanDistance(Reg, I, Ear)); }
	}
	Out = FVector2D(Out, FMath::Max(0.0, Ear.Y - RadioTops[R.Building] - 1.0)).Size();
	if (Out >= FadeOutM) { return 0.0f; }
	// What is built between the radio and the ear: the average of three lines, so one doorway does not switch it.
	double Thick = 0.0;
	const FVector Side = FVector::CrossProduct((Ear - At).GetSafeNormal(), FVector(0.0, 1.0, 0.0)) * 0.35;
	if (const TArray<TPair<int32, float>>* Walls = RadioWalls.Find(R.Building))
	{
		for (const TPair<int32, float>& W : *Walls)
		{
			if (!Engine.IsBuiltAt(W.Key, T, Opts.Mode) || Reg->IsLost(W.Key)) { continue; }
			for (int32 K = -1; K <= 1; ++K)
			{
				if (Crosses(Reg, W.Key, At + Side * K, Ear)) { Thick += W.Value / 3.0; }
			}
		}
	}
	OutHz = FMath::Max(350.0, OpenHz * FMath::Exp(-0.4 * Thick));   // walls take the treble first: the bass is what you hear next door
	const double Near = 6.0 / (6.0 + FVector::Dist(At, Ear));
	return Near / (1.0 + 0.2 * Thick) * (1.0 - FMath::SmoothStep(0.0, FadeOutM, Out));
}

int32 AHabersham4DGameMode::SongAt(int32 Station, double Clock, double& OutFrom) const
{
	// Every building's radios are on one station, so floors do not clash; the next building is a song further on.
	OutFrom = 0.0;
	if (Songs.Num() == 0 || RadioLength <= 0.0) { return -1; }
	double At = Clock;
	for (int32 K = 0; K < Station % Songs.Num(); ++K) { At += Songs[K]->Duration; }
	At = FMath::Fmod(At, RadioLength);
	for (int32 K = 0; K < Songs.Num(); ++K)
	{
		if (At < Songs[K]->Duration) { OutFrom = At; return K; }
		At -= Songs[K]->Duration;
	}
	return 0;
}

void AHabersham4DGameMode::TickRadios(float DeltaSeconds)
{
	if (Radios.Num() == 0) { return; }
	// Real time, so the radios of a building stay together when a frame takes long; tests run on their own clock.
	const double Now = FPlatformTime::Seconds();
	RadioClock += IsTesting() ? DeltaSeconds : Now - RadioRealTime;
	RadioRealTime = Now;
	const AHabershamPlayerController* PC = Controller();
	if (PC == nullptr || PC->PlayerCameraManager == nullptr) { return; }
	const FVector Ear = HabershamCoords::FromUE(PC->PlayerCameraManager->GetCameraLocation());
	for (int32 I = 0; I < Radios.Num(); ++I)
	{
		FRadio& R = Radios[I];
		const int32 Want = bRadios && !IsNight() ? RadioUnit(R) : -1;
		if (R.Unit != Want && R.Gain < Inaudible)   // fades out before it moves
		{
			R.Unit = Want;
			R.Wait = 0.0;
			if (Want >= 0) { R.At = RadioSpot(Want); }
		}
		float Target = 0.0f;
		if (R.Unit >= 0 && R.Unit == Want)
		{
			R.Wait -= DeltaSeconds;
			if (R.Wait <= 0.0)
			{
				R.Heard = HearRadio(R, R.At, Ear, R.HeardHz);
				R.Wait = R.Heard > 0.0f ? 0.1 : 0.25;
			}
			Target = R.Heard;
		}
		if (R.Gain < Inaudible) { R.Hz = R.HeardHz; }
		R.Gain = Target < Inaudible && R.Gain < Inaudible ? 0.0f : FMath::FInterpTo(R.Gain, Target, DeltaSeconds, 4.0f);
		R.Hz = FMath::Exp(FMath::FInterpTo(FMath::Loge(R.Hz), FMath::Loge(R.HeardHz), DeltaSeconds, 4.0f));
		TickRadioVoice(I);
	}
}

void AHabersham4DGameMode::TickRadioVoice(int32 I)
{
	FRadio& R = Radios[I];
	UAudioComponent* V = RadioVoices[I];
	if (R.Gain < Inaudible || Songs.Num() == 0)
	{
		if (V && R.Song >= 0) { V->Stop(); }
		R.Song = -1;
		return;
	}
	if (V == nullptr)
	{
		V = NewObject<UAudioComponent>(this);
		V->bAutoActivate = false;
		V->bAutoDestroy = false;
		V->bOverrideAttenuation = true;
		V->AttenuationOverrides.bAttenuate = false;      // HearRadio does it: walls, floors and the way out
		V->AttenuationOverrides.bSpatialize = true;
		V->AttenuationOverrides.NonSpatializedRadiusStart = 200.0f;
		V->AttenuationOverrides.NonSpatializedRadiusEnd = 50.0f;
		V->SetLowPassFilterEnabled(true);
		V->RegisterComponent();
		RadioVoices[I] = V;
	}
	V->SetWorldLocation(HabershamCoords::ToUE(R.At));
	V->SetVolumeMultiplier(R.Gain * RadioVolume);
	V->SetLowPassFilterFrequency(R.Hz);
	double From = 0.0;
	const int32 Song = SongAt(R.Station, RadioClock, From);
	if (Song != R.Song)
	{
		V->Stop();
		V->SetSound(Songs[Song]);
		V->Play((float)From);
		R.Song = Song;
	}
}

// ---------------------------------------------------------------- test.bat radios

void AHabersham4DGameMode::TestRadios()
{
	// Which floors have a radio, how it sounds from the room, next door, outside and far off, the songs in turn, and the
	// off switch. Passes without the songs too. With -radiometer it also measures what goes to the speakers, and mutes it
	// there. That needs a sound device, a renderer (Unreal places the ears when it draws) and real time, so not test.bat:
	//   -game -RenderOffscreen -test=radios -radiometer -ExecCmds="t.MaxFPS 60" -ini:Engine:[Audio]:UnfocusedVolumeMultiplier=1.0
	static bool bWasOn = true;
	static int32 Pick = -1;
	static double Loud[3] = { 0.0, 0.0, 0.0 };
	static TSharedPtr<FRadioMeter, ESPMode::ThreadSafe> Meter;
	auto On = [this]() { int32 N = 0; for (const FRadio& R : Radios) { N += RadioUnit(R) >= 0 ? 1 : 0; } return N; };
	auto Fly = [this](const FVector& Eye) { EnterFree(false); Walker->StartFly(Eye, FVector(0, 0, -1), false); };
	switch (TestStep)
	{
	case 0:
	{
		bWasOn = bRadios;
		bRadios = true;
		UE_LOG(LogHabersham, Display, TEXT("  %d songs, %.0f s in all"), Songs.Num(), RadioLength);
		Check(Radios.Num() == 27, FString::Printf(TEXT("a radio for each of the 27 floors: %d"), Radios.Num()));
		T = Store.DataDate;
		Check(On() == 0, TEXT("no radios before any building is up"));
		T = T1;
		Check(On() == 0, TEXT("no radios once the crews are gone"));
		T = FScheduleStore::ToUnix(TEXT("2027-06-01T12:00:00"));
		Check(On() == 27, FString::Printf(TEXT("radios on June 1, 2027: %d"), On()));
		Refresh();
		int32 Wrong = 0, Walled = 0;
		for (int32 A = 0; A < Places.Num(); ++A)
		{
			const FVector S = RadioSpot(A);
			Wrong += WhereIs(S).Apartment == A ? 0 : 1;
			for (const TPair<int32, float>& W : RadioWalls[Places[A].Building]) { if (Crosses(Reg, W.Key, S, S + FVector(0.01, 0.0, 0.01))) { ++Walled; break; } }
		}
		Check(Wrong == 0 && Walled == 0, FString::Printf(TEXT("each radio stands inside its apartment (%d not) and clear of the walls (%d not)"), Wrong, Walled));
		// Building 15 is drywalled by then, building 7 still framing.
		Pick = Radios.IndexOfByPredicate([](const FRadio& R) { return R.Building == TEXT("15") && R.Level == TEXT("L2"); });
		const FRadio& R = Radios[Pick];
		const int32 Unit = RadioUnit(R);
		const FVector At = RadioSpot(Unit);
		float Hz[5], G[5];
		int32 Next = -1;
		double NextD = 1e9;
		for (const int32 U : R.Units) { const double D = FVector::Dist(RadioSpot(U), At); if (U != Unit && D < NextD) { NextD = D; Next = U; } }
		G[0] = HearRadio(R, At, At + FVector(0.0, 0.7, 0.0), Hz[0]);
		G[1] = HearRadio(R, At, RadioSpot(Next), Hz[1]);
		const FVector C = Reg->Bounds(R.Building).GetCenter();
		const FVector Way = (C - Reg->Bounds().GetCenter()).GetSafeNormal();
		G[2] = HearRadio(R, At, FVector(At.X, At.Y + 3.2, At.Z), Hz[2]);
		// Straight out of the building: the first point 6 m, then 20 m, clear of its slabs.
		auto Outside = [&](double M) { FVector P = At; const FVector Step = Way.IsNearlyZero() ? FVector(1, 0, 0) : FVector(Way.X, 0.0, Way.Z).GetSafeNormal();
			for (int32 K = 0; K < 400; ++K) { double D = 1e9; for (const int32 I : RadioSlabs[R.Building]) { D = FMath::Min(D, PlanDistance(Reg, I, P)); } if (D >= M) { break; } P += Step * 0.5; } return P; };
		G[3] = HearRadio(R, At, Outside(6.0), Hz[3]);
		G[4] = HearRadio(R, At, Outside(20.0), Hz[4]);
		for (int32 K = 0; K < 5; ++K)
		{
			static const TCHAR* Names[] = { TEXT("in the room"), TEXT("next apartment"), TEXT("floor above"), TEXT("6 m outside"), TEXT("20 m outside") };
			UE_LOG(LogHabersham, Display, TEXT("  %s: volume %.3f, treble to %.0f Hz"), Names[K], G[K], Hz[K]);
		}
		Check(G[0] > 0.7f && Hz[0] > 10000.0f, TEXT("clear in the room"));
		Check(G[1] > 0.02f && G[1] < G[0] * 0.5f && Hz[1] < 4000.0f, TEXT("muffled but heard in the next apartment"));
		Check(G[2] > 0.02f && G[2] < G[0] * 0.8f && Hz[2] < 8000.0f, TEXT("muffled but heard through the floor"));
		Check(G[3] > 0.0f && G[3] < G[1], TEXT("fading outside"));
		Check(G[4] == 0.0f, TEXT("silent 20 m from the building"));
		const double Keep = T;
		T = R.Work[0].X + 2.0 * FScheduleStore::Day;
		float FramedHz = 0.0f;
		const float Framed = HearRadio(R, At, RadioSpot(Next), FramedHz);
		T = Keep;
		Check(Framed > G[1] && FramedHz > Hz[1], FString::Printf(TEXT("clearer through open framing: %.3f, %.0f Hz"), Framed, FramedHz));
		if (Songs.Num() > 0)
		{
			TArray<int32> Heard;
			double At0 = 0.0;
			for (double S = 0.0; S < RadioLength; S += 1.0) { Heard.AddUnique(SongAt(0, S, At0)); }
			Check(Heard.Num() == Songs.Num() && SongAt(0, RadioLength + 1.0, At0) == Heard[0], FString::Printf(TEXT("%d songs in turn, then around again"), Heard.Num()));
			Check(Songs.Num() < 2 || SongAt(1, 0.0, At0) != SongAt(0, 0.0, At0), TEXT("the next building plays another song"));
		}
		if (FAudioDevice* Device = GetWorld()->GetAudioDeviceRaw(); Device && FParse::Param(FCommandLine::Get(), TEXT("radiometer")))
		{
			Meter = MakeShared<FRadioMeter, ESPMode::ThreadSafe>();
			Device->RegisterSubmixBufferListener(Meter.ToSharedRef(), Device->GetMainSubmixObject());
		}
		RadioClock = 30.0;
		Fly(At + FVector(0.0, 0.7, 0.0));
		TestStep = 1;
		TestWait = 180;
		break;
	}
	case 1: case 2: case 3:
	{
		// In the room, in the next apartment, then well outside: a second to settle, two to measure.
		const int32 K = (TestStep - 1);
		if (TestP0.X == 0.0) { TestP0.X = 1.0; if (Meter) { Meter->TakeRms(); } TestWait = 120; return; }
		TestP0.X = 0.0;
		const FRadio& R = Radios[Pick];
		const int64 Samples = Meter ? Meter->Count.load() : 0;
		Loud[K] = Meter ? Meter->TakeRms() : 0.0;
		const UAudioComponent* V = RadioVoices[Pick];
		UE_LOG(LogHabersham, Display, TEXT("  volume %.3f, song %s%s, mixer level %.6f over %lld samples"), R.Gain, R.Song >= 0 ? *Songs[R.Song]->GetName() : TEXT("none"),
			V && V->IsPlaying() ? TEXT(" (playing)") : TEXT(""), Loud[K], Samples);
		if (K == 0)
		{
			Check(R.Gain > 0.7f && (Songs.Num() == 0 || (R.Song >= 0 && V)), TEXT("playing in the room"));
			double D = 1e9;
			FVector To = R.At;
			for (const int32 U : R.Units) { const FVector S = RadioSpot(U); if (U != R.Unit && FVector::Dist(S, R.At) < D) { D = FVector::Dist(S, R.At); To = S; } }
			Fly(To);
		}
		else if (K == 1)
		{
			Check(R.Gain > 0.02f && R.Gain < 0.5f, TEXT("still playing next door, quieter"));
			Fly(Reg->Bounds(R.Building).GetCenter() + FVector(0.0, 60.0, 0.0));
		}
		else
		{
			Check(R.Gain == 0.0f && R.Song < 0, TEXT("stopped after leaving the building"));
			if (Meter)
			{
				Check(Loud[0] > 0.01 && Loud[1] > 0.0005 && Loud[1] < Loud[0] * 0.6 && Loud[2] < 0.0005, FString::Printf(TEXT("mixer level: %.4f in the room, %.4f next door, %.4f outside"), Loud[0], Loud[1], Loud[2]));
			}
			Fly(R.At + FVector(0.0, 0.7, 0.0));
		}
		++TestStep;
		TestWait = 180;
		break;
	}
	case 4:
		Check(Radios[Pick].Gain > 0.7f, TEXT("back in the room it plays again"));
		TestTap(EKeys::M);
		TestStep = 5;
		TestWait = 180;
		break;
	default:
		Check(!bRadios && Radios[Pick].Gain == 0.0f && Radios[Pick].Song < 0, TEXT("M turns the radios off"));
		if (FAudioDevice* Device = GetWorld()->GetAudioDeviceRaw(); Device && Meter) { Device->UnregisterSubmixBufferListener(Meter.ToSharedRef(), Device->GetMainSubmixObject()); }
		Meter.Reset();
		SetRadios(bWasOn);
		EndTest(TestFailures == 0);
		break;
	}
}

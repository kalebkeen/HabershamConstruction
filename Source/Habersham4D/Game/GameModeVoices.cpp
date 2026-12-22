// test.bat voices: what the speakers get from a zombie on your left, on your right, near, far and behind a wall. Measured at the
// mixer and not played. It needs a sound device and a window (no -nosound, no -nullrhi); without them there is nothing to check.
#include "Game/Habersham4DGameMode.h"
#include "Habersham4D.h"
#include "AudioDevice.h"
#include "Data/HabershamCoords.h"
#include "ISubmixBufferListener.h"
#include "Misc/App.h"
#include "Pawns/WalkPawn.h"
#include "Pawns/Weapons.h"
#include "Pawns/ZombiePawn.h"
#include "Components/AudioComponent.h"
#include "Engine/World.h"

namespace
{
	class FSideMeter : public ISubmixBufferListener
	{
	public:
		virtual void OnNewSubmixBuffer(const USoundSubmix*, float* Data, int32 Num, int32 Channels, const int32, double) override
		{
			FScopeLock Lock(&Guard);
			for (int32 K = 0; K < Num; ++K)
			{
				const int32 C = K % Channels;
				if (Channels > 2 && (C == 2 || C == 3)) { continue; }      // center and bass
				(C % 2 == 0 ? Left : Right) += (double)Data[K] * Data[K];
				// How dull it is: the difference from sample to sample is small in deep sound.
				if (K >= Channels) { Steps += FMath::Square((double)Data[K] - Was[C]); }
				Was[C] = Data[K];
			}
			Frames += Num / Channels;
			FMemory::Memzero(Data, Num * sizeof(float));
		}
		void Take(double& L, double& R, double& Bright)
		{
			FScopeLock Lock(&Guard);
			L = FMath::Sqrt(Left / FMath::Max<int64>(Frames, 1));
			R = FMath::Sqrt(Right / FMath::Max<int64>(Frames, 1));
			Bright = Left + Right > 0.0 ? FMath::Sqrt(Steps / (Left + Right)) : 0.0;
			Left = Right = Steps = 0.0;
			Frames = 0;
		}
	private:
		FCriticalSection Guard;
		double Left = 0.0, Right = 0.0, Steps = 0.0, Was[16] = {};
		int64 Frames = 0;
	};
}

void AHabersham4DGameMode::TestVoices()
{
	struct FPlace { const TCHAR* Name; double Ahead, Right; };
	static const FPlace Spots[] = { { TEXT("3 m left"), 0.0, -300.0 }, { TEXT("3 m right"), 0.0, 300.0 }, { TEXT("3 m ahead"), 300.0, 0.0 }, { TEXT("10 m ahead"), 1000.0, 0.0 }, { TEXT("25 m ahead"), 2500.0, 0.0 }, { TEXT("4 m off, behind a wall"), 0.0, 0.0 } };
	static TSharedPtr<FSideMeter, ESPMode::ThreadSafe> Meter;
	static double L[6], R[6], B[6], Since = 0.0;
	static int32 At = 0, Waited = 0;
	FAudioDevice* Device = GetWorld()->GetAudioDeviceRaw();
	switch (TestStep)
	{
	case 0:
		T = T1;
		EnterWalk(0, false);
		SetZombieMode(true);
		TestStep = 1;
		break;
	case 1:
		if (!Zombie && bZombiePlacing && ++Waited < 1500) { return; }
		if (!Zombie || !Device)
		{
			UE_LOG(LogHabersham, Display, TEXT("  no %s: nothing to check"), Zombie ? TEXT("sound device") : TEXT("zombie models"));
			SetZombieMode(false);
			EndTest(TestFailures == 0);
			return;
		}
		FApp::SetUnfocusedVolumeMultiplier(1.0f);
		if (NightSound) { NightSound->Stop(); NightSound = nullptr; }
		Meter = MakeShared<FSideMeter, ESPMode::ThreadSafe>();
		Device->RegisterSubmixBufferListener(Meter.ToSharedRef(), Device->GetMainSubmixObject());
		Walker->SetFeetPosition(FVector(-172, 3.4, 1));
		Walker->TurnTo(63.4, 0.0);            // the open lot
		At = 0;
		TestStep = 2;
		TestWait = 60;
		break;
	case 2:
	{
		if (At == 5) { EnterWalk(0, false); }
		const FVector You = HabershamCoords::ToUE(Walker->FeetPosition()), Eye = HabershamCoords::ToUE(Walker->EyePosition());
		FVector To = You + Walker->GetActorForwardVector() * Spots[At].Ahead + Walker->GetActorRightVector() * Spots[At].Right;
		if (At == 5)
		{
			for (int32 K = 0; K < 72; ++K)
			{
				To = You + FRotator(0.0, K * 5.0, 0.0).Vector() * 400.0;
				FHitResult H;
				if (GetWorld()->LineTraceSingleByObjectType(H, Eye, To + FVector(0, 0, 155), FCollisionObjectQueryParams(ECC_WorldStatic))) { break; }
			}
		}
		Zombie->PlaceAt(To, 0.0);
		Zombie->Pose(TEXT("idle"), 0.5);
		TestStep = 3;
		TestWait = 40;
		break;
	}
	case 3:
	{
		double X;
		Meter->Take(X, X, X);
		Zombie->Moan(0);
		Since = FPlatformTime::Seconds();
		TestStep = 4;
		break;
	}
	case 4:
		if (FPlatformTime::Seconds() - Since < 3.0) { return; }
		Meter->Take(L[At], R[At], B[At]);
		UE_LOG(LogHabersham, Display, TEXT("    %s: left %.5f, right %.5f, brightness %.3f, muffled %.2f"), Spots[At].Name, L[At], R[At], B[At], Zombie->MuffledNow());
		TestStep = ++At < 6 ? 2 : 5;
		At %= 6;
		break;
	case 5:   // the four guns: a real shot is loud and bright, not a thud
	{
		if (!Arsenal || !Arsenal->IsLoaded()) { TestStep = 7; return; }
		double X;
		Meter->Take(X, X, X);
		Arsenal->Say(UHabershamWeapons::Spec(UHabershamWeapons::Revolver + At).Sound);
		Since = FPlatformTime::Seconds();
		TestStep = 6;
		break;
	}
	case 6:
	{
		if (FPlatformTime::Seconds() - Since < 0.35) { return; }
		double SL, SR, SB;
		Meter->Take(SL, SR, SB);
		Check(SL + SR > 0.05 && SB > 0.12, FString::Printf(TEXT("%s: loudness %.3f, brightness %.3f"), UHabershamWeapons::Spec(UHabershamWeapons::Revolver + At).Sound, SL + SR, SB));
		TestStep = ++At < 4 ? 5 : 7;
		TestWait = 240;
		break;
	}
	default:
	{
		auto Both = [](int32 K) { return FMath::Sqrt(L[K] * L[K] + R[K] * R[K]); };
		Check(L[0] > R[0] * 3.0 && R[1] > L[1] * 3.0, TEXT("one on your left is heard on the left, one on your right on the right"));
		Check(Both(2) > Both(3) * 1.6 && Both(3) > Both(4) * 1.6 && Both(4) > 0.0, FString::Printf(TEXT("fading with distance: %.4f, %.4f, %.4f"), Both(2), Both(3), Both(4)));
		Check(B[4] < B[2] * 0.85, TEXT("and duller"));
		Check(Zombie->MuffledNow() > 0.6f && Both(5) < Both(2) * 0.6 && B[5] < B[2] * 0.7, FString::Printf(TEXT("a wall between muffles it: %.4f"), Both(5)));
		Device->UnregisterSubmixBufferListener(Meter.ToSharedRef(), Device->GetMainSubmixObject());
		Meter.Reset();
		SetZombieMode(false);
		EndTest(TestFailures == 0);
		break;
	}
	}
}

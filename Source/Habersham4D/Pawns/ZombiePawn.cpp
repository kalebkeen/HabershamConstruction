#include "Pawns/ZombiePawn.h"
#include "Habersham4D.h"
#include "Sim/ZombiePaths.h"
#include "View/SequenceAnim.h"
#include "Animation/AnimSequence.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/PackageName.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundConcurrency.h"
#include "Components/AudioComponent.h"
#include "Sound/SoundBase.h"

namespace
{
	constexpr float HalfHeight = 75.0f;     // as the walker's
	constexpr float WalkFeet = 53.0f;       // how fast the planted foot moves in the animation (cm/s, measured)
	constexpr float RunFeet = 210.0f;
	constexpr float QuickFeet = 119.0f;     // the fourth walk
	constexpr float CrawlFeet = 33.0f;
	const TCHAR* Pack = TEXT("/Game/ZombieAnimationPack/Animations/Mannequin_UE5/");
	const TCHAR* Sampler = TEXT("/Game/InfectedNPCSampler/Animations/RootMotion/");
	const TCHAR* Kit = TEXT("/Game/FirstPersonHorrorKit/Audio/Zombie/");

	template <class T>
	T* LoadIfThere(const FString& Package)
	{
		if (!FPackageName::DoesPackageExist(Package)) { return nullptr; }
		return LoadObject<T>(nullptr, *(Package + TEXT(".") + FPackageName::GetShortName(Package)));
	}
}

AHabershamZombie::AHabershamZombie()
{
	PrimaryActorTick.bCanEverTick = true;
	AutoPossessAI = EAutoPossessAI::Disabled;
	bUseControllerRotationYaw = false;
	GetCapsuleComponent()->InitCapsuleSize(22.0f, HalfHeight);
	GetCapsuleComponent()->CanCharacterStepUpOn = ECB_No;
	USkeletalMeshComponent* M = GetMesh();
	M->SetRelativeLocationAndRotation(FVector(0.0, 0.0, -HalfHeight), FRotator(0.0, -90.0, 0.0));
	M->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	M->SetAnimationMode(EAnimationMode::AnimationBlueprint);
	M->AnimClass = UHabershamSequenceAnim::StaticClass();
	M->bCastDynamicShadow = true;
	M->SetBoundsScale(1.5f);                // arms out in front stay drawn at the edge of the screen
	M->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;   // shots ask where the bones are
	UCharacterMovementComponent* C = GetCharacterMovement();
	C->bRunPhysicsWithNoController = true;
	C->GravityScale = 1.0f;
	C->MaxAcceleration = 900.0f;
	C->BrakingDecelerationWalking = 900.0f;
	C->SetWalkableFloorAngle(50.0f);
	C->MaxStepHeight = 40.0f;
	C->PerchRadiusThreshold = 5.0f;
	C->bMaintainHorizontalGroundVelocity = true;
	C->bOrientRotationToMovement = false;
	C->bEnablePhysicsInteraction = false;
	C->SetAvoidanceEnabled(false);
}

const TCHAR* AHabershamZombie::MoodName(EMood M)
{
	static const TCHAR* Names[] = { TEXT("idle"), TEXT("wander"), TEXT("notice"), TEXT("chase"), TEXT("attack"), TEXT("break"), TEXT("stagger"), TEXT("dead") };
	return Names[(int32)M];
}

UHabershamSequenceAnim* AHabershamZombie::Anim() const { return Cast<UHabershamSequenceAnim>(GetMesh()->GetAnimInstance()); }

UAnimSequence* AHabershamZombie::Load(const TCHAR* Path)
{
	UAnimSequence* A = LoadIfThere<UAnimSequence>(Path);
	if (A) { Kept.Add(A); }
	return A;
}

USoundBase* AHabershamZombie::LoadSound(const TCHAR* Path)
{
	USoundBase* S = LoadIfThere<USoundBase>(Path);
	if (S) { Kept.Add(S); }
	return S;
}

bool AHabershamZombie::Dress(const FString& MeshPath)
{
	USkeletalMesh* Body = LoadIfThere<USkeletalMesh>(MeshPath);
	const FString P(Pack), I(Sampler), K(Kit);
	IdleSeq = Load(*(I + TEXT("A_Infected_Idle_Sway")));
	ScreamSeq = Load(*(I + TEXT("A_Infected_Scream")));
	WalkSeq = Load(*(P + TEXT("anim_Walk_A")));
	RunSeq = Load(*(P + TEXT("anim_Run_A")));
	Walks[0] = WalkSeq;
	Walks[1] = Load(*(P + TEXT("anim_Walk_B")));
	Walks[2] = Load(*(P + TEXT("anim_Walk_C")));
	Walks[3] = Load(TEXT("/Game/InfectedNPCSampler/Animations/InPlace/A_Infected_Walk_Shamble_InPlace"));
	Crawls[0] = Load(*(P + TEXT("anim_Belly_Crawling_A")));
	Crawls[1] = Load(*(P + TEXT("anim_Belly_Crawling_B")));
	// The first half second of the long ones is only standing there.
	auto AddFall = [this](TArray<FFall>& To, const FString& Path, float From, float Rate) { if (UAnimSequence* A = Load(*Path)) { To.Add({ A, From, Rate }); } };
	AddFall(FallsBack, I + TEXT("A_Infected_Death_Back"), 0.55f, 1.25f);
	AddFall(FallsBack, P + TEXT("anim_Burst_C"), 0.0f, 0.6f);
	AddFall(FallsBack, P + TEXT("anim_Burst_K"), 0.05f, 0.8f);
	AddFall(FallsAhead, I + TEXT("A_Infected_Death_Forward"), 0.45f, 1.25f);
	AddFall(FallsAhead, P + TEXT("anim_Burst_D"), 0.0f, 0.6f);
	for (const TCHAR* N : { TEXT("anim_Taking_Damage_A"), TEXT("anim_Taking_Damage_B"), TEXT("anim_Taking_Damage_C"), TEXT("anim_Taking_Damage_F") }) { if (UAnimSequence* A = Load(*(P + N))) { Flinches.Add(A); } }
	for (const TCHAR* N : { TEXT("anim_Taking_Damage_D"), TEXT("anim_Taking_Damage_E") }) { if (UAnimSequence* A = Load(*(P + N))) { Reels.Add(A); } }
	// When the hand comes through, and when the rest of the animation is only standing there (seconds, measured).
	auto AddStrike = [this](const FString& Path, float HitAt, float Until, float Rate)
	{
		if (UAnimSequence* A = Load(*Path)) { StrikeList.Add({ A, HitAt, Until, Rate }); }
	};
	AddStrike(P + TEXT("anim_Attack_D"), 0.55f, 1.15f, 0.95f);
	AddStrike(I + TEXT("A_Infected_Attack_Swipe_R"), 1.22f, 2.05f, 1.45f);
	AddStrike(P + TEXT("anim_Attack_A"), 0.62f, 2.45f, 1.1f);       // throws itself at you, falls and gets up again
	AddStrike(P + TEXT("anim_Attack_B"), 0.95f, 1.55f, 1.1f);
	if (UAnimSequence* A = Load(*(P + TEXT("anim_Attack_C")))) { CrawlStrike = { A, 1.85f, 2.9f, 1.2f, 1.2f }; }     // the part on the ground
	for (const TCHAR* N : { TEXT("WAV_Zombie_1"), TEXT("WAV_Zombie_2"), TEXT("WAV_Zombie_3") }) { if (USoundBase* S = LoadSound(*(K + N))) { Moans.Add(S); } }
	for (const TCHAR* N : { TEXT("WAV_Attack1"), TEXT("WAV_Attack2"), TEXT("WAV_ZombieAttack") }) { if (USoundBase* S = LoadSound(*(K + N))) { Growls.Add(S); } }
	ScreamSound = LoadSound(*(K + TEXT("WAV_ZombieAttack")));
	Far = NewObject<USoundAttenuation>(this);
	Far->Attenuation.bAttenuate = true;
	Far->Attenuation.bSpatialize = true;
	// From one point (the kit's recordings are stereo and would come from all round otherwise), fading as sound does.
	Far->Attenuation.StereoSpread = 0.0f;
	Far->Attenuation.DistanceAlgorithm = EAttenuationDistanceModel::NaturalSound;
	Far->Attenuation.dBAttenuationAtMax = -38.0f;
	Far->Attenuation.AttenuationShapeExtents = FVector(130.0);
	Far->Attenuation.FalloffDistance = 3600.0f;
	Far->Attenuation.bAttenuateWithLPF = true;
	Far->Attenuation.LPFRadiusMin = 400.0f;
	Far->Attenuation.LPFRadiusMax = 2600.0f;
	Far->Attenuation.LPFFrequencyAtMin = 20000.0f;
	Far->Attenuation.LPFFrequencyAtMax = 500.0f;
	VoicePitch = FMath::FRandRange(0.78f, 1.16f);
	if (!Body || !IdleSeq || !WalkSeq || !RunSeq || StrikeList.Num() == 0)
	{
		UE_LOG(LogHabersham, Warning, TEXT("Zombie: %s"), Body ? TEXT("the animation packs are not installed") : *FString::Printf(TEXT("no model at %s"), *MeshPath));
		return false;
	}
	GetMesh()->SetSkeletalMesh(Body);
	GetMesh()->InitAnim(true);
	if (UHabershamSequenceAnim* A = Anim()) { A->bHoldRoot = true; A->Play(IdleSeq, true); }
	return true;
}

FVector AHabershamZombie::Feet() const { return GetActorLocation() - FVector(0.0, 0.0, HalfHeight); }

void AHabershamZombie::PlaceAt(const FVector& At, double YawDeg)
{
	SetActorLocationAndRotation(At + FVector(0.0, 0.0, HalfHeight + 2.0), FRotator(0.0, YawDeg, 0.0), false, nullptr, ETeleportType::TeleportPhysics);
	GetCharacterMovement()->Velocity = FVector::ZeroVector;
	GetCharacterMovement()->SetMovementMode(MOVE_Falling);
	Facing = YawDeg;
	Way.Reset();
	bAsked = false;
	StuckFor = 0.0;
	StuckCount = 0;
	Unseen = Lost = 0.0;
	bFell = false;
	bSees = bHears = false;
	GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
	Health = FullHealth;
	HurtSoFar = 0.0f;
	Go(EMood::Idle);
}

const TCHAR* AHabershamZombie::WayName(int32 W)
{
	static const TCHAR* Names[] = { TEXT("slow shuffle"), TEXT("arms out"), TEXT("stagger"), TEXT("bad leg"), TEXT("hunched"), TEXT("broken neck"), TEXT("twitcher"), TEXT("stalker"), TEXT("sprinter"), TEXT("crawler") };
	return W >= 0 && W < NumWays ? Names[W] : TEXT("plain");
}

double AHabershamZombie::WalksAt() const
{
	static const FVector2D Speeds[] = { { 58, 72 }, { 74, 92 }, { 70, 90 }, { 62, 80 }, { 105, 130 }, { 74, 92 }, { 110, 135 }, { 140, 162 }, { 165, 190 }, { 48, 62 } };
	return Moves < 0 ? WanderSpeed : FMath::Lerp(Speeds[Moves].X, Speeds[Moves].Y, FMath::Frac(StartsAt * 7.0));
}

void AHabershamZombie::SetWay(int32 InWay, bool bInRuns)
{
	Moves = FMath::Clamp(InWay, 0, NumWays - 1);
	bRuns = bInRuns && Moves != Crawler;
	bLeft = FMath::RandBool();
	StartsAt = FMath::FRand();
	Side = FMath::FRandRange(110.0, 330.0) * (FMath::RandBool() ? 1.0 : -1.0);
	TSharedRef<TArray<FBoneBend>, ESPMode::ThreadSafe> B = MakeShared<TArray<FBoneBend>, ESPMode::ThreadSafe>();
	auto Add = [&](FBoneBend E)
	{
		E.Turn *= FMath::FRandRange(0.85, 1.15);
		// The run leans far forward as it is.
		if (bRuns && E.Child.IsNone() && E.Turn.X < 0.0 && !E.Bone.ToString().StartsWith(TEXT("thigh"))) { E.Turn.X *= 0.25; }
		if (bLeft)
		{
			for (FName* N : { &E.Bone, &E.Child })
			{
				FString S = N->IsNone() ? FString() : N->ToString();
				if (S.RemoveFromEnd(TEXT("_l"))) { *N = FName(S + TEXT("_r")); }
				else if (S.RemoveFromEnd(TEXT("_r"))) { *N = FName(S + TEXT("_l")); }
			}
			const FVector Other = E.Child.IsNone() ? FVector(1, -1, -1) : FVector(-1, 1, 1);
			E.Turn *= Other;
			E.Swing *= Other;
		}
		B->Add(E);
	};
	auto Turn = [&](const TCHAR* Bone, FVector By, FVector Swing = FVector::ZeroVector, float Every = 2.0f, float Phase = 0.0f, bool bJerk = false, bool bAlways = false)
	{
		FBoneBend E;
		E.Bone = Bone; E.Turn = By; E.Swing = Swing; E.Every = Every; E.Phase = Phase; E.bJerk = bJerk; E.bAlways = bAlways;
		Add(E);
	};
	auto Point = [&](const TCHAR* Bone, const TCHAR* Child, FVector To, float Weight, FVector Swing = FVector::ZeroVector, float Every = 2.0f, float Phase = 0.0f, bool bJerk = false)
	{
		FBoneBend E;
		E.Bone = Bone; E.Child = Child; E.Turn = To; E.Swing = Swing; E.Every = Every; E.Phase = Phase; E.Weight = Weight; E.bJerk = bJerk;
		Add(E);
	};
	const TCHAR *UpL = TEXT("upperarm_l"), *LowL = TEXT("lowerarm_l"), *HandL = TEXT("hand_l"), *UpR = TEXT("upperarm_r"), *LowR = TEXT("lowerarm_r"), *HandR = TEXT("hand_r");
	const float P = FMath::FRand();
	if (bRuns)
	{
		// The one run there is goes bent over like an ape: straightened up by as much as suits each.
		static const float Up[] = { 10, 30, 22, 6, 0, 26, 30, 42, 36, 0 };
		Turn(TEXT("spine_01"), FVector(Up[Moves], 0, 0));
		Turn(TEXT("spine_02"), FVector(Up[Moves] * 0.35 + 5.0, 0, 0));
		Turn(TEXT("neck_01"), FVector(12, 0, 0));      // its eyes on you
	}
	switch (Moves)
	{
	case Shuffle:         // worn out: chin on the chest, arms dead weight
		Turn(TEXT("spine_03"), FVector(-6, 0, 0), FVector(0, 5, 0), 4.0f, P);
		Turn(TEXT("neck_01"), FVector(-26, 6, 0), FVector(3, 6, 0), 4.0f, P);
		Turn(TEXT("head"), FVector(-22, 8, 0));
		Point(UpL, LowL, FVector(0.18, 0.30, -1), 0.9f, FVector(0, 0.10, 0), 2.0f, P);
		Point(LowL, HandL, FVector(0.05, 0.35, -1), 0.9f, FVector(0, 0.14, 0), 2.0f, P + 0.1f);
		Point(UpR, LowR, FVector(-0.18, 0.30, -1), 0.9f, FVector(0, -0.10, 0), 2.0f, P);
		Point(LowR, HandR, FVector(-0.05, 0.35, -1), 0.9f, FVector(0, -0.14, 0), 2.0f, P + 0.1f);
		break;
	case ArmsOut:         // both arms straight at you
		Turn(TEXT("neck_01"), FVector(6, 8, 0), FVector(3, 5, 3), 3.1f, P);
		Point(UpL, LowL, FVector(0.28, 1, 0.02), 1.0f, FVector(0.05, 0, 0.10), 2.3f, P);
		Point(LowL, HandL, FVector(-0.02, 1, 0.12), 1.0f, FVector(0, 0, 0.14), 2.3f, P + 0.12f);
		Point(UpR, LowR, FVector(-0.28, 1, -0.10), 1.0f, FVector(0.05, 0, 0.10), 2.7f, P + 0.4f);
		Point(LowR, HandR, FVector(0.02, 1, 0.02), 1.0f, FVector(0, 0, 0.14), 2.7f, P + 0.5f);
		break;
	case Totter:          // as good as falling over, arms out for balance
		Turn(TEXT("spine_01"), FVector(-6, 0, 0), FVector(9, 17, 0), 2.3f, P);
		Turn(TEXT("spine_03"), FVector(-4, 0, 0), FVector(6, 12, 8), 2.3f, P + 0.08f);
		Turn(TEXT("neck_01"), FVector(-4, 0, 0), FVector(10, -16, 0), 2.3f, P + 0.2f);
		Point(UpL, LowL, FVector(0.9, 0.25, -0.55), 0.8f, FVector(0.1, 0.3, 0.55), 2.3f, P + 0.25f);
		Point(LowL, HandL, FVector(0.7, 0.55, -0.3), 0.7f, FVector(0, 0.3, 0.6), 2.3f, P + 0.35f);
		Point(UpR, LowR, FVector(-0.9, 0.2, -0.6), 0.8f, FVector(0.1, 0.3, -0.5), 2.3f, P + 0.25f);
		Point(LowR, HandR, FVector(-0.6, 0.6, -0.5), 0.7f, FVector(0, 0.3, -0.6), 2.3f, P + 0.35f);
		break;
	case BadLeg:          // the right one is stiff and turned out: it leans over it and hauls it after
		Turn(TEXT("spine_01"), FVector(-10, -13, -8));
		Turn(TEXT("spine_03"), FVector(-6, 10, 10));
		Turn(TEXT("neck_01"), FVector(12, 4, 0), FVector(4, 4, 0), 2.6f, P);
		Turn(TEXT("thigh_r"), FVector(0, 7, 28));
		Point(TEXT("calf_r"), TEXT("foot_r"), FVector(-0.16, -0.22, -1), 0.75f);
		Turn(TEXT("foot_r"), FVector(0, 0, 30));
		Point(UpR, LowR, FVector(-0.30, 0.15, -1), 0.9f);
		Point(LowR, HandR, FVector(0.10, 0.35, -1), 0.9f);
		Point(UpL, LowL, FVector(0.75, 0.55, -0.6), 0.8f, FVector(0, 0.2, 0.25), 2.0f, P);
		Point(LowL, HandL, FVector(0.15, 0.95, -0.1), 0.8f, FVector(0, 0, 0.3), 2.0f, P + 0.1f);
		break;
	case Hunched:         // bent double, hands near the ground, looking up at you
		Turn(TEXT("spine_01"), FVector(-34, 0, 0), FVector(3, 5, 0), 1.2f, P);
		Turn(TEXT("spine_03"), FVector(-26, 0, 0), FVector(0, 5, 5), 1.2f, P);
		Turn(TEXT("neck_01"), FVector(26, 0, 0), FVector(0, 7, 0), 2.4f, P);
		Turn(TEXT("head"), FVector(24, 0, 0));
		Point(UpL, LowL, FVector(0.25, 0.30, -1), 1.0f, FVector(0, 0.38, 0), 1.2f, P);
		Point(LowL, HandL, FVector(0.08, 0.35, -1), 1.0f, FVector(0, 0.45, 0), 1.2f, P + 0.1f);
		Point(UpR, LowR, FVector(-0.25, 0.30, -1), 1.0f, FVector(0, -0.38, 0), 1.2f, P);
		Point(LowR, HandR, FVector(-0.08, 0.35, -1), 1.0f, FVector(0, -0.45, 0), 1.2f, P + 0.1f);
		break;
	case BrokenNeck:      // the head lies on one shoulder and lolls about; one arm reaches, one hangs
		Turn(TEXT("spine_03"), FVector(-5, 8, 0));
		Turn(TEXT("neck_01"), FVector(-8, 42, 10), FVector(5, 5, 0), 2.0f, P, false, true);
		Turn(TEXT("head"), FVector(-6, 36, 14), FVector(9, 7, 6), 1.0f, P, false, true);
		Point(UpL, LowL, FVector(0.22, 0.05, -1), 0.95f, FVector(0, 0.12, 0), 2.0f, P);
		Point(LowL, HandL, FVector(0.05, 0.15, -1), 0.95f, FVector(0, 0.2, 0), 2.0f, P + 0.1f);
		Point(UpR, LowR, FVector(-0.45, 0.85, -0.35), 0.85f, FVector(0, 0, 0.12), 2.9f, P);
		Point(LowR, HandR, FVector(0.0, 0.9, 0.35), 0.85f, FVector(0.2, 0, 0.2), 2.9f, P);
		break;
	case Twitcher:        // stops, shakes all over, lurches on
		Turn(TEXT("spine_01"), FVector(-8, 0, 0), FVector(9, 14, 14), 2.0f, 0.1f, true);
		Turn(TEXT("neck_01"), FVector(-5, -8, 0), FVector(16, 22, 28), 2.0f, 0.3f, true);
		Turn(TEXT("head"), FVector(0, -6, 0), FVector(18, 20, 24), 2.0f, 0.5f, true);
		Point(UpL, LowL, FVector(0.55, 0.45, -0.8), 0.9f, FVector(0.35, 0.45, 0.6), 2.0f, 0.7f, true);
		Point(LowL, HandL, FVector(-0.35, 0.8, 0.55), 0.9f, FVector(0.6, 0.4, 0.7), 2.0f, 0.2f, true);
		Point(UpR, LowR, FVector(-0.4, -0.1, -0.95), 0.9f, FVector(0.35, 0.5, 0.5), 2.0f, 0.9f, true);
		Point(LowR, HandR, FVector(0.35, 0.65, -0.35), 0.9f, FVector(0.6, 0.5, 0.7), 2.0f, 0.4f, true);
		break;
	case Stalker:         // upright and stiff, arms at its sides, eyes on you from under its brow
		Turn(TEXT("spine_01"), FVector(3, 0, 0));
		Turn(TEXT("spine_03"), FVector(-5, 0, 0));
		Turn(TEXT("neck_01"), FVector(-18, 0, 0));
		Turn(TEXT("head"), FVector(7, 0, 0));
		Point(UpL, LowL, FVector(0.17, -0.05, -1), 1.0f);
		Point(LowL, HandL, FVector(0.10, 0.10, -1), 1.0f);
		Point(UpR, LowR, FVector(-0.17, -0.05, -1), 1.0f);
		Point(LowR, HandR, FVector(-0.10, 0.10, -1), 1.0f);
		break;
	case Wild:            // tears along, arms flying
		Turn(TEXT("spine_03"), FVector(4, 0, 0), FVector(0, 8, 14), 0.67f, P);
		Turn(TEXT("neck_01"), FVector(16, 0, 0), FVector(6, 10, 0), 0.67f, P);
		Point(UpL, LowL, FVector(0.75, 0.45, 0.10), 1.0f, FVector(0.1, 0.6, 0.75), 0.67f, P);
		Point(LowL, HandL, FVector(0.30, 0.75, 0.45), 1.0f, FVector(0.3, 0.5, 0.8), 0.67f, P + 0.15f);
		Point(UpR, LowR, FVector(-0.75, 0.45, 0.10), 1.0f, FVector(0.1, -0.6, -0.75), 0.67f, P);
		Point(LowR, HandR, FVector(-0.30, 0.75, 0.45), 1.0f, FVector(-0.3, -0.5, -0.8), 0.67f, P + 0.15f);
		break;
	default:              // on its belly: only the head looks up
		Turn(TEXT("neck_01"), FVector(14, 0, 0), FVector(5, 8, 10), 2.8f, P);
		break;
	}
	if (UHabershamSequenceAnim* A = Anim())
	{
		A->Bends = B;
		A->BendWeight = 1.0f;
		A->Clock = StartsAt * 20.0;
	}
}

/** Its walk, run or crawl, as fast as it really moves. */
void AHabershamZombie::Step(bool bRun, double Speed)
{
	static const int32 WalkOf[] = { 0, 1, 2, 0, 3, 1, 3, 3, 3, 0 };
	UHabershamSequenceAnim* A = Anim();
	UAnimSequence* S = WalkSeq;
	float Foot = WalkFeet, Least = 0.4f, Most = 1.9f, Blend = 0.4f;
	if (Moves == Crawler && Crawls[0]) { S = Crawls[bLeft && Crawls[1] ? 1 : 0]; Foot = CrawlFeet; Least = 0.25f; Most = 3.0f; }
	else if (bRun) { S = RunSeq; Foot = RunFeet; Least = 0.5f; Blend = 0.25f; }
	else if (Moves >= 0 && Walks[WalkOf[Moves]]) { S = Walks[WalkOf[Moves]]; Foot = WalkOf[Moves] == 3 ? QuickFeet : WalkFeet; Least = 0.1f; }
	const bool bNew = A->Playing() != S;
	A->Play(S, true, FMath::Clamp((float)Speed / Foot, Least, Most), Blend);
	if (bNew && Moves >= 0) { A->At = StartsAt * S->GetPlayLength(); }
}

/** Some do not move evenly: times its speed. */
double AHabershamZombie::Pace() const
{
	const UHabershamSequenceAnim* A = Anim();
	if (!A || Moves < 0 || !A->Playing()) { return 1.0; }
	// Two strides in each of the slow walks: the right foot is down in the second half of a stride.
	const double Stride = 2.0 * A->Time() / FMath::Max(A->Playing()->GetPlayLength(), 0.1f) + (bLeft ? 0.5 : 0.0);
	switch (Moves)
	{
	case Shuffle: return 1.0 + 0.3 * FMath::Sin(UE_DOUBLE_TWO_PI * 2.0 * Stride);
	case Totter: return 1.0 + 0.45 * FMath::Sin(UE_DOUBLE_TWO_PI * A->Clock / 2.3);
	case BadLeg: return bRuns ? 1.0 : 1.0 + 0.6 * FMath::Sin(UE_DOUBLE_TWO_PI * (Stride - 0.5));
	case Twitcher: return A->FitAt(A->Clock) > 0.5f ? 0.1 : 1.3;
	default: return 1.0;
	}
}

void AHabershamZombie::Join(const FZombiePaths::FField* InField, float InSpeed, float InHealth)
{
	Health = InHealth;
	Field = InField;
	RunSpeed = InSpeed;
	MoanIn = FMath::FRandRange(1.0, 9.0);
	AskIn = FMath::FRandRange(0.0, 0.3);
	GetCharacterMovement()->MaxAcceleration = 1200.0f;
	Go(EMood::Chase);
}

void AHabershamZombie::Pose(const FString& What, double At)
{
	bPosed = true;
	UHabershamSequenceAnim* A = Anim();
	if (!A) { return; }
	A->Clock = At;
	A->bClockHeld = true;
	A->BendWeight = A->BendTo = What == TEXT("walk") || What == TEXT("run") || What == TEXT("way") ? 1.0f : 0.0f;
	if (What == TEXT("way")) { Step(bRuns, 0.0); A->Play(A->Playing(), true, 0.0f, 0.0f, true); A->At = (float)At; return; }
	const FStrike& Bite = CrawlStrike;
	UAnimSequence* S = What == TEXT("hit") && Reels.Num() > 0 ? Reels[0] : What == TEXT("dead") && FallsBack.Num() > 0 ? FallsBack[0].Seq : What == TEXT("bite") && Bite.Seq ? Bite.Seq : What == TEXT("walk") ? WalkSeq : What == TEXT("run") ? RunSeq : What == TEXT("idle") ? IdleSeq : StrikeList[What == TEXT("grab") ? StrikeList.Num() - 1 : 0].Seq;
	// "strike0" to "strike3", "back0" to "back2", "ahead0" and "ahead1": each of its blows and falls.
	auto Nth = [&](const TCHAR* Kind, int32 Num) { const int32 N = What.StartsWith(Kind) ? FCString::Atoi(*What.Mid(FCString::Strlen(Kind))) : -1; return N < Num ? N : -1; };
	if (const int32 N = Nth(TEXT("strike"), StrikeList.Num()); N >= 0) { S = StrikeList[N].Seq; }
	if (const int32 N = Nth(TEXT("back"), FallsBack.Num()); N >= 0) { S = FallsBack[N].Seq; }
	if (const int32 N = Nth(TEXT("ahead"), FallsAhead.Num()); N >= 0) { S = FallsAhead[N].Seq; }
	A->Play(S, false, 0.0f, 0.0f, true);
	A->At = (float)At;
}

/** Straight-line distance to you, very large when you are on another floor. */
double AHabershamZombie::Gap() const
{
	const FVector D = Prey.Feet - Feet();
	return FMath::Abs(D.Z) > 110.0 ? 1e6 : D.Size2D();
}

double AHabershamZombie::RootForward(const UAnimSequence* Seq, float At)
{
	return Seq->ExtractRootTrackTransform(FAnimExtractContext((double)At), nullptr).GetTranslation().Y;   // the mesh faces +y
}

void AHabershamZombie::Say(USoundBase* S, float Volume, float Pitch)
{
	if (!S) { return; }
	if (Voice.IsValid()) { Voice->FadeOut(0.12f, 0.0f); }
	HearIn = 0.0;
	Hear(0.0f);
	Muffled = MuffleTo;
	VoiceVolume = Volume;
	Voice = UGameplayStatics::SpawnSoundAttached(S, GetCapsuleComponent(), NAME_None, FVector(0, 0, 80), EAttachLocation::KeepRelativeOffset, true, Volume * FMath::Lerp(1.0f, 0.35f, Muffled), Pitch * VoicePitch, 0.0f, Far, Moans.Contains(S) ? Together : nullptr);
	if (Voice.IsValid()) { Voice->SetLowPassFilterEnabled(true); }
	Hear(0.0f);
}

void AHabershamZombie::Moan(int32 Which) { if (Moans.IsValidIndex(Which)) { Say(Moans[Which], 0.9f); } }

/** Walls and floors between its mouth and you. */
void AHabershamZombie::Hear(float Dt)
{
	HearIn -= Dt;
	if (HearIn <= 0.0)
	{
		HearIn = 0.2;
		FHitResult H;
		const FVector Mouth = Feet() + FVector(0, 0, 155);
		const FCollisionQueryParams Q(TEXT("ZombieVoice"), false, this);
		const bool bWall = GetWorld()->LineTraceSingleByObjectType(H, Prey.Eye, Mouth, FCollisionObjectQueryParams(ECC_WorldStatic), Q);
		MuffleTo = !bWall ? 0.0f : FMath::Abs(Prey.Eye.Z - Mouth.Z) > 200.0 ? 1.0f : 0.7f;
	}
	Muffled = FMath::FInterpTo(Muffled, MuffleTo, Dt, 5.0f);
	if (!Voice.IsValid()) { return; }
	Voice->SetVolumeMultiplier(VoiceVolume * FMath::Lerp(1.0f, 0.35f, Muffled));
	Voice->SetLowPassFilterFrequency(20000.0f * FMath::Pow(0.015f, Muffled));      // 300 Hz through a floor
}

void AHabershamZombie::Go(EMood M)
{
	Mood = M;
	InMood = 0.0;
	StuckFor = 0.0;
	UHabershamSequenceAnim* A = Anim();
	if (!A) { return; }
	switch (M)
	{
	case EMood::Idle: A->Play(IdleSeq, true, 1.0f, 0.4f); Rest = FMath::FRandRange(2.0, 5.0); break;
	case EMood::Notice:
		A->Play(ScreamSeq ? ScreamSeq : IdleSeq, false, 1.6f, 0.25f, true);
		Say(ScreamSound ? ScreamSound : Growls.Num() > 0 ? Growls[0] : nullptr, 0.9f);
		break;
	default: break;
	}
}

/** Sees you in front of it with nothing between, or hears your steps. */
void AHabershamZombie::Look(float Dt)
{
	LookIn -= Dt;
	if (LookIn > 0.0) { return; }
	LookIn = 0.15;
	bSees = bHears = bTouches = false;
	if (!Prey.bThere) { return; }
	const FVector Eye = Feet() + FVector(0, 0, 160);
	const FVector D = Prey.Eye - Eye;
	const double Dist = D.Size();
	const double Heard = FMath::Max(Prey.Loud, Prey.Speed > 220.0 ? 1800.0 : Prey.Speed > 30.0 ? 700.0 : 250.0);
	bHears = Dist < Heard;
	const bool bFront = FVector::DotProduct(D.GetSafeNormal2D(), GetActorForwardVector()) > (Mood == EMood::Chase ? -0.3 : 0.35);
	if (Dist < SeeRange && bFront)
	{
		FHitResult H;
		FCollisionQueryParams Q(TEXT("ZombieSight"), false, this);
		bSees = !GetWorld()->LineTraceSingleByObjectType(H, Eye, Prey.Eye, FCollisionObjectQueryParams(ECC_WorldStatic), Q);
		// Glass (GameModeZombies.cpp) is seen through but not struck through.
		bTouches = bSees && Dist < 300.0 && !GetWorld()->LineTraceSingleByObjectType(H, Eye, Prey.Eye, FCollisionObjectQueryParams(ECC_WorldDynamic), Q);
	}
}

void AHabershamZombie::Turn(const FVector& Toward, float Dt, float DegPerSec)
{
	if (Toward.SizeSquared2D() < 1.0) { return; }
	Facing = FMath::FixedTurn(Facing, Toward.Rotation().Yaw, DegPerSec * Dt);
	SetActorRotation(FRotator(0.0, Facing, 0.0));
}

/** Keeps the way to you up to date; the old one is walked until the new one is ready. */
void AHabershamZombie::FindWay(float Dt)
{
	AskIn -= Dt;
	if (!Paths) { return; }
	if (Field)
	{
		if (AskIn > 0.0 || GetCharacterMovement()->IsFalling()) { return; }
		const double Off = Gap();
		AskIn = FMath::FRandRange(0.3, 0.45) * (Off > 1500.0 ? 2.0 : 1.0);
		const int32 A = Paths->IsCurrent(*Field) || Off < 800.0 ? Paths->Nearest(Feet()) : -1;
		// Not all along one line: each keeps to its own side of the shortest way, as far as there is room.
		auto Beside = [&](const FVector& To, double By, int32 Next) -> int32
		{
			const FVector D = (To - Feet()).GetSafeNormal2D();
			const int32 S = Paths->Nearest(To + FVector(-D.Y, D.X, 0.0) * By);
			return S >= 0 && FMath::Abs(Paths->SpotAt(S).Z - To.Z) < 40.0 && Paths->Straight(A, S) && (Next < 0 || Paths->Straight(S, Next)) ? S : -1;
		};
		if (A >= 0 && Prey.Spot >= 0 && Off < 800.0 && Paths->Straight(A, Prey.Spot))
		{
			Way = { Prey.Feet };
			if (Off > 260.0) { const int32 S = Beside(Prey.Feet, Side * FMath::Min(1.0, (Off - 200.0) / 350.0), -1); if (S >= 0) { Way = { Paths->SpotAt(S), Prey.Feet }; } }
		}
		else if (A >= 0 && Paths->IsCurrent(*Field) && Field->Has(A))
		{
			Way = Paths->WayIn(*Field, A);
			if (Way.Num() == 0 && Off < 1e5) { Way = { Prey.Feet }; }
			else if (Way.Num() > 1 && FVector::Dist2D(Way[0], Feet()) > 250.0) { const int32 S = Beside(Way[0], Side * 0.5, Paths->Nearest(Way[1])); if (S >= 0) { Way[0] = Paths->SpotAt(S); } }
		}
		else { return; }
		Lost = 0.0;
		WayAt = 0;
		while (WayAt + 1 < Way.Num() && FVector::Dist2D(Way[WayAt], Feet()) < 30.0) { ++WayAt; }
		return;
	}
	if (!bAsked)
	{
		if (AskIn > 0.0 || GetCharacterMovement()->IsFalling()) { return; }
		const int32 A = Paths->Nearest(Feet()), B = Paths->Nearest(Prey.Feet);
		AskIn = 0.35;
		if (A < 0) { return; }
		if (B < 0) { return; }
		Paths->Begin(A, B);
		bAsked = true;
	}
	if (Paths->Step(1.5))
	{
		bAsked = false;
		Way = Paths->Path();
		WayAt = 0;
		// Not back to the middle of the square it already stands past.
		while (WayAt + 1 < Way.Num() && FVector::Dist2D(Way[WayAt], Feet()) < 30.0) { ++WayAt; }
		if (Paths->Reached()) { Way.Add(Prey.Feet); }
		AskIn = FMath::Clamp(Gap() / 2500.0, 0.25, 1.5);
	}
}

/** Standing: steps aside for the others. */
void AHabershamZombie::MakeRoom()
{
	if (Apart.IsNearlyZero(0.05)) { return; }
	GetCharacterMovement()->MaxWalkSpeed = 160.0f;
	AddMovementInput(Apart, 1.0f);
}

/** Walks along the way. False at its end. */
bool AHabershamZombie::Follow(float Dt, double Speed)
{
	const FVector Here = Feet();
	while (WayAt < Way.Num() && FVector::Dist2D(Way[WayAt], Here) < 14.0) { ++WayAt; }
	if (WayAt >= Way.Num()) { return false; }
	const FVector To = Way[WayAt] - Here;
	FVector Dir = To.GetSafeNormal2D();
	if (DoorAhead)
	{
		const int32 D = DoorAhead(Here, Here + Dir * FMath::Min(70.0, To.Size2D() + 20.0));
		if (D >= 0) { Door = D; Blows = 0; DoorSpot = Here + Dir * 70.0; Way.Reset(); Strike = -1; Go(EMood::Break); return true; }
	}
	Turn(Dir, Dt, Speed > 100.0 ? 420.0f : 160.0f);
	GetCharacterMovement()->MaxWalkSpeed = Speed * Pace();
	// One that totters does not keep a straight line where there is room.
	if (Moves == Totter && To.Size2D() > 260.0) { Dir = Dir.RotateAngleAxis(26.0 * FMath::Sin(UE_DOUBLE_TWO_PI * Anim()->Clock / 4.6), FVector::UpVector); }
	// Round the others, but not off its way: a doorway is only wide enough for one.
	AddMovementInput((Dir + Apart * 0.8).GetSafeNormal2D(), 1.0f);

	// Held by something the squares do not know about.
	StuckFor += Dt;
	if (StuckFor > 0.8)
	{
		if (FVector::Dist2D(Here, StuckAt) < 0.8 * Speed * (Moves == Twitcher ? 0.1 : 0.2) && Apart.IsNearlyZero() && Gap() > 200.0)      // not held by you or another of them
		{
			++Unstuck;
			if (Paths) { Paths->Block(Here, Way[WayAt]); }
			if (++StuckCount > 3 && !GetCharacterMovement()->IsFalling()) { const float Had = Health; PlaceAt(Way[WayAt], Facing); Health = Had; Go(EMood::Chase); }
			AskIn = 0.0;
			bAsked = false;
			Way.Reset();
		}
		else { StuckCount = 0; }
		StuckAt = Here;
		StuckFor = 0.0;
	}
	return true;
}

/** A few meters across connected squares, more or less in one direction. */
void AHabershamZombie::PickWander()
{
	Way.Reset();
	WayAt = 0;
	if (!Paths) { return; }
	int32 At = Paths->Nearest(Feet());
	if (At < 0) { return; }
	const FVector Dir = FRotator(0.0, FMath::FRandRange(0.0, 360.0), 0.0).Vector();
	TArray<int32> Steps = { At };
	const int32 N = FMath::RandRange(12, 32);
	for (int32 K = 0; K < N; ++K)
	{
		int32 Link[8];
		FMemory::Memcpy(Link, Paths->Links(At), sizeof(Link));
		int32 Best = -1;
		double BestDot = 0.3;
		for (const int32 L : Link)
		{
			if (L < 0) { continue; }
			// Keeps to the line it set out on.
			const FVector Off = Paths->SpotAt(L) - Paths->SpotAt(Steps[0]);
			const double Dot = FVector::DotProduct((Paths->SpotAt(L) - Paths->SpotAt(At)).GetSafeNormal2D(), Dir) - 0.004 * (Off - Dir * FVector::DotProduct(Off, Dir)).Size2D();
			if (Dot > BestDot) { BestDot = Dot; Best = L; }
		}
		if (Best < 0) { break; }
		At = Best;
		Steps.Add(At);
	}
	if (Steps.Num() < 5) { return; }
	for (int32 K = 4; K < Steps.Num(); K += 4) { Way.Add(Paths->SpotAt(Steps[K])); }
}

bool AHabershamZombie::HitBy(const FVector& From, const FVector& Dir, double MaxDist, double Fat, FVector& OutAt, bool& bOutHead) const
{
	bOutHead = false;
	if (Mood == EMood::Dead) { return false; }
	const USkeletalMeshComponent* M = GetMesh();
	struct FLimb { FName A, B; double Thick; bool bHead; };
	static const FLimb Limbs[] = { { TEXT("neck_01"), TEXT("head"), 11.0, true }, { TEXT("pelvis"), TEXT("spine_03"), 17.0, false }, { TEXT("spine_03"), TEXT("neck_01"), 18.0, false },
		{ TEXT("upperarm_l"), TEXT("lowerarm_l"), 7.0, false }, { TEXT("lowerarm_l"), TEXT("hand_l"), 6.0, false }, { TEXT("upperarm_r"), TEXT("lowerarm_r"), 7.0, false }, { TEXT("lowerarm_r"), TEXT("hand_r"), 6.0, false },
		{ TEXT("thigh_l"), TEXT("calf_l"), 10.0, false }, { TEXT("calf_l"), TEXT("foot_l"), 8.0, false }, { TEXT("thigh_r"), TEXT("calf_r"), 10.0, false }, { TEXT("calf_r"), TEXT("foot_r"), 8.0, false } };
	const FVector To = From + Dir * MaxDist;
	double Best = MaxDist;
	bool bAny = false;
	for (const FLimb& L : Limbs)
	{
		const FVector A = M->GetSocketLocation(L.A);
		FVector B = M->GetSocketLocation(L.B);
		if (L.bHead) { B += (B - A).GetSafeNormal() * 14.0; }      // the bone is at the base of the skull
		FVector OnRay, OnLimb;
		FMath::SegmentDistToSegmentSafe(From, To, A, B, OnRay, OnLimb);
		if (FVector::DistSquared(OnRay, OnLimb) > FMath::Square(L.Thick + Fat)) { continue; }
		const double D = FMath::Max(0.0, FVector::DotProduct(OnRay - From, Dir) - L.Thick);
		// The head counts when it is hit at all: the neck and shoulders behind it are about as far.
		if (!bAny || D < Best - (bOutHead ? 25.0 : 0.0) || (L.bHead && D < Best + 25.0)) { Best = D; bAny = true; bOutHead = L.bHead; OutAt = From + Dir * D; }
	}
	return bAny;
}

bool AHabershamZombie::Hurt(float Amount, const FVector& From, bool bHeavy)
{
	if (Mood == EMood::Dead) { return false; }
	Health -= Amount;
	HurtSoFar += Amount;
	Unseen = 0.0;
	UHabershamSequenceAnim* A = Anim();
	const bool bFromFront = FVector::DotProduct((From - Feet()).GetSafeNormal2D(), GetActorForwardVector()) > 0.0;
	if (Health <= 0.0f)
	{
		Way.Reset();
		bAsked = false;
		Go(EMood::Dead);
		GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
		const TArray<FFall>& Falls = bFromFront && FallsBack.Num() > 0 ? FallsBack : FallsAhead;
		if (A && Moves == Crawler && FallsAhead.Num() > 0) { A->Play(FallsAhead[0].Seq, false, 1.0f, 0.5f, true); A->At = 3.0f; }      // lies there already
		// Thrown down by a heavy hit, else as chance has it.
		else if (A && Falls.Num() > 0) { const FFall& F = Falls[bHeavy && Falls.Num() > 1 ? FMath::RandRange(1, Falls.Num() - 1) : FMath::RandHelper(Falls.Num())]; A->Play(F.Seq, false, F.Rate, 0.12f, true); A->At = F.From; }
		if (Growls.Num() > 0) { Say(Growls[FMath::RandHelper(Growls.Num())], 0.9f, 0.8f); }
		return true;
	}
	const TArray<UAnimSequence*>& Kind = bHeavy ? Reels : Flinches;
	if (Kind.Num() > 0 && (bHeavy || HurtSoFar >= 40.0f) && SinceStagger > (bHeavy ? 0.5 : 1.3))
	{
		++Staggers;
		HurtSoFar = 0.0f;
		SinceStagger = 0.0;
		Strike = -1;
		Go(EMood::Stagger);
		UAnimSequence* S = Kind[FMath::RandHelper(Kind.Num())];
		StaggerFor = bHeavy ? 0.95 : 0.5;
		if (A && Moves == Crawler) { A->SetRate(0.0f); }
		else if (A) { A->Play(S, false, FMath::FRandRange(0.9f, 1.15f), 0.06f, true); }
		if (Growls.Num() > 0) { Say(Growls[FMath::RandHelper(Growls.Num())], 0.8f, 1.1f); }
	}
	else if (Mood == EMood::Idle || Mood == EMood::Wander) { Go(EMood::Chase); AskIn = 0.0; }
	return false;
}

void AHabershamZombie::Freeze()
{
	SetActorTickEnabled(false);
	GetCharacterMovement()->DisableMovement();
	GetCharacterMovement()->SetComponentTickEnabled(false);
	SetActorEnableCollision(false);
	GetMesh()->bPauseAnims = true;
	GetMesh()->bNoSkeletonUpdate = true;
}

void AHabershamZombie::Think(float Dt)
{
	UHabershamSequenceAnim* A = Anim();
	if (!A) { return; }
	InMood += Dt;
	SinceStagger += Dt;
	const double Speed = GetVelocity().Size2D();
	A->BendTo = Mood == EMood::Attack || Mood == EMood::Break || Mood == EMood::Stagger || Mood == EMood::Dead ? 0.0f : 1.0f;
	switch (Mood)
	{
	case EMood::Idle:
		if (bSees || bHears) { Go(EMood::Notice); break; }
		if (bToward && Prey.bThere) { FindWay(Dt); }
		if (InMood > Rest)
		{
			// Every other time it drifts your way, so standing still does not keep you safe for long.
			if (!bToward || Way.Num() == 0) { PickWander(); }
			else if (Way.Num() > 6) { Way.SetNum(6); }
			bToward = !bToward;
			bAsked = false;
			Go(Way.Num() > 0 ? EMood::Wander : EMood::Idle);
		}
		break;
	case EMood::Wander:
		if (bSees || bHears) { Go(EMood::Notice); break; }
		if (!Follow(Dt, WanderSpeed)) { Go(EMood::Idle); break; }
		if (Mood == EMood::Wander) { Step(false, Speed); }
		break;
	case EMood::Notice:
		Turn(Prey.Feet - Feet(), Dt, 240.0f);
		FindWay(Dt);
		if (InMood > 1.1) { Unseen = 0.0; Go(EMood::Chase); }
		break;
	case EMood::Chase:
	{
		if (!Prey.bThere) { Way.Reset(); if (Field) { if (Moves == Crawler) { Step(false, 0.0); } else { A->Play(IdleSeq, true, 1.0f, 0.3f); } break; } Go(EMood::Idle); break; }
		Lost += Dt;
		Unseen = Field || bSees || bHears ? 0.0 : Unseen + Dt;
		if (Unseen > 25.0) { Way.Reset(); Go(EMood::Idle); break; }
		if (Gap() < Reach && bTouches)
		{
			Strike = (FMath::Max(Strike, 0) + FMath::RandRange(1, FMath::Max(1, StrikeList.Num() - 1))) % StrikeList.Num();      // never the same twice running
			bStruck = false;
			Lost = 0.0;
			++Strikes;
			A->Play(StrikeNow().Seq, false, StrikeNow().Rate, 0.15f, true);
			A->At = StrikeNow().From;
			if (Growls.Num() > 0) { Say(Growls[FMath::RandHelper(Growls.Num())], 1.0f, FMath::FRandRange(0.92f, 1.05f)); }
			Go(EMood::Attack);
			break;
		}
		FindWay(Dt);
		if (WayAt >= Way.Num()) { MakeRoom(); }
		const double Away = FVector::Dist(Prey.Feet, Feet());
		const bool bHurry = Field && (Away > SeeRange + 150.0 || (Away > HurryFrom && !bSees));
		const bool bGoes = Follow(Dt, bHurry ? FMath::Max(HurrySpeed, RunSpeed) : RunSpeed);
		if (Mood != EMood::Chase) { break; }
		if (Moves == Crawler || (bGoes && (Speed > 25.0 || Moves == Twitcher))) { Step(bRuns || bHurry, Speed); }
		else if (Speed <= 40.0) { A->Play(IdleSeq, true, 1.3f, 0.3f); }
		break;
	}
	case EMood::Attack:
	{
		const FStrike& S = StrikeNow();
		const float At = A->Time();
		// The animation steps forward: the character takes that step, up to arm's length from you.
		const double Forward = (RootForward(S.Seq, At) - RootForward(S.Seq, FMath::Max(0.0f, At - Dt * S.Rate))) / FMath::Max(Dt, 0.001f);
		if (Forward <= 5.0 || Gap() <= 75.0 || Moves == Crawler) { MakeRoom(); }
		else
		{
			GetCharacterMovement()->MaxWalkSpeed = FMath::Min(Forward, 240.0);
			AddMovementInput((GetActorForwardVector() + Apart).GetSafeNormal2D(), 1.0f);
		}
		if (!bStruck) { Turn(Prey.Feet - Feet(), Dt, 200.0f); }
		if (!bStruck && At >= S.HitAt)
		{
			bStruck = true;
			const bool bFacing = FVector::DotProduct((Prey.Feet - Feet()).GetSafeNormal2D(), GetActorForwardVector()) > 0.4;
			if (Prey.bThere && Gap() < HitReach && bFacing && bTouches) { ++Hits; if (OnHit) { OnHit(); } }
		}
		if (At >= S.Until || A->IsDone()) { Go(EMood::Chase); AskIn = 0.0; }
		break;
	}
	case EMood::Stagger:
		if (InMood > StaggerFor) { Go(EMood::Chase); AskIn = 0.0; }
		break;
	case EMood::Dead:
	{
		// It falls the way the animation does.
		if (!A->Playing() || A->IsDone()) { break; }
		const float At = A->Time();
		const double Forward = (RootForward(A->Playing(), At) - RootForward(A->Playing(), FMath::Max(0.0f, At - Dt * A->Rate))) / FMath::Max(Dt, 0.001f);
		if (FMath::Abs(Forward) > 5.0)
		{
			GetCharacterMovement()->MaxWalkSpeed = FMath::Min(FMath::Abs(Forward), 200.0);
			AddMovementInput(GetActorForwardVector(), Forward > 0.0 ? 1.0f : -1.0f);
		}
		break;
	}
	case EMood::Break:
	{
		Turn(DoorSpot - Feet(), Dt, 300.0f);
		if (!DoorAhead || DoorAhead(Feet(), DoorSpot) != Door) { AskIn = 0.0; Go(Field || (Prey.bThere && Unseen < 25.0) ? EMood::Chase : EMood::Idle); break; }
		const FStrike& S = Moves == Crawler ? StrikeNow() : StrikeList[0];
		if (Strike < 0 || A->Playing() != S.Seq || A->Time() >= S.Until)
		{
			Strike = 0;
			bStruck = false;
			A->Play(S.Seq, false, S.Rate, 0.15f, true);
			A->At = S.From;
		}
		else if (!bStruck && A->Time() >= S.HitAt)
		{
			bStruck = true;
			if (Growls.Num() > 0) { Say(Growls[FMath::RandHelper(Growls.Num())], 0.8f); }
			if (++Blows >= DoorBlows && OnDoorBroken) { OnDoorBroken(Door); }
		}
		break;
	}
	}
}

void AHabershamZombie::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Hear(DeltaSeconds);
	if (bPosed) { return; }
	Look(DeltaSeconds);
	Think(DeltaSeconds);
	// Its steps, when it is near enough to hear them.
	Walked += GetCharacterMovement()->IsMovingOnGround() ? GetVelocity().Size2D() * DeltaSeconds : 0.0;
	if (Walked > 85.0)
	{
		Walked = 0.0;
		if (StepSounds && StepSounds->Num() > 0 && FVector::DistSquared(Prey.Eye, GetActorLocation()) < FMath::Square(1400.0))
		{
			UGameplayStatics::PlaySoundAtLocation(this, (*StepSounds)[FMath::RandHelper(StepSounds->Num())], Feet(), FRotator::ZeroRotator, FMath::Lerp(0.55f, 0.15f, Muffled), VoicePitch * FMath::FRandRange(0.85f, 0.95f), 0.0f, Far, Together);
		}
	}
	MoanIn -= DeltaSeconds;
	if (MoanIn <= 0.0 && Mood != EMood::Dead)
	{
		MoanIn = Field ? FMath::FRandRange(9.0, 20.0) : Mood == EMood::Chase ? FMath::FRandRange(2.5, 5.0) : FMath::FRandRange(5.0, 11.0);
		if (Moans.Num() > 0 && Mood != EMood::Attack && Mood != EMood::Notice) { Say(Moans[FMath::RandHelper(Moans.Num())], Mood == EMood::Chase ? 0.9f : 0.6f, FMath::FRandRange(0.92f, 1.08f)); }
	}
}

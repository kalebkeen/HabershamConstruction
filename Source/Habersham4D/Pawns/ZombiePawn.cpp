#include "Pawns/ZombiePawn.h"
#include "Habersham4D.h"
#include "Pawns/ZombieShapes.h"
#include "Sim/ZombiePaths.h"
#include "View/BodyPiece.h"
#include "View/HitMarks.h"
#include "View/Ragdoll.h"
#include "View/SequenceAnim.h"
#include "Animation/AnimSequence.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Kismet/GameplayStatics.h"
#include "PhysicsEngine/BodyInstance.h"
#include "PhysicsEngine/PhysicsAsset.h"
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
	constexpr float GetUpUntil = 2.45f;     // on its feet again in anim_Attack_A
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
	static const TCHAR* Names[] = { TEXT("idle"), TEXT("wander"), TEXT("notice"), TEXT("chase"), TEXT("attack"), TEXT("break"), TEXT("stagger"), TEXT("dead"), TEXT("climb") };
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
	if (StrikeList.Num() > 0) { if (UAnimSequence* A = LoadIfThere<UAnimSequence>(P + TEXT("anim_Attack_A"))) { GetsUp = { A, 1.0f, 1.0f }; } }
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
	// For when it falls. It has no collision, so there are no bodies until then.
	GetMesh()->SetPhysicsAsset(HabershamRagdoll::For(GetMesh()->GetSkeletalMeshAsset()));
	if (UHabershamSequenceAnim* A = Anim()) { A->bHoldRoot = true; A->Play(IdleSeq, true); }
	return true;
}

FVector AHabershamZombie::Feet() const { return GetActorLocation() - FVector(0.0, 0.0, HalfHeight); }

void AHabershamZombie::PlaceAt(const FVector& At, double YawDeg)
{
	if (Death >= 0) { Mend(); }
	if (UHabershamSequenceAnim* A = Anim(); A && Mood == EMood::Climb) { A->FoldWeight = 0.0f; }
	Window = WindowIndex = -1;
	bRound = false;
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
	Health = Whole = FullHealth;
	HurtSoFar = LegHurt = 0.0f;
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

void AHabershamZombie::LikeWindows(bool bDoes) { Taste = bDoes ? FMath::FRandRange(400.0, 950.0) : 0.0; }

void AHabershamZombie::SetWay(int32 InWay, bool bInRuns)
{
	Moves = FMath::Clamp(InWay, 0, NumWays - 1);
	bRuns = bInRuns && Moves != Crawler;
	bLeft = FMath::RandBool();
	StartsAt = FMath::FRand();
	LikeWindows(FMath::RandBool());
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
	Health = Whole = InHealth;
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
	bSees = bHears = bTouches = bBoarded = false;
	if (!Prey.bThere) { return; }
	bBoarded = DoorAhead && Gap() < 300.0 && DoorAhead(Feet(), Prey.Feet) >= FirstBoards;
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
			const FVector Off2 = (Feet() - Prey.Feet).GetSafeNormal2D();
			const double Turned = FMath::FindDeltaAngleDegrees(Off2.Rotation().Yaw, Round);
			int32 S = -1;
			if (bRound && Off < 480.0 && FMath::Abs(Turned) > 25.0)
			{
				// Those before it are in its way: round them to where there is room, a third of a turn at a time.
				S = Paths->Nearest(Prey.Feet + Off2.RotateAngleAxis(FMath::Clamp(Turned, -55.0, 55.0), FVector::UpVector) * FMath::Clamp(Off, 125.0, 230.0));
				if (S >= 0 && Paths->Straight(A, S) && Paths->Straight(S, Prey.Spot)) { Way = { Paths->SpotAt(S), Prey.Feet }; }
			}
			else if (bRuns && Off > 320.0 && Prey.Going.SizeSquared2D() > FMath::Square(120.0))
			{
				// To where you will be, not to where you are.
				S = Paths->Nearest(Prey.Feet + Prey.Going * FMath::Min(0.9, Off / (RunSpeed + Prey.Going.Size2D())));
				if (S >= 0 && Paths->Straight(A, S) && Paths->Straight(S, Prey.Spot)) { Way = { Paths->SpotAt(S), Prey.Feet }; }
			}
			else if (Off > 260.0) { S = Beside(Prey.Feet, Side * FMath::Min(1.0, (Off - 200.0) / 350.0), -1); if (S >= 0) { Way = { Paths->SpotAt(S), Prey.Feet }; } }
		}
		else if (A >= 0 && Paths->IsCurrent(*Field) && Field->Has(A))
		{
			if (PickWindow(A)) { Lost = 0.0; WayAt = 0; return; }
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

/** A window close by that is not much farther than the shortest way: some take it, so that they do not all come through one door. */
bool AHabershamZombie::PickWindow(int32 At)
{
	if (Taste <= 0.0 || !InWindow) { return false; }
	TArray<TPair<int32, int32>> Near;
	Paths->HatchesNear(Feet(), 1000.0, Near);
	const double Now = GetWorld()->GetTimeSeconds();
	int32 Best = -1;
	double Least = TNumericLimits<double>::Max();
	for (int32 K = 0; K < Near.Num(); ++K)
	{
		const FZombiePaths::FHatch& H = Paths->AllHatches()[Near[K].Key];
		const int32 From = H.Spot[Near[K].Value], To = H.Spot[1 - Near[K].Value];
		// Only one that brings it nearer to you, from where it is and from before the window, or it would climb in and out again.
		if (!Field->Has(To) || !Field->Has(From)) { continue; }
		const bool bOwn = H.Id == Own && Near[K].Value == OwnSide;
		// The one it chose may be a little round about by now: past a door that has come open it still goes in by its window. By less
		// than 100, or it would come straight back out.
		if (bOwn ? Field->Cost[To] > Field->Cost[From] + 90.0f : Field->Cost[To] > FMath::Min(Field->Cost[At], Field->Cost[From]) - 100.0f) { continue; }
		const double All = FVector::Dist2D(Feet(), Paths->SpotAt(From)) + Paths->HatchCost(Near[K].Key, true) + Field->Cost[To]
			+ 200.0 * (HashCombine(GetUniqueID(), GetTypeHash(H.Id)) % 100) / 100.0;      // not all of them the same one (the fast hash gives windows side by side the same)
		// Up to the one it chose it no longer thinks better of it: it would break the glass and walk off.
		const bool bAtIt = bOwn && FVector::DistSquared2D(Feet(), H.Ends[Near[K].Value]) < FMath::Square(250.0);
		if (All >= Field->Cost[At] + Taste && !bAtIt) { continue; }
		// Of those, one of its own: that the glass is out already makes a window no better, and those that others make for or just
		// came through come last. Otherwise all of them end up in the first one that breaks.
		const double Rank = All + (H.bShut ? 0.0 : FZombiePaths::GlassCost) + TakenCost * Paths->OthersFor(Near[K].Key, this, Now) - (bAtIt ? 1000.0 : bOwn ? 150.0 : 0.0);
		if (Rank < Least && (From == At || Paths->Straight(At, From))) { Least = Rank; Best = K; }
	}
	if (Best < 0) { return false; }
	const FZombiePaths::FHatch& H = Paths->AllHatches()[Near[Best].Key];
	const int32 From = H.Spot[Near[Best].Value], To = H.Spot[1 - Near[Best].Value];
	Paths->MakeFor(Near[Best].Key, this, Now);
	Own = H.Id;
	OwnSide = Near[Best].Value;
	Way.Reset();
	if (From != At && FVector::Dist2D(Feet(), Paths->SpotAt(From)) > 30.0) { Way.Add(Paths->SpotAt(From)); }
	Way.Add(Paths->SpotAt(To));
	Way.Append(Paths->WayIn(*Field, To));
	return true;
}

// ---- through a window

/** What stops it where it is breaking something: a door, planks or glass. */
int32 AHabershamZombie::Blocking() const
{
	if (Window >= 0) { return InWindow ? InWindow(Window, Feet()) : -1; }
	return DoorAhead ? DoorAhead(Feet(), DoorSpot) : -1;
}

/** The next step is over a sill: up to it, whatever is in the window out of the way, then in. One at a time; the others help to break it or wait. */
void AHabershamZombie::AtWindow(int32 Index, int32 FromSide, float Dt, double Speed)
{
	const FZombiePaths::FHatch& H = Paths->AllHatches()[Index];
	const FVector Here = Feet(), To = H.Ends[FromSide] - Here;
	const double Dist = To.Size2D();
	Paths->MakeFor(Index, this, GetWorld()->GetTimeSeconds());
	const bool bMine = Dist < 160.0 && Paths->Hold(Index, this, GetWorld()->GetTimeSeconds());
	const int32 In = InWindow(H.Id, Here);
	StuckFor += Dt;
	const bool bHeld = StuckFor > 0.8 && FVector::Dist2D(Here, StuckAt) < 20.0;
	if (StuckFor > 0.8)
	{
		// It cannot get up to it.
		StuckCount = bHeld && bMine && Dist >= 75.0 ? StuckCount + 1 : 0;
		if (StuckCount > 3) { ++Unstuck; const FVector At = H.Ends[FromSide]; const float Had = Health; PlaceAt(At, Facing); Health = Had; Go(EMood::Chase); return; }
		StuckAt = Here;
		StuckFor = 0.0;
	}
	if (In >= 0 && (Dist < 42.0 || (Dist < 140.0 && bHeld)))
	{
		Door = In;
		Blows = 0;
		Window = H.Id;
		WindowIndex = Index;
		DoorSpot = FVector(H.Mid.X, H.Mid.Y, Here.Z);
		Way.Reset();
		Strike = -1;
		Go(EMood::Break);
		return;
	}
	if (In < 0 && bMine && (Dist < 42.0 || (Dist < 75.0 && bHeld))) { StartClimb(H, FromSide); return; }
	if (!bMine && Dist < 130.0)
	{
		Turn(H.Mid - Here, Dt, 160.0f);
		MakeRoom();
		return;
	}
	Turn(To, Dt, Speed > 100.0 ? 420.0f : 160.0f);
	GetCharacterMovement()->MaxWalkSpeed = Speed * Pace();
	AddMovementInput((To.GetSafeNormal2D() + (bMine ? FVector::ZeroVector : Apart * 0.8)).GetSafeNormal2D(), 1.0f);
}

void AHabershamZombie::StartClimb(const FZombiePaths::FHatch& H, int32 FromSide)
{
	Window = H.Id;
	WindowIndex = Paths ? (int32)(&H - Paths->AllHatches().GetData()) : -1;
	ClimbFrom = Feet();
	ClimbEnd = H.Ends[1 - FromSide];
	const FVector Across = H.Normal * (FromSide == 0 ? -1.0 : 1.0), Aside(-Across.Y, Across.X, 0.0);
	// Through the opening where it stands, but not through the jamb.
	const double Off = FVector::DotProduct(ClimbFrom - H.Mid, Aside), Room = FMath::Max(0.0, H.Half - 32.0);
	Sill = H.Mid + Aside * FMath::Clamp(Off, -Room, Room);
	ClimbFor = Moves == Crawler ? 2.9 : bRuns ? 1.45 : 2.1;
	Way.Reset();
	bAsked = false;
	Strike = -1;
	GetCharacterMovement()->StopMovementImmediately();
	GetCharacterMovement()->DisableMovement();
	Facing = Across.Rotation().Yaw;
	Go(EMood::Climb);
	if (UHabershamSequenceAnim* A = Anim())
	{
		if (Moves == Crawler && Crawls[0]) { A->Play(Crawls[bLeft && Crawls[1] ? 1 : 0], true, 1.8f, 0.3f); }
		else { A->Play(IdleSeq, true, 0.6f, 0.25f); }
	}
}

namespace
{
	/** Values at moments, smoothly from one to the next. */
	template <class T>
	struct TMoment { double Key; T Value; };
	using FKeyV = TMoment<FVector>;
	using FKeyD = TMoment<double>;
	template <class T, size_t N>
	T KeyAt(const TMoment<T> (&Keys)[N], double At)
	{
		for (size_t K = 1; K < N; ++K)
		{
			if (At < Keys[K].Key) { return FMath::Lerp(Keys[K - 1].Value, Keys[K].Value, FMath::SmoothStep(0.0, 1.0, (At - Keys[K - 1].Key) / (Keys[K].Key - Keys[K - 1].Key))); }
		}
		return Keys[N - 1].Value;
	}

	/** One leg over the sill, the body bent low with its hands on it, the other leg after. bOther: the other leg first. */
	TSharedRef<const TArray<FBoneBend>, ESPMode::ThreadSafe> Climbing(double At, bool bOther)
	{
		static const FKeyV Thigh1[] = { { 0.0, FVector(0.10, 0.05, -1) }, { 0.22, FVector(0.18, 0.9, 0.75) }, { 0.35, FVector(0.18, 1, 0.55) }, { 0.45, FVector(0.18, 1, 0.10) }, { 0.62, FVector(0.14, 0.55, -1) }, { 1.0, FVector(0.10, 0.05, -1) } };
		static const FKeyV Calf1[] = { { 0.0, FVector(0.02, -0.10, -1) }, { 0.22, FVector(0.02, -0.35, -1) }, { 0.35, FVector(0.02, 0.9, -0.3) }, { 0.62, FVector(0.02, 0.05, -1) }, { 1.0, FVector(0.02, -0.10, -1) } };
		static const FKeyV Thigh2[] = { { 0.0, FVector(-0.10, 0.05, -1) }, { 0.34, FVector(-0.12, -0.25, -1) }, { 0.52, FVector(-0.30, -0.45, -0.8) }, { 0.62, FVector(-0.44, 0.25, -0.30) }, { 0.72, FVector(-0.45, 0.8, -0.25) }, { 0.88, FVector(-0.14, 0.45, -1) }, { 1.0, FVector(-0.10, 0.05, -1) } };
		static const FKeyV Calf2[] = { { 0.0, FVector(-0.02, -0.10, -1) }, { 0.34, FVector(-0.02, -0.25, -1) }, { 0.52, FVector(-0.05, -1, -0.05) }, { 0.72, FVector(-0.05, -0.75, -0.35) }, { 0.88, FVector(-0.02, -0.2, -1) }, { 1.0, FVector(-0.02, -0.10, -1) } };
		static const FKeyV UpArm[] = { { 0.0, FVector(0.25, 0.2, -1) }, { 0.14, FVector(0.30, 0.85, -0.55) }, { 0.50, FVector(0.32, 0.35, -1) }, { 0.72, FVector(0.45, 0.1, -0.9) }, { 1.0, FVector(0.25, 0.2, -1) } };
		static const FKeyV LowArm[] = { { 0.0, FVector(0.05, 0.3, -1) }, { 0.14, FVector(0.0, 0.9, -0.6) }, { 0.50, FVector(0.0, 0.25, -1) }, { 0.72, FVector(0.1, 0.5, -0.8) }, { 1.0, FVector(0.05, 0.3, -1) } };
		static const FKeyD Stoop[] = { { 0.0, 0.0 }, { 0.2, -34.0 }, { 0.5, -46.0 }, { 0.75, -30.0 }, { 1.0, 0.0 } };
		TSharedRef<TArray<FBoneBend>, ESPMode::ThreadSafe> L = MakeShared<TArray<FBoneBend>, ESPMode::ThreadSafe>();
		auto Put = [&](const TCHAR* Bone, const TCHAR* Child, FVector To)
		{
			FBoneBend E;
			E.Bone = Bone;
			if (Child) { E.Child = Child; }
			E.Turn = To;
			L->Add(E);
		};
		const double S = KeyAt(Stoop, At), M = bOther ? -1.0 : 1.0;
		const FVector Mirror(M, 1, 1);
		Put(TEXT("spine_01"), nullptr, FVector(S * 0.6, 0, 0));
		Put(TEXT("spine_03"), nullptr, FVector(S * 0.4, 0, 0));
		Put(TEXT("neck_01"), nullptr, FVector(-S * 0.9, 0, 0));      // its eyes on you
		Put(TEXT("head"), nullptr, FVector(-S * 0.75, 0, 0));
		const TCHAR *ThighA = bOther ? TEXT("thigh_r") : TEXT("thigh_l"), *CalfA = bOther ? TEXT("calf_r") : TEXT("calf_l"), *FootA = bOther ? TEXT("foot_r") : TEXT("foot_l");
		const TCHAR *ThighB = bOther ? TEXT("thigh_l") : TEXT("thigh_r"), *CalfB = bOther ? TEXT("calf_l") : TEXT("calf_r"), *FootB = bOther ? TEXT("foot_l") : TEXT("foot_r");
		Put(ThighA, CalfA, KeyAt(Thigh1, At) * Mirror);
		Put(CalfA, FootA, KeyAt(Calf1, At) * Mirror);
		Put(ThighB, CalfB, KeyAt(Thigh2, At) * Mirror);
		Put(CalfB, FootB, KeyAt(Calf2, At) * Mirror);
		const FVector U = KeyAt(UpArm, At), D = KeyAt(LowArm, At), Right(-1, 1, 1);
		Put(TEXT("upperarm_l"), TEXT("lowerarm_l"), U);
		Put(TEXT("lowerarm_l"), TEXT("hand_l"), D);
		Put(TEXT("upperarm_r"), TEXT("lowerarm_r"), U * Right);
		Put(TEXT("lowerarm_r"), TEXT("hand_r"), D * Right);
		return L;
	}
}

/** Where it is, 0 before the window to 1 behind it. */
void AHabershamZombie::ClimbTo(double At)
{
	UHabershamSequenceAnim* A = Anim();
	const FVector Across = FRotator(0.0, Facing, 0.0).Vector();
	auto Along = [&](const FVector& P) { return FVector::DotProduct(P - Sill, Across); };
	const double In = Along(ClimbFrom), Out = Along(ClimbEnd), Z0 = ClimbFrom.Z, Z1 = ClimbEnd.Z;
	const FVector SideIn = ClimbFrom - Sill - Across * In, SideOut = ClimbEnd - Sill - Across * Out;
	double X, Z, Lean = 0.0;
	if (Moves == Crawler)
	{
		// On its belly up the wall, over the sill and down again head first.
		const FKeyD Xs[] = { { 0.0, In }, { 0.38, FMath::Max(In, -42.0) }, { 0.60, 0.0 }, { 0.80, FMath::Min(Out, 42.0) }, { 1.0, Out } };
		const FKeyD Zs[] = { { 0.0, Z0 }, { 0.38, FMath::Lerp(Z0, Sill.Z, 0.75) }, { 0.60, Sill.Z + 9.0 }, { 0.80, FMath::Lerp(Z1, Sill.Z, 0.7) }, { 1.0, Z1 } };
		const FKeyD Leans[] = { { 0.0, 0.0 }, { 0.30, 62.0 }, { 0.60, 0.0 }, { 0.78, -52.0 }, { 1.0, 0.0 } };
		X = KeyAt(Xs, At);
		Z = KeyAt(Zs, At);
		Lean = KeyAt(Leans, At);
	}
	else
	{
		// The hips stay a little above the sill; the legs do the rest.
		const double Over = FMath::Max(Sill.Z - 44.0, FMath::Max(Z0, Z1));
		const FKeyD Xs[] = { { 0.0, In }, { 0.24, FMath::Max(In, -44.0) }, { 0.52, -4.0 }, { 0.78, FMath::Min(Out, 34.0) }, { 1.0, Out } };
		const FKeyD Zs[] = { { 0.0, Z0 }, { 0.20, FMath::Lerp(Z0, Over, 0.25) }, { 0.45, Over }, { 0.62, Over }, { 0.86, Z1 }, { 1.0, Z1 } };
		X = KeyAt(Xs, At);
		Z = KeyAt(Zs, At);
		if (A)
		{
			A->Folds = Climbing(At, bLeft);
			A->FoldWeight = (float)FMath::Min(1.0, FMath::Min(At / 0.12, (1.0 - At) / 0.10));
		}
	}
	// Sideways to the middle of the opening and back out to where it is going.
	const double Aside = FMath::Clamp(At < 0.5 ? 1.0 - At / 0.3 : (At - 0.7) / 0.3, 0.0, 1.0);
	FVector P = Sill + Across * X + (At < 0.5 ? SideIn : SideOut) * Aside;
	P.Z = Z;
	const FRotator Turned(Lean, Facing, 0.0);
	SetActorLocationAndRotation(P + Turned.RotateVector(FVector(0, 0, HalfHeight)), Turned, false, nullptr, ETeleportType::TeleportPhysics);
}

void AHabershamZombie::EndClimb()
{
	ClimbTo(1.0);
	if (UHabershamSequenceAnim* A = Anim()) { A->FoldWeight = 0.0f; }
	SetActorLocationAndRotation(ClimbEnd + FVector(0, 0, HalfHeight + 2.0), FRotator(0.0, Facing, 0.0), false, nullptr, ETeleportType::TeleportPhysics);
	GetCharacterMovement()->SetMovementMode(MOVE_Falling);
	if (Paths && Paths->AllHatches().IsValidIndex(WindowIndex)) { Paths->MakeFor(WindowIndex, this, GetWorld()->GetTimeSeconds(), FZombiePaths::UsedFor); }
	Window = WindowIndex = Own = -1;
	AskIn = 0.0;
	++Climbs;
	Go(EMood::Chase);
	if (OnClimb) { OnClimb(); }
	// Shot in the leg on the sill: down it goes now.
	if (Moves != Crawler && Crawls[0] && FallsAhead.Num() > 0 && (HasLost(ShinL) || HasLost(ShinR) || LegHurt > 0.35f * Whole)) { GoDown(); }
}

void AHabershamZombie::PoseClimb(const FZombiePaths::FHatch& H, int32 FromSide, double Through)
{
	bPosed = true;
	PlaceAt(H.Ends[FromSide], 0.0);
	StartClimb(H, FromSide);
	if (UHabershamSequenceAnim* A = Anim()) { A->BendWeight = A->BendTo = 0.0f; A->bClockHeld = true; A->Play(A->Playing(), true, 0.0f, 0.0f, true); }
	ClimbTo(Through);
}

/** Room for the others, on top of the way it goes: not into a hole in the floor. */
FVector AHabershamZombie::RoomFor(const FVector& Dir) const
{
	if (!Paths || Apart.IsNearlyZero(0.05)) { return Apart; }
	return Paths->OverShaft(Feet(), (Dir + Apart * 0.8).GetSafeNormal2D() * 45.0) ? FVector::ZeroVector : Apart;
}

/** Standing: steps aside for the others. */
void AHabershamZombie::MakeRoom()
{
	if (Apart.IsNearlyZero(0.05)) { return; }
	const FVector Off = RoomFor(FVector::ZeroVector);
	GetCharacterMovement()->MaxWalkSpeed = 160.0f;
	AddMovementInput(Off, 1.0f);
}

/** Its arms at you: never the same blow twice running. */
void AHabershamZombie::StrikeOut()
{
	Strike = (FMath::Max(Strike, 0) + FMath::RandRange(1, FMath::Max(1, StrikeList.Num() - 1))) % StrikeList.Num();
	bStruck = false;
	bGrabbed = true;
	Lost = 0.0;
	++Strikes;
	Anim()->Play(StrikeNow().Seq, false, StrikeNow().Rate, 0.15f, true);
	Anim()->At = StrikeNow().From;
	if (Growls.Num() > 0) { Say(Growls[FMath::RandHelper(Growls.Num())], 1.0f, FMath::FRandRange(0.92f, 1.05f)); }
	Go(EMood::Attack);
}

/** Walks along the way. False at its end. */
bool AHabershamZombie::Follow(float Dt, double Speed)
{
	const FVector Here = Feet();
	while (WayAt < Way.Num() && FVector::Dist2D(Way[WayAt], Here) < 14.0) { ++WayAt; }
	if (WayAt >= Way.Num()) { return false; }
	const FVector To = Way[WayAt] - Here;
	FVector Dir = To.GetSafeNormal2D();
	int32 FromSide = 0;
	if (const int32 H = Paths && InWindow ? Paths->HatchTo(Here, Way[WayAt], FromSide) : -1; H >= 0) { AtWindow(H, FromSide, Dt, Speed); return true; }
	Window = WindowIndex = -1;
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
	AddMovementInput((Dir + RoomFor(Dir) * 0.8).GetSafeNormal2D(), 1.0f);

	// Held by something the squares do not know about.
	StuckFor += Dt;
	if (StuckFor > 0.8)
	{
		// At the edge of a boarded opening, a little to one side of it.
		const int32 D = DoorAhead ? DoorAhead(Here, Here + Dir * FMath::Min(130.0, To.Size2D() + 20.0)) : -1;
		if (D >= FirstBoards && FVector::Dist2D(Here, StuckAt) < 20.0) { Door = D; Blows = 0; DoorSpot = Here + Dir * 130.0; Way.Reset(); Strike = -1; Go(EMood::Break); return true; }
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

bool AHabershamZombie::HitBy(const FVector& From, const FVector& Dir, double MaxDist, double Fat, FVector& OutAt, int32& OutLimb) const
{
	OutLimb = -1;
	if (Mood == EMood::Dead) { return false; }
	const USkeletalMeshComponent* M = GetMesh();
	struct FLimb { FName A, B; double Thick; bool bHead; };      // in the order of ELimb
	static const FLimb Limbs[] = { { TEXT("neck_01"), TEXT("head"), 11.0, true }, { TEXT("pelvis"), TEXT("spine_03"), 17.0, false }, { TEXT("spine_03"), TEXT("neck_01"), 18.0, false },
		{ TEXT("upperarm_l"), TEXT("lowerarm_l"), 7.0, false }, { TEXT("lowerarm_l"), TEXT("hand_l"), 6.0, false }, { TEXT("upperarm_r"), TEXT("lowerarm_r"), 7.0, false }, { TEXT("lowerarm_r"), TEXT("hand_r"), 6.0, false },
		{ TEXT("thigh_l"), TEXT("calf_l"), 10.0, false }, { TEXT("calf_l"), TEXT("foot_l"), 8.0, false }, { TEXT("thigh_r"), TEXT("calf_r"), 10.0, false }, { TEXT("calf_r"), TEXT("foot_r"), 8.0, false } };
	const FVector To = From + Dir * MaxDist;
	double Best = MaxDist;
	bool bAny = false;
	for (int32 K = 0; K < NumLimbs; ++K)
	{
		const FLimb& L = Limbs[K];
		if (HasLost(K)) { continue; }
		const FVector A = M->GetSocketLocation(L.A);
		FVector B = M->GetSocketLocation(L.B);
		if (L.bHead) { B += (B - A).GetSafeNormal() * 14.0; }      // the bone is at the base of the skull
		FVector OnRay, OnLimb;
		FMath::SegmentDistToSegmentSafe(From, To, A, B, OnRay, OnLimb);
		if (FVector::DistSquared(OnRay, OnLimb) > FMath::Square(L.Thick + Fat)) { continue; }
		const double D = FMath::Max(0.0, FVector::DotProduct(OnRay - From, Dir) - L.Thick);
		// The head counts when it is hit at all: the neck and shoulders behind it are about as far.
		if (!bAny || D < Best - (OutLimb == Head ? 25.0 : 0.0) || (L.bHead && D < Best + 25.0)) { Best = D; bAny = true; OutLimb = K; OutAt = From + Dir * D; }
	}
	return bAny;
}

const TCHAR* AHabershamZombie::DeathName(int32 D)
{
	static const TCHAR* Names[] = { TEXT("head snaps back"), TEXT("thrown back"), TEXT("spun round"), TEXT("pitches forward"), TEXT("knocked sideways"), TEXT("to its knees"), TEXT("staggers on, then drops"), TEXT("falls"), TEXT("goes limp") };
	return D >= 0 && D < NumDeaths ? Names[D] : TEXT("alive");
}

bool AHabershamZombie::Hurt(const FZombieBlow& In)
{
	if (Mood == EMood::Dead) { return false; }
	FZombieBlow B = In;
	if (B.Dir.IsNearlyZero()) { B.Dir = (GetActorLocation() - B.From).GetSafeNormal(); }
	if (B.At.IsNearlyZero()) { B.At = GetMesh()->GetSocketLocation(TEXT("spine_03")); }
	const bool bHeavy = B.bHeavy, bLeg = B.Limb >= ThighL && B.Limb <= ShinR, bArm = B.Limb >= UpperArmL && B.Limb <= ForearmR;
	const double Dist = FVector::Dist(B.From, GetActorLocation());
	Health -= B.Amount;
	HurtSoFar += B.Amount;
	Unseen = 0.0;
	if (bLeg) { LegHurt += B.Amount; }
	// A limb comes off when it is hit hard: the shotgun close by, the sniper rifle, the axe.
	const bool bTears = (B.How == FZombieBlow::Buckshot && Dist < 650.0 && B.Amount > 36.0f) || B.How == FZombieBlow::Heavy || (B.How == FZombieBlow::Blade && B.Amount > 60.0f);
	if ((bLeg || bArm) && bTears && FMath::FRand() < 0.8f) { Sever(B.Limb, B.Dir, false); }
	// Shot in the leg it is not finished yet, now and then not even by the shot that should have been the last.
	if (bLeg && Mood != EMood::Climb && Moves != Crawler && !bToCrawl && Crawls[0] && FallsAhead.Num() > 0 && (HasLost(B.Limb) || LegHurt > 0.35f * Whole) && (Health > 0.0f || (!B.bBlast && FMath::FRand() < 0.6f)))
	{
		Health = FMath::Max(Health, 0.3f * Whole);
		GoDown();
		return false;
	}
	UHabershamSequenceAnim* A = Anim();
	if (Health <= 0.0f)
	{
		// What killed it decides how it goes down.
		const double Runs = FVector::DotProduct(GetVelocity(), GetActorForwardVector());
		int32 How = Fall;
		if (Moves == Crawler || bToCrawl) { How = Limp; }
		else if (B.How == FZombieBlow::Cart) { How = Thrown; }
		else if (Mood == EMood::Climb) { How = B.Limb == Head ? Snap : B.How == FZombieBlow::Buckshot && Dist < 750.0 ? Thrown : Limp; }      // hangs over the sill, or drops off it
		else if (B.How == FZombieBlow::Club) { How = Knocked; }
		else if (B.How == FZombieBlow::Blade) { How = Kneel; }
		else if (B.How == FZombieBlow::Buckshot && Dist < 750.0) { How = Thrown; }
		else if (B.Limb == Head && (B.How != FZombieBlow::Heavy || FMath::RandBool())) { How = Snap; }
		else if (B.How == FZombieBlow::Heavy) { How = Spun; }
		else if (Runs > 170.0 && FMath::FRand() < 0.8f) { How = Pitch; }
		else
		{
			// Riddled with bullets: anything, but not the same as the one before.
			static int32 Last = -1;
			const int32 Any[] = { Slow, Kneel, Fall, Fall, Spun, Slow };
			do { How = Any[FMath::RandHelper(UE_ARRAY_COUNT(Any))]; } while (How == Last);
			Last = How;
		}
		if (B.Limb == Head && !HasLost(Head))
		{
			const float Off = B.How == FZombieBlow::Heavy ? 1.0f : B.How == FZombieBlow::Buckshot ? (Dist < 750.0 ? 0.9f : 0.2f) : B.How == FZombieBlow::Blade ? 0.6f : B.How == FZombieBlow::Club ? 0.15f : 0.4f;
			if (FMath::FRand() < Off) { Sever(Head, B.Dir, B.How != FZombieBlow::Blade && FMath::FRand() < 0.65f); }
		}
		Die(How, B);
		return true;
	}
	if (bToCrawl || Mood == EMood::Climb) { return false; }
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

void AHabershamZombie::Mend()
{
	USkeletalMeshComponent* M = GetMesh();
	if (IsLimp())
	{
		M->SetSimulatePhysics(false);
		M->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		M->AttachToComponent(GetCapsuleComponent(), FAttachmentTransformRules::KeepRelativeTransform);
		M->SetRelativeLocationAndRotation(FVector(0.0, 0.0, -HalfHeight), FRotator(0.0, -90.0, 0.0));
		M->bNoSkeletonUpdate = false;
	}
	for (UStaticMeshComponent* C : Stumps) { if (C) { C->DestroyComponent(); } }
	Stumps.Empty();
	for (const TCHAR* B : { TEXT("head"), TEXT("upperarm_l"), TEXT("lowerarm_l"), TEXT("upperarm_r"), TEXT("lowerarm_r"), TEXT("calf_l"), TEXT("calf_r") }) { M->UnHideBoneByName(B); }
	Wounds.Empty();
	Gone = 0;
	Death = -1;
	SinceLimp = -1.0;
	bToCrawl = false;
	if (UHabershamSequenceAnim* A = Anim()) { A->FoldWeight = A->HipsWeight = 0.0f; A->SetRate(1.0f); }
	GetCharacterMovement()->SetMovementMode(MOVE_Walking);
	GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
}

void AHabershamZombie::GoDown()
{
	Strike = -1;
	Way.Reset();
	bAsked = false;
	bToCrawl = true;
	++Staggers;
	Go(EMood::Stagger);
	const FFall& F = FallsAhead[0];
	StaggerFor = 1.45;
	if (UHabershamSequenceAnim* A = Anim()) { A->Play(F.Seq, false, F.Rate * 1.25f, 0.15f, true); A->At = F.From; }
	if (Growls.Num() > 0) { Say(Growls[FMath::RandHelper(Growls.Num())], 0.9f, 1.05f); }
}

void AHabershamZombie::Sever(int32 Limb, const FVector& Push, bool bBursts)
{
	struct FCut { FName Bone, On; double Size; uint32 Takes; };
	auto Bits = [](std::initializer_list<int32> L) { uint32 M = 0; for (int32 K : L) { M |= 1u << K; } return M; };
	FCut C;
	switch (Limb)
	{
	case Head: C = { TEXT("head"), TEXT("neck_01"), 1.0, Bits({ Head }) }; break;
	case UpperArmL: C = { TEXT("upperarm_l"), TEXT("clavicle_l"), 1.05, Bits({ UpperArmL, ForearmL }) }; break;
	case ForearmL: C = { TEXT("lowerarm_l"), TEXT("upperarm_l"), 0.85, Bits({ ForearmL }) }; break;
	case UpperArmR: C = { TEXT("upperarm_r"), TEXT("clavicle_r"), 1.05, Bits({ UpperArmR, ForearmR }) }; break;
	case ForearmR: C = { TEXT("lowerarm_r"), TEXT("upperarm_r"), 0.85, Bits({ ForearmR }) }; break;
	case ThighL: case ShinL: C = { TEXT("calf_l"), TEXT("thigh_l"), 1.2, Bits({ ShinL }) }; break;
	case ThighR: case ShinR: C = { TEXT("calf_r"), TEXT("thigh_r"), 1.2, Bits({ ShinR }) }; break;
	default: return;
	}
	USkeletalMeshComponent* M = GetMesh();
	if ((Gone & C.Takes) == C.Takes || M->GetBoneIndex(C.Bone) == INDEX_NONE) { return; }
	Gone |= C.Takes;
	const FTransform Joint = M->GetSocketTransform(C.Bone), On = M->GetSocketTransform(C.On);
	M->HideBoneByName(C.Bone, EPhysBodyOp::PBO_None);
	const FVector At = On.InverseTransformPosition(Joint.GetLocation());
	const FVector Along = Limb == Head ? On.InverseTransformVectorNoScale(Joint.GetUnitAxis(EAxis::X)) : At.GetSafeNormal();
	Stumps.Add(AHabershamPiece::Stump(M, C.On, At - Along * 1.0, Along, C.Size));
	Wounds.Add({ C.On, At, Along, Limb == Head ? 2.6f : 1.8f, 0.0 });
	const FVector Off = On.TransformVectorNoScale(Along);
	if (Marks)
	{
		Marks->Bleed(Joint.GetLocation(), (Push + Off * 0.6).GetSafeNormal(), bBursts ? 34 : 20);
		Marks->Burst(Joint.GetLocation() + Off * (Limb == Head ? 8.0 : 3.0), (Push + Off * 0.5).GetSafeNormal(), bBursts ? 26 : 7, bBursts ? 460.0 : 260.0);
	}
	if (bBursts) { return; }
	FActorSpawnParameters SP;
	SP.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	if (AHabershamPiece* P = GetWorld()->SpawnActor<AHabershamPiece>(AHabershamPiece::StaticClass(), Joint.GetLocation(), FRotator::ZeroRotator, SP))
	{
		const FVector Speed = Push * FMath::FRandRange(140.0, 300.0) + Off * 90.0 + FVector(0, 0, FMath::FRandRange(120.0, 240.0)) + FMath::VRand() * 50.0 + GetVelocity() * 0.5;
		P->Make(M->GetSkeletalMeshAsset(), C.Bone, Joint, Speed, FMath::VRand() * FMath::FRandRange(300.0, 800.0), C.Size, Marks);
		if (OnPiece) { OnPiece(P); } else { P->SetLifeSpan(30.0f); }
	}
}

/** Blood from where something came off: in beats, weaker each time. */
void AHabershamZombie::Bleeding(float Dt)
{
	for (int32 K = Wounds.Num() - 1; K >= 0; --K)
	{
		FWound& W = Wounds[K];
		W.Left -= Dt;
		W.Beat -= Dt;
		if (W.Left <= 0.0f) { Wounds.RemoveAt(K); continue; }
		if (W.Beat > 0.0 || !Marks) { continue; }
		W.Beat = 0.04;
		const double Strong = 0.35 + 0.65 * FMath::Square(FMath::Sin(W.Left * 7.0));
		const FTransform X = GetMesh()->GetSocketTransform(W.Bone);
		Marks->Drip(X.TransformPosition(W.At), X.TransformVectorNoScale(W.Along) * (60.0 + 190.0 * Strong * FMath::Min(1.0f, W.Left)), 2);
	}
}

namespace
{
	TSharedRef<const TArray<FBoneBend>, ESPMode::ThreadSafe> Folded(bool bKneel, float Side)
	{
		TSharedRef<TArray<FBoneBend>, ESPMode::ThreadSafe> L = MakeShared<TArray<FBoneBend>, ESPMode::ThreadSafe>();
		auto Turn = [&](const TCHAR* Bone, FVector By, FVector Swing = FVector::ZeroVector, float Every = 1.1f) { FBoneBend E; E.Bone = Bone; E.Turn = By; E.Swing = Swing; E.Every = Every; L->Add(E); };
		auto Point = [&](const TCHAR* Bone, const TCHAR* Child, FVector To, float Weight, FVector Swing = FVector::ZeroVector) { FBoneBend E; E.Bone = Bone; E.Child = Child; E.Turn = To; E.Weight = Weight; E.Swing = Swing; E.Every = 1.1f; L->Add(E); };
		if (bKneel)
		{
			Turn(TEXT("spine_01"), FVector(-8, 5 * Side, 0));
			Turn(TEXT("spine_03"), FVector(-12, 4 * Side, 0));
			Turn(TEXT("neck_01"), FVector(-24, 9 * Side, 0));
			Turn(TEXT("head"), FVector(-20, 8 * Side, 0));
			Point(TEXT("thigh_l"), TEXT("calf_l"), FVector(0.16, 0.14, -1), 1.0f);
			Point(TEXT("calf_l"), TEXT("foot_l"), FVector(0.05, -1, 0.10), 1.0f);
			Point(TEXT("thigh_r"), TEXT("calf_r"), FVector(-0.16, 0.10, -1), 1.0f);
			Point(TEXT("calf_r"), TEXT("foot_r"), FVector(-0.05, -1, 0.10), 1.0f);
			Point(TEXT("upperarm_l"), TEXT("lowerarm_l"), FVector(0.26, 0.05, -1), 0.95f);
			Point(TEXT("lowerarm_l"), TEXT("hand_l"), FVector(0.05, 0.30, -1), 0.95f);
			Point(TEXT("upperarm_r"), TEXT("lowerarm_r"), FVector(-0.26, 0.05, -1), 0.95f);
			Point(TEXT("lowerarm_r"), TEXT("hand_r"), FVector(-0.05, 0.30, -1), 0.95f);
		}
		else        // hurt to death and still on its feet: swaying, one hand on its chest
		{
			Turn(TEXT("spine_01"), FVector(-16, 6 * Side, 0), FVector(5, 13, 0));
			Turn(TEXT("spine_03"), FVector(-14, 5 * Side, 0), FVector(4, 9, 6));
			Turn(TEXT("neck_01"), FVector(-18, 0, 0), FVector(12, -12, 0));
			Point(TEXT("upperarm_l"), TEXT("lowerarm_l"), FVector(0.45, 0.35, -0.9), 0.9f);
			Point(TEXT("lowerarm_l"), TEXT("hand_l"), FVector(-0.9, 0.45, 0.35), 0.9f);
			Point(TEXT("upperarm_r"), TEXT("lowerarm_r"), FVector(-0.35, 0.05, -1), 0.9f, FVector(0, 0.25, 0));
			Point(TEXT("lowerarm_r"), TEXT("hand_r"), FVector(-0.15, 0.25, -1), 0.9f, FVector(0, 0.3, 0));
		}
		return L;
	}
}

void AHabershamZombie::Die(int32 How, const FZombieBlow& B)
{
	Health = FMath::Min(Health, 0.0f);
	Way.Reset();
	bAsked = bToCrawl = false;
	const double Ran = GetVelocity().Size2D();
	if (Mood == EMood::Climb && How != Snap && How != Thrown) { How = Limp; }
	Window = WindowIndex = -1;
	Go(EMood::Dead);
	Death = How;
	SinceLimp = -1.0;
	bPooled = false;
	BoneWas.Reset();
	BoneSpeed.Reset();
	GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
	Shove = B.Dir.IsNearlyZero() ? -GetActorForwardVector() : B.Dir;
	if (Death == Knocked) { Shove = Shove.RotateAngleAxis(68.0 * B.Side, FVector::UpVector); }
	Shove = Shove.GetSafeNormal2D();
	UHabershamSequenceAnim* A = Anim();
	const bool bFromFront = FVector::DotProduct(Shove, GetActorForwardVector()) < 0.0;
	Spin = Slowing = 0.0;
	Hurled = B.Throw;
	LimpIn = 0.0;
	if (A)
	{
		A->Clock = FMath::FRandRange(0.0, 1.1);
		switch (Death)
		{
		case Spun:
			LimpIn = 0.30;
			Spin = (FVector::DotProduct(B.At - GetActorLocation(), FVector::CrossProduct(FVector::UpVector, Shove)) > 0.0 ? -1.0 : 1.0) * FMath::FRandRange(560.0, 800.0);
			break;
		case Kneel:
			A->Folds = Folded(true, FMath::FRandRange(-1.0f, 1.0f));
			LimpIn = FMath::FRandRange(0.75, 1.25);
			A->SetRate(0.0f);
			break;
		case Slow:
			A->Folds = Folded(false, FMath::FRandRange(-1.0f, 1.0f));
			LimpIn = FMath::FRandRange(1.1, 1.9);
			Slowing = FMath::Clamp(Ran, 45.0, 110.0) * (FMath::RandBool() ? 1.0 : -0.75);      // on, or reeling back
			A->Play(WalkSeq, true, (float)(Slowing / WalkFeet), 0.2f);
			break;
		case Fall:
		{
			const TArray<FFall>& Falls = bFromFront && FallsBack.Num() > 0 ? FallsBack : FallsAhead;
			LimpIn = 2.0;           // or as soon as it is half down
			if (Falls.Num() > 0) { const FFall& F = Falls[FMath::RandHelper(Falls.Num())]; A->Play(F.Seq, false, F.Rate, 0.12f, true); A->At = F.From; }
			break;
		}
		default: break;
		}
	}
	if (Growls.Num() > 0 && !HasLost(Head)) { Say(Growls[FMath::RandHelper(Growls.Num())], 0.9f, 0.8f); }
	if (LimpIn <= 0.0) { GetCharacterMovement()->StopMovementImmediately(); GoLimp(); }
}

/** Until the physics take over: what is left of it on its feet. */
void AHabershamZombie::Dying(float Dt)
{
	if (IsLimp())
	{
		SinceLimp += Dt;
		if (!bPooled && SinceLimp > 0.9 && IsDown())
		{
			bPooled = true;
			if (Marks) { Marks->Pool(Lies(), FMath::FRandRange(60.0, 105.0)); if (HasLost(Head)) { Marks->Pool(GetMesh()->GetSocketLocation(TEXT("neck_01")), FMath::FRandRange(50.0, 80.0)); } }
		}
		return;
	}
	UHabershamSequenceAnim* A = Anim();
	if (!A) { return; }
	// How fast each part is going, so that it goes on like that.
	for (const FName Bone : HabershamRagdoll::Bones())
	{
		const FVector P = GetMesh()->GetSocketLocation(Bone);
		if (const FVector* Was = BoneWas.Find(Bone)) { if (Dt > 0.0f) { BoneSpeed.Add(Bone, (P - *Was) / Dt); } }
		BoneWas.Add(Bone, P);
	}
	UCharacterMovementComponent* C = GetCharacterMovement();
	switch (Death)
	{
	case Spun:
		SetActorRotation(FRotator(0.0, GetActorRotation().Yaw + Spin * Dt, 0.0));
		C->MaxWalkSpeed = 170.0f;
		AddMovementInput(Shove, 1.0f);
		break;
	case Kneel:
		A->FoldWeight = FMath::SmoothStep(0.0f, 1.0f, (float)(InMood / 0.34));
		A->HipsWeight = FMath::Square(FMath::Min(1.0f, (float)(InMood / 0.36)));
		A->HipsAt = 50.0f;
		break;
	case Slow:
	{
		A->FoldWeight = FMath::SmoothStep(0.0f, 1.0f, (float)(InMood / 0.4));
		const double Left = FMath::Clamp((LimpIn - InMood) / 0.6, 0.15, 1.0);
		A->SetRate((float)(Slowing * Left / WalkFeet));
		C->MaxWalkSpeed = (float)FMath::Abs(Slowing * Left);
		AddMovementInput(GetActorForwardVector(), Slowing > 0.0 ? 1.0f : -1.0f);
		break;
	}
	default:
	{
		// It falls the way the animation does, until it is half down.
		if (!A->Playing() || A->IsDone()) { LimpIn = 0.0; break; }
		const float At = A->Time();
		const double Forward = (RootForward(A->Playing(), At) - RootForward(A->Playing(), FMath::Max(0.0f, At - Dt * A->Rate))) / FMath::Max(Dt, 0.001f);
		if (FMath::Abs(Forward) > 5.0)
		{
			C->MaxWalkSpeed = FMath::Min(FMath::Abs(Forward), 200.0);
			AddMovementInput(GetActorForwardVector(), Forward > 0.0 ? 1.0f : -1.0f);
		}
		if (GetMesh()->GetSocketLocation(TEXT("pelvis")).Z - Feet().Z < 62.0 || GetMesh()->GetSocketLocation(TEXT("neck_01")).Z - Feet().Z < 80.0) { LimpIn = 0.0; }
		break;
	}
	}
	if (InMood >= LimpIn && BoneSpeed.Num() > 0) { GoLimp(); }
}

/** From here on it is only weight: each part keeps the speed it had, and the blow adds its own. */
void AHabershamZombie::GoLimp()
{
	SinceLimp = 0.0;
	USkeletalMeshComponent* M = GetMesh();
	const FVector Went = GetCharacterMovement()->Velocity, Floor = Feet(), Ahead = GetActorForwardVector();
	GetCharacterMovement()->DisableMovement();
	if (UHabershamSequenceAnim* A = Anim()) { A->SetRate(0.0f); }
	M->SetCollisionObjectType(ECC_PhysicsBody);
	M->SetCollisionResponseToAllChannels(ECR_Ignore);
	M->SetCollisionResponseToChannel(ECC_WorldStatic, ECR_Block);
	M->SetCollisionEnabled(ECollisionEnabled::PhysicsOnly);
	if (M->Bodies.Num() == 0) { M->RecreatePhysicsState(); }
	M->SetSimulatePhysics(true);
	if (M->Bodies.Num() == 0) { M->SetCollisionEnabled(ECollisionEnabled::NoCollision); return; }
	struct FOff { int32 Limb; const TCHAR* Bone; };
	for (const FOff& O : { FOff{ Head, TEXT("head") }, FOff{ UpperArmL, TEXT("upperarm_l") }, FOff{ ForearmL, TEXT("lowerarm_l") }, FOff{ UpperArmR, TEXT("upperarm_r") }, FOff{ ForearmR, TEXT("lowerarm_r") }, FOff{ ShinL, TEXT("calf_l") }, FOff{ ShinR, TEXT("calf_r") } })
	{
		if (HasLost(O.Limb)) { M->TermBodiesBelow(O.Bone); }
	}
	const FVector Up = FVector::UpVector, Across = FVector::CrossProduct(Up, Shove);
	const double Much = FMath::FRandRange(0.85, 1.2), Lean = FMath::FRandRange(-60.0, 60.0);
	for (const FName Bone : HabershamRagdoll::Bones())
	{
		FBodyInstance* B = M->GetBodyInstance(Bone);
		if (!B || !B->IsValidBodyInstance()) { continue; }
		const FVector* Had = BoneSpeed.Find(Bone);
		FVector V = Had ? *Had : Went;
		const double High = FMath::Clamp((M->GetSocketLocation(Bone).Z - Floor.Z) / 160.0, 0.0, 1.1);       // 1 at the head
		const bool bHead = Bone == TEXT("head"), bChest = Bone == TEXT("spine_03");
		switch (Death)
		{
		case Snap: V = V * 0.35 + (bHead ? Shove * 420.0 + Up * 60.0 : Shove * 95.0 * High + Across * Lean * High); break;
		case Thrown: V = V * 0.2 + (Shove * (150.0 + 330.0 * High) + Up * (170.0 + (High < 0.6 ? 60.0 : 0.0)) + Across * Lean * High) * Much; break;
		case Spun: V += Shove * 60.0 * High; break;
		case Pitch: V = Went * (0.55 + 0.75 * High) + Ahead * 70.0 * High + Across * Lean * High * 0.6 - Up * (bHead || bChest ? 60.0 : 0.0); break;
		case Knocked: V = V * 0.4 + (Shove * (30.0 + 330.0 * High * High) + Up * 45.0 * High) * Much; break;
		case Kneel: V += Ahead * (High > 0.35 ? 95.0 : 10.0) * Much + Across * Lean * 0.5 * High; break;
		case Slow: V += Ahead * (Slowing > 0.0 ? 60.0 : -70.0) * High + Across * Lean * High; break;
		case Limp: V = V * 0.5 + Shove * 90.0 + Up * 40.0; break;
		default: break;
		}
		if (Hurled > 0.0) { V = Shove * Hurled * (0.85 + 0.25 * High) + Up * (60.0 + Hurled * (High < 0.6 ? 0.36 : 0.26)) + Across * Lean * High; }      // a cart: as fast as it went, legs up
		B->SetLinearVelocity(V.GetClampedToMaxSize(900.0), false);
	}
	M->WakeAllRigidBodies();
}

FVector AHabershamZombie::Lies() const { return GetMesh()->GetSocketLocation(TEXT("pelvis")); }

bool AHabershamZombie::IsDown() const
{
	if (Mood != EMood::Dead) { return false; }
	if (InMood > 3.0) { return true; }
	const FVector Hips = Lies(), Top = GetMesh()->GetSocketLocation(TEXT("spine_03"));
	return InMood > 0.3 && FMath::Max(Hips.Z, Top.Z) - FMath::Min(Feet().Z, Hips.Z - 10.0) < 48.0;
}

bool AHabershamZombie::IsAtRest() const
{
	if (Mood != EMood::Dead) { return false; }
	if (!IsLimp() || GetMesh()->Bodies.Num() == 0) { return InMood > 2.9; }
	if (Wounds.Num() > 0 || SinceLimp < 1.8) { return false; }
	return SinceLimp > 4.5 || (GetMesh()->GetPhysicsLinearVelocity(TEXT("pelvis")).Size() < 6.0 && GetMesh()->GetPhysicsLinearVelocity(TEXT("spine_03")).Size() < 8.0);
}

void AHabershamZombie::Freeze()
{
	SetActorTickEnabled(false);
	if (IsLimp())
	{
		// Left lying just as the physics put it.
		GetMesh()->bNoSkeletonUpdate = true;
		GetMesh()->PutAllRigidBodiesToSleep();
		GetMesh()->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	}
	GetCharacterMovement()->DisableMovement();
	GetCharacterMovement()->SetComponentTickEnabled(false);
	SetActorEnableCollision(false);
	GetMesh()->bPauseAnims = true;
	GetMesh()->bNoSkeletonUpdate = true;
}

/** Down through a floor: it lies there a moment, a little the worse for it, and gets up again. */
void AHabershamZombie::Landed(const FHitResult& Hit)
{
	Super::Landed(Hit);
	bInAir = false;
	const double Hard = -GetCharacterMovement()->Velocity.Z;
	if (Hard < 560.0 || Mood == EMood::Dead || bPosed) { return; }
	++TimesFallen;
	Health = FMath::Max(FMath::Min(Health, 0.1f * Whole), Health - 0.15f * Whole * (float)(Hard / 830.0));
	Strike = -1;
	Way.Reset();
	bAsked = false;
	Window = WindowIndex = -1;      // whatever it was breaking is upstairs
	Lost = 0.0;
	GetCharacterMovement()->StopMovementImmediately();
	if (OnThud) { OnThud(this); }
	if (bToCrawl) { return; }
	Go(EMood::Stagger);
	SinceStagger = 0.0;
	UHabershamSequenceAnim* A = Anim();
	if (!A) { return; }
	if (Moves == Crawler || !GetsUp.Seq) { StaggerFor = 0.9; A->SetRate(0.0f); return; }
	const float Rate = FMath::FRandRange(0.85f, 1.1f);
	StaggerFor = (GetUpUntil - GetsUp.From) / Rate;
	A->Play(GetsUp.Seq, false, Rate, 0.08f, true);
	A->At = GetsUp.From;
	if (Growls.Num() > 0) { Say(Growls[FMath::RandHelper(Growls.Num())], 0.9f, 0.9f); }
}

void AHabershamZombie::Think(float Dt)
{
	UHabershamSequenceAnim* A = Anim();
	if (!A) { return; }
	InMood += Dt;
	SinceStagger += Dt;
	// In the air: legs and arms going, until it lands.
	if (Mood != EMood::Dead && !bToCrawl && GetCharacterMovement()->IsFalling() && GetVelocity().Z < -220.0)
	{
		if (!bInAir) { bInAir = true; Strike = -1; if (Moves != Crawler) { A->Play(RunSeq, true, 1.7f, 0.2f); } }
		StuckFor = 0.0;
		return;
	}
	bInAir = false;
	const double Speed = GetVelocity().Size2D();
	A->BendTo = bToCrawl || Mood == EMood::Climb || Mood == EMood::Attack || Mood == EMood::Break || Mood == EMood::Stagger || Mood == EMood::Dead ? 0.0f : 1.0f;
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
		if (bTouches && (bBoarded ? Gap() < GrabReach && !bGrabbed : Gap() < Reach)) { StrikeOut(); break; }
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
			if (const FVector On = (GetActorForwardVector() + Apart).GetSafeNormal2D(); !Paths || !Paths->OverShaft(Feet(), On * 45.0)) { AddMovementInput(On, 1.0f); }
		}
		if (!bStruck) { Turn(Prey.Feet - Feet(), Dt, 200.0f); }
		if (!bStruck && At >= S.HitAt)
		{
			bStruck = true;
			const bool bFacing = FVector::DotProduct((Prey.Feet - Feet()).GetSafeNormal2D(), GetActorForwardVector()) > 0.4;
			if (Prey.bThere && Gap() < (bBoarded ? GrabReach + 12.0 : HitReach) && bFacing && bTouches) { ++Hits; if (OnHit) { OnHit(); } }
		}
		if (At >= S.Until || A->IsDone()) { Go(EMood::Chase); AskIn = 0.0; }
		break;
	}
	case EMood::Stagger:
		if (bToCrawl)
		{
			const float At = A->Time();
			const double Forward = (RootForward(A->Playing(), At) - RootForward(A->Playing(), FMath::Max(0.0f, At - Dt * A->Rate))) / FMath::Max(Dt, 0.001f);
			if (Forward > 5.0) { GetCharacterMovement()->MaxWalkSpeed = FMath::Min(Forward, 200.0); AddMovementInput(GetActorForwardVector(), 1.0f); }
			if (InMood > StaggerFor)
			{
				bToCrawl = false;
				SetWay(Crawler, false);
				RunSpeed = WalksAt();
				A->BendWeight = 0.0f;
				A->Play(Crawls[bLeft && Crawls[1] ? 1 : 0], true, 0.6f, 0.7f, true);
				Go(EMood::Chase);
				AskIn = 0.0;
			}
			break;
		}
		if (InMood > StaggerFor) { Go(EMood::Chase); AskIn = 0.0; }
		break;
	case EMood::Dead:
		Dying(Dt);
		break;
	case EMood::Climb:
		if (Paths && WindowIndex >= 0 && WindowIndex < Paths->AllHatches().Num()) { Paths->Hold(WindowIndex, this, GetWorld()->GetTimeSeconds()); Paths->MakeFor(WindowIndex, this, GetWorld()->GetTimeSeconds()); }
		Lost = 0.0;
		if (InMood >= ClimbFor) { EndClimb(); }
		else { ClimbTo(InMood / ClimbFor); }
		break;
	case EMood::Break:
	{
		Turn(DoorSpot - Feet(), Dt, 300.0f);
		if (Paths && Window >= 0 && Paths->AllHatches().IsValidIndex(WindowIndex)) { Paths->MakeFor(WindowIndex, this, GetWorld()->GetTimeSeconds()); }
		if (Blocking() != Door) { Window = -1; AskIn = 0.0; Go(Field || (Prey.bThere && Unseen < 25.0) ? EMood::Chase : EMood::Idle); break; }
		const FStrike& S = Moves == Crawler ? StrikeNow() : StrikeList[0];
		if (Strike < 0 || A->Playing() != S.Seq || A->Time() >= S.Until)
		{
			// Between the planks at you, every other time.
			if (Door >= FirstBoards && Door < FirstPane && bBoarded && bTouches && !bGrabbed && Gap() < GrabReach) { StrikeOut(); break; }
			Strike = 0;
			bStruck = false;
			A->Play(S.Seq, false, S.Rate, 0.15f, true);
			A->At = S.From;
		}
		else if (!bStruck && A->Time() >= S.HitAt)
		{
			bStruck = true;
			if (Growls.Num() > 0) { Say(Growls[FMath::RandHelper(Growls.Num())], 0.8f); }
			bGrabbed = false;
			if (Door >= FirstPane) { if (OnPane) { OnPane(Door - FirstPane, ++Blows >= PaneBlows); } }
			else if (Door >= FirstBoards) { if (OnBoards) { OnBoards(Door); } }
			else if (++Blows >= DoorBlows && OnDoorBroken) { OnDoorBroken(Door); }
		}
		break;
	}
	}
}

void AHabershamZombie::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	FZombieShapes::Update(GetMesh());     // belly and trousers put right in the poses that need it
	Hear(DeltaSeconds);
	if (bPosed) { return; }
	if (Mood != EMood::Dead) { Look(DeltaSeconds); }
	Think(DeltaSeconds);
	if (Wounds.Num() > 0) { Bleeding(DeltaSeconds); }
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

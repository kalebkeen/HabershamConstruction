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
#include "Sound/SoundBase.h"

namespace
{
	constexpr float HalfHeight = 75.0f;     // as the walker's
	constexpr float WalkFeet = 53.0f;       // how fast the planted foot moves in the animation (cm/s, measured)
	constexpr float RunFeet = 210.0f;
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
	static const TCHAR* Names[] = { TEXT("idle"), TEXT("wander"), TEXT("notice"), TEXT("chase"), TEXT("attack"), TEXT("break") };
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
	// When the hand comes through, and when the rest of the animation is only standing there (seconds, measured).
	auto AddStrike = [this](const FString& Path, float HitAt, float Until, float Rate)
	{
		if (UAnimSequence* A = Load(*Path)) { StrikeList.Add({ A, HitAt, Until, Rate }); }
	};
	AddStrike(P + TEXT("anim_Attack_D"), 0.55f, 1.15f, 0.95f);
	AddStrike(I + TEXT("A_Infected_Attack_Swipe_R"), 1.22f, 2.05f, 1.45f);
	AddStrike(P + TEXT("anim_Attack_B"), 0.95f, 1.55f, 1.1f);
	for (const TCHAR* N : { TEXT("WAV_Zombie_1"), TEXT("WAV_Zombie_2"), TEXT("WAV_Zombie_3") }) { if (USoundBase* S = LoadSound(*(K + N))) { Moans.Add(S); } }
	for (const TCHAR* N : { TEXT("WAV_Attack1"), TEXT("WAV_Attack2"), TEXT("WAV_ZombieAttack") }) { if (USoundBase* S = LoadSound(*(K + N))) { Growls.Add(S); } }
	ScreamSound = LoadSound(*(K + TEXT("WAV_ZombieAttack")));
	Far = NewObject<USoundAttenuation>(this);
	Far->Attenuation.bAttenuate = true;
	Far->Attenuation.bSpatialize = true;
	Far->Attenuation.AttenuationShapeExtents = FVector(150.0);
	Far->Attenuation.FalloffDistance = 3000.0f;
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
	Unseen = 0.0;
	bSees = bHears = false;
	Go(EMood::Idle);
}

void AHabershamZombie::Pose(const FString& What, double At)
{
	bPosed = true;
	UHabershamSequenceAnim* A = Anim();
	if (!A) { return; }
	UAnimSequence* S = What == TEXT("walk") ? WalkSeq : What == TEXT("run") ? RunSeq : What == TEXT("idle") ? IdleSeq : StrikeList[What == TEXT("grab") ? StrikeList.Num() - 1 : 0].Seq;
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
	if (S) { UGameplayStatics::SpawnSoundAttached(S, GetCapsuleComponent(), NAME_None, FVector(0, 0, 80), EAttachLocation::KeepRelativeOffset, true, Volume, Pitch, 0.0f, Far); }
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
	const double Heard = Prey.Speed > 220.0 ? 1800.0 : Prey.Speed > 30.0 ? 700.0 : 250.0;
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

/** Walks along the way. False at its end. */
bool AHabershamZombie::Follow(float Dt, double Speed)
{
	const FVector Here = Feet();
	while (WayAt < Way.Num() && FVector::Dist2D(Way[WayAt], Here) < 14.0) { ++WayAt; }
	if (WayAt >= Way.Num()) { return false; }
	const FVector To = Way[WayAt] - Here;
	const FVector Dir = To.GetSafeNormal2D();
	if (DoorAhead)
	{
		const int32 D = DoorAhead(Here, Here + Dir * FMath::Min(70.0, To.Size2D() + 20.0));
		if (D >= 0) { Door = D; Blows = 0; DoorSpot = Here + Dir * 70.0; Way.Reset(); Strike = -1; Go(EMood::Break); return true; }
	}
	Turn(Dir, Dt, Speed > 100.0 ? 420.0f : 160.0f);
	GetCharacterMovement()->MaxWalkSpeed = Speed;
	AddMovementInput(Dir, 1.0f);

	// Held by something the squares do not know about.
	StuckFor += Dt;
	if (StuckFor > 0.8)
	{
		if (FVector::Dist2D(Here, StuckAt) < 0.8 * Speed * 0.2)
		{
			++Unstuck;
			if (Paths) { Paths->Block(Here, Way[WayAt]); }
			if (++StuckCount > 3 && !GetCharacterMovement()->IsFalling()) { PlaceAt(Way[WayAt], Facing); Go(EMood::Chase); }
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

void AHabershamZombie::Think(float Dt)
{
	UHabershamSequenceAnim* A = Anim();
	if (!A) { return; }
	InMood += Dt;
	const double Speed = GetVelocity().Size2D();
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
		if (Mood == EMood::Wander) { A->Play(WalkSeq, true, FMath::Clamp((float)Speed / WalkFeet, 0.4f, 1.6f), 0.4f); }
		break;
	case EMood::Notice:
		Turn(Prey.Feet - Feet(), Dt, 240.0f);
		FindWay(Dt);
		if (InMood > 1.1) { Unseen = 0.0; Go(EMood::Chase); }
		break;
	case EMood::Chase:
	{
		if (!Prey.bThere) { Way.Reset(); Go(EMood::Idle); break; }
		Unseen = bSees || bHears ? 0.0 : Unseen + Dt;
		if (Unseen > 25.0) { Way.Reset(); Go(EMood::Idle); break; }
		if (Gap() < Reach && bTouches)
		{
			Strike = FMath::RandHelper(StrikeList.Num());
			bStruck = false;
			++Strikes;
			A->Play(StrikeList[Strike].Seq, false, StrikeList[Strike].Rate, 0.15f, true);
			if (Growls.Num() > 0) { Say(Growls[FMath::RandHelper(Growls.Num())], 1.0f, FMath::FRandRange(0.92f, 1.05f)); }
			Go(EMood::Attack);
			break;
		}
		FindWay(Dt);
		if (Mood == EMood::Chase && Follow(Dt, ChaseSpeed) && Mood == EMood::Chase && Speed > 40.0) { A->Play(RunSeq, true, FMath::Clamp((float)Speed / RunFeet, 0.5f, 1.4f), 0.25f); }
		else if (Mood == EMood::Chase && Speed <= 40.0) { A->Play(IdleSeq, true, 1.3f, 0.3f); }
		break;
	}
	case EMood::Attack:
	{
		const FStrike& S = StrikeList[Strike];
		const float At = A->Time();
		// The animation steps forward: the character takes that step, up to arm's length from you.
		const double Forward = (RootForward(S.Seq, At) - RootForward(S.Seq, FMath::Max(0.0f, At - Dt * S.Rate))) / FMath::Max(Dt, 0.001f);
		if (Forward > 5.0 && Gap() > 75.0)
		{
			GetCharacterMovement()->MaxWalkSpeed = FMath::Min(Forward, ChaseSpeed);
			AddMovementInput(GetActorForwardVector(), 1.0f);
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
	case EMood::Break:
	{
		Turn(DoorSpot - Feet(), Dt, 300.0f);
		if (!DoorAhead || DoorAhead(Feet(), DoorSpot) != Door) { AskIn = 0.0; Go(Prey.bThere && Unseen < 25.0 ? EMood::Chase : EMood::Idle); break; }
		const FStrike& S = StrikeList[0];
		if (Strike < 0 || A->Playing() != S.Seq || A->Time() >= S.Until)
		{
			Strike = 0;
			bStruck = false;
			A->Play(S.Seq, false, S.Rate, 0.15f, true);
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
	if (bPosed) { return; }
	Look(DeltaSeconds);
	Think(DeltaSeconds);
	MoanIn -= DeltaSeconds;
	if (MoanIn <= 0.0)
	{
		MoanIn = Mood == EMood::Chase ? FMath::FRandRange(2.5, 5.0) : FMath::FRandRange(5.0, 11.0);
		if (Moans.Num() > 0 && Mood != EMood::Attack && Mood != EMood::Notice) { Say(Moans[FMath::RandHelper(Moans.Num())], Mood == EMood::Chase ? 0.9f : 0.6f, FMath::FRandRange(0.92f, 1.08f)); }
	}
}

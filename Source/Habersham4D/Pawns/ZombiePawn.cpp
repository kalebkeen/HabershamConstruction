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
	DeathBack = Load(*(I + TEXT("A_Infected_Death_Back")));
	DeathAhead = Load(*(I + TEXT("A_Infected_Death_Forward")));
	for (const TCHAR* N : { TEXT("anim_Taking_Damage_B"), TEXT("anim_Taking_Damage_F") }) { if (UAnimSequence* A = Load(*(P + N))) { Flinches.Add(A); } }
	for (const TCHAR* N : { TEXT("anim_Taking_Damage_D"), TEXT("anim_Taking_Damage_E") }) { if (UAnimSequence* A = Load(*(P + N))) { Reels.Add(A); } }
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

void AHabershamZombie::Join(const FZombiePaths::FField* InField, float InSpeed)
{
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
	UAnimSequence* S = What == TEXT("hit") && Reels.Num() > 0 ? Reels[0] : What == TEXT("dead") && DeathBack ? DeathBack : What == TEXT("walk") ? WalkSeq : What == TEXT("run") ? RunSeq : What == TEXT("idle") ? IdleSeq : StrikeList[What == TEXT("grab") ? StrikeList.Num() - 1 : 0].Seq;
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
		if (A >= 0 && Prey.Spot >= 0 && Off < 800.0 && Paths->Straight(A, Prey.Spot)) { Way = { Prey.Feet }; }
		else if (A >= 0 && Paths->IsCurrent(*Field) && Field->Has(A))
		{
			Way = Paths->WayIn(*Field, A);
			if (Way.Num() == 0 && Off < 1e5) { Way = { Prey.Feet }; }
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
	const FVector Dir = To.GetSafeNormal2D();
	if (DoorAhead)
	{
		const int32 D = DoorAhead(Here, Here + Dir * FMath::Min(70.0, To.Size2D() + 20.0));
		if (D >= 0) { Door = D; Blows = 0; DoorSpot = Here + Dir * 70.0; Way.Reset(); Strike = -1; Go(EMood::Break); return true; }
	}
	Turn(Dir, Dt, Speed > 100.0 ? 420.0f : 160.0f);
	GetCharacterMovement()->MaxWalkSpeed = Speed;
	// Round the others, but not off its way: a doorway is only wide enough for one.
	AddMovementInput((Dir + Apart * 0.7).GetSafeNormal2D(), 1.0f);

	// Held by something the squares do not know about.
	StuckFor += Dt;
	if (StuckFor > 0.8)
	{
		if (FVector::Dist2D(Here, StuckAt) < 0.8 * Speed * 0.2 && Apart.IsNearlyZero() && Gap() > 200.0)      // not held by you or another of them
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
		UAnimSequence* S = bFromFront && DeathBack ? DeathBack : DeathAhead ? DeathAhead : DeathBack;
		// The first half second is only standing there.
		if (A && S) { A->Play(S, false, 1.25f, 0.12f, true); A->At = S == DeathBack ? 0.55f : 0.45f; }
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
		if (A) { A->Play(S, false, 1.0f, 0.06f, true); }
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
		if (!Prey.bThere) { Way.Reset(); if (Field) { A->Play(IdleSeq, true, 1.0f, 0.3f); break; } Go(EMood::Idle); break; }
		Lost += Dt;
		Unseen = Field || bSees || bHears ? 0.0 : Unseen + Dt;
		if (Unseen > 25.0) { Way.Reset(); Go(EMood::Idle); break; }
		if (Gap() < Reach && bTouches)
		{
			Strike = FMath::RandHelper(StrikeList.Num());
			bStruck = false;
			Lost = 0.0;
			++Strikes;
			A->Play(StrikeList[Strike].Seq, false, StrikeList[Strike].Rate, 0.15f, true);
			if (Growls.Num() > 0) { Say(Growls[FMath::RandHelper(Growls.Num())], 1.0f, FMath::FRandRange(0.92f, 1.05f)); }
			Go(EMood::Attack);
			break;
		}
		FindWay(Dt);
		if (WayAt >= Way.Num()) { MakeRoom(); }
		if (Mood == EMood::Chase && Follow(Dt, Field && FVector::Dist(Prey.Feet, Feet()) > HurryFrom ? HurrySpeed : RunSpeed) && Mood == EMood::Chase && Speed > 40.0) { A->Play(RunSeq, true, FMath::Clamp((float)Speed / RunFeet, 0.5f, 1.9f), 0.25f); }
		else if (Mood == EMood::Chase && Speed <= 40.0) { A->Play(IdleSeq, true, 1.3f, 0.3f); }
		break;
	}
	case EMood::Attack:
	{
		const FStrike& S = StrikeList[Strike];
		const float At = A->Time();
		// The animation steps forward: the character takes that step, up to arm's length from you.
		const double Forward = (RootForward(S.Seq, At) - RootForward(S.Seq, FMath::Max(0.0f, At - Dt * S.Rate))) / FMath::Max(Dt, 0.001f);
		if (Forward <= 5.0 || Gap() <= 75.0) { MakeRoom(); }
		else
		{
			GetCharacterMovement()->MaxWalkSpeed = FMath::Min(Forward, RunSpeed);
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

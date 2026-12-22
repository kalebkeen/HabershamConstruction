#include "Pawns/Weapons.h"
#include "Habersham4D.h"
#include "Pawns/Bodycam.h"
#include "Pawns/WalkPawn.h"
#include "View/SequenceAnim.h"
#include "Animation/AnimSequence.h"
#include "Camera/CameraComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/PackageName.h"
#include "ProceduralMeshComponent.h"
#include "Sound/SoundBase.h"

namespace
{
	// name, mesh, part, part at, scale, grip, sight, muzzle, gun, one hand, auto, magazine, full, pack, pellets, damage, head, every, reload, spread, kick, aim fov, reach, heavy, sound, ammo
	const FWeaponSpec Specs[] = {
		{ TEXT("knife"), TEXT("SM_knife_001"), nullptr, FVector::ZeroVector, 0.60f, FVector(0, 0, 2), FVector::ZeroVector, FVector::ZeroVector,
			false, true, false, 0, 0, 0, 1, 34.0f, 2.0f, 0.42f, 0.0f, 0.0f, 0.0f, 0.0f, 175.0f, false, nullptr, nullptr },
		{ TEXT("baseball bat"), TEXT("SM_baseball_bat_001"), nullptr, FVector::ZeroVector, 0.75f, FVector(0, 0, -8), FVector::ZeroVector, FVector::ZeroVector,
			false, true, false, 0, 0, 0, 1, 40.0f, 1.5f, 0.75f, 0.0f, 0.0f, 0.0f, 0.0f, 210.0f, true, nullptr, nullptr },
		{ TEXT("axe"), TEXT("SM_axe_001"), nullptr, FVector::ZeroVector, 0.65f, FVector(0, 0, 6), FVector::ZeroVector, FVector::ZeroVector,
			false, true, false, 0, 0, 0, 1, 70.0f, 1.5f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 200.0f, true, nullptr, nullptr },
		{ TEXT("hockey stick"), TEXT("SM_hockey_stick_001"), nullptr, FVector::ZeroVector, 0.85f, FVector(0, 0, -8), FVector::ZeroVector, FVector::ZeroVector,
			false, true, false, 0, 0, 0, 1, 34.0f, 1.5f, 0.7f, 0.0f, 0.0f, 0.0f, 0.0f, 235.0f, true, nullptr, nullptr },
		{ TEXT("revolver"), TEXT("SM_pistol_001"), TEXT("SM_pistol_drum_001"), FVector(20.08, 0, 11.67), 0.52f, FVector(-1.5, 0, -1), FVector(10, 0, 20.5), FVector(51, 0, 15),
			true, true, false, 6, 36, 12, 1, 45.0f, 2.5f, 0.38f, 1.9f, 1.2f, 2.2f, 62.0f, 0.0f, false, TEXT("SW_Revolver"), TEXT("revolver rounds") },
		{ TEXT("shotgun"), TEXT("SM_shotgun_001"), TEXT("SM_shotgun_handguard_001"), FVector(75.71, 0, 14.25), 0.55f, FVector(1, 0, 1), FVector(10, 0, 23.6), FVector(128, 0, 20),
			true, false, false, 6, 30, 8, 9, 14.0f, 1.6f, 0.95f, 2.8f, 3.2f, 4.5f, 66.0f, 0.0f, true, TEXT("SW_Shotgun"), TEXT("shotgun shells") },
		{ TEXT("rifle"), TEXT("SM_rifle_001"), TEXT("SM_rifle_magazine_001"), FVector(46.64, 0, 5.13), 0.55f, FVector(0, 0, 6), FVector(48, 0, 37.0), FVector(119, 0, 25.5),
			true, false, true, 30, 75, 30, 1, 26.0f, 3.0f, 0.11f, 2.2f, 1.5f, 0.9f, 58.0f, 0.0f, false, TEXT("SW_Rifle"), TEXT("rifle rounds") },
		{ TEXT("sniper rifle"), TEXT("SM_sniper_rifle_001"), TEXT("SM_sight_001"), FVector(24.44, 0, 15.26), 0.60f, FVector(-1, 0, 1), FVector(0, 0, 23.0), FVector(128, 0, 10.5),
			true, false, false, 5, 25, 5, 1, 110.0f, 3.0f, 1.35f, 2.6f, 4.0f, 5.0f, 18.0f, 0.0f, true, TEXT("SW_Sniper"), TEXT("sniper rounds") },
	};
	static_assert(UE_ARRAY_COUNT(Specs) == UHabershamWeapons::Num, "one line for each kind");

	// The kit's rifle hold faces +x, unlike its flashlight, which faces +y. Measured in it: the right hand, and the middle of its fist.
	const FTransform HandInHold(FQuat(0.03724, -0.26213, 0.95959, -0.09531), FVector(26.16, 16.91, 125.08));
	const FVector Fist(35.6, 16.8, 123.2);
	const FVector GunAt(37.0, 13.5, -21.0);         // where the fist is, from the eye: ahead, right, up
	const FVector PistolAt(46.0, 12.0, -17.0);
	const FVector MeleeAt(43.0, 17.0, -23.0);
	constexpr float ChangeTime = 0.22f;             // hands down, and again up
	constexpr float FlashTime = 0.045f;

	template <class T>
	T* LoadIfThere(const FString& Package)
	{
		if (!FPackageName::DoesPackageExist(Package)) { return nullptr; }
		return LoadObject<T>(nullptr, *(Package + TEXT(".") + FPackageName::GetShortName(Package)));
	}

	float Ease(float K) { return FMath::SmoothStep(0.0f, 1.0f, K); }

	/** Between key poses at given moments. */
	struct FKeyPose { float At; FVector Move; FRotator Turn; };
	void Between(TConstArrayView<FKeyPose> Keys, float At, FVector& Move, FRotator& Turn)
	{
		int32 K = 0;
		while (K + 2 < Keys.Num() && At > Keys[K + 1].At) { ++K; }
		const float A = Ease(FMath::Clamp((At - Keys[K].At) / (Keys[K + 1].At - Keys[K].At), 0.0f, 1.0f));
		Move = FMath::Lerp(Keys[K].Move, Keys[K + 1].Move, A);
		Turn = FMath::Lerp(Keys[K].Turn, Keys[K + 1].Turn, A);
	}
	constexpr float BlowAt = 0.42f;                 // of the way through a swing
}

const FWeaponSpec& UHabershamWeapons::Spec(int32 Kind) { return Specs[Kind]; }

UHabershamWeapons::UHabershamWeapons()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickGroup = TG_PostPhysics;
	Meshes.SetNum(Num);
	Parts.SetNum(Num);
}

AHabershamWalkPawn* UHabershamWeapons::Walker() const { return Cast<AHabershamWalkPawn>(GetOwner()); }

bool UHabershamWeapons::Load(UHabershamBodycam* InCam)
{
	if (bReady) { return true; }
	Cam = InCam;
	AHabershamWalkPawn* W = Walker();
	if (!Cam || !Cam->HasArms() || !W) { return false; }
	const FString Pack = TEXT("/Game/Weapons_Free/Meshes/"), Anims = TEXT("/Game/FirstPersonHorrorKit/Characters/Animations/"), Ours = TEXT("/Game/Habersham4D/Sounds/");
	for (int32 K = 0; K < Num; ++K)
	{
		Meshes[K] = LoadIfThere<UStaticMesh>(Pack + Specs[K].Mesh);
		if (Specs[K].Part) { Parts[K] = LoadIfThere<UStaticMesh>(Pack + Specs[K].Part); }
		if (!Meshes[K]) { return false; }
	}
	HoldSeq = LoadIfThere<UAnimSequence>(Anims + TEXT("FP_Rifle_Idle"));
	RunSeq = LoadIfThere<UAnimSequence>(Anims + TEXT("FP_Rifle_Run"));
	FireSeq = LoadIfThere<UAnimSequence>(Anims + TEXT("FP_Rifle_Fire"));
	if (!HoldSeq) { return false; }
	for (const TCHAR* N : { TEXT("SW_Revolver"), TEXT("SW_Shotgun"), TEXT("SW_Rifle"), TEXT("SW_Sniper"), TEXT("SW_Revolver2"), TEXT("SW_Shotgun2"), TEXT("SW_Rifle2"), TEXT("SW_Sniper2"), TEXT("SW_Dry"), TEXT("SW_ReloadOut"), TEXT("SW_ReloadIn"), TEXT("SW_Pump"),
		TEXT("SW_Swing"), TEXT("SW_HitBody"), TEXT("SW_HitHard"), TEXT("SW_Take"), TEXT("SW_Fall") })
	{
		if (USoundBase* S = LoadIfThere<USoundBase>(Ours + N)) { Sounds.Add(N, S); }
	}
	auto Make = [&](const TCHAR* Name, USceneComponent* To, FName Socket)
	{
		UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(W, Name);
		C->SetupAttachment(To, Socket);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->SetCastShadow(false);
		C->SetFirstPersonPrimitiveType(EFirstPersonPrimitiveType::FirstPerson);
		C->SetVisibility(false);
		C->RegisterComponent();
		return C;
	};
	Body = Make(TEXT("WeaponBody"), Cam->ArmsMesh(), TEXT("hand_r"));
	Extra = Make(TEXT("WeaponPart"), Body, NAME_None);
	MakeFlash();
	bReady = true;
	Empty();
	return true;
}

/** Two crossed bursts, bright in the middle and gone at the tips. */
void UHabershamWeapons::MakeFlash()
{
	AHabershamWalkPawn* W = Walker();
	Flash = NewObject<UProceduralMeshComponent>(W, TEXT("WeaponFlash"));
	Flash->SetupAttachment(Body);
	Flash->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Flash->SetCastShadow(false);
	Flash->SetFirstPersonPrimitiveType(EFirstPersonPrimitiveType::FirstPerson);
	Flash->RegisterComponent();
	TArray<FVector> V;
	TArray<int32> I;
	TArray<FLinearColor> C;
	auto Star = [&](const FVector& X, const FVector& Y, const FVector& Mid, int32 Tips, double Long, double Short)
	{
		const int32 M = V.Add(Mid);
		C.Add(FLinearColor(1.0f, 0.86f, 0.55f, 1.0f));
		for (int32 K = 0; K <= Tips * 2; ++K)
		{
			const double A = PI * K / Tips, R = K % 2 ? Short : Long * (0.62 + 0.38 * FMath::Abs(FMath::Sin(K * 2.4)));
			V.Add(Mid + (X * FMath::Cos(A) + Y * FMath::Sin(A)) * R);
			C.Add(FLinearColor(1.0f, 0.42f, 0.10f, 0.0f));
			if (K > 0) { I.Append({ M, M + K, M + K + 1 }); }
		}
	};
	Star(FVector::YAxisVector, FVector::ZAxisVector, FVector(2, 0, 0), 7, 15.0, 5.0);
	Star(FVector::XAxisVector * 1.8, FVector::ZAxisVector * 0.6, FVector(10, 0, 0), 3, 17.0, 7.0);
	Star(FVector::XAxisVector * 1.8, FVector::YAxisVector * 0.6, FVector(10, 0, 0), 3, 17.0, 7.0);
	Flash->CreateMeshSection_LinearColor(0, V, I, TArray<FVector>(), TArray<FVector2D>(), C, TArray<FProcMeshTangent>(), false);
	if (UMaterialInterface* M = LoadIfThere<UMaterialInterface>(TEXT("/Game/Habersham4D/Materials/M_Overlay")))
	{
		UMaterialInstanceDynamic* D = UMaterialInstanceDynamic::Create(M, this);
		D->SetScalarParameterValue(TEXT("Brightness"), 60.0f);
		Flash->SetMaterial(0, D);
	}
	Flash->SetVisibility(false);
	FlashLight = NewObject<UPointLightComponent>(W, TEXT("WeaponFlashLight"));
	FlashLight->SetupAttachment(W->Camera);
	FlashLight->SetRelativeLocation(FVector(90.0, 10.0, -5.0));
	FlashLight->SetIntensityUnits(ELightUnits::Candelas);
	FlashLight->SetIntensity(140.0f);
	FlashLight->SetAttenuationRadius(1400.0f);
	FlashLight->SetLightColor(FLinearColor(1.0f, 0.66f, 0.34f));
	FlashLight->SetCastShadows(false);
	FlashLight->SetVisibility(false);
	FlashLight->RegisterComponent();
}

void UHabershamWeapons::Empty()
{
	for (int32 K = 0; K < Num; ++K) { bHave[K] = false; Loaded[K] = Reserve[K] = 0; }
	bHave[Knife] = true;
	Want = None;
	bPosed = false;
	Swing = -1.0f;
	ReloadLeft = Wait = AimK = Bloom = KickLeft = Kicked = 0.0f;
	bAim = false;
	Raised = 1.0f;
	Show(None);
}

void UHabershamWeapons::Give(int32 Kind)
{
	if (!bHave[Kind]) { bHave[Kind] = true; Loaded[Kind] = Specs[Kind].Magazine; }
	Reserve[Kind] = Specs[Kind].Full - Loaded[Kind];
}

void UHabershamWeapons::Say(const TCHAR* Sound, float Volume, float Pitch)
{
	if (const TObjectPtr<USoundBase>* S = Sounds.Find(Sound)) { UGameplayStatics::PlaySound2D(this, *S, Volume, Pitch); }
}

/** Puts it in the hand, out of sight or not. */
void UHabershamWeapons::Show(int32 Kind)
{
	Now = Kind;
	if (!bReady) { return; }
	USkeletalMeshComponent* Arms = Cam->ArmsMesh();
	Cam->SetTorch(Kind == None);
	const bool bOn = Kind != None;
	Body->SetVisibility(bOn);
	Extra->SetVisibility(bOn && Parts[Kind]);
	Flash->SetVisibility(false);
	const bool bOne = bOn && Specs[Kind].bOneHand;
	if (bOne) { Arms->HideBoneByName(TEXT("clavicle_l"), EPhysBodyOp::PBO_None); }
	else { Arms->UnHideBoneByName(TEXT("clavicle_l")); }
	if (!bOn) { Arms->SetRelativeLocationAndRotation(UHabershamBodycam::ArmsAt(), UHabershamBodycam::ArmsTurn()); return; }

	const FWeaponSpec& S = Specs[Kind];
	Body->SetStaticMesh(Meshes[Kind]);
	// Guns point ahead. Knife and clubs stand up out of the fist, leaning forward: the axe with its blade ahead, the stick turned over.
	const FQuat Lean = FRotator(-38.0, -14.0, 0.0).Quaternion();
	FQuat Turn = FQuat::Identity;
	if (Kind == Knife) { Turn = FRotator(-52.0, 0.0, 0.0).Quaternion() * FRotator(0.0, 90.0, 0.0).Quaternion(); }
	else if (Kind == Bat) { Turn = Lean; }
	else if (Kind == Axe) { Turn = Lean * FRotator(0.0, 180.0, 0.0).Quaternion(); }
	else if (Kind == Stick) { Turn = Lean * FRotator(180.0, 0.0, 0.0).Quaternion(); }
	const FTransform InHold(Turn, Fist - Turn.RotateVector(S.Grip * S.Scale), FVector(S.Scale));
	Body->SetRelativeTransform(InHold.GetRelativeTransform(HandInHold));
	if (Parts[Kind]) { Extra->SetStaticMesh(Parts[Kind]); Extra->SetRelativeLocation(S.PartAt); }
	Flash->SetRelativeLocation(S.Muzzle);
	if (UHabershamSequenceAnim* A = Cast<UHabershamSequenceAnim>(Arms->GetAnimInstance())) { A->Play(HoldSeq, true, 1.0f, 0.0f, true); }
	PlaceArms();
}

void UHabershamWeapons::Take(int32 Kind)
{
	if (!bReady || !Has(Kind) || Kind == Want) { return; }
	Want = Kind;
	ReloadLeft = 0.0f;
	Swing = -1.0f;
	Say(TEXT("SW_Take"), 0.35f, 1.1f);
}

void UHabershamWeapons::Next(int32 Step)
{
	int32 K = Want;
	for (int32 N = 0; N <= Num; ++N)
	{
		K += Step;
		if (K >= Num) { K = None; }
		if (K < None) { K = Num - 1; }
		if (Has(K)) { break; }
	}
	Take(K);
}

void UHabershamWeapons::Reload()
{
	if (!bReady || Now == None || Want != Now || !Specs[Now].bGun || ReloadLeft > 0.0f) { return; }
	if (Loaded[Now] >= Specs[Now].Magazine || Reserve[Now] <= 0) { return; }
	ReloadLeft = Specs[Now].ReloadTime;
	bClicked = false;
	Say(TEXT("SW_ReloadOut"), 0.7f);
}

void UHabershamWeapons::Trigger(bool bPressed, bool bDown)
{
	if (!bReady || bPosed) { return; }
	if (Now == None && Want == None)
	{
		if (bPressed) { int32 Best = Knife; for (int32 K = 0; K < Num; ++K) { if (bHave[K] && (!Specs[K].bGun || Loaded[K] + Reserve[K] > 0)) { Best = K; } } Take(Best); }
		return;
	}
	if (Now == None || IsChanging() || Wait > 0.0f) { return; }
	const FWeaponSpec& S = Specs[Now];
	if (!(bPressed || (bDown && S.bAuto))) { return; }
	if (!S.bGun)
	{
		if (Swing >= 0.0f) { return; }
		Swing = 0.0f;
		bLanded = false;
		SwingSide = -SwingSide;
		Wait = S.Every;
		Say(TEXT("SW_Swing"), 0.6f, FMath::FRandRange(0.92f, 1.08f) * (Now == Knife ? 1.3f : 1.0f));
		return;
	}
	if (ReloadLeft > 0.0f) { return; }
	if (Loaded[Now] <= 0)
	{
		if (!bPressed) { return; }
		if (Reserve[Now] > 0) { Reload(); }
		else { Say(TEXT("SW_Dry"), 0.7f); Wait = 0.25f; }
		return;
	}
	Fire();
}

void UHabershamWeapons::Fire()
{
	AHabershamWalkPawn* W = Walker();
	const FWeaponSpec& S = Specs[Now];
	--Loaded[Now];
	Wait = S.Every;
	const double Wide = FMath::Lerp((double)S.Spread + Bloom, S.Pellets > 1 ? S.Spread * 0.7 : 0.05, (double)AimK);
	const FVector From = W->Camera->GetComponentLocation(), Ahead = W->Camera->GetForwardVector();
	TArray<FVector> Dirs;
	for (int32 K = 0; K < S.Pellets; ++K) { Dirs.Add(FMath::VRandCone(Ahead, FMath::DegreesToRadians(Wide))); }
	Bloom = FMath::Min(Bloom + (S.bAuto ? 0.5f : 1.0f), 3.0f);
	Kicked = 1.0f;
	KickLeft += S.Kick * FMath::Lerp(1.0f, 0.7f, AimK);
	FlashLeft = FlashTime;
	Flash->SetRelativeRotation(FRotator(0.0, 0.0, FMath::FRandRange(0.0, 360.0)));
	Flash->SetRelativeScale3D(FVector(FMath::FRandRange(0.8, 1.2) * (S.Pellets > 1 || Now == Sniper ? 1.5 : 1.0)));
	const FString Other = FString(S.Sound) + TEXT("2");
	Say(FMath::RandBool() && Sounds.Contains(*Other) ? *Other : S.Sound, 1.0f, FMath::FRandRange(0.97f, 1.03f));
	if (FireSeq && !S.bOneHand) { if (UHabershamSequenceAnim* A = Cast<UHabershamSequenceAnim>(Cam->ArmsMesh()->GetAnimInstance())) { A->Play(FireSeq, false, S.bAuto ? 2.0f : 1.0f, 0.03f, true); } }
	if (OnShot) { OnShot(Now, From, Dirs); }
}

/** The arms, and with them the weapon, where the moment wants them: at the hip, at the eye, dipping, jumping back or swinging. */
void UHabershamWeapons::PlaceArms()
{
	if (Now == None) 
	{
		Cam->ArmsMesh()->SetRelativeLocationAndRotation(UHabershamBodycam::ArmsAt() + FVector(-6.0, 0.0, -45.0) * (1.0 - Ease(Raised)), UHabershamBodycam::ArmsTurn());
		return;
	}
	const FWeaponSpec& S = Specs[Now];
	FVector At = S.bGun ? (S.bOneHand ? PistolAt : GunAt) : MeleeAt;
	FRotator Turn(0.0, 0.0, 0.0);
	if (S.bGun)
	{
		// Aiming: the sights on the line of sight.
		const FVector Up = (S.Sight - S.Grip) * S.Scale;
		const FVector Sighted(S.bOneHand ? 50.0 : 30.0, 0.0, -Up.Z - 0.4);
		At = FMath::Lerp(At, Sighted, (double)Ease(AimK));
		At += FVector(-4.5, 0.0, 0.8) * Kicked * (S.bAuto ? 0.45 : 1.0);
		Turn.Pitch += Kicked * (S.bOneHand ? 9.0 : S.bAuto ? 1.0 : 4.0) * (1.0 - 0.6 * AimK);
		if (ReloadLeft > 0.0f)
		{
			const float Gone = S.ReloadTime - ReloadLeft;
			const float K = Ease(FMath::Clamp(FMath::Min(Gone, ReloadLeft) / 0.35f, 0.0f, 1.0f));
			At += FVector(-3.0, -2.0, -9.0) * K;
			Turn += FRotator(24.0, -14.0, -22.0) * K;
		}
	}
	FVector Move = FVector::ZeroVector;
	FRotator Arc = FRotator::ZeroRotator;
	if (Swing >= 0.0f)
	{
		if (Now == Knife)
		{
			const FKeyPose Stab[] = { { 0.0f, FVector::ZeroVector, FRotator::ZeroRotator }, { 0.22f, FVector(-12, 4, -2), FRotator(8, 12, 0) },
				{ BlowAt, FVector(14, -8, -8), FRotator(20, -12, 0) }, { 0.55f, FVector(12, -7, -8), FRotator(16, -12, 0) }, { 1.0f, FVector::ZeroVector, FRotator::ZeroRotator } };
			Between(Stab, Swing, Move, Arc);
		}
		else if (SwingSide > 0)     // over the shoulder and down
		{
			const FKeyPose Chop[] = { { 0.0f, FVector::ZeroVector, FRotator::ZeroRotator }, { 0.25f, FVector(-4, 3, 12), FRotator(38, 10, 8) },
				{ BlowAt, FVector(8, -8, 6), FRotator(-12, -14, -6) }, { 0.60f, FVector(4, -12, -8), FRotator(-55, -20, -14) }, { 1.0f, FVector::ZeroVector, FRotator::ZeroRotator } };
			Between(Chop, Swing, Move, Arc);
		}
		else                        // across, right to left
		{
			const FKeyPose Sweep[] = { { 0.0f, FVector::ZeroVector, FRotator::ZeroRotator }, { 0.25f, FVector(-2, 8, 8), FRotator(12, 38, 40) },
				{ BlowAt, FVector(10, -8, 10), FRotator(-16, -16, -62) }, { 0.60f, FVector(2, -18, 4), FRotator(-20, -55, -80) }, { 1.0f, FVector::ZeroVector, FRotator::ZeroRotator } };
			Between(Sweep, Swing, Move, Arc);
		}
	}
	At += FVector(-6.0, 0.0, -38.0) * (1.0 - Ease(Raised));
	// The arm turns about the shoulder in a swing, the gun about the fist otherwise.
	const FVector Shoulder(4.0, 17.0, -8.0);
	FTransform T(FQuat::Identity, At - Fist);
	T *= FTransform(FQuat::Identity, -At) * FTransform(Turn.Quaternion(), At);
	T *= FTransform(FQuat::Identity, -Shoulder) * FTransform(Arc.Quaternion(), Shoulder + Move);
	Cam->ArmsMesh()->SetRelativeTransform(T);
}

void UHabershamWeapons::Pose(int32 Kind, float AimAt, float Moment)
{
	bPosed = true;
	Want = Kind;
	Raised = 1.0f;
	AimK = AimAt;
	if (Kind != None && Specs[Kind].bGun) { Kicked = 0.0f; Flash->SetVisibility(Moment > 0.0f); }
	else { Swing = Moment > 0.0f ? Moment : -1.0f; SwingSide = 1; }
	Show(Kind);
	if (Kind != None && Specs[Kind].bGun) { Flash->SetVisibility(Moment > 0.0f); FlashLight->SetVisibility(Moment > 0.0f); }
	Cam->AimFov = Kind != None && Specs[Kind].bGun ? FMath::Lerp(UHabershamBodycam::StillFov, (double)Specs[Kind].AimFov, (double)AimAt) : 0.0;
	Body->SetVisibility(Kind != None && !IsScoped());
	Cam->ArmsMesh()->SetVisibility(!IsScoped());
	Extra->SetVisibility(Kind != None && Parts[Kind] && !IsScoped());
}

void UHabershamWeapons::TickComponent(float Dt, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(Dt, TickType, ThisTickFunction);
	AHabershamWalkPawn* W = Walker();
	if (!bReady || !W || Dt <= 0.0f) { return; }
	if (!Cam->IsOn())       // flying, driving: nothing in the hands
	{
		if (Body->IsVisible()) { Body->SetVisibility(false); Extra->SetVisibility(false); }
		if (FlashLight->IsVisible()) { FlashLight->SetVisibility(false); Flash->SetVisibility(false); }
		return;
	}
	if (bPosed) { return; }
	const float WaitBefore = Wait;
	Wait = FMath::Max(0.0f, Wait - Dt);
	Kicked = FMath::FInterpTo(Kicked, 0.0f, Dt, 11.0f);
	Bloom = FMath::Max(0.0f, Bloom - Dt * 3.5f);

	// One down, the other up.
	if (Want != Now)
	{
		Raised -= Dt / ChangeTime;
		if (Raised <= 0.0f) { Raised = 0.0f; Show(Want); }
	}
	else { Raised = FMath::Min(1.0f, Raised + Dt / ChangeTime); }

	const FWeaponSpec* S = Now == None ? nullptr : &Specs[Now];
	const double Speed = W->GetVelocity().Size2D();
	const bool bRuns = Speed > 220.0;
	const bool bAiming = bAim && S && S->bGun && ReloadLeft <= 0.0f && !IsChanging() && !bRuns;
	AimK = FMath::Clamp(AimK + (bAiming ? Dt : -Dt) / (Now == Sniper ? 0.28f : 0.18f), 0.0f, 1.0f);
	Cam->AimFov = AimK > 0.0f && S ? FMath::Lerp(Cam->PlainFov(), IsScoped() || Now != Sniper ? (double)S->AimFov : 60.0, (double)Ease(AimK)) : 0.0;

	if (ReloadLeft > 0.0f)
	{
		ReloadLeft -= Dt;
		if (!bClicked && ReloadLeft < 0.55f) { bClicked = true; Say(Now == Shotgun || Now == Sniper ? TEXT("SW_Pump") : TEXT("SW_ReloadIn"), 0.7f); }
		if (ReloadLeft <= 0.0f)
		{
			ReloadLeft = 0.0f;
			const int32 N = FMath::Min(S->Magazine - Loaded[Now], Reserve[Now]);
			Loaded[Now] += N;
			Reserve[Now] -= N;
		}
	}
	// The pump and the bolt between shots.
	if ((Now == Shotgun || Now == Sniper) && ReloadLeft <= 0.0f && Loaded[Now] > 0 && WaitBefore > S->Every - 0.4f && Wait <= S->Every - 0.4f && Wait > 0.0f) { Say(TEXT("SW_Pump"), 0.6f); }
	if (Swing >= 0.0f)
	{
		Swing += Dt / (S ? FMath::Max(S->Every * 0.95f, 0.2f) : 1.0f);
		if (!bLanded && Swing >= BlowAt) { bLanded = true; if (OnBlow) { OnBlow(Now); } }
		if (Swing >= 1.0f) { Swing = -1.0f; }
	}
	if (KickLeft > 0.0f)
	{
		const float Up = FMath::Min(KickLeft, FMath::Max(KickLeft * 18.0f, 4.0f) * Dt);
		KickLeft -= Up;
		W->Look(0.0, FMath::DegreesToRadians(Up));
	}

	FlashLeft = FMath::Max(0.0f, FlashLeft - Dt);
	const bool bFlash = FlashLeft > 0.0f;
	Flash->SetVisibility(bFlash && !IsScoped());
	FlashLight->SetVisibility(bFlash);
	// Behind the scope there is nothing to see of the gun.
	const bool bGunSeen = !IsScoped();
	Body->SetVisibility(Now != None && bGunSeen);
	Extra->SetVisibility(Now != None && Parts[Now] && bGunSeen);
	Cam->ArmsMesh()->SetVisibility(bGunSeen);

	if (Now != None)
	{
		if (UHabershamSequenceAnim* A = Cast<UHabershamSequenceAnim>(Cam->ArmsMesh()->GetAnimInstance()))
		{
			if (A->Playing() != FireSeq || A->IsDone()) { A->Play(bRuns && RunSeq && S->bGun ? RunSeq.Get() : HoldSeq.Get(), true, 1.0f, 0.15f); }
		}
	}
	PlaceArms();
}

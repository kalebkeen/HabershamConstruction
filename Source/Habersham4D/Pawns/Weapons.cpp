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
#include "Camera/PlayerCameraManager.h"
#include "GameFramework/PlayerController.h"
#include "Engine/StaticMesh.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/PackageName.h"
#include "ProceduralMeshComponent.h"
#include "Sound/SoundBase.h"

namespace
{
	// name, mesh, part, part at, scale, grip, sight, muzzle, gun, one hand, auto, magazine, full, pack, pellets, damage, head, every, spread, kick, aim fov, reach, heavy, sound, ammo
	const FWeaponSpec Specs[] = {
		{ TEXT("knife"), TEXT("SM_knife_001"), nullptr, FVector::ZeroVector, 0.60f, FVector(0, 0, 2), FVector::ZeroVector, FVector::ZeroVector,
			false, true, false, 0, 0, 0, 1, 34.0f, 2.0f, 0.42f, 0.0f, 0.0f, 0.0f, 175.0f, false, nullptr, nullptr },
		{ TEXT("baseball bat"), TEXT("SM_baseball_bat_001"), nullptr, FVector::ZeroVector, 0.75f, FVector(0, 0, -8), FVector::ZeroVector, FVector::ZeroVector,
			false, true, false, 0, 0, 0, 1, 40.0f, 1.5f, 0.75f, 0.0f, 0.0f, 0.0f, 210.0f, true, nullptr, nullptr },
		{ TEXT("axe"), TEXT("SM_axe_001"), nullptr, FVector::ZeroVector, 0.65f, FVector(0, 0, 6), FVector::ZeroVector, FVector::ZeroVector,
			false, false, false, 0, 0, 0, 1, 70.0f, 1.5f, 1.0f, 0.0f, 0.0f, 0.0f, 200.0f, true, nullptr, nullptr },
		{ TEXT("hockey stick"), TEXT("SM_hockey_stick_001"), nullptr, FVector::ZeroVector, 0.85f, FVector(0, 0, -8), FVector::ZeroVector, FVector::ZeroVector,
			false, true, false, 0, 0, 0, 1, 34.0f, 1.5f, 0.7f, 0.0f, 0.0f, 0.0f, 235.0f, true, nullptr, nullptr },
		{ TEXT("revolver"), TEXT("SM_pistol_001"), TEXT("SM_pistol_drum_001"), FVector(20.08, 0, 11.67), 0.52f, FVector(-1.5, 0, -1), FVector(10, 0, 20.5), FVector(51, 0, 15),
			true, true, false, 6, 36, 12, 1, 120.0f, 2.5f, 0.20f, 1.2f, 2.4f, 62.0f, 0.0f, false, TEXT("SW_Revolver"), TEXT("revolver rounds") },
		{ TEXT("shotgun"), TEXT("SM_shotgun_001"), TEXT("SM_shotgun_handguard_001"), FVector(68.0, 0, 14.25), 0.55f, FVector(1, 0, 1), FVector(10, 0, 23.6), FVector(128, 0, 20),
			true, false, false, 6, 30, 8, 9, 26.0f, 1.0f, 0.95f, 3.2f, 4.2f, 66.0f, 0.0f, true, TEXT("SW_Shotgun"), TEXT("shotgun shells") },
		{ TEXT("rifle"), TEXT("SM_rifle_001"), TEXT("SM_rifle_magazine_001"), FVector(46.64, 0, 5.13), 0.55f, FVector(0, 0, 6), FVector(48, 0, 37.0), FVector(119, 0, 25.5),
			true, false, true, 30, 75, 30, 1, 40.0f, 4.0f, 0.08f, 1.5f, 0.6f, 58.0f, 0.0f, false, TEXT("SW_Rifle"), TEXT("rifle rounds") },
		{ TEXT("sniper rifle"), TEXT("SM_sniper_rifle_001"), TEXT("SM_sight_001"), FVector(24.44, 0, 15.26), 0.60f, FVector(-1, 0, 1), FVector(0, 0, 23.0), FVector(128, 0, 10.5),
			true, false, false, 5, 25, 5, 1, 190.0f, 3.0f, 1.20f, 4.0f, 5.0f, 18.0f, 0.0f, true, TEXT("SW_Sniper"), TEXT("sniper rounds") },
	};
	static_assert(UE_ARRAY_COUNT(Specs) == UHabershamWeapons::Num, "one line for each kind");

	// Toward Call of Duty: Black Ops (2010). From its published numbers (callofduty.fandom.com: Python, Commando, Stakeout, L96A1): the
	// aim times of all but the revolver, the pump's and the bolt's pace, the rifle's 750 rounds a minute, reload and head x4, which way
	// each one kicks, and where the revolver and the rifle begin to do less. Damage is set by how many shots a zombie took there, for
	// ours have less health. The rest is by feel.
	// aim, change, side from, to, back, bloom, most, loss, moving, quick, quick empty, fall from, to, times, through
	const FGunFeel Feels[] = {
		{ 0.20f, 0.18f, 0.8f, 1.2f, 8.0f, 1.0f, 3.0f, 5.0f, 1.5f, 1.0f, 1.0f, 1000.0f, 3000.0f, 0.5f, 1 },
		{ 0.20f, 0.22f, -0.5f, 0.8f, 6.0f, 0.0f, 0.0f, 5.0f, 0.5f, 1.0f, 1.0f, 700.0f, 1800.0f, 0.25f, 0 },
		{ 0.25f, 0.24f, -0.45f, 0.45f, 9.0f, 0.5f, 2.5f, 4.0f, 2.0f, 2.45f / 2.05f, 3.15f / 2.55f, 3750.0f, 5000.0f, 0.67f, 1 },
		{ 0.40f, 0.30f, -0.8f, 0.8f, 5.0f, 0.0f, 0.0f, 5.0f, 3.0f, 1.0f, 1.0f, 10000.0f, 20000.0f, 1.0f, 2 },
	};
	static_assert(UE_ARRAY_COUNT(Feels) == UHabershamWeapons::Num - UHabershamWeapons::Revolver, "one line for each gun");
	constexpr float KickKept = 0.1f;                // of a kick the view does not come back by
	constexpr float AskedFor = 0.25f;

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
const FGunFeel& UHabershamWeapons::Feel(int32 Kind) { return Feels[Kind - Revolver]; }

float UHabershamWeapons::DamageAt(int32 Kind, double Far)
{
	const FGunFeel& F = Feel(Kind);
	return (float)FMath::GetMappedRangeValueClamped(FVector2D(F.FallFrom, F.FallTo), FVector2D(1.0, F.FallTimes), Far);
}

float UHabershamWeapons::SpreadNow() const
{
	if (Now < Revolver) { return 0.0f; }
	const FWeaponSpec& S = Specs[Now];
	const float Moves = (float)FMath::Clamp(Walker()->GetVelocity().Size2D() / (AHabershamWalkPawn::RunSpeed * 100.0), 0.0, 1.0);
	return FMath::Lerp(S.Spread + Bloom + Feel(Now).MoveSpread * Moves, S.Pellets > 1 ? S.Spread * 0.7f : 0.05f, AimK);
}

void UHabershamWeapons::SightLine(FVector& OutAt, FVector& OutDir) const
{
	const FTransform Eye = Walker()->Camera->GetComponentTransform(), G = Body->GetComponentTransform();
	OutAt = Eye.InverseTransformPosition(G.TransformPosition(Specs[Now].Sight));
	OutDir = Eye.InverseTransformVectorNoScale(G.GetUnitAxis(EAxis::X));
}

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
	// The guns again with their bolt or handle loose, and what goes into them (Scripts/make_weapon_parts.py).
	for (const TCHAR* N : { TEXT("SM_sniper_body"), TEXT("SM_sniper_bolt"), TEXT("SM_rifle_body"), TEXT("SM_rifle_handle"), TEXT("SM_round"), TEXT("SM_shell"), TEXT("SM_cases"), TEXT("SM_loader") })
	{
		if (UStaticMesh* M = LoadIfThere<UStaticMesh>(FString(TEXT("/Game/Weapons_Free/Habersham/")) + N)) { Pieces.Add(N, M); }
	}
	HoldSeq = LoadIfThere<UAnimSequence>(Anims + TEXT("FP_Rifle_Idle"));
	RunSeq = LoadIfThere<UAnimSequence>(Anims + TEXT("FP_Rifle_Run"));
	FireSeq = LoadIfThere<UAnimSequence>(Anims + TEXT("FP_Rifle_Fire"));
	if (!HoldSeq) { return false; }
	for (const TCHAR* N : { TEXT("SW_Revolver"), TEXT("SW_Shotgun"), TEXT("SW_Rifle"), TEXT("SW_Sniper"), TEXT("SW_Revolver2"), TEXT("SW_Shotgun2"), TEXT("SW_Rifle2"), TEXT("SW_Sniper2"), TEXT("SW_Dry"), TEXT("SW_ReloadOut"), TEXT("SW_ReloadIn"), TEXT("SW_Pump"),
		TEXT("SW_Swing"), TEXT("SW_HitBody"), TEXT("SW_HitHard"), TEXT("SW_Take"), TEXT("SW_Fall"), TEXT("SW_Splinter"), TEXT("SW_Blast"), TEXT("SW_Beep"), TEXT("SW_Heave"), TEXT("SW_Chop"), TEXT("SW_Hammer"), TEXT("SW_Plank") })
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
	Body = Make(TEXT("WeaponBody"), Cam->ArmsMesh(), NAME_None);
	Extra = Make(TEXT("WeaponPart"), Body, NAME_None);
	Bolt = Make(TEXT("WeaponBolt"), Body, NAME_None);
	Item = Make(TEXT("WeaponItem"), Body, NAME_None);
	Cases = Make(TEXT("WeaponCases"), Body, NAME_None);
	Cases->SetStaticMesh(Pieces.FindRef(TEXT("SM_cases")));
	for (int32 K = 0; K < 6; ++K) { Ejected.Add(Make(*FString::Printf(TEXT("WeaponEjected%d"), K), W->Camera, NAME_None)); }
	Flying.SetNum(Ejected.Num());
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
	for (int32 K = 0; K < Num; ++K) { bHave[K] = bUnpumped[K] = false; Loaded[K] = Reserve[K] = 0; }
	SideLeft = Owed = OwedSide = 0.0f;
	if (Walker()) { Walker()->bNoRun = false; }
	bHave[Knife] = true;
	Want = None;
	bPosed = false;
	Swing = -1.0f;
	Work = EWork::None;
	bShootNext = false;
	Wait = CycleIn = AimK = Bloom = KickLeft = Kicked = 0.0f;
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
	if (Cam) { Cam->Nudge = FRotator::ZeroRotator; }
	Style = Kind == Axe ? Style : -1;
	Axe0 = AxeWas = AxeFrom = HabershamAxe::Ready();
	SinceBit = -1.0f;
	Drag = Knock = 0.0f;
	bAgain = false;
	Work = EWork::None;
	WorkAt = CycleIn = Free = 0.0f;
	bStop = bShootNext = false;
	Mixed = 1.0f;
	// The wait of the one put away is over; a shot not pumped yet still has to be.
	Wait = Over = Asked = Bloom = 0.0f;
	if (Kind != None && bUnpumped[Kind] && Loaded[Kind] > 0) { CycleIn = 0.12f; }
	if (!bReady) { return; }
	Act = HabershamGunWork::At(Now, EWork::None, 0.0f, false);
	if (UHabershamSequenceAnim* A = Cast<UHabershamSequenceAnim>(Cam->ArmsMesh()->GetAnimInstance())) { A->bFists = Now == Axe; }
	if (Now == None) { if (UHabershamSequenceAnim* A = Cast<UHabershamSequenceAnim>(Cam->ArmsMesh()->GetAnimInstance())) { A->Arms[0].Weight = A->Arms[1].Weight = 0.0f; } }
	Bolt->SetVisibility(false);
	Item->SetVisibility(false);
	Cases->SetVisibility(false);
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
	// With its bolt or handle apart, when there is one.
	UStaticMesh* Whole = Pieces.FindRef(Kind == Sniper ? TEXT("SM_sniper_body") : TEXT("SM_rifle_body"));
	UStaticMesh* Loose = Pieces.FindRef(Kind == Sniper ? TEXT("SM_sniper_bolt") : TEXT("SM_rifle_handle"));
	const bool bApart = (Kind == Sniper || Kind == Rifle) && Whole && Loose;
	Body->SetStaticMesh(bApart ? Whole : Meshes[Kind].Get());
	Bolt->SetStaticMesh(bApart ? Loose : nullptr);
	// Guns point ahead. Knife and clubs stand up out of the fist, leaning forward: the axe with its blade ahead, the stick turned over.
	const FQuat Lean = FRotator(-38.0, -14.0, 0.0).Quaternion();
	FQuat Turn = FQuat::Identity;
	if (Kind == Knife) { Turn = FRotator(-52.0, 0.0, 0.0).Quaternion() * FRotator(0.0, 90.0, 0.0).Quaternion(); }
	else if (Kind == Bat) { Turn = Lean; }
	else if (Kind == Axe) { Turn = Lean * FRotator(0.0, 180.0, 0.0).Quaternion(); }
	else if (Kind == Stick) { Turn = Lean * FRotator(180.0, 0.0, 0.0).Quaternion(); }
	InHold = FTransform(Turn, Fist - Turn.RotateVector(S.Grip * S.Scale), FVector(S.Scale));
	InHand = InHold.GetRelativeTransform(HandInHold);
	Body->SetRelativeTransform(InHold);
	if (Parts[Kind]) { Extra->SetStaticMesh(Parts[Kind]); Extra->SetRelativeLocation(S.PartAt); }
	Flash->SetRelativeLocation(S.Muzzle);
	if (UHabershamSequenceAnim* A = Cast<UHabershamSequenceAnim>(Arms->GetAnimInstance())) { A->Play(HoldSeq, true, 1.0f, 0.0f, true); }
	PlaceArms();
}

void UHabershamWeapons::Take(int32 Kind)
{
	if (!bReady || !Has(Kind) || Kind == Want) { return; }
	Want = Kind;
	Asked = 0.0f;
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
	if (!bReady || Now == None || Want != Now || !Specs[Now].bGun || IsReloading()) { return; }
	if (Loaded[Now] >= Specs[Now].Magazine || Reserve[Now] <= 0) { return; }
	bEmpty = Loaded[Now] == 0;
	bStop = bShootNext = bUnpumped[Now] = false;
	CycleIn = Asked = 0.0f;
	Begin(HabershamGunWork::ByOnes(Now) ? EWork::Open : EWork::Whole);
}

void UHabershamWeapons::Begin(EWork Next)
{
	From = Act;
	Mixed = 0.0f;
	MixTime = Next == EWork::None ? 0.16f : 0.09f;
	Work = Next;
	WorkAt = 0.0f;
	if (Next != EWork::None) { Cam->ArmsMesh()->UnHideBoneByName(TEXT("clavicle_l")); }
}

void UHabershamWeapons::Happen(const FGunEvent& E)
{
	const FWeaponSpec& S = Specs[Now];
	if (E.Do == FGunEvent::Sound) { Say(E.Name, E.Volume, E.Pitch * FMath::FRandRange(0.97f, 1.03f)); }
	else if (E.Do == FGunEvent::Load)
	{
		const int32 N = FMath::Min(Work == EWork::One ? 1 : S.Magazine - Loaded[Now], Reserve[Now]);
		Loaded[Now] += N;
		Reserve[Now] -= N;
	}
	else
	{
		// Out to the right, spinning.
		UStaticMeshComponent* C = Ejected[NextEjected];
		FEjected& F = Flying[NextEjected];
		NextEjected = (NextEjected + 1) % Ejected.Num();
		C->SetStaticMesh(Pieces.FindRef(Now == Shotgun ? TEXT("SM_shell") : TEXT("SM_round")));
		const FTransform G = Body->GetComponentTransform(), Eye = Walker()->Camera->GetComponentTransform();
		F.At = Eye.InverseTransformPosition(G.TransformPosition(Now == Shotgun ? FVector(26, 4, 18) : Now == Sniper ? FVector(20, 4, 14) : FVector(26, 4, 26)));
		F.Speed = FVector(FMath::FRandRange(-45.0, -10.0), FMath::FRandRange(110.0, 170.0), FMath::FRandRange(70.0, 130.0));
		F.Spin = FVector(FMath::FRandRange(-500.0, 500.0), FMath::FRandRange(500.0, 1100.0), FMath::FRandRange(-300.0, 300.0));
		F.Left = 0.7f;
		C->SetRelativeScale3D(FVector(S.Scale) * (Now == Rifle ? FVector(0.55, 0.9, 0.9) : Now == Sniper ? FVector(0.75, 1.0, 1.0) : FVector::OneVector));
		C->SetRelativeLocationAndRotation(F.At, FRotator::ZeroRotator);
	}
}

/** On through the pump, the bolt or the reload; what happens at its moments happens. */
void UHabershamWeapons::DoWork(float Dt)
{
	const FWeaponSpec& S = Specs[Now];
	if (Want != Now) { return; }        // half done, it goes down as it is
	if (bUnpumped[Now] && Loaded[Now] > 0 && Work == EWork::None && CycleIn <= 0.0f) { CycleIn = 0.01f; }     // however it came to be left like that
	if (CycleIn > 0.0f)
	{
		CycleIn -= Dt;
		if (CycleIn <= 0.0f && Work == EWork::None && Loaded[Now] > 0) { Begin(EWork::Cycle); }
	}
	if (Mixed < 1.0f) { Mixed = FMath::Min(1.0f, Mixed + Dt / MixTime); }
	if (Work != EWork::None)
	{
		const float Was = WorkAt, Long = HabershamGunWork::Length(Now, Work, bEmpty);
		WorkAt += Dt * (Work != EWork::Whole ? 1.0f : bEmpty ? Feel(Now).QuickEmpty : Feel(Now).Quick);
		for (const FGunEvent& E : HabershamGunWork::Events(Now, Work, bEmpty)) { if (E.At >= Was && E.At < WorkAt) { Happen(E); } }
		const bool bMore = Loaded[Now] < S.Magazine && Reserve[Now] > 0 && !bStop;
		if (Work == EWork::One && bStop && WorkAt < 0.2f) { Begin(EWork::Close); }
		else if (WorkAt >= Long)
		{
			const float Past = WorkAt - Long;
			switch (Work)
			{
			case EWork::Open: case EWork::One:
				Begin(bMore ? EWork::One : EWork::Close);
				if (Work == EWork::One) { Mixed = FMath::Max(Mixed, 0.5f); }
				break;
			case EWork::Close: Begin(Now == Shotgun && bEmpty && Loaded[Now] > 0 ? EWork::Cycle : EWork::None); bEmpty = false; break;
			default: bUnpumped[Now] = false; Begin(EWork::None); break;
			}
			WorkAt = Work == EWork::None ? 0.0f : FMath::Min(Past, 0.05f);
		}
		if (Work == EWork::None && bShootNext) { bShootNext = false; Mixed = 1.0f; Fire(); }
	}
	Act = FGunAct::Mix(From, HabershamGunWork::At(Now, Work, WorkAt, bEmpty), Mixed);
	Free = FMath::Clamp(Free + (Act.Right.Weight > 0.0f || (S.bOneHand && Work == EWork::Whole && WorkAt < 2.45f) || (Now == Rifle && Work == EWork::Whole && bEmpty && WorkAt > 1.5f) ? Dt : -Dt) / 0.12f, 0.0f, 1.0f);
	if (S.bOneHand && Work == EWork::None && Mixed >= 1.0f && !Cam->ArmsMesh()->IsBoneHiddenByName(TEXT("clavicle_l"))) { Cam->ArmsMesh()->HideBoneByName(TEXT("clavicle_l"), EPhysBodyOp::PBO_None); }
}

void UHabershamWeapons::Assemble()
{
	if (Now == None) { return; }
	const FWeaponSpec& S = Specs[Now];
	USkeletalMeshComponent* Arms = Cam->ArmsMesh();
	// In the right hand, or left hanging where that holds it while the hand is busy.
	FTransform G = InHand * Arms->GetSocketTransform(TEXT("hand_r"), RTS_Component);
	if (Free > 0.0f) { FTransform B; B.Blend(G, InHold, FMath::SmoothStep(0.0f, 1.0f, Free)); G = B; }
	Body->SetRelativeTransform(G);
	if (Now == Axe) { HoldAxe(Arms->GetRelativeTransform()); return; }
	if (!S.bGun) { if (UHabershamSequenceAnim* A = Cast<UHabershamSequenceAnim>(Arms->GetAnimInstance())) { A->Arms[0].Weight = A->Arms[1].Weight = 0.0f; } return; }
	Extra->SetRelativeTransform(Act.Part * FTransform(S.PartAt));
	Bolt->SetRelativeTransform(Act.Bolt);
	const bool bSeen = Body->IsVisible();
	Bolt->SetVisibility(bSeen && Bolt->GetStaticMesh());
	Item->SetVisibility(bSeen && Act.Item != EGunItem::None);
	if (Act.Item != EGunItem::None)
	{
		Item->SetStaticMesh(Pieces.FindRef(Act.Item == EGunItem::Shell ? TEXT("SM_shell") : Act.Item == EGunItem::Round ? TEXT("SM_round") : TEXT("SM_loader")));
		Item->SetRelativeTransform(Act.ItemAt);
	}
	Cases->SetVisibility(bSeen && Act.bCases);
	Cases->SetRelativeTransform(Act.CasesAt);
	if (UHabershamSequenceAnim* A = Cast<UHabershamSequenceAnim>(Arms->GetAnimInstance()))
	{
		// The arms come from your own shoulders, below the picture, however the gun is turned.
		const FTransform InView = Arms->GetRelativeTransform();
		auto Shouldered = [&](FArmReach& R, double Mirror)
		{
			R.Shoulder = InView.InverseTransformPosition(FVector(-8.0, -20.0 * Mirror, -34.0));
			R.Elbow = InView.InverseTransformVectorNoScale(FVector(-0.2, Mirror > 0.0 ? -1.1 : 0.55, Mirror > 0.0 ? -0.7 : -0.9));
		};
		auto Put = [&](FArmReach& R, const FHandAt& H, double Mirror)
		{
			R.Weight = H.Weight;
			if (H.Weight <= 0.0f) { return; }
			// The left hand's bones point along the fingers and out of its back; the right hand's the other way.
			const FVector F = G.TransformVectorNoScale(H.Fingers).GetSafeNormal(), P = (G.TransformVectorNoScale(H.Palm) - F * FVector::DotProduct(G.TransformVectorNoScale(H.Palm), F)).GetSafeNormal();
			R.Turn = FRotationMatrix::MakeFromXY(F * Mirror, P * -Mirror).ToQuat();
			R.At = G.TransformPosition(H.At) - F * 8.5 - P * 3.5;
			Shouldered(R, Mirror);
		};
		Put(A->Arms[0], Act.Left, 1.0);
		Put(A->Arms[1], Act.Right, -1.0);
		if (S.bOneHand && Free > 0.0f)
		{
			FArmReach& R = A->Arms[1];
			R.Weight = Free;
			R.At = HandInHold.GetLocation();
			R.Turn = HandInHold.GetRotation();
			Shouldered(R, -1.0);
		}
	}
}

void UHabershamWeapons::MoveEjected(float Dt)
{
	for (int32 K = 0; K < Flying.Num(); ++K)
	{
		FEjected& F = Flying[K];
		if (F.Left <= 0.0f) { if (Ejected[K]->IsVisible()) { Ejected[K]->SetVisibility(false); } continue; }
		F.Left -= Dt;
		F.Speed.Z -= 700.0 * Dt;
		F.At += F.Speed * Dt;
		Ejected[K]->SetVisibility(true);
		Ejected[K]->SetRelativeLocation(F.At);
		Ejected[K]->AddLocalRotation(FRotator(F.Spin.Y * Dt, F.Spin.Z * Dt, F.Spin.X * Dt));
	}
}

void UHabershamWeapons::Trigger(bool bPressed, bool bDown)
{
	if (!bReady || bPosed) { return; }
	if (Now == None && Want == None)
	{
		if (bPressed) { int32 Best = Knife; for (int32 K = 0; K < Num; ++K) { if (bHave[K] && (!Specs[K].bGun || Loaded[K] + Reserve[K] > 0)) { Best = K; } } Take(Best); }
		return;
	}
	if (Now == Axe && bPressed && Swing >= 0.0f && Wait > 0.0f && Wait < 0.45f) { bAgain = true; }
	if (bPressed && Now >= Revolver && Want == Now && !IsReloading()) { Asked = AskedFor; }
	if (Now == None || IsChanging() || Wait > 0.0f) { return; }
	const FWeaponSpec& S = Specs[Now];
	if (!(bPressed || (bDown && S.bAuto))) { return; }
	if (!S.bGun)
	{
		if (Now == Axe) { SwingAxe(); return; }
		if (Swing >= 0.0f) { return; }
		Swing = 0.0f;
		bLanded = false;
		SwingSide = -SwingSide;
		Wait = S.Every;
		Say(TEXT("SW_Swing"), 0.6f, FMath::FRandRange(0.92f, 1.08f) * (Now == Knife ? 1.3f : 1.0f));
		return;
	}
	if (Work != EWork::None)
	{
		// Loading one at a time, you can stop early and shoot.
		if (bPressed && HabershamGunWork::ByOnes(Now) && IsReloading() && Loaded[Now] > 0) { bStop = bShootNext = true; }
		return;
	}
	if (bUnpumped[Now] && Loaded[Now] > 0) { return; }
	if (Loaded[Now] <= 0)
	{
		if (!bPressed) { return; }
		Asked = 0.0f;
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
	const FGunFeel& F = Feel(Now);
	--Loaded[Now];
	Wait = FMath::Max(0.0f, S.Every - Over);
	Over = Asked = 0.0f;
	bUnpumped[Now] = Now == Shotgun || Now == Sniper;
	CycleIn = Now == Shotgun ? 0.24f : Now == Sniper ? 0.20f : 0.0f;
	const double Wide = SpreadNow();
	const FVector Eye = Cam->Drawn.GetLocation();
	FVector Ahead = Cam->Drawn.GetUnitAxis(EAxis::X);
	// The steps shake the picture and not the camera itself: from the hip it goes to the middle of what you see. Aiming, the sights are on the camera's own line.
	if (const APlayerController* PC = Cast<APlayerController>(W->GetController()); PC && PC->PlayerCameraManager)
	{
		const FVector Seen = PC->PlayerCameraManager->GetCameraRotation().Vector();
		if (FVector::DotProduct(Seen, Ahead) > 0.99) { Ahead = FMath::Lerp(Seen, Ahead, (double)AimK).GetSafeNormal(); }
	}
	TArray<FVector> Dirs;
	for (int32 K = 0; K < S.Pellets; ++K) { Dirs.Add(FMath::VRandCone(Ahead, FMath::DegreesToRadians(Wide))); }
	Bloom = FMath::Min(Bloom + F.BloomStep, F.BloomMost);
	Kicked = 1.0f;
	const float Softer = FMath::Lerp(1.0f, 0.7f, AimK);
	KickLeft += S.Kick * Softer * FMath::FRandRange(0.8f, 1.1f);
	SideLeft += FMath::FRandRange(F.SideFrom, F.SideTo) * Softer;
	BackRate = F.Back;
	FlashLeft = FlashTime;
	Flash->SetRelativeRotation(FRotator(0.0, 0.0, FMath::FRandRange(0.0, 360.0)));
	Flash->SetRelativeScale3D(FVector(FMath::FRandRange(0.8, 1.2) * (S.Pellets > 1 || Now == Sniper ? 1.5 : 1.0)));
	const FString Other = FString(S.Sound) + TEXT("2");
	Say(FMath::RandBool() && Sounds.Contains(*Other) ? *Other : S.Sound, 1.0f, FMath::FRandRange(0.97f, 1.03f));
	if (FireSeq && !S.bOneHand) { if (UHabershamSequenceAnim* A = Cast<UHabershamSequenceAnim>(Cam->ArmsMesh()->GetAnimInstance())) { A->Play(FireSeq, false, S.bAuto ? 2.0f : 1.0f, 0.03f, true); } }
	if (Now == Rifle) { Happen({ 0.0f, FGunEvent::Eject }); }
	if (OnShot) { OnShot(Now, Eye, Dirs); }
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
		At += Act.Move;
		Turn += Act.Turn;
	}
	FVector Move = FVector::ZeroVector;
	FRotator Arc = FRotator::ZeroRotator;
	if (Swing >= 0.0f && Now != Axe)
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
	if (S.bGun && AimK > 0.0f)
	{
		// The hands breathe in the animation. At the eye the arms are moved against it, so that the sights stay where the shot goes.
		FTransform G = InHand * Cam->ArmsMesh()->GetSocketTransform(TEXT("hand_r"), RTS_Component), H = InHold, Still;
		G.RemoveScaling();
		H.RemoveScaling();
		Still.Blend(FTransform::Identity, G.Inverse() * H, Ease(AimK));
		T = Still * T;
	}
	Cam->ArmsMesh()->SetRelativeTransform(T);
}

double UHabershamWeapons::DrawnTo() const
{
	const AHabershamWalkPawn* W = Walker();
	if (!W || Now == None || !Body->GetStaticMesh()) { return 0.0; }
	const FBox B = Body->GetStaticMesh()->GetBoundingBox();
	double Far = 0.0;
	for (int32 K = 0; K < 8; ++K)
	{
		const FVector P(K & 1 ? B.Max.X : B.Min.X, K & 2 ? B.Max.Y : B.Min.Y, K & 4 ? B.Max.Z : B.Min.Z);
		Far = FMath::Max(Far, W->Camera->GetComponentTransform().InverseTransformPosition(Body->GetComponentTransform().TransformPosition(P)).X);
	}
	return Far * Cam->HeldScale();
}

/** A long gun reaches farther than the wall you stand against, which then hides its front and the sights: it is drawn nearer the eye, no smaller to look at. */
void UHabershamWeapons::KeepOffWalls()
{
	const AHabershamWalkPawn* W = Walker();
	double Part = 1.0;
	if (Now >= Revolver && Body->IsVisible() && Body->GetStaticMesh())
	{
		const FVector Eye = W->Camera->GetComponentLocation(), Ahead = W->Camera->GetForwardVector();
		const FBox B = Body->GetStaticMesh()->GetBoundingBox();
		FCollisionObjectQueryParams Hard(ECC_WorldStatic);
		Hard.AddObjectTypesToQuery(ECC_Destructible);      // nailed up planks
		const FCollisionQueryParams Q(TEXT("Gun"), false, W);
		for (int32 K = 0; K < 9; ++K)       // the corners, and the middle of its front
		{
			const FVector P(K & 1 || K == 8 ? B.Max.X : B.Min.X, K == 8 ? B.GetCenter().Y : K & 2 ? B.Max.Y : B.Min.Y, K == 8 ? B.GetCenter().Z : K & 4 ? B.Max.Z : B.Min.Z);
			const FVector To = (Body->GetComponentTransform().TransformPosition(P) - Eye) * UHabershamBodycam::PlainHeld;
			FHitResult H;
			if (FVector::DotProduct(To, Ahead) > 5.0 && GetWorld()->SweepSingleByObjectType(H, Eye, Eye + To, FQuat::Identity, Hard, FCollisionShape::MakeSphere(3.0f), Q)) { Part = FMath::Min(Part, (double)H.Time * 0.95); }
		}
	}
	Cam->SetHeldScale(UHabershamBodycam::PlainHeld * FMath::Max(Part, 0.25));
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
	if (Kind == Axe)       // for the axe: which swing (10 more: into a wall), and seconds into it
	{
		Style = (int32)AimAt % 10;
		AimK = 0.0f;
		const bool bIn = AimAt >= 10.0f && Moment >= HabershamAxe::BlowAt(Style);
		Axe0 = AxeWas = Moment <= 0.0f ? HabershamAxe::Ready() : bIn ? HabershamAxe::Bitten(Style, Moment - HabershamAxe::BlowAt(Style)) : HabershamAxe::At(Style, Moment);
	}
	if (Kind != None && Specs[Kind].bGun) { Flash->SetVisibility(Moment > 0.0f); FlashLight->SetVisibility(Moment > 0.0f); }
	Cam->Steady = Kind >= Revolver ? AimK : 0.0f;
	Cam->AimFov = Kind != None && Specs[Kind].bGun ? FMath::Lerp(UHabershamBodycam::StillFov, (double)Specs[Kind].AimFov, (double)AimAt) : 0.0;
	Body->SetVisibility(Kind != None && !IsScoped());
	Cam->ArmsMesh()->SetVisibility(!IsScoped());
	Extra->SetVisibility(Kind != None && Parts[Kind] && !IsScoped());
	Assemble();
}

void UHabershamWeapons::PoseWork(EWork InWork, float T, bool bInEmpty)
{
	Work = InWork;
	WorkAt = T;
	Act = HabershamGunWork::At(Now, Work, T, bInEmpty);
	Free = Act.Right.Weight > 0.0f || (Specs[Now].bOneHand && Work == EWork::Whole) ? 1.0f : 0.0f;
	Cam->ArmsMesh()->UnHideBoneByName(TEXT("clavicle_l"));
	PlaceArms();
	Assemble();
}

void UHabershamWeapons::TickComponent(float Dt, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(Dt, TickType, ThisTickFunction);
	AHabershamWalkPawn* W = Walker();
	if (!bReady || !W || Dt <= 0.0f) { return; }
	if (!Cam->IsOn())       // flying, driving: nothing in the hands
	{
		W->bNoRun = false;
		AimK = 0.0f;       // or the scope would stay before your eyes at the wheel of a cart
		if (Body->IsVisible()) { Body->SetVisibility(false); Extra->SetVisibility(false); Bolt->SetVisibility(false); Item->SetVisibility(false); Cases->SetVisibility(false); }
		if (FlashLight->IsVisible()) { FlashLight->SetVisibility(false); Flash->SetVisibility(false); }
		return;
	}
	if (bPosed) { if (Now >= Revolver) { PlaceArms(); } Assemble(); KeepOffWalls(); return; }
	Over = Wait > 0.0f && Wait < Dt ? Dt - Wait : 0.0f;
	Wait = FMath::Max(0.0f, Wait - Dt);
	Kicked *= FMath::Exp(-11.0f * Dt);
	Bloom = FMath::Max(0.0f, Bloom - Dt * (Now >= Revolver ? Feel(Now).BloomLoss : 5.0f));
	const float Change = Now >= Revolver ? Feel(Now).ChangeTime : ChangeTime;

	// One down, the other up.
	if (Want != Now || bLower)
	{
		Raised -= Dt / Change;
		if (Raised <= 0.0f) { Raised = 0.0f; if (Want != Now) { Show(Want); } }
	}
	else { Raised = FMath::Min(1.0f, Raised + Dt / Change); }

	const FWeaponSpec* S = Now == None ? nullptr : &Specs[Now];
	const double Speed = W->GetVelocity().Size2D();
	// Aiming ends a run.
	W->bNoRun = bAim && S && S->bGun && !IsReloading() && !IsChanging();
	const bool bRuns = Speed > 220.0;
	const bool bAiming = bAim && S && S->bGun && !IsReloading() && !(Work == EWork::Cycle && Now == Sniper && WorkAt < 0.75f) && !IsChanging() && !bRuns;
	AimK = FMath::Clamp(AimK + (bAiming ? Dt : -Dt) / (Now >= Revolver ? Feel(Now).AimTime : 0.18f), 0.0f, 1.0f);
	Cam->Steady = Now >= Revolver ? (IsScoped() ? 1.0f : 0.75f * Ease(AimK)) : 0.0f;
	Cam->AimFov = AimK > 0.0f && S ? FMath::Lerp(Cam->PlainFov(), IsScoped() || Now != Sniper ? (double)S->AimFov : 60.0, (double)Ease(AimK)) : 0.0;

	if (S && S->bGun) { DoWork(Dt); }
	if (Asked > 0.0f)
	{
		Asked -= Dt;
		if (Now >= Revolver && Work == EWork::None && Wait <= 0.0f && !IsChanging() && !bUnpumped[Now]) { Trigger(true, false); Asked = 0.0f; }
	}
	// Shot empty it is loaded again without being asked.
	if (Now >= Revolver && Loaded[Now] <= 0 && Reserve[Now] > 0 && Work == EWork::None && Kicked < 0.1f && !IsChanging() && !bLower) { Reload(); }
	MoveEjected(Dt);
	if (Now == Axe) { TickAxe(Dt); }
	else if (Swing >= 0.0f)
	{
		Swing += Dt / (S ? FMath::Max(S->Every * 0.95f, 0.2f) : 1.0f);
		if (!bLanded && Swing >= BlowAt) { bLanded = true; if (OnBlow) { OnBlow(Now); } }
		if (Swing >= 1.0f) { Swing = -1.0f; }
	}
	TickKick(Dt);

	const bool bFlash = FlashLeft > 0.0f;       // one picture at least, however slow
	FlashLeft = FMath::Max(0.0f, FlashLeft - Dt);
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
			if (A->Playing() != FireSeq || A->IsDone()) { A->Play(bRuns && RunSeq && S->bGun && Work == EWork::None ? RunSeq.Get() : HoldSeq.Get(), true, 1.0f, 0.15f); }
		}
	}
	PlaceArms();
	Assemble();
	KeepOffWalls();
}

/** The view jumps with a shot and comes back down. What you pull it down by yourself it does not come back by again. */
void UHabershamWeapons::TickKick(float Dt)
{
	AHabershamWalkPawn* W = Walker();
	const float Pulled = (float)FMath::RadiansToDegrees(W->Pitch - LastPitch), Turned = -(float)FMath::RadiansToDegrees(W->Yaw - LastYaw);
	if (Pulled < 0.0f) { Owed = FMath::Max(0.0f, Owed + Pulled); }
	if (Turned * OwedSide < 0.0f) { OwedSide = FMath::Abs(Turned) >= FMath::Abs(OwedSide) ? 0.0f : OwedSide + Turned; }
	const float Jump = 1.0f - FMath::Exp(-25.0f * Dt), Back = 1.0f - FMath::Exp(-BackRate * Dt);
	const float Up = KickLeft * Jump, Side = SideLeft * Jump, Down = Owed * Back, SideBack = OwedSide * Back;
	KickLeft -= Up;
	SideLeft -= Side;
	Owed += Up * (1.0f - KickKept) - Down;
	OwedSide += Side * (1.0f - KickKept) - SideBack;
	if (FMath::Abs(Up - Down) > 1e-4f || FMath::Abs(Side - SideBack) > 1e-4f) { W->Look(-FMath::DegreesToRadians(Side - SideBack), FMath::DegreesToRadians(Up - Down)); }
	LastPitch = W->Pitch;
	LastYaw = W->Yaw;
}

// ---------------------------------------------------------------- the axe

/** From where it is now into the next swing: another than the last, and out of a side swing mostly back the other way. */
void UHabershamWeapons::SwingAxe()
{
	const int32 Last = Style;
	int32 Next = HabershamAxe::FromRight;
	if (Last == HabershamAxe::FromRight) { Next = FMath::FRand() < 0.6f ? HabershamAxe::FromLeft : HabershamAxe::Overhead; }
	else if (Last == HabershamAxe::FromLeft) { Next = FMath::FRand() < 0.5f ? HabershamAxe::Overhead : FMath::FRand() < 0.5f ? HabershamAxe::Slant : HabershamAxe::FromRight; }
	else if (Last >= 0) { Next = FMath::FRand() < 0.6f ? HabershamAxe::FromRight : FMath::FRand() < 0.5f ? HabershamAxe::FromLeft : Last == HabershamAxe::Slant ? HabershamAxe::Overhead : HabershamAxe::Slant; }
	Style = Next;
	AxeFrom = Axe0;
	Swing = 0.0f;
	SinceBit = -1.0f;
	Drag = 0.0f;
	bLanded = bWhooshed = bAgain = false;
	SwingSide = Style == HabershamAxe::FromLeft ? 1 : -1;
	Wait = (float)HabershamAxe::NextAt(Style);
}

void UHabershamWeapons::Met(HabershamAxe::EMet What)
{
	if (Now != Axe || Swing < 0.0f) { return; }
	if (What == HabershamAxe::EMet::Wall)
	{
		SinceBit = 0.0f;
		Knock = 1.0f;
		KnockAt = 0.0f;
		Say(TEXT("SW_Chop"), 1.0f, FMath::FRandRange(0.92f, 1.06f));
	}
	else if (What == HabershamAxe::EMet::Flesh)
	{
		Drag = 0.10f;
		Knock = 0.6f;
		KnockAt = 0.0f;
	}
}

void UHabershamWeapons::TickAxe(float Dt)
{
	AxeWas = Axe0;
	Strides += Dt;
	KnockAt += Dt;
	FRotator Sway = FRotator::ZeroRotator;
	if (Swing < 0.0f)
	{
		// Held ready: it breathes, and swings a little with your steps.
		Axe0 = HabershamAxe::Ready();
		const double Walks = FMath::Clamp(Walker()->GetVelocity().Size2D() / 340.0, 0.0, 1.0);
		const double Step = UE_DOUBLE_TWO_PI * Strides * (Walks > 0.05 ? 1.7 : 0.25);
		Axe0.At += FVector(0.0, FMath::Sin(Step * 0.5) * (0.3 + 2.0 * Walks), FMath::Sin(Step) * (0.35 + 1.2 * Walks));
		if (Walks > 0.8) { Axe0.At += FVector(-4, -3, -3); }
		Axe0 = FAxePose::Mix(AxeWas, Axe0, FMath::Min(1.0, Dt * 12.0));
		if (bAgain) { SwingAxe(); }
	}
	else
	{
		if (SinceBit >= 0.0f)
		{
			SinceBit += Dt;
			Axe0 = HabershamAxe::Bitten(Style, SinceBit);
			if (SinceBit >= HabershamAxe::BittenFor) { Swing = SinceBit = -1.0f; }
		}
		else
		{
			// Through a body it goes slower for a moment.
			Drag = FMath::Max(0.0f, Drag - Dt);
			Swing += Dt * (Drag > 0.0f ? 0.18f : 1.0f);
			const double Blow = HabershamAxe::BlowAt(Style);
			if (!bWhooshed && Swing >= HabershamAxe::LetGoAt(Style) + 0.02) { bWhooshed = true; Say(TEXT("SW_Heave"), 0.8f, FMath::FRandRange(0.92f, 1.08f)); }
			if (!bLanded && Swing >= Blow)
			{
				bLanded = true;
				Swing = (float)Blow;
				if (OnBlow) { OnBlow(Now); }
			}
			Axe0 = SinceBit >= 0.0f ? HabershamAxe::Bitten(Style, 0.0) : FAxePose::Mix(AxeFrom, HabershamAxe::At(Style, Swing), FMath::SmoothStep(0.0, 1.0, FMath::Min(1.0, Swing / 0.26)));
			Sway = HabershamAxe::Sway(Style, Swing);
			if (Swing >= HabershamAxe::Length(Style)) { Swing = -1.0f; }
		}
		if (bAgain && Wait <= 0.0f && bLanded) { SwingAxe(); }
	}
	// The blow comes back up the arms into the view.
	if (Knock > 0.0f)
	{
		const double K = Knock * FMath::Exp(-KnockAt * 11.0);
		if (K < 0.01) { Knock = 0.0f; }
		const double Rings = FMath::Cos(KnockAt * 44.0), To = Style == HabershamAxe::FromRight ? 1.0 : Style == HabershamAxe::FromLeft ? -1.0 : 0.3;
		Sway += FRotator((Style == HabershamAxe::Overhead ? 2.6 : 1.3) * K * Rings, 2.0 * To * K * Rings, 2.4 * To * K * FMath::Sin(KnockAt * 38.0));
	}
	// Eased, so that neither a wall nor the next swing jerks it to another place.
	Cam->Nudge = FMath::RInterpTo(Cam->Nudge, Sway, Dt, 30.0f);
}

/** Both hands on the handle, the arms from your own shoulders. */
void UHabershamWeapons::HoldAxe(const FTransform& InView)
{
	UHabershamSequenceAnim* A = Cast<UHabershamSequenceAnim>(Cam->ArmsMesh()->GetAnimInstance());
	if (!A) { return; }
	const double Size = Specs[Axe].Scale;
	const FVector Down = FVector(-6.0, 0.0, -38.0) * (1.0 - Ease(Raised));
	constexpr double LowHand = 0.0, NextHand = 15.0, TopHand = 58.0;       // up the handle, in the model
	auto Place = [&](const FAxePose& P)
	{
		const FQuat Q = P.Turn();
		return FTransform(Q, P.At + Down - Q.RotateVector(FVector(0, 0, NextHand)) * Size, FVector(Size)).GetRelativeTransform(InView);
	};
	const FTransform G = Place(Axe0);
	const double High = FMath::SmoothStep(-13.0, 8.0, Axe0.At.Z);       // hands over the head: you lean in under them, and the arms stay clear of the lens
	// The arms take their pose one picture later than the axe would.
	Body->SetRelativeTransform(Place(AxeWas));
	for (int32 K = 0; K < 2; ++K)
	{
		const double Mirror = K == 0 ? 1.0 : -1.0;
		FArmReach& R = A->Arms[K];
		// Reaching across, that shoulder comes along too.
		const double Lean = FMath::Max(High, 0.7 * FMath::SmoothStep(4.0, 18.0, Axe0.At.Y * Mirror));
		// Each hand is rolled about the handle to where its arm comes from, and holds it a little aslant when it points away from you.
		const FVector Grip = G.TransformPosition(FVector(0, 0, K == 0 ? LowHand : FMath::Lerp(NextHand, TopHand, Axe0.Slide)));
		const FVector H = G.GetUnitAxis(EAxis::Z), Shoulder = InView.InverseTransformPosition(FVector(-8.0 + 26.0 * Lean, -20.0 * Mirror, -30.0 - 5.0 * Lean) + Down);
		const FVector Arm = (Grip - Shoulder).GetSafeNormal(), Low = InView.InverseTransformVectorNoScale(FVector(0.0, 0.0, -0.6));
		const FVector To = Arm + Low * FMath::Max(0.0, FVector::DotProduct(Arm, H));
		const FVector Out = (To - H * FVector::DotProduct(To, H)).GetSafeNormal();
		const FVector P = FVector::CrossProduct(H, Out) * Mirror;
		const FVector F = (Out + H * 0.85 * FMath::Max(0.0, FVector::DotProduct(Arm, H))).GetSafeNormal();
		R.Turn = FRotationMatrix::MakeFromXY(F * Mirror, P * -Mirror).ToQuat();
		R.At = Grip - F * 8.5 - P * 3.5;
		R.Shoulder = Shoulder;
		R.Elbow = InView.InverseTransformVectorNoScale(FVector(-0.2, -0.75 * Mirror, FMath::Lerp(-0.8, -0.2, FMath::Clamp(Axe0.Head.X, 0.0, 1.0))));
		R.Weight = 1.0f;
	}
}

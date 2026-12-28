// Weapons in zombie mode: the keys, what a shot or a blow hits, and the guns, clubs and ammo lying about. They are on the
// kitchen counters that stand on the current date, on material deliveries, by the golf carts, and a few on the ground near
// where you start; other places every time. The models are the Weapons FREE pack's (ASSET_SOURCES.md): without it there are none.
// Left button fires or swings, right aims, R reloads, E takes, G sets a charge (GameModeBreach.cpp), 1 is the flashlight, 2 to 9 and the wheel are the weapons.
// A gun comes with all the ammo you can carry for it. One in ten zombies leaves ammo or a health kit. Those, and any ammo for a
// gun you have, you take up by walking over them.
#include "Game/Habersham4DGameMode.h"
#include "Habersham4D.h"
#include "Data/HabershamCoords.h"
#include "Game/HabershamPlayerController.h"
#include "Pawns/Bodycam.h"
#include "Pawns/CartPawn.h"
#include "Pawns/WalkPawn.h"
#include "Pawns/Weapons.h"
#include "Pawns/ZombiePawn.h"
#include "Sim/SiteGround.h"
#include "Sim/ZombiePaths.h"
#include "View/BodyPiece.h"
#include "View/ElementsActor.h"
#include "View/HitMarks.h"
#include "View/SequenceAnim.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Camera/CameraComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Dom/JsonObject.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "InputCoreTypes.h"
#include "Materials/MaterialInterface.h"

namespace
{
	constexpr double TakeReach = 240.0;       // cm from the eye
	constexpr int32 MaxBodies = 6;            // twice that in a round
	constexpr int32 MaxPieces = 12;
	constexpr double WalkReach = 61.0;        // 2 ft: taken up by walking over it
	constexpr float KitHealth = 40.0f;

	/** Something to find: mostly ammo. */
	void PickKind(int32& Kind, bool& bAmmo)
	{
		struct FChance { int32 Kind; bool bAmmo; int32 Of; };
		static const FChance Chances[] = { { UHabershamWeapons::Revolver, true, 22 }, { UHabershamWeapons::Shotgun, true, 18 }, { UHabershamWeapons::Rifle, true, 16 }, { UHabershamWeapons::Sniper, true, 8 }, { UHabershamWeapons::Revolver, false, 8 },
			{ UHabershamWeapons::Shotgun, false, 8 }, { UHabershamWeapons::Rifle, false, 6 }, { UHabershamWeapons::Sniper, false, 4 }, { UHabershamWeapons::Bat, false, 4 }, { UHabershamWeapons::Axe, false, 3 }, { UHabershamWeapons::Stick, false, 3 } };
		int32 Left = FMath::RandHelper(100);
		for (const FChance& C : Chances)
		{
			Kind = C.Kind;
			bAmmo = C.bAmmo;
			Left -= C.Of;
			if (Left < 0) { return; }
		}
	}
}

void AHabersham4DGameMode::DropSomething(const FVector& At)
{
	int32 Kind = 0;
	bool bAmmo = false;
	PickKind(Kind, bAmmo);
	AddPickup(Kind, bAmmo, At);
}

/** One in ten leaves something: a health kit, or ammo for a gun you carry. */
bool AHabersham4DGameMode::DropFrom(const FVector& At)
{
	if (!Arsenal || !Arsenal->IsLoaded() || FMath::FRand() >= DropShare(Game.Number)) { return false; }
	TArray<int32> Guns;
	for (int32 K = UHabershamWeapons::Revolver; K < UHabershamWeapons::Num; ++K) { if (Arsenal->Has(K)) { Guns.Add(K); } }
	const bool bHealth = Guns.Num() == 0 || FMath::RandBool();
	AddPickup(bHealth ? HealthKind : Guns[FMath::RandHelper(Guns.Num())], !bHealth, At);
	return true;
}

/** Zombie mode went on: the weapons come out, with only a knife. */
void AHabersham4DGameMode::SetupWeapons()
{
	if (!Arsenal)
	{
		Arsenal = NewObject<UHabershamWeapons>(Walker, TEXT("Weapons"));
		Arsenal->RegisterComponent();
		Arsenal->OnShot = [this](int32 Kind, const FVector& From, const TArray<FVector>& Dirs) { WeaponShot(Kind, From, Dirs); };
		Arsenal->OnBlow = [this](int32 Kind) { WeaponBlow(Kind); };
	}
	ZombieKills = 0;
	HitShown = 0.0f;
	bFireHeld = false;
	if (!Arsenal->Load(Bodycam))
	{
		UE_LOG(LogHabersham, Log, TEXT("No weapons: the weapons pack or the bodycam kit is not installed"));
		return;
	}
	Arsenal->Empty();
	Arsenal->Give(UHabershamWeapons::Axe);      // to break through with
	Charges = 3;
	Planks = PlanksAtFirst;
	if (!HitMarks) { HitMarks = GetWorld()->SpawnActor<AHabershamHitMarks>(); HitMarks->DrawnZ = [this](const FVector& W) { return DrawnZ(W); }; }
	HitMarks->Clear();
	PickupT = TNumericLimits<double>::Lowest();
	SeedPickups();
}

void AHabersham4DGameMode::ClearWeapons()
{
	if (Arsenal && Arsenal->IsLoaded()) { Arsenal->Empty(); }
	if (HitMarks) { HitMarks->Clear(); }
	for (AHabershamZombie* Z : Corpses) { if (Z) { Z->Destroy(); } }
	Corpses.Empty();
	for (AHabershamPiece* P : Pieces) { if (P) { P->Destroy(); } }
	Pieces.Empty();
	ClearPickups();
	PickupT = TNumericLimits<double>::Lowest();
}

void AHabersham4DGameMode::ClearPickups()
{
	for (FPickup& P : Pickups) { P.Boxes.Empty(); HidePickup(P); }
	Pickups.Empty();
	PickupAimed = -1;
	if (AmmoBoxes) { AmmoBoxes->ClearInstances(); }
	if (Glint) { Glint->SetVisibility(false); }
}

void AHabersham4DGameMode::HidePickup(FPickup& P)
{
	for (const TWeakObjectPtr<UStaticMeshComponent>& C : P.Meshes) { if (C.IsValid()) { C->DestroyComponent(); } }
	P.Meshes.Empty();
	for (const int32 B : P.Boxes) { if (AmmoBoxes) { AmmoBoxes->UpdateInstanceTransform(B, FTransform(FQuat::Identity, P.At, FVector::ZeroVector), true, true, true); } }
	P.Boxes.Empty();
}

/** The floor as drawn: outdoors the paving has a thickness the collision leaves out. */
double AHabersham4DGameMode::DrawnZ(const FVector& W) const
{
	const FVector D = HabershamCoords::FromUE(W);
	if (!Ground || !Ground->IsBuilt()) { return W.Z; }
	const double G = Ground->HeightAt(D.X, D.Z);
	if (FMath::Abs(D.Y - G) > 0.25) { return W.Z; }
	return FMath::Max(W.Z, HabershamCoords::ToUE(D.X, Reg->PavedTop(D.X, D.Z, G), D.Z).Z);
}

/** Lays one down at At (Unreal), on its side. */
void AHabersham4DGameMode::AddPickup(int32 Kind, bool bAmmo, const FVector& Where)
{
	const FVector At(Where.X, Where.Y, DrawnZ(Where));
	FPickup P;
	P.Kind = Kind;
	P.bAmmo = bAmmo;
	P.At = At;
	const FWeaponSpec& S = UHabershamWeapons::Spec(P.IsHealth() || P.IsLumber() ? 0 : Kind);
	const FQuat Round = FRotator(0.0, FMath::FRandRange(0.0, 360.0), 0.0).Quaternion();
	// Each its own component: the pack's material cannot be drawn instanced.
	auto Put = [&](UStaticMesh* M, const FTransform& X)
	{
		if (!M) { return; }
		UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(Reg);
		C->SetupAttachment(Reg->GetRootComponent());
		C->SetMobility(EComponentMobility::Movable);
		C->SetStaticMesh(M);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->SetCullDistance(3000.0f);
		C->RegisterComponent();
		C->SetWorldTransform(X);
		P.Meshes.Add(C);
	};
	if (P.IsHealth() || P.IsLumber() || (bAmmo && (Kind == UHabershamWeapons::Shotgun || Kind == UHabershamWeapons::Sniper)))
	{
		if (!AmmoBoxes)
		{
			AmmoBoxes = NewObject<UInstancedStaticMeshComponent>(Reg);
			AmmoBoxes->SetupAttachment(Reg->GetRootComponent());
			AmmoBoxes->SetMobility(EComponentMobility::Movable);
			AmmoBoxes->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
			AmmoBoxes->SetMaterial(0, LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Habersham4D/Materials/M_Element.M_Element")));
			AmmoBoxes->SetNumCustomDataFloats(4);
			AmmoBoxes->SetCullDistances(2500, 3500);
			AmmoBoxes->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			AmmoBoxes->RegisterComponent();
		}
		auto Box = [&](double Up, const FVector& Size, const FLinearColor& Paint)
		{
			const int32 B = AmmoBoxes->AddInstance(FTransform(Round, At + FVector(0, 0, Up), Size / 100.0), true);
			AmmoBoxes->SetCustomData(B, TArray<float>{ Paint.R, Paint.G, Paint.B, 0.0f }, true);
			P.Boxes.Add(B);
		};
		if (P.IsLumber())      // four planks, not quite on top of each other
		{
			for (int32 K = 0; K < LumberPack; ++K)
			{
				const FQuat Askew = Round * FRotator(0.0, FMath::FRandRange(-6.0, 6.0), 0.0).Quaternion();
				const int32 B = AmmoBoxes->AddInstance(FTransform(Askew, At + FVector(0, 0, 2.0 + 3.9 * (K / 2)) + Round.RotateVector(FVector(FMath::FRandRange(-7.0, 7.0), K % 2 ? 7.4 : -7.4, 0)), FVector(118.0, 13.6, 3.7) / 100.0), true);
				const float Shade = FMath::FRandRange(0.8f, 1.1f);
				AmmoBoxes->SetCustomData(B, TArray<float>{ 0.52f * Shade, 0.34f * Shade, 0.17f * Shade, 0.0f }, true);
				P.Boxes.Add(B);
			}
		}
		else if (P.IsHealth())      // a white case with a red cross on the lid
		{
			Box(5.5, FVector(30, 21, 11), FLinearColor(0.80f, 0.80f, 0.78f));
			Box(11.1, FVector(13, 4.5, 0.6), FLinearColor(0.62f, 0.01f, 0.01f));
			Box(11.1, FVector(4.5, 13, 0.6), FLinearColor(0.62f, 0.01f, 0.01f));
		}
		else { Box(3.0, FVector(13, 8, 6), Kind == UHabershamWeapons::Shotgun ? FLinearColor(0.45f, 0.03f, 0.02f) : FLinearColor(0.05f, 0.16f, 0.06f)); }
	}
	else if (bAmmo && Kind == UHabershamWeapons::Revolver) { Put(Arsenal->PartOf(Kind), FTransform(Round * FRotator(90.0, 0.0, 0.0).Quaternion(), At + FVector(0, 0, 3.6), FVector(0.95))); }
	else if (bAmmo) { Put(Arsenal->PartOf(Kind), FTransform(Round * FRotator(0.0, 0.0, 90.0).Quaternion(), At + FVector(0, 0, 1.6), FVector(0.65))); }
	else
	{
		// Clubs are drawn standing: laid down flat, the axe on its side.
		const FQuat Lie = S.bGun ? FRotator(0.0, 0.0, 90.0).Quaternion() : FRotator(-90.0, 0.0, 0.0).Quaternion() * FRotator(0.0, 90.0, 0.0).Quaternion();
		const FTransform X(Round * Lie, At + FVector(0, 0, Kind == UHabershamWeapons::Bat ? 3.8 : 3.0), FVector(S.Scale));
		Put(Arsenal->MeshOf(Kind), X);
		if (S.Part) { Put(Arsenal->PartOf(Kind), FTransform(S.PartAt) * X); }
	}
	Pickups.Add(MoveTemp(P));
}

/** What lies on the counters, the deliveries and by the carts on this date. */
void AHabersham4DGameMode::SeedPickups()
{
	if (!bZombies || !Arsenal || !Arsenal->IsLoaded() || T == PickupT) { return; }
	PickupT = T;
	ClearPickups();
	for (AHabershamZombie* Z : Corpses) { if (Z) { Z->Destroy(); } }     // the floor under them may be gone
	Corpses.Empty();
	if (HitMarks) { HitMarks->Clear(); }
	bNearSeeded = false;
	SeedLumber();
	const int32 Lumber = Pickups.Num();
	TMap<FString, TArray<int32>> Counters;
	TArray<int32> Stacks;
	for (int32 I = 0; I < Reg->Num(); ++I)
	{
		if (!Reg->IsVisibleRecord(I)) { continue; }
		FString C, B, U;
		Reg->Records[I]->TryGetStringField(TEXT("category"), C);
		if (C == TEXT("countertops"))
		{
			Reg->Records[I]->TryGetStringField(TEXT("building"), B);
			Reg->Records[I]->TryGetStringField(TEXT("unit"), U);
			if (Reg->SizeOf(I).X * Reg->SizeOf(I).Z > 0.15) { Counters.FindOrAdd(B + TEXT(" ") + U).Add(I); }
		}
		else if (C == TEXT("deliveries")) { Stacks.Add(I); }
	}
	for (const TPair<FString, TArray<int32>>& Unit : Counters)
	{
		TArray<int32> Free = Unit.Value;
		for (float Chance = 0.7f; Free.Num() > 0 && FMath::FRand() < Chance; Chance *= 0.35f)
		{
			const int32 K = FMath::RandHelper(Free.Num());
			FVector Top;
			Reg->TopSpot(Free[K], Top);
			DropSomething(HabershamCoords::ToUE(Top));
			Free.RemoveAtSwap(K);
		}
	}
	const int32 OnCounters = Pickups.Num() - Lumber;
	for (int32 N = 0; N < 12 && Stacks.Num() > 0; ++N)
	{
		const int32 K = FMath::RandHelper(Stacks.Num());
		FVector Top;
		if (Reg->TopSpot(Stacks[K], Top) > 0.1 && Top.Y - Ground->HeightAt(Top.X, Top.Z) < 1.5) { DropSomething(HabershamCoords::ToUE(Top)); }
		Stacks.RemoveAtSwap(K);
	}
	for (int32 K = 0; K < Carts.Num(); ++K)
	{
		const AHabershamCartPawn* C = Carts[K];
		if (!C || !Engine.IsBuiltAt(CartLight[K], T, Opts.Mode) || FMath::FRand() > 0.5f) { continue; }
		FVector At = C->GetActorLocation() + C->GetActorRightVector() * (FMath::RandBool() ? 130.0 : -130.0);
		const FVector D = HabershamCoords::FromUE(At);
		At.Z = HabershamCoords::ToUE(D.X, Ground->HeightAt(D.X, D.Z), D.Z).Z;
		FHitResult H;
		if (GetWorld()->LineTraceSingleByObjectType(H, At + FVector(0, 0, 120), At - FVector(0, 0, 200), FCollisionObjectQueryParams(ECC_WorldStatic))) { DropSomething(H.ImpactPoint); }
	}
	UE_LOG(LogHabersham, Log, TEXT("Weapons and ammo: %d on counters in %d apartments, %d elsewhere; %d stacks of planks"), OnCounters, Counters.Num(), Pickups.Num() - OnCounters - Lumber, Lumber);
}

/** On the ground round you, from the search that places a zombie: a revolver and two more things the first time, one more with every zombie. */
void AHabersham4DGameMode::DropNear(const TArray<TPair<int32, double>>& Spots, int32 Extra)
{
	if (!Arsenal || !Arsenal->IsLoaded()) { return; }
	int32 Want = bNearSeeded ? 1 + Extra : 3 + Extra;
	const bool bFirst = !bNearSeeded;
	bNearSeeded = true;
	for (int32 K = 0, Stacks = 2; K < 200 && Stacks > 0 && Spots.Num() > 0; ++K)
	{
		const TPair<int32, double>& S = Spots[FMath::RandHelper(Spots.Num())];
		if (S.Value < 300.0 || S.Value > 1600.0) { continue; }
		AddPickup(LumberKind, false, ZombiePaths.SpotAt(S.Key));
		--Stacks;
	}
	for (int32 K = 0; K < 400 && Want > 0 && Spots.Num() > 0; ++K)
	{
		const TPair<int32, double>& S = Spots[FMath::RandHelper(Spots.Num())];
		if (S.Value < 350.0 || S.Value > (bFirst ? 1300.0 : 2500.0)) { continue; }
		int32 Kind = UHabershamWeapons::Revolver;
		bool bAmmo = false;
		if (!bFirst || Want < 3 + Extra || Arsenal->Has(UHabershamWeapons::Revolver)) { PickKind(Kind, bAmmo); }
		AddPickup(Kind, bAmmo, ZombiePaths.SpotAt(S.Key));
		--Want;
	}
}

/** The one looked at within reach, or right at your feet. */
int32 AHabersham4DGameMode::FindPickup() const
{
	const FVector Eye = Walker->Camera->GetComponentLocation(), Ahead = Walker->Camera->GetForwardVector();
	const FVector Feet = HabershamCoords::ToUE(Walker->FeetPosition());
	int32 Best = -1;
	double BestOff = 1e9;
	for (int32 I = 0; I < Pickups.Num(); ++I)
	{
		const FPickup& P = Pickups[I];
		if (P.bTaken || FVector::DistSquared(P.At, Eye) > FMath::Square(TakeReach)) { continue; }
		const FVector To = P.At + FVector(0, 0, 3) - Eye;
		const double Along = FVector::DotProduct(To, Ahead);
		double Off = Along > 0.0 ? (To - Ahead * Along).Size() : 1e9;
		if (Off > 45.0 && FVector::Dist2D(P.At, Feet) < 70.0 && FMath::Abs(P.At.Z - Feet.Z) < 60.0) { Off = 45.0 + FVector::Dist2D(P.At, Feet); }
		if (Off > 115.0 || Off >= BestOff || (Off > 45.0 && FVector::Dist2D(P.At, Feet) >= 70.0)) { continue; }
		// Not through a wall or a floor.
		FHitResult H;
		if (GetWorld()->LineTraceSingleByObjectType(H, Eye, P.At + FVector(0, 0, 8), FCollisionObjectQueryParams(ECC_WorldStatic)) && FVector::Dist(H.ImpactPoint, P.At) > 40.0) { continue; }
		Best = I;
		BestOff = Off;
	}
	return Best;
}

/** E: takes what is offered. False when nothing is. */
bool AHabersham4DGameMode::TakePickup()
{
	if (!OnFootForZombies() || !Pickups.IsValidIndex(PickupAimed) || Pickups[PickupAimed].bTaken) { return false; }
	TakeUp(Pickups[PickupAimed], true);
	return true;
}

/** Takes it, if there is any use for it. Asked for with E it tells why not. */
bool AHabersham4DGameMode::TakeUp(FPickup& P, bool bAsked)
{
	FString Why;
	if (P.IsHealth())
	{
		if (PlayerHealth >= 100.0f) { Why = TEXT("You are not hurt"); }
		else
		{
			PlayerHealth = FMath::Min(100.0f, PlayerHealth + KitHealth);
			ShowToast(TEXT("Health"));
		}
	}
	else if (P.IsLumber())
	{
		const int32 Had = Planks;
		Planks = FMath::Min(MaxPlanks, Planks + LumberPack);
		if (Planks == Had) { Why = FString::Printf(TEXT("You cannot carry more than %d planks"), MaxPlanks); }
		else { ShowToast(FString::Printf(TEXT("%d planks"), Planks - Had)); }
	}
	else
	{
		const FWeaponSpec& S = UHabershamWeapons::Spec(P.Kind);
		const bool bHas = Arsenal->Has(P.Kind);
		if (P.bAmmo && !bHas) { Why = FString::Printf(TEXT("You have no %s yet, and it comes with its own ammo"), S.Name); }
		else if (bHas && !S.bGun) { Why = FString::Printf(TEXT("You already have a %s"), S.Name); }
		else if (bHas && Arsenal->Room(P.Kind) == 0) { Why = FString::Printf(TEXT("You cannot carry more %s"), S.AmmoName); }
		else if (bHas) { ShowToast(FString::Printf(TEXT("%d %s"), Arsenal->AddAmmo(P.Kind, P.bAmmo ? S.Pack : S.Full), S.AmmoName)); }
		else
		{
			Arsenal->Give(P.Kind);
			Arsenal->Take(P.Kind);
			ShowToast(S.bGun ? FString::Printf(TEXT("You have the %s and %d %s   (key %d)"), S.Name, S.Full, S.AmmoName, P.Kind + 2) : FString::Printf(TEXT("You have the %s   (key %d)"), S.Name, P.Kind + 2));
		}
	}
	if (!Why.IsEmpty())
	{
		if (bAsked) { ShowToast(Why); }
		return false;
	}
	Arsenal->Say(TEXT("SW_Take"), 0.7f);
	P.bTaken = true;
	HidePickup(P);
	PickupAimed = -1;
	return true;
}

/** Health, and ammo for a gun you have: on the ground or a counter within 2 ft of you, with no wall between. */
void AHabersham4DGameMode::WalkOver()
{
	const FVector Feet = HabershamCoords::ToUE(Walker->FeetPosition());
	for (FPickup& P : Pickups)
	{
		if (P.bTaken || !(P.IsHealth() || P.IsLumber() || P.bAmmo) || FVector::DistSquared2D(P.At, Feet) > FMath::Square(WalkReach) || P.At.Z < Feet.Z - 40.0 || P.At.Z > Feet.Z + 140.0) { continue; }
		FHitResult H;
		if (GetWorld()->LineTraceSingleByObjectType(H, Walker->Camera->GetComponentLocation(), P.At + FVector(0, 0, 8), FCollisionObjectQueryParams(ECC_WorldStatic)) && FVector::Dist(H.ImpactPoint, P.At) > 40.0) { continue; }
		TakeUp(P, false);
	}
}

void AHabersham4DGameMode::WeaponShot(int32 Kind, const FVector& From, const TArray<FVector>& Dirs)
{
	const FWeaponSpec& S = UHabershamWeapons::Spec(Kind);
	++ShotsFired;
	NoiseLeft = 0.5;
	struct FHurt { AHabershamZombie* Z; float Total; float On[AHabershamZombie::NumLimbs]; FVector At, Dir; };
	TArray<FHurt, TInlineAllocator<8>> Hurt;
	const TArray<AHabershamZombie*> All = AllZombies();
	int32 Bled = 0;
	TArray<FHitResult> Walls;
	FCollisionQueryParams Q(TEXT("Shot"), false, Walker);
	for (const FVector& D : Dirs)
	{
		FHitResult H;
		const bool bWall = GetWorld()->LineTraceSingleByObjectType(H, From, From + D * 30000.0, FCollisionObjectQueryParams(ECC_WorldStatic), Q);
		const double Far = bWall ? H.Distance : 30000.0;
		FVector At;
		int32 Limb = -1;
		// A bullet goes on through, and does less to the next one behind.
		TArray<AHabershamZombie*> Left = All;
		float Still = 1.0f;
		int32 Bodies = 0;
		while (AHabershamZombie* Z = Bodies > UHabershamWeapons::Feel(Kind).Through ? nullptr : FirstHit(Left, From, D, Far, 0.0, At, Limb))
		{
			++Bodies;
			Left.Remove(Z);
			const double Gone = FVector::Dist(From, At);
			FHurt* E = Hurt.FindByPredicate([Z](const FHurt& O) { return O.Z == Z; });
			if (!E) { E = &Hurt.Add_GetRef({ Z, 0.0f, {}, At, D }); }
			const float Does = S.Damage * (Limb == AHabershamZombie::Head ? S.HeadTimes : 1.0f) * UHabershamWeapons::DamageAt(Kind, Gone) * Still;
			Still *= 0.6f;
			E->Total += Does;
			E->On[Limb] += Does;
			if (Bled++ < 5) { HitMarks->Bleed(At, D, Dirs.Num() > 1 ? 9 : Kind == UHabershamWeapons::Sniper ? 26 : 15); }
		}
		if (Bodies == 0 && bWall) { HitMarks->Chip(H.ImpactPoint, H.ImpactNormal, true); if (MovableHit(H) < 0) { Walls.Add(H); } }
	}
	if (Kind == UHabershamWeapons::Shotgun) { BlowIn(From, Walls); }
	ShotAtBoards(Kind, From, Dirs);
	for (const FHurt& E : Hurt)
	{
		FZombieBlow B;
		B.Amount = E.Total;
		B.From = From;
		B.At = E.At;
		B.Dir = E.Dir;
		B.bHeavy = S.bHeavy && (Dirs.Num() == 1 || E.Total >= 2.0f * S.Damage);     // not for one stray pellet
		B.How = Kind == UHabershamWeapons::Shotgun ? FZombieBlow::Buckshot : Kind == UHabershamWeapons::Sniper ? FZombieBlow::Heavy : FZombieBlow::Bullet;
		B.Limb = 0;
		for (int32 K = 1; K < AHabershamZombie::NumLimbs; ++K) { if (E.On[K] > E.On[B.Limb]) { B.Limb = K; } }
		ZombieHurtBy(E.Z, B);
	}
}

/** Every zombie on its feet: the one that roams, or the crowd of a round. */
TArray<AHabershamZombie*> AHabersham4DGameMode::AllZombies() const
{
	TArray<AHabershamZombie*> Out;
	if (Zombie && !Zombie->IsDead()) { Out.Add(Zombie); }
	for (AHabershamZombie* Z : Crowd) { if (Z && !Z->IsDead()) { Out.Add(Z); } }
	return Out;
}

/** The nearest one along a line. */
AHabershamZombie* AHabersham4DGameMode::FirstHit(const TArray<AHabershamZombie*>& All, const FVector& From, const FVector& Dir, double Far, double Fat, FVector& OutAt, int32& OutLimb) const
{
	AHabershamZombie* Best = nullptr;
	for (AHabershamZombie* Z : All)
	{
		if (FMath::PointDistToSegment(Z->GetActorLocation(), From, From + Dir * Far) > 160.0) { continue; }
		FVector At;
		int32 Limb = -1;
		if (!Z->HitBy(From, Dir, Far, Fat, At, Limb)) { continue; }
		Best = Z;
		OutAt = At;
		OutLimb = Limb;
		Far = FMath::Max(1.0, FVector::DotProduct(At - From, Dir));
	}
	return Best;
}

void AHabersham4DGameMode::WeaponBlow(int32 Kind)
{
	const FWeaponSpec& S = UHabershamWeapons::Spec(Kind);
	const FVector From = Walker->Camera->GetComponentLocation(), D = Walker->Camera->GetForwardVector();
	FCollisionQueryParams Q(TEXT("Blow"), false, Walker);
	FHitResult H;
	const bool bWall = GetWorld()->LineTraceSingleByObjectType(H, From, From + D * S.Reach, FCollisionObjectQueryParams(ECC_WorldStatic), Q);
	FVector At;
	int32 Limb = -1;
	if (Kind != UHabershamWeapons::Knife && BlowAtBoards(Kind, From, D, bWall ? H.Distance : S.Reach)) { return; }      // a blade goes between the planks
	if (AHabershamZombie* Z = FirstHit(AllZombies(), From, D, bWall ? H.Distance : S.Reach, Kind == UHabershamWeapons::Knife ? 16.0 : 24.0, At, Limb))
	{
		HitMarks->Bleed(At, D, Kind == UHabershamWeapons::Bat || Kind == UHabershamWeapons::Stick ? 8 : 16);
		Arsenal->Say(TEXT("SW_HitBody"), 0.9f, FMath::FRandRange(0.9f, 1.1f));
		FZombieBlow B;
		B.Amount = S.Damage * (Limb == AHabershamZombie::Head ? S.HeadTimes : 1.0f);
		B.From = From;
		B.At = At;
		B.Dir = D;
		B.bHeavy = S.bHeavy;
		B.Limb = Limb;
		B.How = Kind == UHabershamWeapons::Knife || Kind == UHabershamWeapons::Axe ? FZombieBlow::Blade : FZombieBlow::Club;
		B.Side = Arsenal->SwungTo();
		Arsenal->Met(HabershamAxe::EMet::Flesh);
		ZombieHurtBy(Z, B);
	}
	else if (bWall)
	{
		Arsenal->Met(HabershamAxe::EMet::Wall);
		HitMarks->Chip(H.ImpactPoint, H.ImpactNormal, false);
		if (const int32 M = MovableHit(H); M >= 0) { BlowAtMovable(M, Kind, D); return; }
		if (Kind == UHabershamWeapons::Axe && Chop(H.ImpactPoint, H.ImpactNormal)) { return; }
		if (Kind != UHabershamWeapons::Axe) { Arsenal->Say(TEXT("SW_HitHard"), 0.7f, FMath::FRandRange(0.9f, 1.1f)); }
	}
	else if (Kind == UHabershamWeapons::Axe && AimsAtFloor(From, D, S.Reach, nullptr, At))      // into a hole that is still small
	{
		Arsenal->Met(HabershamAxe::EMet::Wall);
		Chop(At, FVector::UpVector);
	}
}

/** The oldest of what came off them goes when there is too much. */
void AHabersham4DGameMode::KeepPiece(AHabershamPiece* P)
{
	Pieces.Add(P);
	if (Pieces.Num() > MaxPieces) { if (Pieces[0]) { Pieces[0]->Destroy(); } Pieces.RemoveAt(0); }
}

void AHabersham4DGameMode::ZombieHurtBy(AHabershamZombie* Z, const FZombieBlow& B)
{
	HitShown = 1.0f;
	const bool bHead = bHitHead = B.Limb == AHabershamZombie::Head;
	Z->Marks = HitMarks;
	if (!Z->OnPiece) { Z->OnPiece = [this](AHabershamPiece* P) { KeepPiece(P); }; }
	const int32 Had = Pieces.Num() > 0 ? Pieces.Last()->GetUniqueID() : 0;
	const bool bWhole = !Z->HasLost(AHabershamZombie::Head);
	const bool bDead = Z->Hurt(B);
	if (Arsenal && ((Pieces.Num() > 0 && Pieces.Last()->GetUniqueID() != Had) || (bWhole && Z->HasLost(AHabershamZombie::Head)))) { Arsenal->Say(TEXT("SW_HitBody"), 1.0f, FMath::FRandRange(0.62f, 0.75f)); }
	if (bDead)
	{
		++ZombieKills;
		if (!InRounds()) { ShowToast(FString::Printf(TEXT("It is down%s. Another will come."), bHead ? TEXT(", shot in the head") : TEXT(""))); }
	}
}

/** Its body stays where it fell. True when it has come to rest and is one of the bodies now. */
bool AHabersham4DGameMode::LayDown(AHabershamZombie* Z)
{
	if (!Z || !Z->IsDead()) { return false; }
	if (!Z->bFell && Z->IsDown())
	{
		Z->bFell = true;
		DropFrom(Z->Feet());
		if (Arsenal) { Arsenal->Say(TEXT("SW_Fall"), 0.6f * (float)FMath::GetMappedRangeValueClamped(FVector2D(300.0, 2500.0), FVector2D(1.0, 0.1), FVector::Dist(Z->Feet(), HabershamCoords::ToUE(Walker->FeetPosition())))); }
	}
	if (!Z->IsAtRest()) { return false; }
	Z->Freeze();
	Corpses.Add(Z);
	if (Corpses.Num() > (InRounds() ? 2 * MaxBodies : MaxBodies)) { if (Corpses[0]) { Corpses[0]->Destroy(); } Corpses.RemoveAt(0); }
	return true;
}

/** Roaming: when one is down the next comes from somewhere else. */
void AHabersham4DGameMode::TickBody()
{
	if (bHoldBody || !LayDown(Zombie)) { return; }
	Zombie = nullptr;
	bZombiePlacing = true;
	bZombieLooking = false;
	ZombieWait = 5.0;
}

void AHabersham4DGameMode::TickWeapons(float Dt)
{
	HitShown = FMath::Max(0.0f, HitShown - Dt * 5.0f);
	NoiseLeft = FMath::Max(0.0, NoiseLeft - Dt);
	if (!bZombies || !Arsenal || !Arsenal->IsLoaded()) { return; }
	const AHabershamPlayerController* PC = Controller();
	const bool bGoes = OnFootForZombies() && !bPlansOpen && !bNoteOpen && !Walker->bHold && DeadFor < 0.0 && Game.Phase != ERound::Over;
	if ((OnFootForZombies() || DrivingForZombies()) && !bPlansOpen && !bNoteOpen && !Walker->bHold) { TickCharges(Dt); }
	if (bGoes) { WalkOver(); }
	PickupAimed = bGoes ? FindPickup() : -1;
	TickBoards(Dt, bGoes && MovableHeld < 0);
	TickFurniture(Dt, bGoes);
	if (!bGoes || !PC) { Arsenal->Aim(false); bFireHeld = false; if (Glint) { Glint->SetVisibility(false); } return; }
	if (PickupAimed >= 0 && MovableHeld < 0)
	{
		const FPickup& P = Pickups[PickupAimed];
		const FWeaponSpec& S = UHabershamWeapons::Spec(P.IsHealth() || P.IsLumber() ? 0 : P.Kind);
		DoorHint = P.IsLumber() ? FString::Printf(TEXT("E   take %d planks"), LumberPack) : P.IsHealth() ? TEXT("E   take the health kit") : P.bAmmo ? FString::Printf(TEXT("E   take %d %s"), S.Pack, S.AmmoName) : FString::Printf(TEXT("E   take the %s"), S.Name);
	}
	// A faint light over the nearest thing, so it can be found in the dark.
	if (!Glint)
	{
		Glint = NewObject<UPointLightComponent>(Reg);
		Glint->SetupAttachment(Reg->GetRootComponent());
		Glint->SetMobility(EComponentMobility::Movable);
		Glint->SetIntensityUnits(ELightUnits::Candelas);
		Glint->SetIntensity(0.8f);
		Glint->SetAttenuationRadius(110.0f);
		Glint->SetLightColor(FLinearColor(1.0f, 0.82f, 0.5f));
		Glint->SetCastShadows(false);
		Glint->RegisterComponent();
	}
	const FVector Feet = HabershamCoords::ToUE(Walker->FeetPosition());
	int32 Near = -1;
	double NearD = FMath::Square(900.0);
	for (int32 I = 0; I < Pickups.Num(); ++I)
	{
		const double D = Pickups[I].bTaken || FMath::Abs(Pickups[I].At.Z - Feet.Z) > 200.0 ? 1e12 : FVector::DistSquared(Pickups[I].At, Feet);
		if (D < NearD) { NearD = D; Near = I; }
	}
	Glint->SetVisibility(Near >= 0);
	if (Near >= 0) { Glint->SetLightColor(Pickups[Near].IsHealth() ? FLinearColor(0.45f, 1.0f, 0.5f) : FLinearColor(1.0f, 0.82f, 0.5f)); Glint->SetWorldLocation(Pickups[Near].At + FVector(0, 0, 45.0)); }

	// The keys. The click that takes hold of the mouse does not fire.
	const bool bMouse = PC->IsLookCaptured() || IsTesting();
	const bool bDown = bMouse && !Arsenal->bLower && PC->IsInputKeyDown(EKeys::LeftMouseButton);
	const bool bPressed = bMouse && bLookWas && PC->WasInputKeyJustPressed(EKeys::LeftMouseButton);
	bLookWas = bMouse;
	if (MovableHeld >= 0) { Arsenal->Aim(false); bFireHeld = false; return; }      // both hands are on it
	if (bPressed) { bFireHeld = true; }
	if (!bDown) { bFireHeld = false; }
	Arsenal->Aim(bMouse && PC->IsInputKeyDown(EKeys::RightMouseButton));
	if (bPressed || bFireHeld) { Arsenal->Trigger(bPressed, bFireHeld); }
	if (PC->WasInputKeyJustPressed(EKeys::R)) { Arsenal->Reload(); }
	if (PC->WasInputKeyJustPressed(EKeys::G)) { LayCharge(); }
	const FKey Digits[] = { EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four, EKeys::Five, EKeys::Six, EKeys::Seven, EKeys::Eight, EKeys::Nine };
	for (int32 K = 0; K < UE_ARRAY_COUNT(Digits); ++K)
	{
		if (!PC->WasInputKeyJustPressed(Digits[K])) { continue; }
		if (Arsenal->Has(K - 1)) { Arsenal->Take(K - 1); }
		else { ShowToast(FString::Printf(TEXT("You have not found a %s yet"), UHabershamWeapons::Spec(K - 1).Name)); }
	}
	if (PC->WasInputKeyJustPressed(EKeys::MouseScrollUp)) { Arsenal->Next(-1); }
	if (PC->WasInputKeyJustPressed(EKeys::MouseScrollDown)) { Arsenal->Next(1); }
}

FString AHabersham4DGameMode::WeaponText() const
{
	if (DrivingForZombies()) { return TEXT("Golf cart"); }
	if (!Arsenal || !Arsenal->IsLoaded()) { return FString(); }
	const int32 K = Arsenal->Held();
	if (K == UHabershamWeapons::None) { return TEXT("Flashlight"); }
	FString Name = UHabershamWeapons::Spec(K).Name;
	Name[0] = FChar::ToUpper(Name[0]);
	return Name;
}

FString AHabersham4DGameMode::AmmoText() const
{
	if (DrivingForZombies()) { return FString::Printf(TEXT("%d mph"), FMath::RoundToInt32(FMath::Abs(Cart(Driving)->Speed) / 44.7)); }
	const int32 K = Arsenal && Arsenal->IsLoaded() ? Arsenal->Held() : UHabershamWeapons::None;
	if (K == UHabershamWeapons::None || !UHabershamWeapons::Spec(K).bGun) { return FString(); }
	if (Arsenal->IsReloading()) { return HabershamGunWork::ByOnes(K) ? FString::Printf(TEXT("reloading  %d / %d"), Arsenal->InMagazine(K), Arsenal->Spare(K)) : TEXT("reloading"); }
	if (Arsenal->InMagazine(K) == 0) { return Arsenal->Spare(K) > 0 ? TEXT("empty: R reloads") : TEXT("no ammo"); }
	return FString::Printf(TEXT("%d / %d"), Arsenal->InMagazine(K), Arsenal->Spare(K));
}

/** From the middle of the view to where a shot may go, as a share of half its width; below 0 for no crosshair. */
double AHabersham4DGameMode::CrossGap() const
{
	if (!Arsenal || !Arsenal->IsReady() || Arsenal->Aimed() > 0.5f || Walker->bHold || DeadFor >= 0.0 || DrivingForZombies()) { return -1.0; }
	return FMath::Tan(FMath::DegreesToRadians((double)Arsenal->SpreadNow())) / FMath::Tan(FMath::DegreesToRadians(FMath::Max(Walker->BodycamFov, 10.0) * 0.5));
}

bool AHabersham4DGameMode::IsAiming() const { return bZombies && Arsenal && Arsenal->IsLoaded() && Arsenal->Held() >= UHabershamWeapons::Revolver && Arsenal->Aimed() > 0.5f; }

float AHabersham4DGameMode::ScopeShade() const { return Arsenal && Arsenal->IsLoaded() ? Arsenal->ScopeShade() : 0.0f; }

bool AHabersham4DGameMode::IsScoped() const { return Arsenal && Arsenal->IsLoaded() && Arsenal->IsScoped(); }

/** For the shot list: "weapon": "shotgun", "aim": 0 to 1, "weapon_at": the moment of a swing, or above 0 the flash (the axe: "aim" is which swing, 10 more into a wall, "weapon_at" seconds); "drop": kinds laid down ahead (100 more: ammo; 200: health). */
void AHabersham4DGameMode::PoseWeapon(const TSharedPtr<FJsonObject>& Shot)
{
	if (!Arsenal || !Arsenal->IsLoaded()) { return; }
	FString Name;
	double AimAt = 0.0, Moment = 0.0;
	Shot->TryGetNumberField(TEXT("aim"), AimAt);
	Shot->TryGetNumberField(TEXT("weapon_at"), Moment);
	if (Shot->TryGetStringField(TEXT("weapon"), Name))
	{
		for (int32 K = 0; K < UHabershamWeapons::Num; ++K) { if (Name == UHabershamWeapons::Spec(K).Name) { Arsenal->Give(K); Arsenal->Pose(K, (float)AimAt, (float)Moment); } }
		// "work": [what (1 pump or bolt, 2 whole reload, 3 open, 4 one round, 5 close), seconds into it, 1 if it was empty]
		const TArray<TSharedPtr<FJsonValue>>* Did = nullptr;
		if (Shot->TryGetArrayField(TEXT("work"), Did) && Did->Num() > 2) { Arsenal->PoseWork((EWork)(int32)(*Did)[0]->AsNumber(), (float)(*Did)[1]->AsNumber(), (*Did)[2]->AsNumber() > 0.0); }
	}
	bool bFind = false;
	if (Shot->TryGetBoolField(TEXT("find"), bFind) && bFind)        // beside something lying on a counter
	{
		for (int32 I = 0; I < Pickups.Num() * 12; ++I)
		{
			const FVector P = Pickups[I / 12].At, From = P + FRotator(0, (I % 12) * 30.0, 0).Vector() * 95.0 + FVector(0, 0, 60);
			FHitResult H;
			const FCollisionObjectQueryParams O(ECC_WorldStatic);
			if (Pickups[I / 12].bAmmo || GetWorld()->LineTraceSingleByObjectType(H, P + FVector(0, 0, 10), From, O) || !GetWorld()->LineTraceSingleByObjectType(H, From, From - FVector(0, 0, 250), O) || P.Z - H.ImpactPoint.Z < 70.0) { continue; }
			if (GetWorld()->OverlapAnyTestByObjectType(H.ImpactPoint + FVector(0, 0, 95), FQuat::Identity, O, FCollisionShape::MakeCapsule(32.0f, 85.0f))) { continue; }
			Walker->SetFeetPosition(HabershamCoords::FromUE(H.ImpactPoint) + FVector(0, 0.03, 0));
			const FVector D = HabershamCoords::DirFromUE(P - HabershamCoords::ToUE(Walker->EyePosition())).GetSafeNormal();
			Walker->TurnTo(FMath::RadiansToDegrees(FMath::Atan2(-D.X, -D.Z)), FMath::RadiansToDegrees(FMath::Asin(D.Y)) + 8.0);
			break;
		}
	}
	const TArray<TSharedPtr<FJsonValue>>* A = nullptr;
	if (!Shot->TryGetArrayField(TEXT("drop"), A)) { return; }
	const FVector You = HabershamCoords::ToUE(Walker->FeetPosition());
	for (int32 K = 0; K < A->Num(); ++K)
	{
		const int32 Kind = (int32)(*A)[K]->AsNumber();
		AddPickup(Kind == 200 ? HealthKind : Kind == 201 ? LumberKind : Kind % 100, Kind >= 100 && Kind < 200, You + Walker->GetActorForwardVector() * (110.0 + 55.0 * (K / 4)) + Walker->GetActorRightVector() * (-75.0 + 50.0 * (K % 4)));
	}
}

void AHabersham4DGameMode::PoseDeaths(const TSharedPtr<FJsonObject>& Shot)
{
	const TArray<TSharedPtr<FJsonValue>>* A = nullptr;
	if (!Shot->TryGetArrayField(TEXT("die"), A)) { return; }
	Shot->TryGetNumberField(TEXT("after"), ShotAfter);
	const FVector Eye = Walker->Camera->GetComponentLocation();
	for (int32 K = 0; K < A->Num() && K < Crowd.Num(); ++K)
	{
		// A death, or -1 - a limb: that comes off and it lives; 100 more: with the head off, 200 more: burst.
		int32 How = (int32)(*A)[K]->AsNumber();
		AHabershamZombie* Z = Crowd[K];
		FMath::RandInit(300 + K);
		FZombieBlow B;
		B.From = Eye;
		B.Dir = (Z->GetActorLocation() - Eye).GetSafeNormal();
		B.At = Z->GetActorLocation() + FVector(0, 0, 50) + Walker->GetActorRightVector() * 12.0;
		Z->Marks = HitMarks;
		Z->OnPiece = [this](AHabershamPiece* P) { KeepPiece(P); };
		Z->Unpose();
		if (UHabershamSequenceAnim* N = Cast<UHabershamSequenceAnim>(Z->GetMesh()->GetAnimInstance())) { N->bClockHeld = false; N->SetRate(1.0f); }
		if (HitMarks) { HitMarks->Bleed(B.At, B.Dir, 15); }
		if (How < 0) { Z->Sever(-1 - How, B.Dir, false); if (-1 - How >= AHabershamZombie::ThighL) { Z->GoDown(); } else { Z->Mood = AHabershamZombie::EMood::Chase; } continue; }
		if (How >= 100) { Z->Sever(AHabershamZombie::Head, B.Dir, How >= 200); }
		How %= 100;
		if (How == AHabershamZombie::Pitch) { Z->GetCharacterMovement()->Velocity = Z->GetActorForwardVector() * 280.0; }
		Z->Die(How, B);
	}
}

// ---------------------------------------------------------------- test.bat weapons

void AHabersham4DGameMode::TestWeapons()
{
	// Every weapon in turn against a zombie that comes from a few meters off, with the real keys; then picking things up, the bodies, and off again.
	static int32 Kind = 0, Waited = 0, Shots = 0, Before = 0;
	static FVector Stand = FVector::ZeroVector, From = FVector::ZeroVector;
	auto AimAt = [this](const FVector& At)
	{
		const FVector D = HabershamCoords::DirFromUE(At - HabershamCoords::ToUE(Walker->EyePosition())).GetSafeNormal();
		Walker->TurnTo(FMath::RadiansToDegrees(FMath::Atan2(-D.X, -D.Z)), FMath::RadiansToDegrees(FMath::Asin(D.Y)));
	};
	if (TestStep >= 7) { PlayerHealth = 100.0f; }       // the next one is on its way to you meanwhile
	switch (TestStep)
	{
	case 0:
		T = T1;
		EnterWalk(0, false);
		SetZombieMode(true);
		Waited = 0;
		TestStep = 1;
		break;
	case 1:
		if (!Arsenal || !Arsenal->IsLoaded())
		{
			UE_LOG(LogHabersham, Display, TEXT("  no weapons pack here: nothing to check"));
			SetZombieMode(false);
			EndTest(TestFailures == 0);
			return;
		}
		if (!Zombie && bZombiePlacing && ++Waited < 1500) { return; }
		Check(Zombie != nullptr, TEXT("a zombie is there"));
		if (!Zombie) { EndTest(false); return; }
		Check(Arsenal->Held() == UHabershamWeapons::None && Arsenal->Has(UHabershamWeapons::Knife) && !Arsenal->Has(UHabershamWeapons::Revolver), TEXT("you start with the flashlight, a knife and an axe"));
		Check(Arsenal->NumSounds() == 24, FString::Printf(TEXT("%d of 24 sounds"), Arsenal->NumSounds()));
		Check(Pickups.Num() > 40 && Pickups.Num() < 400, FString::Printf(TEXT("%d things to find"), Pickups.Num()));
		{
			int32 Close = 0, Off = 0;
			bool bGun = false;
			for (const FPickup& P : Pickups)
			{
				if (FVector::Dist(P.At, HabershamCoords::ToUE(Walker->FeetPosition())) < 1400.0) { ++Close; bGun |= P.Kind == UHabershamWeapons::Revolver && !P.bAmmo; }
				FHitResult H;
				if (!GetWorld()->LineTraceSingleByObjectType(H, P.At + FVector(0, 0, 12), P.At - FVector(0, 0, 130), FCollisionObjectQueryParams(ECC_WorldStatic))) { ++Off; }
			}
			Check(Close >= 3 && bGun, FString::Printf(TEXT("%d of them close by, one a revolver"), Close));
			Check(Off == 0, FString::Printf(TEXT("%d hang in the air"), Off));
		}
		TestStep = 2;
		break;
	case 2:   // somewhere outside with 5 m of open ground
	{
		const FVector You = HabershamCoords::ToUE(Walker->FeetPosition());
		SetAllDoors(true);
		ZombiePaths.Begin(ZombiePaths.Nearest(You), -1, 6000.0, 60000);
		ZombiePaths.Step(1e6);
		TArray<TPair<int32, double>> F;
		ZombiePaths.Found(F);
		bool bFound = false;
		for (int32 K = 0; K < 4000 && !bFound; ++K)
		{
			const TPair<int32, double>& S = F[FMath::RandHelper(F.Num())];
			if (S.Value < 1500.0) { continue; }
			Stand = ZombiePaths.SpotAt(S.Key);
			From = Stand + FRotator(0, FMath::RandHelper(8) * 45.0, 0).Vector() * 500.0;
			const int32 N = ZombiePaths.Nearest(From);
			if (N < 0 || !ZombiePaths.Straight(S.Key, N)) { continue; }
			From = ZombiePaths.SpotAt(N);
			bFound = FMath::Abs(From.Z - Stand.Z) < 40.0;
		}
		Check(bFound, TEXT("open ground to stand on"));
		if (!bFound) { EndTest(false); return; }
		for (int32 K = 0; K < UHabershamWeapons::Num; ++K) { if (!Arsenal->Has(K)) { Arsenal->Give(K); } }
		for (int32 K = UHabershamWeapons::Revolver; K < UHabershamWeapons::Num; ++K)
		{
			const int32 All = Arsenal->InMagazine(K) + Arsenal->Spare(K);
			Check(All == UHabershamWeapons::Spec(K).Full && All >= 25 && All <= 75 && Arsenal->AddAmmo(K, 10) == 0, FString::Printf(TEXT("the %s comes with all you can carry: %d"), UHabershamWeapons::Spec(K).Name, All));
		}
		Kind = 0;
		bHoldBody = true;          // looked at before the next one comes
		TestStep = 3;
		break;
	}
	case 3:
		if (Kind >= UHabershamWeapons::Num) { TestStep = 6; return; }
		Walker->SetFeetPosition(HabershamCoords::FromUE(Stand) + FVector(0, 0.05, 0));
		Zombie->PlaceAt(From, (Stand - From).Rotation().Yaw);
		Zombie->Pose(TEXT("idle"), 0.5);
		PlayerHealth = 100.0f;
		AimAt(From + FVector(0, 0, 115));
		{
			const FKey Digits[] = { EKeys::Two, EKeys::Three, EKeys::Four, EKeys::Five, EKeys::Six, EKeys::Seven, EKeys::Eight, EKeys::Nine };
			TestTap(Digits[Kind]);
		}
		Before = ZombieKills;
		Shots = 0;
		Waited = 0;
		TestWait = 60;
		TestStep = 4;
		break;
	case 4:
		if (Waited == 0)
		{
			Check(Arsenal->Held() == Kind && !Arsenal->IsChanging(), FString::Printf(TEXT("the %s is in your hand"), UHabershamWeapons::Spec(Kind).Name));
			Zombie->Unpose();
			if (UHabershamSequenceAnim* N = Cast<UHabershamSequenceAnim>(Zombie->GetMesh()->GetAnimInstance())) { N->bClockHeld = false; }
			Zombie->Mood = AHabershamZombie::EMood::Chase;
			Shots = Kind >= UHabershamWeapons::Revolver ? Arsenal->InMagazine(Kind) + Arsenal->Spare(Kind) : 0;
		}
		++Waited;
		if (ZombieKills == Before && Waited < 60 * 15)
		{
			AimAt(Zombie->IsCrawling() ? Zombie->GetMesh()->GetSocketLocation(TEXT("spine_03")) : Zombie->Feet() + FVector(0, 0, 108));
			if (UHabershamWeapons::Spec(Kind).bGun || FVector::Dist2D(Zombie->Feet(), Stand) < UHabershamWeapons::Spec(Kind).Reach - 30.0)
			{
				if (UHabershamWeapons::Spec(Kind).bAuto) { TestKey(EKeys::LeftMouseButton, true); }
				else if (Waited % 6 == 1) { TestTap(EKeys::LeftMouseButton); }
			}
			return;
		}
		TestKey(EKeys::LeftMouseButton, false);
		Shots -= Kind >= UHabershamWeapons::Revolver ? Arsenal->InMagazine(Kind) + Arsenal->Spare(Kind) : 0;
		Check(ZombieKills == Before + 1 && Zombie->IsDead(), FString::Printf(TEXT("%s: it is down after %.1f s, %d shots, %d staggers; you have %.0f left"), UHabershamWeapons::Spec(Kind).Name, Waited / 60.0, Shots, Zombie->Staggers, PlayerHealth));
		{
			// Each kind of weapon has its own way.
			const int32 D = Zombie->DiedOf();
			const bool bFits = D == AHabershamZombie::Limp || (Kind == UHabershamWeapons::Bat || Kind == UHabershamWeapons::Stick ? D == AHabershamZombie::Knocked : Kind == UHabershamWeapons::Knife || Kind == UHabershamWeapons::Axe ? D == AHabershamZombie::Kneel
				: Kind == UHabershamWeapons::Shotgun ? D == AHabershamZombie::Thrown : Kind == UHabershamWeapons::Sniper ? D == AHabershamZombie::Spun || D == AHabershamZombie::Snap : D >= 0 && D != AHabershamZombie::Knocked && D != AHabershamZombie::Thrown);
			Check(bFits, FString::Printf(TEXT("killed with the %s it %s"), UHabershamWeapons::Spec(Kind).Name, AHabershamZombie::DeathName(D)));
		}
		Zombie->Staggers = 0;
		if (ZombieKills == Before) { UE_LOG(LogHabersham, Display, TEXT("    %s, %s, %.0f cm off, %d stand, health %.0f, looking at it %.2f, placing %d"), *ZombieLine(), Zombie->IsCrawling() ? TEXT("crawling") : TEXT("upright"), FVector::Dist2D(Zombie->Feet(), HabershamCoords::ToUE(Walker->FeetPosition())), Arsenal->Held(), Zombie->Health, FVector::DotProduct(Walker->Camera->GetForwardVector(), (Zombie->GetActorLocation() - Walker->Camera->GetComponentLocation()).GetSafeNormal()), bZombiePlacing ? 1 : 0); ++Kind; TestStep = 3; return; }
		TestStep = 5;
		Waited = 0;
		break;
	case 5:
		if (Zombie && !(Zombie->IsDown() && Zombie->SinceDead() > 1.4) && ++Waited < 240) { return; }
		Check(Zombie && Zombie->GetMesh()->GetSocketLocation(Zombie->HasLost(AHabershamZombie::Head) ? TEXT("neck_01") : TEXT("head")).Z - Zombie->Feet().Z < 70.0, FString::Printf(TEXT("it lies on the ground (head %.0f cm up)"), Zombie ? Zombie->GetMesh()->GetSocketLocation(Zombie->HasLost(AHabershamZombie::Head) ? TEXT("neck_01") : TEXT("head")).Z - Zombie->Feet().Z : -1.0));
		Check(Zombie && Zombie->IsLimp() && Zombie->IsDown() && FMath::Abs(Zombie->Lies().Z - Zombie->Feet().Z) < 60.0 && FVector::Dist(Zombie->Lies(), Zombie->Feet()) < 500.0, FString::Printf(TEXT("and did not go through it or fly off (hips %.0f cm up, %.0f cm away)"), Zombie ? Zombie->Lies().Z - Zombie->Feet().Z : -1.0, Zombie ? FVector::Dist2D(Zombie->Lies(), Zombie->Feet()) : -1.0));
		if (++Kind == UHabershamWeapons::Num) { TestStep = 6; Waited = 0; return; }
		TestStep = 3;
		break;
	case 6:   // the last one is left where it fell and another comes
		bHoldBody = false;
		if ((Zombie || Corpses.Num() == 0) && ++Waited < 600) { return; }
		Check(Corpses.Num() == 1 && !Zombie, TEXT("the body stays"));
		Check(ZombieKills == UHabershamWeapons::Num, FString::Printf(TEXT("%d of them down"), ZombieKills));
		// Reloading, with the key: the rifle.
		Arsenal->Take(UHabershamWeapons::Rifle);
		TestWait = 60;
		TestStep = 7;
		break;
	case 7:
		Before = Arsenal->InMagazine(UHabershamWeapons::Rifle);
		Shots = Arsenal->Spare(UHabershamWeapons::Rifle);
		TestTap(EKeys::R);
		TestWait = 60 * 3;
		TestStep = 8;
		break;
	case 8:
		Check(Before < 30 && Arsenal->InMagazine(UHabershamWeapons::Rifle) == 30 && Arsenal->Spare(UHabershamWeapons::Rifle) == Shots - (30 - Before) && !bFastPicture, FString::Printf(TEXT("R reloads (%d to %d, %d spare)"), Before, Arsenal->InMagazine(UHabershamWeapons::Rifle), Arsenal->Spare(UHabershamWeapons::Rifle)));
		TestWait = 60;
		TestStep = 20;
		Kind = UHabershamWeapons::Revolver;
		break;
	case 20:   // each gun from empty, and how long that takes
		Arsenal->Take(Kind);
		TestWait = 60;
		TestStep = 21;
		break;
	case 21:
		Arsenal->SetLoaded(Kind, 0);
		Arsenal->AddAmmo(Kind, 100);
		Shots = Arsenal->Spare(Kind);
		TestTap(EKeys::R);
		Waited = 0;
		TestWait = 3;
		TestStep = 22;
		break;
	case 22:
		if (Arsenal->Working() != EWork::None && ++Waited < 60 * 8) { return; }
		{
			const float Sec = (Waited + 3) / 60.0f, Want = Kind == UHabershamWeapons::Revolver ? 2.6f : Kind == UHabershamWeapons::Shotgun ? 4.1f : Kind == UHabershamWeapons::Rifle ? 2.55f : 3.2f;
			const int32 M = UHabershamWeapons::Spec(Kind).Magazine;
			Check(Arsenal->InMagazine(Kind) == M && Arsenal->Spare(Kind) == Shots - M && FMath::Abs(Sec - Want) < 0.25f, FString::Printf(TEXT("the %s from empty: %d in %.2f s"), UHabershamWeapons::Spec(Kind).Name, Arsenal->InMagazine(Kind), Sec));
		}
		if (++Kind < UHabershamWeapons::Num) { TestStep = 20; return; }
		Arsenal->Take(UHabershamWeapons::Shotgun);
		TestWait = 60;
		TestStep = 23;
		break;
	case 23:
		Arsenal->SetLoaded(UHabershamWeapons::Shotgun, 0);
		TestTap(EKeys::R);
		TestWait = 80;
		TestStep = 24;
		break;
	case 24:   // two shells in: that will do
		Before = Arsenal->InMagazine(UHabershamWeapons::Shotgun);
		Shots = Before + Arsenal->Spare(UHabershamWeapons::Shotgun);
		TestTap(EKeys::LeftMouseButton);
		TestWait = 60;
		TestStep = 25;
		break;
	case 25:
		Check(Before >= 1 && Before < 6 && Before + Arsenal->Spare(UHabershamWeapons::Shotgun) <= Shots && Arsenal->InMagazine(UHabershamWeapons::Shotgun) + Arsenal->Spare(UHabershamWeapons::Shotgun) == Shots - 1 && !Arsenal->IsReloading(), FString::Printf(TEXT("%d shells in, a click stops the loading and shoots"), Before));
		Arsenal->SetLoaded(UHabershamWeapons::Shotgun, 1);
		{
			const FVector At = Stand + Walker->GetActorForwardVector() * 100.0;
			const int32 N = ZombiePaths.Nearest(At);
			AddPickup(UHabershamWeapons::Shotgun, true, N >= 0 ? ZombiePaths.SpotAt(N) : At);
			AimAt(Pickups.Last().At);
		}
		TestWait = 60;
		TestStep = 9;
		break;
	case 9:
		Check(PickupAimed == Pickups.Num() - 1 && DoorHint.Contains(TEXT("shotgun shells")), FString::Printf(TEXT("the shells are offered: %s"), *DoorHint));
		Before = Arsenal->Spare(UHabershamWeapons::Shotgun);
		Shots = FMath::Min(UHabershamWeapons::Spec(UHabershamWeapons::Shotgun).Pack, Arsenal->Room(UHabershamWeapons::Shotgun));
		TestTap(EKeys::E);
		TestWait = 5;
		TestStep = 10;
		break;
	case 10:
		Check(Arsenal->Spare(UHabershamWeapons::Shotgun) == Before + Shots && Shots > 0 && Pickups.Last().bTaken, FString::Printf(TEXT("E takes them (%d)"), Shots));
		{
			// By walking over: health within 2 ft, not from farther off, and not when you are well.
			const FVector Feet = HabershamCoords::ToUE(Walker->FeetPosition()), Off = Walker->GetActorRightVector();
			ClearPickups();
			AddPickup(HealthKind, false, Feet + Off * 55.0);
			AddPickup(HealthKind, false, Feet - Off * 75.0);
			PlayerHealth = 100.0f;
			WalkOver();
			Check(!Pickups[0].bTaken, TEXT("a health kit stays where it is while you are well"));
			PlayerHealth = 30.0f;
			WalkOver();
			Check(Pickups[0].bTaken && !Pickups[1].bTaken && FMath::Abs(PlayerHealth - 70.0f) < 0.1f, FString::Printf(TEXT("hurt, you take it up from 55 cm, and not the one 75 cm off (health %.0f)"), PlayerHealth));
			int32 Health = 0, Drops = 0;
			for (int32 K = 0; K < 3000; ++K) { if (DropFrom(Feet + Off * 500.0)) { ++Drops; Health += Pickups.Last().IsHealth() ? 1 : 0; } }
			Check(Drops > 230 && Drops < 370 && Health > Drops / 3 && Health < Drops * 2 / 3, FString::Printf(TEXT("%d of 3000 zombies leave something, %d of them health"), Drops, Health));
			ClearPickups();
			PlayerHealth = 100.0f;
		}
		TestTap(EKeys::Nine);
		TestKey(EKeys::RightMouseButton, true);
		TestWait = 90;
		TestStep = 11;
		break;
	case 11:
		Check(IsScoped() && Walker->BodycamFov < 20.0, FString::Printf(TEXT("the right button looks through the scope (%.0f degrees)"), Walker->BodycamFov));
		TestKey(EKeys::RightMouseButton, false);
		TestTap(EKeys::One);
		TestWait = 90;
		TestStep = 12;
		break;
	case 12:
		Check(!IsScoped() && FMath::Abs(Walker->BodycamFov - 87.0) < 1.0 && Arsenal->Held() == UHabershamWeapons::None, TEXT("1 is the flashlight again"));
		Waited = 0;
		TestStep = 13;
		break;
	case 13:
		if (!Zombie && ++Waited < 60 * 30) { return; }
		Check(Zombie && !Zombie->IsDead() && Zombie->Health > 99.0f, FString::Printf(TEXT("another one comes (%.0f s)"), Waited / 60.0));
		Check(!Zombie || Corpses.Num() == 0 || Zombie->GetMesh()->GetSkeletalMeshAsset() != Corpses[0]->GetMesh()->GetSkeletalMeshAsset(), FString::Printf(TEXT("the next one looks different: %s"), Zombie ? *GetNameSafe(Zombie->GetMesh()->GetSkeletalMeshAsset()) : TEXT("none")));
		if (!Zombie) { EndTest(false); return; }
		{
			FZombieBlow B;
			B.Amount = 60.0f;
			B.From = Zombie->Feet() + FVector(200, 0, 150);
			B.Dir = FVector(-1, 0, 0);
			B.How = FZombieBlow::Buckshot;
			B.Limb = AHabershamZombie::ShinL;
			B.At = Zombie->GetMesh()->GetSocketLocation(TEXT("calf_l"));
			Before = HitMarks ? HitMarks->NumStains() : 0;
			ZombieHurtBy(Zombie, B);
		}
		TestWait = 60 * 3;
		TestStep = 14;
		break;
	case 14:
		Check(Zombie && !Zombie->IsDead() && Zombie->MovesAs() == AHabershamZombie::Crawler, TEXT("shot in the leg it comes on crawling"));
		if (!Zombie) { EndTest(false); return; }
		{
			FZombieBlow B;
			B.Amount = 500.0f;
			B.From = Zombie->Feet() + FVector(400, 0, 150);
			B.How = FZombieBlow::Heavy;
			B.Limb = AHabershamZombie::Head;
			Zombie->Sever(AHabershamZombie::ForearmR, FVector(-1, 0, 0), false);
			ZombieHurtBy(Zombie, B);
			Check(Zombie->IsDead() && Zombie->HasLost(AHabershamZombie::Head) && Zombie->HasLost(AHabershamZombie::ForearmR) && !Zombie->HasLost(AHabershamZombie::UpperArmR), TEXT("the sniper rifle takes its head off"));
		}
		TestWait = 120;
		TestStep = 15;
		break;
	case 15:
		Check(HitMarks && HitMarks->NumStains() > Before + 6 && Pieces.Num() > 0 && Pieces.Num() <= MaxPieces, FString::Printf(TEXT("%d stains, %d pieces lying about"), HitMarks ? HitMarks->NumStains() - Before : -1, Pieces.Num()));
		SetZombieMode(false);
		Check(Pieces.Num() == 0, TEXT("the pieces are gone"));
		Check(!Zombie && Corpses.Num() == 0 && Pickups.Num() == 0 && !Arsenal->Has(UHabershamWeapons::Rifle), TEXT("off: bodies, weapons and ammo are gone"));
		EndTest(TestFailures == 0);
		break;
	default:
		break;
	}
}

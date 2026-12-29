// Breaking the buildings in zombie mode: the axe and the shotgun close by knock holes in walls, doors and windows, and a charge
// (G) blows a way through a wall or a floor. The ways the zombies take are looked at again round each hole. Everything stands
// again when zombie mode is turned off, when another game is started or when the date changes. How a record is cut is in View/ElementsBreak.cpp.
#include "Game/Habersham4DGameMode.h"
#include "Habersham4D.h"
#include "Data/HabershamCoords.h"
#include "Pawns/Bodycam.h"
#include "Pawns/WalkPawn.h"
#include "Pawns/Weapons.h"
#include "Pawns/ZombiePawn.h"
#include "Sim/ZombiePaths.h"
#include "View/ElementsActor.h"
#include "View/HitMarks.h"
#include "View/Rubble.h"
#include "Camera/CameraComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Dom/JsonObject.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Materials/MaterialInterface.h"
#include "RHI.h"
#include "RenderCore.h"

namespace
{
	constexpr double ChargeRadius = 125.0;
	constexpr double ChargeFuse = 4.0;
	constexpr double ChargeKills = 480.0;       // cm: zombies are hurt this far away
	constexpr double ChargeHurtsYou = 420.0;
	constexpr int32 MaxCharges = 6;
	const FCollisionObjectQueryParams Built(ECC_WorldStatic);
}

/** Knocks a hole and sees to all that follows from it. False when there is nothing there that breaks. */
bool AHabersham4DGameMode::Breach(const FHabershamHole& In, double Speed, int32 Dust)
{
	FHabershamHole Hole = In;
	double Top = 0.0;
	const bool bFloor = ThroughFloor(Hole, Top), bThrough = bFloor && !Hole.bSkin;
	const FHabershamBreak B = Reg->Break(Hole);
	if (!B.Any()) { return false; }
	BrokenT = T;
	BreachMs = B.Ms;
	for (const FHabershamBreak::FBit& W : B.Bits) { WoodSplit += W.Kind == 1 ? 1 : 0; }
	if (!Rubble) { Rubble = GetWorld()->SpawnActor<AHabershamRubble>(); }
	Rubble->Throw(B, Hole.At, bThrough ? FVector::DownVector : Hole.Normal, Hole.Radius * 0.8, Speed);
	if (bThrough) { Rubble->Dust(FVector(Hole.At.X, Hole.At.Y, Top - AHabershamElements::FloorDeep), FVector::DownVector, Dust, Hole.Radius * 0.9, Speed * 0.5); }
	Rubble->Dust(Hole.At, Hole.Normal, Dust, Hole.Radius * 0.9, Speed * 0.6);
	// A door goes with its frame.
	for (const FDoor& D : Doors)
	{
		if (Reg->IsVisibleRecord(D.Record) && B.Lost.Num() > 0 && Hole.Edge(HabershamCoords::ToUE(D.Opening.GetCenter()), 1.0) < 0.0) { Reg->Lose(D.Record); Reg->Flush(); }
	}
	bDoorCollisionDirty = true;
	DropFixedGlass();
	if (bThrough) { FloorOpened(Hole, Top); }
	for (const int32 I : B.Lost) { ZombiePaths.Opened(I); }
	ZombiePaths.Touch(B.Box);
	FieldWait = 0.0;
	if (FMath::Abs(Hole.Normal.Z) < 0.5) { WallHoles.Add(Hole); }
	LoosenBoards(Hole);
	FurnitureNear(Hole, B.Box);
	if (HitMarks) { HitMarks->Wipe([&Hole](const FVector& P) { return Hole.Edge(P, 1.05) < 0.0; }); }
	// What lay there falls.
	for (int32 I = 0, N = Pickups.Num(); I < N; ++I)
	{
		if (Pickups[I].bTaken || !B.Box.IsInside(Pickups[I].At)) { continue; }
		FHitResult H;
		const FVector At = Pickups[I].At;
		if (!GetWorld()->LineTraceSingleByObjectType(H, At + FVector(0, 0, 12), At - FVector(0, 0, 900), Built) || At.Z - H.ImpactPoint.Z < 14.0) { continue; }
		const int32 Kind = Pickups[I].Kind;
		const bool bAmmo = Pickups[I].bAmmo;
		HidePickup(Pickups[I]);
		Pickups[I].bTaken = true;
		AddPickup(Kind, bAmmo, H.ImpactPoint);
	}
	if (FMath::Abs(Hole.Normal.Z) > 0.7 && !Hole.bSkin)
	{
		for (int32 I = Corpses.Num() - 1; I >= 0; --I) { if (Corpses[I] && FVector::Dist2D(Corpses[I]->Feet(), Hole.At) < Hole.Radius && FMath::Abs(Corpses[I]->Feet().Z - Hole.At.Z) < 120.0) { Corpses[I]->Destroy(); Corpses.RemoveAt(I); } }
	}
	return true;
}

/** Everything stands again. */
void AHabersham4DGameMode::MendBuildings()
{
	for (FCharge& C : Laid) { if (C.Light.IsValid()) { C.Light->DestroyComponent(); } }
	Laid.Empty();
	if (ChargeMesh) { ChargeMesh->ClearInstances(); }
	if (Rubble) { Rubble->Clear(); }
	ClearBoards();
	WallHoles.Empty();
	ZombiePaths.ClearShafts();
	const TArray<FFloorWound> Were = FloorWounds;
	FloorWounds.Empty();
	const bool bMoved = bFurnitureMoved;
	if (bMoved || !bZombies || Reg->IsBroken()) { ClearFurniture(); }
	if (!Reg->IsBroken() && !bMoved) { return; }
	if (Reg->IsBroken())
	{
		Reg->MendBreaks();
		bDirty = true;
		Refresh();
	}
	BuildCollision();
	StepClear(&Were);
}

/** You stood in one of the holes, or where a sofa belongs: beside it, then. */
void AHabersham4DGameMode::StepClear(const TArray<FFloorWound>* Were)
{
	if (!OnFootForZombies()) { return; }
	const FVector Feet = HabershamCoords::ToUE(Walker->FeetPosition());
	const FCollisionShape Body = FCollisionShape::MakeCapsule(23.0f, 70.0f);
	const FCollisionQueryParams Q(TEXT("Mend"), false, Walker);
	auto Free = [&](const FVector& F) { return !GetWorld()->OverlapAnyTestByObjectType(F + FVector(0, 0, 82), FQuat::Identity, Built, Body, Q); };
	if (Free(Feet)) { return; }
	FVector On;
	bool bOn = false;
	if (Were)
	{
		FloorWounds = *Were;
		bOn = StandOnMended(Feet, On);
		FloorWounds.Empty();
	}
	if (bOn && Free(On)) { Walker->SetFeetPosition(HabershamCoords::FromUE(On)); Walker->GetCharacterMovement()->Velocity = FVector::ZeroVector; return; }
	for (double R = 15.0; R < 260.0; R += 15.0)
	{
		for (int32 K = 0; K < 16; ++K)
		{
			const FVector F = Feet + FRotator(0, K * 22.5, 0).Vector() * R;
			FHitResult H;
			if (!Free(F) || !GetWorld()->LineTraceSingleByObjectType(H, F + FVector(0, 0, 60), F - FVector(0, 0, 60), Built, Q)) { continue; }
			Walker->SetFeetPosition(HabershamCoords::FromUE(F));
			return;
		}
	}
}

/** The axe in a wall. */
bool AHabersham4DGameMode::Chop(const FVector& At, const FVector& Normal)
{
	const int32 WoodWas = WoodSplit;
	FHitResult Met;
	Met.ImpactPoint = At;
	Met.ImpactNormal = Normal;
	FVector On;
	if (AimsAtFloor(At, -Normal, 0.0, &Met, On))
	{
		if (!HitFloor(On, 1)) { return false; }
		if (WoodSplit > WoodWas && Planks < MaxPlanks) { ++Planks; ShowToast(FString::Printf(TEXT("A plank from the floor   (%d)"), Planks)); }
		Arsenal->Say(TEXT("SW_Splinter"), 0.9f, FMath::FRandRange(0.8f, 1.0f));
		return true;
	}
	FHabershamHole H;
	H.At = At;
	H.Normal = Normal;
	H.Radius = 38.0;
	H.Depth = 24.0;
	if (FMath::Abs(Normal.Z) < 0.5)      // low down it takes the wall away to the floor, nothing left to step over
	{
		FHitResult F;
		const FVector Off = At + Normal * 12.0;
		if (GetWorld()->LineTraceSingleByObjectType(F, Off, Off - FVector(0, 0, 70), Built)) { H.Down = FMath::Max(0.0, F.Distance - H.Radius * 0.5); }
	}
	H.Seed = FMath::VRand() * 300.0;
	const int32 Had = WoodSplit;
	if (!Breach(H, 230.0, 4)) { return false; }
	if (WoodSplit > Had && Planks < MaxPlanks) { ++Planks; ShowToast(FString::Printf(TEXT("A plank from the wall   (%d)"), Planks)); }
	Arsenal->Say(TEXT("SW_Splinter"), 0.9f, FMath::FRandRange(0.88f, 1.12f));
	return true;
}

/** Buckshot from close by, where most of it went in. */
bool AHabersham4DGameMode::BlowIn(const FVector& From, const TArray<FHitResult>& Walls)
{
	if (ShotAtFloor(From, Walls)) { return true; }
	if (Walls.Num() < 5) { return false; }
	FVector At = FVector::ZeroVector;
	for (const FHitResult& W : Walls) { At += W.ImpactPoint / Walls.Num(); }
	const FHitResult* Mid = &Walls[0];
	for (const FHitResult& W : Walls) { if (FVector::DistSquared(W.ImpactPoint, At) < FVector::DistSquared(Mid->ImpactPoint, At)) { Mid = &W; } }
	if (FVector::Dist(From, Mid->ImpactPoint) > 380.0) { return false; }
	FHabershamHole H;
	H.At = Mid->ImpactPoint;
	H.Normal = Mid->ImpactNormal;
	H.Radius = 31.0;
	H.Depth = 30.0;
	H.Seed = FMath::VRand() * 300.0;
	if (!Breach(H, 420.0, 6)) { return false; }
	Arsenal->Say(TEXT("SW_Splinter"), 0.7f, FMath::FRandRange(0.75f, 0.9f));
	return true;
}

/** G: a charge on the wall, the door or the floor you look at within reach, else at your feet. */
void AHabersham4DGameMode::LayCharge()
{
	if (Charges <= 0) { ShowToast(TEXT("No charges left. You get two more after each round.")); return; }
	const FVector From = Walker->Camera->GetComponentLocation(), D = Walker->Camera->GetForwardVector();
	const FCollisionQueryParams Q(TEXT("Charge"), false, Walker);
	FHitResult H;
	if (!GetWorld()->LineTraceSingleByObjectType(H, From, From + D * 230.0, Built, Q))
	{
		const FVector Ahead = From + D.GetSafeNormal2D() * 60.0;
		if (!GetWorld()->LineTraceSingleByObjectType(H, Ahead, Ahead - FVector(0, 0, 300), Built, Q)) { return; }
	}
	FCharge C;
	C.At = H.ImpactPoint;
	C.Normal = H.ImpactNormal;
	C.Left = ChargeFuse;
	if (!ChargeMesh)
	{
		ChargeMesh = NewObject<UInstancedStaticMeshComponent>(Reg);
		ChargeMesh->SetupAttachment(Reg->GetRootComponent());
		ChargeMesh->SetMobility(EComponentMobility::Movable);
		ChargeMesh->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
		ChargeMesh->SetMaterial(0, LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Habersham4D/Materials/M_Element.M_Element")));
		ChargeMesh->SetNumCustomDataFloats(4);
		ChargeMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		ChargeMesh->RegisterComponent();
	}
	// Two blocks taped together, a timer on them.
	const FQuat Turn = FRotationMatrix::MakeFromXZ(C.Normal, FMath::Abs(C.Normal.Z) > 0.8 ? D.GetSafeNormal2D() : FVector::UpVector).ToQuat();
	auto Box = [&](const FVector& Mid, const FVector& Size, const FLinearColor& P)
	{
		const int32 N = ChargeMesh->AddInstance(FTransform(Turn, C.At + Turn.RotateVector(Mid + FVector(1.8, 0, 0)), Size / 100.0), true);
		ChargeMesh->SetCustomData(N, TArray<float>{ P.R, P.G, P.B, 0.0f }, true);
		C.Parts.Add(N);
	};
	Box(FVector(3, 0, 4.4), FVector(6, 24, 8), FLinearColor(0.42f, 0.36f, 0.22f));
	Box(FVector(3, 0, -4.4), FVector(6, 24, 8), FLinearColor(0.42f, 0.36f, 0.22f));
	Box(FVector(3, -8, 0), FVector(6.6, 3, 17.6), FLinearColor(0.02f, 0.02f, 0.02f));
	Box(FVector(3, 8, 0), FVector(6.6, 3, 17.6), FLinearColor(0.02f, 0.02f, 0.02f));
	Box(FVector(7, 0, 0), FVector(3, 8, 6), FLinearColor(0.05f, 0.05f, 0.06f));
	Box(FVector(8.7, 0, 0.6), FVector(0.4, 5.6, 2.4), FLinearColor(0.9f, 0.02f, 0.01f));
	UPointLightComponent* L = NewObject<UPointLightComponent>(Reg);
	L->SetupAttachment(Reg->GetRootComponent());
	L->SetMobility(EComponentMobility::Movable);
	L->SetIntensityUnits(ELightUnits::Candelas);
	L->SetLightColor(FLinearColor(1.0f, 0.05f, 0.02f));
	L->SetAttenuationRadius(260.0f);
	L->SetCastShadows(false);
	L->SetIntensity(0.0f);
	L->RegisterComponent();
	L->SetWorldLocation(C.At + C.Normal * 20.0);
	C.Light = L;
	Laid.Add(MoveTemp(C));
	if (InRounds()) { --Charges; }       // walking about you may try as many as you like
	Arsenal->Say(TEXT("SW_Take"), 0.9f, 0.8f);
	ShowToast(TEXT("Charge set: get back!"));
}

void AHabersham4DGameMode::TickCharges(float Dt)
{
	if (BlastLight)
	{
		BlastLeft -= Dt;
		BlastLight->SetVisibility(BlastLeft > 0.0f);
		if (BlastLeft > 0.0f) { BlastLight->SetIntensity(2200.0f * FMath::Square(BlastLeft / 0.35f)); }
	}
	for (int32 I = Laid.Num() - 1; I >= 0; --I)
	{
		FCharge& C = Laid[I];
		const double Had = C.Left;
		C.Left -= Dt;
		// Beeps that come closer together.
		C.Beep -= Dt;
		if (C.Beep <= 0.0 && C.Left > 0.05)
		{
			C.Beep = FMath::Lerp(0.09, 0.55, FMath::Clamp(C.Left / ChargeFuse, 0.0, 1.0));
			C.Lit = 0.07;
			Arsenal->Say(TEXT("SW_Beep"), 0.5f * (float)FMath::GetMappedRangeValueClamped(FVector2D(200.0, 1800.0), FVector2D(1.0, 0.15), FVector::Dist(C.At, Walker->Camera->GetComponentLocation())), Had < 1.0 ? 1.2f : 1.0f);
		}
		C.Lit -= Dt;
		if (C.Light.IsValid()) { C.Light->SetIntensity(C.Lit > 0.0 ? 5.0f : 0.25f); }
		if (C.Left > 0.0) { continue; }
		const FCharge Goes = C;
		for (const int32 P : C.Parts) { ChargeMesh->UpdateInstanceTransform(P, FTransform(FQuat::Identity, C.At, FVector::ZeroVector), true, true, true); }
		if (C.Light.IsValid()) { C.Light->DestroyComponent(); }
		Laid.RemoveAt(I);
		if (Laid.Num() == 0) { ChargeMesh->ClearInstances(); }
		Explode(Goes.At, Goes.Normal);
	}
}

void AHabersham4DGameMode::Explode(const FVector& At, const FVector& Normal)
{
	FHabershamHole H;
	H.At = At;
	H.Normal = Normal;
	H.Radius = ChargeRadius;
	H.Depth = FMath::Abs(Normal.Z) > 0.7 ? 75.0 : 55.0;
	H.Seed = FMath::VRand() * 300.0;
	if (FMath::Abs(Normal.Z) < 0.5)      // on a wall: open down to the floor
	{
		FHitResult F;
		const FVector Off = At + Normal * 40.0;
		if (GetWorld()->LineTraceSingleByObjectType(F, Off, Off - FVector(0, 0, 260), Built)) { H.Down = FMath::Max(0.0, F.Distance - ChargeRadius * 0.6); }
	}
	Breach(H, 720.0, 26);
	Flash(At, Normal);
	const FVector Eye = Walker->Camera->GetComponentLocation();
	const double Away = FVector::Dist(At, Eye);
	Arsenal->Say(TEXT("SW_Blast"), (float)FMath::GetMappedRangeValueClamped(FVector2D(400.0, 5000.0), FVector2D(1.0, 0.25), Away), FMath::FRandRange(0.95f, 1.05f));
	NoiseLeft = 2.0;
	// Zombies and you. A floor between spares both.
	for (AHabershamZombie* Z : AllZombies())
	{
		const FVector Mid = Z->GetActorLocation();
		const double D = FVector::Dist(Mid, At);
		if (D > ChargeKills || FMath::Abs(Mid.Z - At.Z) > 260.0) { continue; }
		FZombieBlow B;
		B.Amount = (float)(HealthIn(FMath::Max(1, Game.Number)) * 2.2 * (1.0 - D / ChargeKills)) + 60.0f;
		B.From = At - (Mid - At).GetSafeNormal() * 40.0;
		B.At = Mid + FVector(0, 0, 20);
		B.Dir = (Mid - At + FVector(0, 0, 60)).GetSafeNormal();
		B.bHeavy = true;
		B.How = FZombieBlow::Buckshot;
		B.bBlast = true;
		B.Limb = D < 260.0 ? FMath::RandRange(1, AHabershamZombie::NumLimbs - 1) : 0;
		HitMarks->Bleed(B.At, B.Dir, 18);
		ZombieHurtBy(Z, B);
	}
	const double Felt = 1.0 - Away / ChargeHurtsYou;
	if (Bodycam && Away < 1500.0) { Bodycam->Jolt(); }
	if (Felt > 0.0 && DeadFor < 0.0 && Game.Phase != ERound::Over)
	{
		PlayerHealth = FMath::Max(0.0f, PlayerHealth - (float)(130.0 * Felt));
		SinceBlow = 0.0;
		ZombieHurt = 1.0f;
		if (PlayerHealth <= 0.0f) { DeadFor = 0.0; ++ZombieDeaths; }
	}
}

FString AHabersham4DGameMode::ChargeText() const
{
	if (!Arsenal || !Arsenal->IsLoaded()) { return FString(); }
	const FString Wood = FString::Printf(TEXT("%d plank%s        "), Planks, Planks == 1 ? TEXT("") : TEXT("s"));
	return Wood + (InRounds() ? FString::Printf(TEXT("G   %d charge%s"), Charges, Charges == 1 ? TEXT("") : TEXT("s")) : FString(TEXT("G   charge")));
}

void AHabersham4DGameMode::MoreCharges(int32 Count) { Charges = FMath::Min(MaxCharges, Charges + Count); }

/** For the shot list: "holes": [[x, y, z, normal x, y, z, radius, depth, down], ...] in the data frame, meters; "boom": seconds since a charge went off at the first of them. */
void AHabersham4DGameMode::PoseHoles(const TSharedPtr<FJsonObject>& Shot)
{
	const TArray<TSharedPtr<FJsonValue>>* A = nullptr;
	if (!Shot->TryGetArrayField(TEXT("holes"), A)) { return; }
	if (CollisionT != T) { BuildCollision(); }
	FMath::RandInit(77);
	for (const auto& One : *A)
	{
		const TArray<TSharedPtr<FJsonValue>>& V = One->AsArray();
		auto N = [&V](int32 K) { return V.IsValidIndex(K) ? V[K]->AsNumber() : 0.0; };
		FHabershamHole H;
		H.At = HabershamCoords::ToUE(FVector(N(0), N(1), N(2)));
		H.Normal = HabershamCoords::DirToUE(FVector(N(3), N(4), N(5))).GetSafeNormal();
		H.Radius = N(6) * 100.0;
		H.Depth = N(7) * 100.0;
		H.Down = N(8) * 100.0;
		H.Seed = FMath::VRand() * 300.0;
		Breach(H, 4.0 * H.Radius + 150.0, 0);
	}
}

void AHabersham4DGameMode::PoseBoom(const TSharedPtr<FJsonObject>& Shot)
{
	const TArray<TSharedPtr<FJsonValue>>* A = nullptr;
	double Boom = 0.0;
	if (!Shot->TryGetNumberField(TEXT("boom"), Boom) || !Shot->TryGetArrayField(TEXT("holes"), A) || A->Num() == 0) { return; }
	const TArray<TSharedPtr<FJsonValue>>& V = (*A)[0]->AsArray();
	const FVector At = HabershamCoords::ToUE(FVector(V[0]->AsNumber(), V[1]->AsNumber(), V[2]->AsNumber())), N = HabershamCoords::DirToUE(FVector(V[3]->AsNumber(), V[4]->AsNumber(), V[5]->AsNumber())).GetSafeNormal();
	Flash(At, N);
	Rubble->Dust(At, N, 26, 110.0, 430.0);
	ShotAfter = Boom;
}

/** What a charge looks like when it goes off. */
void AHabersham4DGameMode::Flash(const FVector& At, const FVector& Normal)
{
	if (!Rubble) { Rubble = GetWorld()->SpawnActor<AHabershamRubble>(); }
	Rubble->Fireball(At + Normal * 30.0);
	if (!BlastLight)
	{
		BlastLight = NewObject<UPointLightComponent>(Reg);
		BlastLight->SetupAttachment(Reg->GetRootComponent());
		BlastLight->SetMobility(EComponentMobility::Movable);
		BlastLight->SetIntensityUnits(ELightUnits::Candelas);
		BlastLight->SetLightColor(FLinearColor(1.0f, 0.55f, 0.22f));
		BlastLight->SetAttenuationRadius(2600.0f);
		BlastLight->SetCastShadows(false);
		BlastLight->RegisterComponent();
	}
	BlastLight->SetWorldLocation(At + Normal * 70.0);
	BlastLeft = 0.35f;
}

// ---------------------------------------------------------------- test.bat breach

void AHabersham4DGameMode::TestBreach()
{
	static FVector You, Far, Wall, Out;
	static int32 Waited = 0, Frames = 0, Boxes = 0, Seen = 0, Holes = 0;
	static double Clock = 0.0, Worst = 0.0, Last = 0.0, Ms = 0.0, WorstMs = 0.0, Before = 0.0;
	auto Walk = [this](const FVector& A, const FVector& B)
	{
		const int32 From = ZombiePaths.Nearest(A), To = ZombiePaths.Nearest(B);
		if (From < 0 || To < 0) { return -1.0; }
		ZombiePaths.Begin(From, To, 20000.0, 60000);
		ZombiePaths.Step(1e6);
		return ZombiePaths.Reached() ? ZombiePaths.CostTo(To) / 100.0 : -1.0;
	};
	auto Count = [this]() { int32 N = 0; for (int32 I = 0; I < Reg->Num(); ++I) { N += Reg->IsVisibleRecord(I) ? 1 : 0; } return N; };
	auto AimAt = [this](const FVector& At)
	{
		const FVector D = HabershamCoords::DirFromUE(At - HabershamCoords::ToUE(Walker->EyePosition())).GetSafeNormal();
		Walker->TurnTo(FMath::RadiansToDegrees(FMath::Atan2(-D.X, -D.Z)), FMath::RadiansToDegrees(FMath::Asin(D.Y)));
	};
	PlayerHealth = 100.0f;
	switch (TestStep)
	{
	case 0:
	{
		T = T1;
		int32 Unit = 0;
		for (int32 I = 0; I < Apartments.Num(); ++I) { FString L; Apartments[I]->TryGetStringField(TEXT("level"), L); if (L == TEXT("L2")) { Unit = I; break; } }
		EnterWalk(Unit, false);
		SetAllDoors(false);
		SetZombieMode(true);
		for (FDoor& D : Doors) { D.Open = 0.0; PoseDoor(D); }
		Reg->Flush();
		TestWait = 20;
		TestStep = 1;
		break;
	}
	case 1:    // a wall with a room on both sides and a long way round
	{
		if (!Arsenal || !Arsenal->IsLoaded()) { UE_LOG(LogHabersham, Display, TEXT("  no weapons here: nothing to check")); SetZombieMode(false); EndTest(TestFailures == 0); return; }
		Boxes = Reg->NumCollisionBoxes();
		Seen = Count();
		You = HabershamCoords::ToUE(Walker->FeetPosition());
		const double Home = You.Z;
		TArray<TPair<int32, double>> F;
		ZombiePaths.Begin(ZombiePaths.Nearest(You), -1, 1200.0, 60000);
		ZombiePaths.Step(1e6);
		ZombiePaths.Found(F);
		FMath::RandInit(5);
		Before = 0.0;
		for (int32 K = 0; K < 1500 && F.Num() > 0; ++K)
		{
			const FVector A = ZombiePaths.SpotAt(F[FMath::RandHelper(F.Num())].Key), Up(0, 0, 110);
			if (FMath::Abs(A.Z - Home) > 3.0) { continue; }
			for (int32 D = 0; D < 4; ++D)
			{
				const FVector Dir = FRotator(0, Walker->GetActorRotation().Yaw + 90.0 * D, 0).Vector();
				FHitResult H, H2;
				if (!GetWorld()->LineTraceSingleByObjectType(H, A + Up, A + Up + Dir * 130.0, Built)) { continue; }
				const FVector N = -H.ImpactNormal, B = H.ImpactPoint - Up + N * 90.0;
				if (FMath::Abs(N.Z) > 0.1 || ZombiePaths.Nearest(B) < 0 || FMath::Abs(ZombiePaths.SpotAt(ZombiePaths.Nearest(B)).Z - Home) > 3.0) { continue; }
				if (GetWorld()->LineTraceSingleByObjectType(H2, H.ImpactPoint - N * 5.0, H.ImpactPoint - N * 260.0, Built) || GetWorld()->LineTraceSingleByObjectType(H2, B + Up, B + Up + N * 160.0, Built)) { continue; }
				// one wall, not the two back to back between apartments: ten chops are meant for one
				FHitResult Back;
				if (!GetWorld()->LineTraceSingleByObjectType(Back, B + Up, H.ImpactPoint, Built) || FVector::DotProduct(Back.ImpactPoint - H.ImpactPoint, N) > 25.0) { continue; }
				// room for a body on both sides: a kitchen counter is lower than the lines above, and nobody gets past it
				FHitResult Body;
				const FVector Mid(0, 0, 95), Face = H.ImpactPoint - Up + Mid;
				const double Deep = FVector::DotProduct(Back.ImpactPoint - H.ImpactPoint, N);
				const FCollisionShape Fits = FCollisionShape::MakeCapsule(23.0, 55.0);
				if (GetWorld()->SweepSingleByObjectType(Body, Face - N * 110.0, Face - N * 28.0, FQuat::Identity, Built, Fits) || GetWorld()->SweepSingleByObjectType(Body, Face + N * 90.0, Face + N * (Deep + 28.0), FQuat::Identity, Built, Fits)) { continue; }
				// no furniture on either side, which would take the blows or stand in the hole: that is test.bat furniture
				if (MovableOver(H.ImpactPoint - Up, FMath::RadiansToDegrees(FMath::Atan2(N.Y, N.X)), FVector2D(150.0, 70.0), 200.0) >= 0) { continue; }
				const double W = Walk(A, B);
				if (W > Before) { Before = W; Wall = H.ImpactPoint; Out = -N; Far = B; You = Wall - Up + Out * 110.0; }
			}
		}
		const FVector O = HabershamCoords::FromUE(Wall), N = HabershamCoords::DirFromUE(Out);
		Check(Before > 6.0, FString::Printf(TEXT("a wall at %.2f %.2f %.2f (faces %.2f %.2f), %.1f m of walking to its other side"), O.X, O.Y, O.Z, N.X, N.Z, Before));
		Walker->SetFeetPosition(HabershamCoords::FromUE(You));
		Arsenal->Give(UHabershamWeapons::Axe);
		Arsenal->Take(UHabershamWeapons::Axe);
		Zombie = nullptr;
		Holes = Waited = 0;
		TestWait = 60;
		TestStep = 2;
		break;
	}
	case 2:    // through it with the axe: at three heights, a little to each side
	{
		const FVector Side = FVector::CrossProduct(Out, FVector::UpVector);
		if (Holes < 10)
		{
			const double Heights[] = { 150.0, 95.0, 45.0 };
			AimAt(FVector(Wall.X, Wall.Y, You.Z + Heights[Holes % 3]) + Side * (Holes >= 6 ? 0.0 : Holes >= 3 ? 24.0 : -24.0));
			static int32 Style = -1, Same = 0, Kinds = 0, Bites = 0;
			static bool bBit = false;
			static double Sways = 0.0;
			if (Holes == 0 && Waited == 0) { Style = -1; Same = Kinds = Bites = 0; Sways = 0.0; }
			if (Waited == 0) { Before = Reg->NumParts(); bBit = false; }
			bBit |= Arsenal->IsStuck();
			Sways = FMath::Max(Sways, (double)FMath::Max(FMath::Abs(Bodycam->Nudge.Yaw), FMath::Abs(Bodycam->Nudge.Pitch)));
			if (Waited == 74)
			{
				Same += Arsenal->AxeSwing() == Style ? 1 : 0;
				Style = Arsenal->AxeSwing();
				Kinds |= 1 << Style;
				Bites += bBit ? 1 : 0;
			}
			if (Waited == 2) { TestTap(EKeys::LeftMouseButton); }
			if (++Waited < 75) { return; }
			Waited = 0;
			++Holes;
			const double Through = Walk(You, Far);
			if (Through < 0.0 || Through > 4.0) { return; }
			Check(Holes <= 9, FString::Printf(TEXT("%d chops with the axe and you can walk through (%.1f m)"), Holes, Through));
			Check(Same == 0 && FMath::CountBits((uint64)Kinds) >= 2, FString::Printf(TEXT("%d different swings, never the same twice in a row"), (int32)FMath::CountBits((uint64)Kinds)));
			Check(Bites >= Holes - 1 && Sways > 2.0 && Sways < 10.0, FString::Printf(TEXT("the axe stuck in the wall %d of %d times; the view turned up to %.1f degrees with it"), Bites, Holes, Sways));
		}
		else { Check(false, TEXT("the axe opened no way through in ten chops")); }
		Check(Reg->IsBroken() && Rubble && Rubble->NumLying() > 20, FString::Printf(TEXT("%d parts drawn in place of what was hit, %d pieces of rubble; %.1f ms for the last chop"), Reg->NumParts(), Rubble ? Rubble->NumLying() : 0, BreachMs));
		Waited = 0;
		TestStep = 3;
		break;
	}
	case 3:    // a zombie on the other side comes through the hole; it is a long way round
		if (!Zombie || bZombiePlacing) { if (++Waited > 3000) { Check(false, TEXT("no zombie came")); TestStep = 4; } return; }
		if (Frames == 0)
		{
			Zombie->PlaceAt(Far, 0.0);
			Zombie->Mood = AHabershamZombie::EMood::Chase;
			Holes = ZombieBlows;
			Waited = 0;
			Frames = 1;
			return;
		}
		if (Zombie->Mood == AHabershamZombie::EMood::Idle || Zombie->Mood == AHabershamZombie::EMood::Wander) { Zombie->Mood = AHabershamZombie::EMood::Chase; }
		if (ZombieBlows == Holes && ++Waited < 60 * 20) { return; }
		Check(ZombieBlows > Holes && Waited < 60 * 6, FString::Printf(TEXT("a zombie comes through the hole and strikes after %.1f s"), Waited / 60.0));
		Frames = 0;
		TestStep = 4;
		break;
	case 4:    // everything stands again, also when you are in the hole
	{
		Walker->SetFeetPosition(HabershamCoords::FromUE(FVector(Wall.X, Wall.Y, You.Z + 2.0) - Out * 7.0));
		MendBuildings();
		const FVector Now = HabershamCoords::ToUE(Walker->FeetPosition());
		Check(FMath::Abs(FVector::DotProduct(Now - Wall, Out)) > 18.0 && FVector::Dist2D(Now, Wall) < 200.0, FString::Printf(TEXT("you are put beside the wall you stood in (%.0f cm from it)"), FVector::DotProduct(Now - Wall, Out)));
		Walker->SetFeetPosition(HabershamCoords::FromUE(You));
		Check(!Reg->IsBroken() && Reg->NumLost == 0 && Reg->NumCollisionBoxes() == Boxes && Count() == Seen, FString::Printf(TEXT("mended: %d of %d walls to bump into, %d of %d things there"), Reg->NumCollisionBoxes(), Boxes, Count(), Seen));
		Before = Walk(You, Far);
		Check(Before > 6.0, FString::Printf(TEXT("and it is a long way round again (%.1f m)"), Before));
		Arsenal->Give(UHabershamWeapons::Shotgun);
		Arsenal->Take(UHabershamWeapons::Shotgun);
		AimAt(Wall);
		TestWait = 60;
		TestStep = 5;
		break;
	}
	case 5:
		AimAt(Wall);
		if (Zombie) { Zombie->PlaceAt(You + FVector(0, 0, -50000), 0.0); }
		TestTap(EKeys::LeftMouseButton);
		TestWait = 10;
		TestStep = 6;
		break;
	case 6:
	{
		Check(Reg->IsBroken(), FString::Printf(TEXT("the shotgun from 1 m leaves a hole (%d parts, %.1f ms)"), Reg->NumParts(), BreachMs));
		MendBuildings();
		// A charge with the key, on the wall, and a zombie near it.
		AimAt(Wall);
		Holes = ZombieKills;
		if (Zombie) { Zombie->PlaceAt(Far, 0.0); Zombie->Mood = AHabershamZombie::EMood::Idle; }
		TestTap(EKeys::G);
		TestWait = 6;
		TestStep = 7;
		break;
	}
	case 7:
		Check(Laid.Num() == 1, TEXT("G sets a charge on the wall"));
		if (Laid.Num() == 1) { const FVector P = Laid[0].At; Check(FVector::Dist(P, Wall) < 60.0, FString::Printf(TEXT("where you look (%.0f cm off)"), FVector::Dist(P, Wall))); }
		Waited = 0;
		TestStep = 8;
		break;
	case 8:
	{
		if (Zombie && !Zombie->IsDead()) { Zombie->PlaceAt(Far, 0.0); }
		if (Laid.Num() > 0 && ++Waited < 60 * 8) { return; }
		Check(Waited > 60 * 3 && Waited < 60 * 5, FString::Printf(TEXT("it goes off after %.1f s"), Waited / 60.0));
		const double Through = Walk(You, Far);
		Check(Through > 0.0 && Through < 4.0, FString::Printf(TEXT("and there is a way through (%.1f m; %d parts, %.1f ms)"), Through, Reg->NumParts(), BreachMs));
		Check(ZombieKills > Holes, TEXT("the zombie beside it is dead"));
		Check(SinceBlow < 0.1, TEXT("it hurts you too, that close"));
		// And one through the floor.
		Explode(You + Out * 60.0, FVector::UpVector);
		FHitResult H;
		GetWorld()->LineTraceSingleByObjectType(H, You + Out * 60.0 + FVector(0, 0, 40), You + Out * 60.0 - FVector(0, 0, 900), Built);
		Check(H.Distance > 250.0, FString::Printf(TEXT("a charge on the floor opens it: %.1f m down (%.1f ms)"), H.Distance / 100.0 - 0.4, BreachMs));
		SetZombieMode(false);
		TestWait = 5;
		TestStep = 9;
		break;
	}
	case 9:
		Check(!Reg->IsBroken() && Reg->NumLost == 0 && Count() == Seen && (!Rubble || Rubble->NumLying() == 0), FString::Printf(TEXT("zombie mode off: everything stands again (%d of %d things)"), Count(), Seen));
		if (!FParse::Param(FCommandLine::Get(), TEXT("speed"))) { EndTest(TestFailures == 0); return; }
		TestStep = 10;
		break;
	case 10:   // -speed: a crowd round you, with -holes a charge every other second near you
		FParse::Value(FCommandLine::Get(), TEXT("alive="), MaxAlive);
		StartRounds();
		Waited = Frames = Holes = 0;
		Ms = WorstMs = 0.0;
		TestStep = 11;
		break;
	case 11:
		if (SpawnSpots.Num() == 0 && ++Waited < 1800) { return; }
		Game.Number = 7;
		Game.Phase = ERound::Fight;
		Game.ToCome = ZombiesIn(7) - Crowd.Num();
		Waited = 0;
		Clock = Last = FPlatformTime::Seconds();
		TestStep = 12;
		break;
	case 12:
	{
		++Waited;
		++Frames;
		const double Now = FPlatformTime::Seconds();
		Worst = Waited < 10 ? 0.0 : FMath::Max(Worst, (Now - Last) * 1000.0);
		Last = Now;
		const FVector P = HabershamCoords::ToUE(Walker->FeetPosition());
		static const bool bHoles = FParse::Param(FCommandLine::Get(), TEXT("holes"));
		if (bHoles && Waited > 60 * 45 && Waited % 90 == 0 && Holes < 40)
		{
			FHitResult H;
			const FVector D = FRotator(0, FMath::FRandRange(0.0, 360.0), 0).Vector();
			FVector From = P + FVector(0, 0, 110) + D * FMath::FRandRange(0.0, 700.0);
			if (GetWorld()->LineTraceSingleByObjectType(H, From, From + D * 1500.0, Built))
			{
				FHabershamHole O;
				O.At = H.ImpactPoint; O.Normal = H.ImpactNormal; O.Radius = 125; O.Depth = 55; O.Seed = FMath::VRand() * 300;
				BreachMs = 0.0;
				if (Breach(O, 720.0, 26)) { ++Holes; Ms += BreachMs; WorstMs = FMath::Max(WorstMs, BreachMs); Rubble->Fireball(H.ImpactPoint); }
			}
		}
		if (Waited % 600 == 0)
		{
			int32 Close = 0, Lost = 0;
			for (const AHabershamZombie* Z : AllZombies()) { Close += FVector::Dist(Z->Feet(), P) < 450.0 ? 1 : 0; Lost += Z->Lost > 1.0 ? 1 : 0; }
			UE_LOG(LogHabersham, Display, TEXT("    %3d s: %d there, %d close, %d without a way; %d holes, %d parts; %.1f ms a frame, worst %.1f; game %.1f, draw %.1f, GPU %.1f ms"), Waited / 60, AllZombies().Num(), Close, Lost, Holes, Reg->NumParts(),
				(Now - Clock) * 1000.0 / Frames, Worst, FPlatformTime::ToMilliseconds(GGameThreadTime), FPlatformTime::ToMilliseconds(GRenderThreadTime), FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles()));
			Clock = Now;
			Frames = 0;
			Worst = 0.0;
		}
		if (Waited < 60 * 120) { return; }
		if (Holes > 0) { UE_LOG(LogHabersham, Display, TEXT("    a hole takes %.1f ms, at worst %.1f"), Ms / Holes, WorstMs); }
		SetZombieMode(false);
		EndTest(TestFailures == 0);
		break;
	}
	default:
		break;
	}
}

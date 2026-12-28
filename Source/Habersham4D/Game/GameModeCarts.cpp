// Golf carts, for fun: one parked in each cart stall (Structure D and the bays at buildings 12 and 13, each
// under its type M light from E2.20), shown once its stall is built. Walk up, E to drive, E or Esc to get out.
// The cart (Pawns/CartPawn) collides with what the walker collides with on the current date.
#include "Game/Habersham4DGameMode.h"
#include "Habersham4D.h"
#include "Data/HabershamCoords.h"
#include "View/ElementsActor.h"
#include "Sim/SiteGround.h"
#include "Pawns/CartPawn.h"
#include "Pawns/WalkPawn.h"
#include "Game/HabershamPlayerController.h"
#include "Engine/World.h"
#include "Engine/StaticMesh.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Dom/JsonObject.h"

const TCHAR* AHabersham4DGameMode::CartHelp = TEXT("<help>Golf cart: W or Up for gas, S or Down to back up, A / D or Left / Right to steer, Space to brake.  V switches between the chase camera and the driver's seat.  E or Esc gets out.  [ and ] step a week; the cart stops at whatever is built that day.</>");

namespace
{
	FString CartStr(const TSharedPtr<FJsonObject>& O, const TCHAR* Key)
	{
		FString S;
		O->TryGetStringField(Key, S);
		return S;
	}

	bool IsStubUp(const TSharedPtr<FJsonObject>& O)
	{
		const TArray<TSharedPtr<FJsonValue>>* Tags = nullptr;
		if (!O->TryGetArrayField(TEXT("tags"), Tags)) { return false; }
		for (const TSharedPtr<FJsonValue>& T : *Tags)
		{
			if (T->Type == EJson::String && T->AsString().Contains(TEXT("stub up"))) { return true; }
		}
		return false;
	}

	FVector Flat(const FVector& V) { return FVector(V.X, 0.0, V.Z); }
}

AHabershamCartPawn* AHabersham4DGameMode::Cart(int32 Index) const
{
	return Carts.IsValidIndex(Index) ? Carts[Index].Get() : nullptr;
}

void AHabersham4DGameMode::BuildCarts()
{
	Carts.Reset();
	CartLight.Reset();
	TArray<int32> StallLights, Stubs;
	for (int32 I = 0; I < Reg->Num(); ++I)
	{
		const TSharedPtr<FJsonObject>& R = Reg->Records[I];
		if (CartStr(R, TEXT("fixture")) == TEXT("disk_light_M")) { StallLights.Add(I); }
		else if (IsStubUp(R)) { Stubs.Add(I); }
	}
	if (StallLights.Num() == 0) { return; }
	UMaterialInterface* Mat = nullptr;
	// The product model (Scripts/remakes), in real size with its own materials; -oldcart or a missing file: the drawn one.
	UStaticMesh* Mesh = FParse::Param(FCommandLine::Get(), TEXT("oldcart")) ? nullptr
		: LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Remakes/Mesh/SM_golf_cart.SM_golf_cart"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	const bool bProduct = Mesh != nullptr;
	UStaticMesh* Wheel = bProduct ? LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Remakes/Mesh/SM_golf_cart_wheel.SM_golf_cart_wheel")) : nullptr;
	UStaticMesh* SteerWheel = bProduct ? LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Remakes/Mesh/SM_golf_cart_steer.SM_golf_cart_steer")) : nullptr;
	if (!Mesh) { Mesh = Reg->ModelMesh(TEXT("golf_cart"), Mat); }
	if (!Mesh)
	{
		UE_LOG(LogHabersham, Error, TEXT("No golf cart model (golf_cart_v2.glb in the fixtures folder): the carts are left out"));
		return;
	}
	const double HalfLen = AHabershamCartPawn::Length / 200.0;   // meters
	for (int32 I : StallLights)
	{
		const FString B = CartStr(Reg->Records[I], TEXT("building"));
		const FVector C = Reg->CenterOf(I);
		// The row of stalls runs toward the nearest other cart light; the charger stub up is to one side of it.
		FVector Row(1, 0, 0);
		double Best = 1e9;
		for (int32 J : StallLights)
		{
			if (J == I || CartStr(Reg->Records[J], TEXT("building")) != B) { continue; }
			const FVector D = Flat(Reg->CenterOf(J) - C);
			if (D.Size() < Best) { Best = D.Size(); Row = D.GetSafeNormal(); }
		}
		FVector Nose(-Row.Z, 0.0, Row.X);
		double Out = 0.0;
		Best = 1e9;
		for (int32 J : Stubs)
		{
			if (CartStr(Reg->Records[J], TEXT("building")) != B) { continue; }
			const FVector D = Flat(Reg->CenterOf(J) - C);
			if (D.Size() >= Best) { continue; }
			Best = D.Size();
			const FVector P = D - Row * FVector::DotProduct(D, Row);
			if (P.Size() > 0.05) { Nose = P.GetSafeNormal(); Out = P.Size(); }
		}
		// Nose in toward the charger, 45 cm past the line of stub ups (they stand beside the cart): the tail is clear of
		// Structure D's gates and the nose of the condensers at buildings 12 and 13.
		const FVector At = C + Nose * (Out + 0.45 - HalfLen);
		FVector G(At.X, C.Y - 3.0, At.Z);
		FVector Hit;
		if (Ground && Ground->RayHit(FVector(At.X, C.Y - 0.3, At.Z), FVector(0, -1, 0), 20.0, Hit)) { G.Y = Hit.Y; }
		FActorSpawnParameters SP;
		SP.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		AHabershamCartPawn* Ca = GetWorld()->SpawnActor<AHabershamCartPawn>(AHabershamCartPawn::StaticClass(), HabershamCoords::ToUE(G), FRotator::ZeroRotator, SP);
		if (!Ca) { continue; }
		Ca->PavedZ = [this](const FVector& W)
		{
			const FVector D = HabershamCoords::FromUE(W);
			if (!Ground || !Ground->IsBuilt()) { return W.Z; }
			return HabershamCoords::ToUE(D.X, Reg->PavedTop(D.X, D.Z, Ground->HeightAt(D.X, D.Z)), D.Z).Z;
		};
		Ca->Setup(Mesh, Mat, HabershamCoords::ToUE(G), HabershamCoords::DirToUE(Nose).Rotation().Yaw);
		if (Wheel && SteerWheel) { Ca->SetupWheels(Wheel, SteerWheel); }
		Carts.Add(Ca);
		CartLight.Add(I);
	}
	UE_LOG(LogHabersham, Log, TEXT("Golf carts: %d, %s model"), Carts.Num(), bProduct ? TEXT("product") : TEXT("drawn"));
}

void AHabersham4DGameMode::SettleCarts()
{
	CartsT = T;
	for (int32 K = 0; K < Carts.Num(); ++K)
	{
		if (!Carts[K]) { continue; }
		Carts[K]->bCollisionReady = T == CollisionT;
		if (K != Driving) { Carts[K]->Settle(); }
	}
}

void AHabersham4DGameMode::TickCarts(float DeltaSeconds)
{
	if (Carts.Num() == 0) { return; }
	const AHabershamPlayerController* PC = Controller();
	// Something else took the view (an apartment picked from the list, the overview): the cart is left where it is.
	if (Driving >= 0 && (!PC || PC->GetPawn() != Cart(Driving)))
	{
		if (AHabershamCartPawn* C = Cart(Driving)) { C->SetDriving(false); }
		Driving = -1;
	}
	for (int32 K = 0; K < Carts.Num(); ++K)
	{
		if (Carts[K]) { Carts[K]->SetActorHiddenInGame(K != Driving && !Engine.IsBuiltAt(CartLight[K], T, Opts.Mode)); }
	}
	CartNear = -1;
	if (Driving < 0 && (Walking >= 0 || bRoaming) && Walker->bActive && !Walker->bFlying)
	{
		const FVector Feet = HabershamCoords::ToUE(Walker->FeetPosition());
		double Best = 230.0;   // cm from the cart's middle: beside it or at either end
		for (int32 K = 0; K < Carts.Num(); ++K)
		{
			if (!Carts[K] || Carts[K]->IsHidden()) { continue; }
			const FVector D = Carts[K]->GetActorLocation() - Feet;
			if (FMath::Abs(D.Z) > 150.0) { continue; }
			const double H = FVector2D(D.X, D.Y).Size();
			if (H < Best) { Best = H; CartNear = K; }
		}
		if (CartNear >= 0) { DoorHint = TEXT("E   drive the golf cart"); }
	}
}

void AHabersham4DGameMode::EnterCart(int32 Index)
{
	AHabershamCartPawn* C = Cart(Index);
	if (!C || Driving >= 0 || (bZombies && (DeadFor >= 0.0 || Game.Phase == ERound::Over))) { return; }
	Driving = Index;
	CartNear = -1;
	DoorHint.Empty();
	Walker->Stop();
	PossessPawn(C);
	C->SetActorHiddenInGame(false);
	C->SetDriving(true);
	if (bLeftPanel) { InfoText = CartHelp; }
	++PanelSerial;
	bDirty = true;
}

void AHabersham4DGameMode::ExitCart()
{
	AHabershamCartPawn* C = Cart(Driving);
	Driving = -1;
	if (!C) { return; }
	C->SetDriving(false);
	// Out on the driver's side (the left), a little behind the middle, facing the way the cart faces.
	const FRotator R(0.0, C->Yaw, 0.0);
	FVector Feet = C->GetActorLocation() - FRotator(0.0, C->Yaw + 90.0, 0.0).Vector() * 115.0 - R.Vector() * 20.0 + FVector(0, 0, 10.0);
	if (bZombies) { Feet = CartExit(C, Feet); }
	PossessPawn(Walker);
	Walker->Start(HabershamCoords::FromUE(Feet), HabershamCoords::DirFromUE(R.Vector()), true);
	if (bLeftPanel) { InfoText = Walking >= 0 ? FootHelp() : FreeHelp; }
	++PanelSerial;
	bDirty = true;
}

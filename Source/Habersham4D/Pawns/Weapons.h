#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Pawns/AxeSwing.h"
#include "Pawns/WeaponWork.h"
#include "Weapons.generated.h"

class AHabershamWalkPawn;
class UAnimSequence;
class UHabershamBodycam;
class UPointLightComponent;
class UProceduralMeshComponent;
class USoundBase;
class UStaticMesh;
class UStaticMeshComponent;

/** One kind of weapon. Lengths are the mesh's own centimeters (the pack's models are nearly twice life size), before Scale. */
struct FWeaponSpec
{
	const TCHAR* Name;              // as in "take the shotgun"
	const TCHAR* Mesh;
	const TCHAR* Part;              // magazine, drum, pump or sight: a model of its own, or null
	FVector PartAt;
	float Scale;
	FVector Grip;                   // the point in the fist
	FVector Sight;                  // guns: comes to the middle of the view when aiming
	FVector Muzzle;                 // guns: where the flash is
	bool bGun;
	bool bOneHand;
	bool bAuto;
	int32 Magazine;
	int32 Full;                     // rounds it comes with, and the most you carry for it
	int32 Pack;                     // rounds in what lies about or is dropped
	int32 Pellets;
	float Damage;                   // of one pellet or one blow, out of a zombie's 100
	float HeadTimes;
	float Every;                    // seconds between shots or blows
	float Spread;                   // degrees either side when not aiming
	float Kick;                     // degrees the view jumps
	float AimFov;                   // horizontal, degrees
	float Reach;                    // cm, melee
	bool bHeavy;                    // always staggers a zombie
	const TCHAR* Sound;             // the shot
	const TCHAR* AmmoName;
};

/** How a gun handles, on top of its FWeaponSpec. Degrees, seconds and centimeters. */
struct FGunFeel
{
	float AimTime;                  // to bring it to the eye
	float ChangeTime;               // to put it away, and again to take it out
	float SideFrom, SideTo;         // the kick sideways, to the right
	float Back;                     // how fast the view comes back down after a kick, per second
	float BloomStep, BloomMost, BloomLoss;      // spread added by a shot, at the most, and lost per second
	float MoveSpread;               // spread added at a run, when not aiming
	float Quick, QuickEmpty;        // speed of the reload in Pawns/WeaponWork.cpp
	float FallFrom, FallTo, FallTimes;          // from here on it does less, down to this share
	int32 Through;                  // zombies a bullet goes on through
};

/**
 * The weapons in your hands in zombie mode: what you carry, the arms holding it, aiming, firing, reloading and swinging. The
 * models are the Weapons FREE pack's and the arms the Bodycam Kit's (not in the GitHub repository); the sounds are our own
 * (Scripts/make_weapon_sounds.py). What a shot or a blow hits is decided by the game mode (GameModeWeapons.cpp).
 */
UCLASS()
class HABERSHAM4D_API UHabershamWeapons : public UActorComponent
{
	GENERATED_BODY()

public:
	enum EKind : int32 { None = -1, Knife, Bat, Axe, Stick, Revolver, Shotgun, Rifle, Sniper, Num };   // None: the flashlight
	static const FWeaponSpec& Spec(int32 Kind);
	/** Of the guns only. */
	static const FGunFeel& Feel(int32 Kind);
	/** The share of its damage a gun still does this far off (cm). */
	static float DamageAt(int32 Kind, double Far);

	UHabershamWeapons();
	/** Loads the models and sounds. False without the weapons pack or the arms. */
	bool Load(UHabershamBodycam* InCam);
	bool IsLoaded() const { return bReady; }
	/** Forgets everything carried but a knife. */
	void Empty();
	virtual void TickComponent(float DeltaSeconds, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	// What you carry.
	bool Has(int32 Kind) const { return Kind == None || (Kind >= 0 && Kind < Num && bHave[Kind]); }
	/** With all the ammo you can carry for it; one you have is filled up again. */
	void Give(int32 Kind);
	int32 Held() const { return Now; }
	int32 InMagazine(int32 Kind) const { return Loaded[Kind]; }
	/** For the tests. */
	void SetLoaded(int32 Kind, int32 Count) { Loaded[Kind] = Count; }
	int32 Spare(int32 Kind) const { return Reserve[Kind]; }
	/** Room for this many more rounds. */
	int32 Room(int32 Kind) const { return FMath::Max(0, Spec(Kind).Full - Loaded[Kind] - Reserve[Kind]); }
	/** As many as there is room for; how many that was. */
	int32 AddAmmo(int32 Kind, int32 Count) { const int32 N = FMath::Min(Count, Room(Kind)); Reserve[Kind] += N; return N; }
	UStaticMesh* MeshOf(int32 Kind) const { return Meshes[Kind]; }
	UStaticMesh* PartOf(int32 Kind) const { return Parts[Kind]; }

	// The controls.
	void Take(int32 Kind);              // puts the one in hand away first
	void Next(int32 Step);              // mouse wheel
	void Trigger(bool bPressed, bool bDown);
	void Aim(bool bOn) { bAim = bOn; }
	void Reload();
	/** In the hand at once, held still, for pictures: aiming 0 to 1 and the moment of a swing (0 to 1) or of the flash. */
	void Pose(int32 Kind, float AimAt, float Moment);
	/** And at this moment of a pump or a reload. */
	void PoseWork(EWork InWork, float T, bool bInEmpty);
	void Say(const TCHAR* Sound, float Volume = 1.0f, float Pitch = 1.0f);

	bool bLower = false;            // the hands are busy with something else
	bool IsReloading() const { return Work > EWork::Cycle; }
	/** Pumping, working the bolt or reloading. */
	EWork Working() const { return Work; }
	bool IsChanging() const { return Want != Now || Raised < 1.0f; }
	float Aimed() const { return AimK; }
	/** Degrees either side a shot may go now, for the gun in hand. */
	float SpreadNow() const;
	/** Whether a gun is up and ready, for the crosshair. */
	bool IsReady() const { return bReady && Now >= Revolver && !IsChanging() && !IsReloading() && !bLower; }
	/** For the tests: where the sights are from the eye, and the way the barrel points (camera space). */
	void SightLine(FVector& OutAt, FVector& OutDir) const;
	bool NeedsCycle(int32 Kind) const { return bUnpumped[Kind]; }
	bool IsScoped() const { return Now == Sniper && AimK > 0.85f; }
	/** 0 to 1: how black the picture is as the eye comes to the scope, before you see through it. */
	float ScopeShade() const { return Now == Sniper && !IsScoped() ? FMath::SmoothStep(0.45f, 0.70f, AimK) : 0.0f; }
	/** How far ahead of the eye the gun ends as it is drawn, cm. */
	double DrawnTo() const;
	int32 SwungTo() const { return Now == Axe && Style == HabershamAxe::Overhead ? 0 : SwingSide > 0 ? 1 : -1; }
	/** What the blow that just came through met: the axe stops in a wall and drags through a body. */
	void Met(HabershamAxe::EMet What);
	int32 AxeSwing() const { return Style; }
	bool IsStuck() const { return SinceBit >= 0.0f; }
	int32 NumSounds() const { return Sounds.Num(); }

	/** A shot: once per trigger pull, with every pellet's direction (Unreal). */
	TFunction<void(int32 Kind, const FVector& From, const TArray<FVector>& Dirs)> OnShot;
	/** A blow comes through. */
	TFunction<void(int32 Kind)> OnBlow;

private:
	void Show(int32 Kind);
	void Fire();
	void PlaceArms();
	void KeepOffWalls();
	void TickKick(float Dt);
	void Begin(EWork Next);
	void DoWork(float Dt);
	void Happen(const FGunEvent& E);
	/** The gun's moving pieces and the hands on them. */
	void Assemble();
	void MoveEjected(float Dt);
	void MakeFlash();
	AHabershamWalkPawn* Walker() const;

	UPROPERTY()
	TObjectPtr<UHabershamBodycam> Cam;
	UPROPERTY()
	TArray<TObjectPtr<UStaticMesh>> Meshes;
	UPROPERTY()
	TArray<TObjectPtr<UStaticMesh>> Parts;
	UPROPERTY()
	TMap<FName, TObjectPtr<USoundBase>> Sounds;
	UPROPERTY()
	TObjectPtr<UStaticMeshComponent> Body;
	UPROPERTY()
	TObjectPtr<UStaticMeshComponent> Extra;
	UPROPERTY()
	TObjectPtr<UStaticMeshComponent> Bolt;
	UPROPERTY()
	TObjectPtr<UStaticMeshComponent> Item;
	UPROPERTY()
	TObjectPtr<UStaticMeshComponent> Cases;
	UPROPERTY()
	TArray<TObjectPtr<UStaticMeshComponent>> Ejected;
	UPROPERTY()
	TMap<FName, TObjectPtr<UStaticMesh>> Pieces;
	UPROPERTY()
	TObjectPtr<UProceduralMeshComponent> Flash;
	UPROPERTY()
	TObjectPtr<UPointLightComponent> FlashLight;
	UPROPERTY()
	TObjectPtr<UAnimSequence> HoldSeq;
	UPROPERTY()
	TObjectPtr<UAnimSequence> RunSeq;
	UPROPERTY()
	TObjectPtr<UAnimSequence> FireSeq;

	bool bReady = false;
	bool bPosed = false;
	bool bHave[Num] = {};
	int32 Loaded[Num] = {};
	int32 Reserve[Num] = {};
	int32 Now = None, Want = None;
	float Raised = 1.0f;            // 0 with the hands out of sight below
	bool bAim = false;
	float AimK = 0.0f;
	float Wait = 0.0f;              // until the next shot or blow
	EWork Work = EWork::None;
	float WorkAt = 0.0f;            // seconds into it
	bool bEmpty = false;            // when the reload began
	bool bStop = false;             // no more rounds: you want to shoot
	bool bShootNext = false;
	float CycleIn = 0.0f;           // until the pump or the bolt is worked
	FGunAct Act, From;              // now, and what it is still blending from
	float Mixed = 1.0f, MixTime = 0.1f;
	float Free = 0.0f;              // 1: the gun hangs in the air while the right hand is off it
	FTransform InHold, InHand;
	struct FEjected { FVector At, Speed, Spin; float Left = 0.0f; };
	TArray<FEjected> Flying;
	int32 NextEjected = 0;
	float Swing = -1.0f;            // 0 to 1 through a blow, or -1
	bool bLanded = false;
	int32 SwingSide = 1;
	// The axe: Swing is in seconds.
	int32 Style = -1;
	FAxePose Axe0, AxeFrom, AxeWas;     // now, what the swing is blending from, and one picture ago
	float SinceBit = -1.0f;         // in a wall
	float Drag = 0.0f;              // slowed down by a body
	float Knock = 0.0f, KnockAt = 0.0f;
	float Strides = 0.0f;
	bool bAgain = false;            // the next one is asked for already
	bool bWhooshed = false;
	void SwingAxe();
	void TickAxe(float Dt);
	void HoldAxe(const FTransform& InView);
	float Kicked = 0.0f;            // 1 just after a shot
	float Bloom = 0.0f;             // spread added by firing on
	float FlashLeft = 0.0f;
	float KickLeft = 0.0f, SideLeft = 0.0f;     // degrees of the view's jump still to come, up and to the right
	float Owed = 0.0f, OwedSide = 0.0f;         // and what it will come back by
	float BackRate = 8.0f;
	double LastPitch = 0.0, LastYaw = 0.0;
	float Over = 0.0f;              // the part of the last picture after the gun was ready again: the next shot comes that much sooner
	float Asked = 0.0f;             // a click just before the gun was ready still counts, for this long
	bool bUnpumped[Num] = {};       // fired, and the pump or the bolt not worked yet
};

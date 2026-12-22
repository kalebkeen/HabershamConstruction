#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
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
	float ReloadTime;
	float Spread;                   // degrees either side when not aiming
	float Kick;                     // degrees the view jumps
	float AimFov;                   // horizontal, degrees
	float Reach;                    // cm, melee
	bool bHeavy;                    // always staggers a zombie
	const TCHAR* Sound;             // the shot
	const TCHAR* AmmoName;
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
	void Say(const TCHAR* Sound, float Volume = 1.0f, float Pitch = 1.0f);

	bool IsReloading() const { return ReloadLeft > 0.0f; }
	bool IsChanging() const { return Want != Now || Raised < 1.0f; }
	float Aimed() const { return AimK; }
	bool IsScoped() const { return Now == Sniper && AimK > 0.85f; }
	int32 NumSounds() const { return Sounds.Num(); }

	/** A shot: once per trigger pull, with every pellet's direction (Unreal). */
	TFunction<void(int32 Kind, const FVector& From, const TArray<FVector>& Dirs)> OnShot;
	/** A blow comes through. */
	TFunction<void(int32 Kind)> OnBlow;

private:
	void Show(int32 Kind);
	void Fire();
	void PlaceArms();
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
	float ReloadLeft = 0.0f;
	bool bClicked = false;
	float Swing = -1.0f;            // 0 to 1 through a blow, or -1
	bool bLanded = false;
	int32 SwingSide = 1;
	float Kicked = 0.0f;            // 1 just after a shot
	float Bloom = 0.0f;             // spread added by firing on
	float FlashLeft = 0.0f;
	float KickLeft = 0.0f;          // degrees of the view's jump still to come
};

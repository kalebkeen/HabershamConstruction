#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "Sim/ZombiePaths.h"
#include "ZombiePawn.generated.h"

class UAnimSequence;
class UHabershamSequenceAnim;
class USoundBase;
class AHabershamHitMarks;
class AHabershamPiece;
class USoundAttenuation;
class USoundConcurrency;
class UAudioComponent;

/** What the zombies know about you this frame (Unreal centimeters). */
struct FZombiePrey
{
	bool bThere = false;        // on foot and alive
	FVector Feet = FVector::ZeroVector;
	FVector Eye = FVector::ZeroVector;
	FVector Going = FVector::ZeroVector;      // cm/s
	double Speed = 0.0;         // cm/s: running is heard farther than walking
	double Loud = 0.0;          // a shot just now: heard this far (cm)
	int32 Spot = -1;            // the square you stand on (one of a crowd is told, one alone looks)
};

/** What a shot or a blow does to one. */
struct FZombieBlow
{
	enum EHow : uint8 { Bullet, Buckshot, Heavy, Club, Blade, Cart };      // Heavy: the sniper rifle
	float Amount = 0.0f;
	FVector From = FVector::ZeroVector;
	FVector At = FVector::ZeroVector;       // where it went in; zero: the chest
	FVector Dir = FVector::ZeroVector;      // zero: away from From
	EHow How = Bullet;
	bool bHeavy = false;                    // always makes it stagger
	int32 Limb = -1;                        // AHabershamZombie::ELimb
	int32 Side = 1;                         // clubs: which way they swing
	double Throw = 0.0;                     // carts: a body flies off this fast (cm/s)
	bool bBlast = false;                    // a charge: what it should kill does not crawl on
};

/**
 * One zombie: wanders, notices you by sight or by sound, runs you down and strikes. It is moved by the same
 * character movement as the walker, on the same walk collision; the way comes from FZombiePaths. The body is any
 * skeletal mesh on the UE5 mannequin's bones (Habersham4D.ini or -zombie=), so models can be swapped freely.
 */
UCLASS()
class HABERSHAM4D_API AHabershamZombie : public ACharacter
{
	GENERATED_BODY()

public:
	/** Ten ways to move, made from the packs' four walks, one run and two crawls by turning the arms, back, neck and legs. */
	enum EWay : int32 { Shuffle, ArmsOut, Totter, BadLeg, Hunched, BrokenNeck, Twitcher, Stalker, Wild, Crawler, NumWays };
	static const TCHAR* WayName(int32 W);
	enum ELimb : int32 { Head, Belly, Chest, UpperArmL, ForearmL, UpperArmR, ForearmR, ThighL, ShinL, ThighR, ShinR, NumLimbs };
	/** How it dies: chosen by what killed it. The end of each is left to the physics. */
	enum EDeath : int32 { Snap, Thrown, Spun, Pitch, Knocked, Kneel, Slow, Fall, Limp, NumDeaths };
	static const TCHAR* DeathName(int32 D);
	enum class EMood : uint8 { Idle, Wander, Notice, Chase, Attack, Break, Stagger, Dead, Climb };

	static constexpr double WanderSpeed = 60.0;
	static constexpr double ChaseSpeed = 240.0;    // faster than your walk (150), slower than your run (340)
	static constexpr double Reach = 135.0;         // starts a strike this close
	static constexpr double HitReach = 165.0;      // and it lands if you are still this close
	static constexpr double SeeRange = 3000.0;
	static constexpr float Damage = 25.0f;
	static constexpr int32 DoorBlows = 3;
	static constexpr float FullHealth = 100.0f;

	AHabershamZombie();
	virtual void Tick(float DeltaSeconds) override;
	virtual void Landed(const FHitResult& Hit) override;
	/** Hit the ground hard after a fall through a floor. */
	TFunction<void(AHabershamZombie*)> OnThud;
	int32 TimesFallen = 0;

	/** The body, the animations and the sounds. False without a model or the animation packs. */
	bool Dress(const FString& MeshPath);
	void PlaceAt(const FVector& Feet, double YawDeg);
	FVector Feet() const;
	/** Whether a line from From along Dir (unit) goes through the body as it stands now, and where. */
	bool HitBy(const FVector& From, const FVector& Dir, double MaxDist, double Fat, FVector& OutAt, int32& OutLimb) const;
	/** True when that killed it. */
	bool Hurt(const FZombieBlow& B);
	/** Dies this way, now. */
	void Die(int32 How, const FZombieBlow& B);
	int32 DiedOf() const { return Death; }
	/** Shot in the leg: goes down and comes on crawling. */
	void GoDown();
	/** The part from that limb's joint on comes off. A burst one goes to pieces instead of flying off whole. */
	void Sever(int32 Limb, const FVector& Push, bool bBursts);
	bool HasLost(int32 Limb) const { return (Gone & (1 << Limb)) != 0; }
	/** Where the body is, wherever it fell. */
	FVector Lies() const;
	bool IsDown() const;
	/** Dead and no longer moving. */
	bool IsAtRest() const;
	bool IsLimp() const { return SinceLimp >= 0.0; }
	AHabershamHitMarks* Marks = nullptr;
	TFunction<void(AHabershamPiece*)> OnPiece;
	bool IsDead() const { return Mood == EMood::Dead; }
	bool IsCrawling() const { return Moves == Crawler; }
	/** Dead and lying still: only the picture of it is left. */
	void Freeze();
	double SinceDead() const { return Mood == EMood::Dead ? InMood : 0.0; }
	float Health = FullHealth;
	int32 Staggers = 0;
	/** Held still in one moment of an animation (walk, run, attack, idle), for pictures. */
	void Pose(const FString& What, double At);
	void Unpose() { bPosed = false; }
	/** How it moves from now on. bInRuns: the same bearing, but running. */
	void SetWay(int32 InWay, bool bInRuns);
	/** Whether it looks for a window of its own. SetWay leaves that to chance. */
	void LikeWindows(bool bDoes);
	int32 MovesAs() const { return Moves; }
	bool Runs() const { return bRuns; }
	/** A speed that suits the way it walks (cm/s). */
	double WalksAt() const;
	static const TCHAR* MoodName(EMood M);

	/** One of a crowd: always knows where you are, follows the shared field and keeps a little way off the others. */
	void Join(const FZombiePaths::FField* InField, float InSpeed, float InHealth = FullHealth);
	double RunsAt() const { return RunSpeed; }
	/** Without a way to you for this long (seconds). */
	double Lost = 0.0;
	FVector Apart = FVector::ZeroVector;    // away from the others close by, 0 to 1
	bool bFell = false;                     // the thud of its fall was heard

	EMood Mood = EMood::Idle;
	FZombiePaths* Paths = nullptr;
	FZombiePrey Prey;
	/** A strike landed. */
	TFunction<void()> OnHit;
	/** The closed door in the way when walking from A toward B, or -1. */
	TFunction<int32(const FVector& A, const FVector& B)> DoorAhead;
	/** It has beaten this door open. */
	TFunction<void(int32)> OnDoorBroken;
	/** From here on DoorAhead means planks nailed over an opening: they come off blow by blow (OnBoards), and it reaches for you between them. */
	static constexpr int32 FirstBoards = 100000;
	static constexpr double GrabReach = 100.0;
	TFunction<void(int32)> OnBoards;
	/** And from here on glass in a window (the record): it takes PaneBlows. */
	static constexpr int32 FirstPane = 200000;
	static constexpr int32 PaneBlows = 2;
	/** What is still in a window (a record) for one who stands at these feet: planks, glass, or -1 when it is open. */
	TFunction<int32(int32, const FVector&)> InWindow;
	/** It struck the glass; true: that broke it. */
	TFunction<void(int32, bool)> OnPane;
	TFunction<void()> OnClimb;
	bool IsClimbing() const { return Mood == EMood::Climb; }
	/** For pictures: halfway (0 to 1) over the sill of a window, from this side. */
	void PoseClimb(const FZombiePaths::FHatch& H, int32 FromSide, double Through);
	int32 Climbs = 0;
	/** Others stand where it would: it comes at you from this side instead (yaw as seen from you). */
	bool bRound = false;
	double Round = 0.0;

	/** Shared by all of them: only so many moan at once, the nearest. */
	USoundConcurrency* Together = nullptr;
	const TArray<USoundBase*>* StepSounds = nullptr;     // or none
	/** Moans now (0, 1 or 2), for the test. */
	void Moan(int32 Which);
	float MuffledNow() const { return Muffled; }
	void Hear(float Dt);
	bool SeesPrey() const { return bSees; }
	bool HasWay() const { return Way.Num() > 0; }
	int32 Strikes = 0, Hits = 0, Unstuck = 0;

private:
	struct FStrike { UAnimSequence* Seq = nullptr; float HitAt = 0.0f, Until = 0.0f, Rate = 1.0f, From = 0.0f; };
	struct FFall { UAnimSequence* Seq = nullptr; float From = 0.0f, Rate = 1.0f; };
	void Go(EMood M);
	void Look(float Dt);
	void Think(float Dt);
	void MakeRoom();
	void Step(bool bRun, double Speed);
	double Pace() const;
	const FStrike& StrikeNow() const { return Moves == Crawler && CrawlStrike.Seq ? CrawlStrike : StrikeList[FMath::Max(Strike, 0)]; }
	bool Follow(float Dt, double Speed);
	// through a window
	void AtWindow(int32 Index, int32 FromSide, float Dt, double Speed);
	void StartClimb(const FZombiePaths::FHatch& H, int32 FromSide);
	void ClimbTo(double Through);
	void EndClimb();
	int32 Blocking() const;
	int32 Window = -1, WindowIndex = -1;    // the record it is at, and its place in Paths
	FVector ClimbFrom = FVector::ZeroVector, ClimbEnd = FVector::ZeroVector, Sill = FVector::ZeroVector;
	double ClimbFor = 2.0;
	double Taste = 0.0;                     // goes this much farther (cm) for a window of its own
	static constexpr double TakenCost = 160.0;     // each other one that makes for a window or just used it makes it this much worse than the next window (cm)
	int32 Own = -1, OwnSide = 0;            // the window (a record) it made up its mind for, and from which side
	bool PickWindow(int32 At);
	void StrikeOut();
	FVector RoomFor(const FVector& Dir) const;
	bool bBoarded = false, bGrabbed = false;      // planks between you and it; it reached through them last time
	void Turn(const FVector& Toward, float Dt, float DegPerSec);
	void FindWay(float Dt);
	void PickWander();
	void Say(USoundBase* S, float Volume, float Pitch = 1.0f);
	double Gap() const;
	static double RootForward(const UAnimSequence* Seq, float At);

	// Its voice: one mouth, a pitch of its own, and quieter and duller through walls and floors.
	TWeakObjectPtr<UAudioComponent> Voice;
	float VoicePitch = 1.0f, VoiceVolume = 1.0f;
	float Muffled = 0.0f, MuffleTo = 0.0f;  // 0 in the open, 1 behind walls
	double HearIn = 0.0, Walked = 0.0;
	UPROPERTY()
	TArray<TObjectPtr<UObject>> Kept;       // animations and sounds
	UPROPERTY()
	TObjectPtr<USoundAttenuation> Far;
	UHabershamSequenceAnim* Anim() const;
	UAnimSequence* Load(const TCHAR* Path);
	USoundBase* LoadSound(const TCHAR* Path);
	UAnimSequence* IdleSeq = nullptr;
	UAnimSequence* WalkSeq = nullptr;
	UAnimSequence* RunSeq = nullptr;
	UAnimSequence* ScreamSeq = nullptr;
	UAnimSequence* Walks[4] = {};           // three slow ones and a quicker one
	UAnimSequence* Crawls[2] = {};
	TArray<FFall> FallsBack, FallsAhead;
	FFall GetsUp;                           // from the floor to its feet
	bool bInAir = false;
	FStrike CrawlStrike;
	int32 Moves = -1;                       // EWay, or the plain walk and run
	bool bRuns = true, bLeft = false;       // left: the other way round
	float StartsAt = 0.0f;                  // where in the animation, 0 to 1: no two in step
	double Side = 0.0;                      // comes at you from this far to one side (cm)
	TArray<UAnimSequence*> Flinches;        // short
	TArray<UAnimSequence*> Reels;           // longer
	double StaggerFor = 0.0, SinceStagger = 10.0;
	float HurtSoFar = 0.0f;                 // since it last staggered
	TArray<FStrike> StrikeList;
	TArray<USoundBase*> Moans;
	TArray<USoundBase*> Growls;
	USoundBase* ScreamSound = nullptr;

	void Dying(float Dt);
	void GoLimp();
	/** Whole and on its feet again. */
	void Mend();
	UPROPERTY()
	TArray<TObjectPtr<class UStaticMeshComponent>> Stumps;
	void Bleeding(float Dt);
	int32 Death = -1;
	FVector Shove = FVector::ZeroVector;    // the way the blow went
	double LimpIn = 0.0, SinceLimp = -1.0;
	double Spin = 0.0, Slowing = 0.0, Hurled = 0.0;
	TMap<FName, FVector> BoneWas, BoneSpeed;
	struct FWound { FName Bone; FVector At, Along; float Left = 0.0f; double Beat = 0.0; };
	TArray<FWound> Wounds;                  // still bleeding
	uint32 Gone = 0;                        // limbs that came off
	float LegHurt = 0.0f, Whole = FullHealth;
	bool bToCrawl = false, bPooled = false;

	const FZombiePaths::FField* Field = nullptr;
	double RunSpeed = ChaseSpeed;
	static constexpr double HurrySpeed = 300.0;   // one of a crowd while it is far off and out of your sight
	static constexpr double HurryFrom = 1900.0;
	TArray<FVector> Way;
	int32 WayAt = 0;
	bool bAsked = false;
	bool bToward = false;
	double AskIn = 0.0;
	double InMood = 0.0;
	double Unseen = 0.0;
	double LookIn = 0.0;
	double MoanIn = 3.0;
	double Rest = 0.0;
	bool bSees = false, bHears = false, bTouches = false;
	int32 Strike = -1;
	bool bStruck = false;
	int32 Door = -1, Blows = 0;
	FVector DoorSpot = FVector::ZeroVector;
	FVector StuckAt = FVector::ZeroVector;
	double StuckFor = 0.0;
	int32 StuckCount = 0;
	double Facing = 0.0;
	bool bPosed = false;
};

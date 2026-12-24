#include "Pawns/Bodycam.h"
#include "Habersham4D.h"
#include "Pawns/WalkPawn.h"
#include "View/SequenceAnim.h"
#include "Animation/AnimSequence.h"
#include "Camera/CameraComponent.h"
#include "Camera/CameraShakeBase.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/PointLightComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/SpotLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInterface.h"
#include "Misc/PackageName.h"
#include "Sound/SoundBase.h"

namespace
{
	// The kit's numbers.
	constexpr double MoveLag = 10.0;        // how fast the camera catches up with the body, per second
	constexpr double TurnLag = 13.0;        // and with where you look
	constexpr double MaxLean = 2.0;         // degrees
	constexpr double LeanSpeed = 3.0;
	const FString Kit = TEXT("/Game/FirstPersonHorrorKit/");

	template <class T>
	T* LoadIfThere(const FString& Path)
	{
		const FString Package = Kit + Path;
		if (!FPackageName::DoesPackageExist(Package)) { return nullptr; }
		return LoadObject<T>(nullptr, *(Package + TEXT(".") + FPackageName::GetShortName(Package)));
	}

	TSubclassOf<UCameraShakeBase> LoadShake(const TCHAR* Name)
	{
		const FString Package = Kit + TEXT("Blueprints/Camera/") + Name;
		if (!FPackageName::DoesPackageExist(Package)) { return nullptr; }
		return LoadClass<UCameraShakeBase>(nullptr, *(Package + TEXT(".") + Name + TEXT("_C")));
	}
}

UHabershamBodycam::UHabershamBodycam()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;
	PrimaryComponentTick.TickGroup = TG_PostPhysics;   // after the walker has moved
}

AHabershamWalkPawn* UHabershamBodycam::Walker() const { return Cast<AHabershamWalkPawn>(GetOwner()); }
UHabershamSequenceAnim* UHabershamBodycam::ArmsAnim() const { return Arms ? Cast<UHabershamSequenceAnim>(Arms->GetAnimInstance()) : nullptr; }
bool UHabershamBodycam::HasArms() const { return Arms && Arms->GetSkeletalMeshAsset() && ArmsIdle; }

void UHabershamBodycam::Load()
{
	AHabershamWalkPawn* W = Walker();
	if (bLoaded || !W) { return; }
	bLoaded = true;
	Lens = LoadIfThere<UMaterialInterface>(TEXT("Misc/Bodycam/M_Bodycam_Inst"));
	Beam = LoadIfThere<UMaterialInterface>(TEXT("Demo/FPFlashlightAnims/Mesh/Material/M_Light"));
	const FString Anims = TEXT("Demo/FPFlashlightAnims/Animations/");
	ArmsIdle = LoadIfThere<UAnimSequence>(Anims + TEXT("AS_Flashlight_Idle"));
	ArmsWalk = LoadIfThere<UAnimSequence>(Anims + TEXT("AS_Flashlight_Walk"));
	ArmsRun = LoadIfThere<UAnimSequence>(Anims + TEXT("AS_Flashlight_Sprint"));
	IdleShake = LoadShake(TEXT("BP_Idle"));
	WalkShake = LoadShake(TEXT("BP_Walk"));
	RunShake = LoadShake(TEXT("BP_Run"));
	HitShake = LoadShake(TEXT("BP_Attack"));
	ClickOn = LoadIfThere<USoundBase>(TEXT("Audio/Flashlight/SW_OnFlashlight"));
	ClickOff = LoadIfThere<USoundBase>(TEXT("Audio/Flashlight/SW_OffFlashlight"));
	USkeletalMesh* Body = LoadIfThere<USkeletalMesh>(TEXT("Characters/FirstPersonArms/Mesh/SK_Mannequin_Arms"));
	if (Body && ArmsIdle)
	{
		Arms = NewObject<USkeletalMeshComponent>(W, TEXT("BodycamArms"));
		Arms->SetupAttachment(W->Camera);
		Arms->SetRelativeLocationAndRotation(ArmsAt(), ArmsTurn());
		Arms->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Arms->SetCastShadow(false);
		// Drawn small and close to the lens, so the hands do not poke through a wall you stand against.
		Arms->SetFirstPersonPrimitiveType(EFirstPersonPrimitiveType::FirstPerson);
		Arms->SetAnimationMode(EAnimationMode::AnimationBlueprint);
		Arms->AnimClass = UHabershamSequenceAnim::StaticClass();
		Arms->SetSkeletalMeshAsset(Body);
		Arms->SetVisibility(false);
		Arms->RegisterComponent();
		if (UStaticMesh* M = LoadIfThere<UStaticMesh>(TEXT("Demo/FPFlashlightAnims/Mesh/SM_Flashlight")))
		{
			Torch = NewObject<UStaticMeshComponent>(W, TEXT("BodycamTorch"));
			Torch->SetupAttachment(Arms, TEXT("FlashLight"));
			Torch->SetStaticMesh(M);
			Torch->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Torch->SetCastShadow(false);
			Torch->SetFirstPersonPrimitiveType(EFirstPersonPrimitiveType::FirstPerson);
			Torch->SetVisibility(false);
			Torch->RegisterComponent();
		}
	}
	Spill = NewObject<UPointLightComponent>(W, TEXT("BodycamSpill"));
	Spill->SetupAttachment(W->Flashlight);
	Spill->SetIntensityUnits(ELightUnits::Candelas);
	Spill->SetIntensity(0.6f);
	Spill->SetAttenuationRadius(250.0f);
	Spill->SetCastShadows(false);
	Spill->SetLightColor(FLinearColor(0.80f, 0.90f, 1.0f));
	Spill->SetVisibility(false);
	Spill->RegisterComponent();
	// A real beam falls off so fast that its far half shows nothing. This one is even, and over at the end of its reach.
	Throw = NewObject<USpotLightComponent>(W, TEXT("BodycamThrow"));
	Throw->SetupAttachment(W->Flashlight);
	Throw->bUseInverseSquaredFalloff = false;
	Throw->LightFalloffExponent = 1.0f;
	Throw->SetAttenuationRadius(TorchReach);
	Throw->SetInnerConeAngle(5.0f);
	Throw->SetOuterConeAngle(32.0f);
	Throw->SetRelativeRotation(FRotator(5.0, 0.0, 0.0));
	Throw->SetCastShadows(false);
	Throw->SetSpecularScale(0.3f);
	Throw->SetLightColor(FLinearColor(0.80f, 0.90f, 1.0f));
	Throw->SetVisibility(false);
	Throw->RegisterComponent();
	UE_LOG(LogHabersham, Log, TEXT("Bodycam: arms %s, lens %s, %d of 4 camera shakes"), HasArms() ? TEXT("yes") : TEXT("no"), Lens ? TEXT("yes") : TEXT("no"), NumShakes());
}

void UHabershamBodycam::SetOn(bool bInOn, APostProcessVolume* Post)
{
	AHabershamWalkPawn* W = Walker();
	if (bInOn == bOn || !W) { return; }
	bOn = bInOn;
	if (bOn) { Load(); }
	if (Post)
	{
		FPostProcessSettings& PS = Post->Settings;
		if (Lens) { PS.RemoveBlendable(Lens); if (bOn) { PS.AddBlendable(Lens.Get(), 1.0f); } }
		PS.bOverride_VignetteIntensity = bOn;
		PS.VignetteIntensity = 0.9f;                 // the kit's dark ring
		PS.bOverride_FilmGrainIntensity = bOn;
		PS.FilmGrainIntensity = 0.35f;
	}
	if (Arms) { Arms->SetVisibility(bOn); }
	if (Torch) { Torch->SetVisibility(bOn && bTorch); }
	AimFov = 0.0;
	Steady = 0.0f;
	if (Spill && !bOn) { Spill->SetVisibility(false); Throw->SetVisibility(false); }
	USpotLightComponent* F = W->Flashlight;
	const USpotLightComponent* Plain = GetDefault<AHabershamWalkPawn>()->Flashlight;
	F->SetAttenuationRadius(bOn ? TorchReach : Plain->AttenuationRadius);
	F->SetOuterConeAngle(bOn ? 46.0f : Plain->OuterConeAngle);
	F->SetInnerConeAngle(bOn ? 16.0f : Plain->InnerConeAngle);
	F->SetCastShadows(bOn);
	F->SetLightColor(bOn ? FLinearColor(0.80f, 0.90f, 1.0f) : Plain->GetLightColor());
	F->SetLightFunctionMaterial(bOn ? Beam.Get() : nullptr);
	F->SetRelativeLocationAndRotation(bOn ? FVector(15.0, -6.0, -8.0) : Plain->GetRelativeLocation(), bOn ? FRotator(-7.0, 1.0, 0.0) : Plain->GetRelativeRotation());
	W->Camera->SetEnableFirstPersonScale(bOn);
	SetHeldScale(PlainHeld);
	if (!bOn) { W->Camera->SetFirstPersonScale(1.0f); }
	W->BodycamFov = bOn ? StillFov : 0.0;
	Fov = StillFov;
	Lean = 0.0;
	bFresh = true;
	SetComponentTickEnabled(bOn);
	if (!bOn)
	{
		if (const APlayerController* PC = Cast<APlayerController>(W->GetController())) { if (PC->PlayerCameraManager) { PC->PlayerCameraManager->StopAllCameraShakes(true); } }
		W->ResetCamera();
	}
}

void UHabershamBodycam::SetHeldScale(double Scale)
{
	Held = Scale;
	AHabershamWalkPawn* W = Walker();
	if (!W) { return; }
	W->Camera->SetFirstPersonScale((float)Held);
	W->NearClip = Held < PlainHeld ? (float)(GNearClippingPlane * Held / PlainHeld) : 0.0f;      // so that no more of it is cut off at the eye
}

void UHabershamBodycam::SetTorch(bool bIn)
{
	bTorch = bIn;
	if (Torch) { Torch->SetVisibility(bOn && bTorch); }
}

void UHabershamBodycam::Jolt()
{
	const AHabershamWalkPawn* W = Walker();
	const APlayerController* PC = W ? Cast<APlayerController>(W->GetController()) : nullptr;
	if (bOn && HitShake && PC && PC->PlayerCameraManager) { PC->PlayerCameraManager->StartCameraShake(HitShake, 1.0f); }
}

void UHabershamBodycam::Click(bool bLit)
{
	if (!bOn) { return; }
	if (USoundBase* S = bLit ? ClickOn : ClickOff) { UGameplayStatics::PlaySound2D(this, S, 0.8f); }
}

void UHabershamBodycam::TickComponent(float Dt, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(Dt, TickType, ThisTickFunction);
	AHabershamWalkPawn* W = Walker();
	if (!bOn || !W || Dt <= 0.0f) { return; }
	if (Spill && Spill->IsVisible() != W->Flashlight->IsVisible()) { Spill->SetVisibility(W->Flashlight->IsVisible()); Throw->SetVisibility(W->Flashlight->IsVisible()); }
	if (Throw) { Throw->SetIntensity(ThrowK * RoomK * FMath::Lerp(0.3f, 1.0f, Dim)); }
	const FVector Velocity = W->GetVelocity();
	const double Speed = W->bHold ? 0.0 : Velocity.Size2D();
	const bool bRun = Speed > 220.0;
	const bool bWalk = Speed > 20.0;

	// The camera trails the head.
	const FVector Head = W->GetActorTransform().TransformPosition(FVector(0.0, 0.0, W->EyeAboveCenter()));
	const FQuat Aim = FRotator(FMath::RadiansToDegrees(W->Pitch), W->GetActorRotation().Yaw, 0.0).Quaternion();
	if (bFresh || FVector::DistSquared(Head, Eye) > FMath::Square(150.0))   // moved elsewhere
	{
		bFresh = false;
		Eye = Head;
		View = Aim;
	}
	Eye = FMath::VInterpTo(Eye, Head, Dt, MoveLag);
	View = FMath::QInterpTo(View, Aim, Dt, TurnLag * (1.0 + 2.0 * Steady));
	const double Side = FVector::DotProduct(Velocity, W->GetActorRightVector()) / (AHabershamWalkPawn::WalkSpeed * 100.0);
	Lean = FMath::FInterpTo(Lean, FMath::Clamp(Side, -1.0, 1.0) * MaxLean, Dt, LeanSpeed);
	W->Camera->SetWorldLocationAndRotation(Eye, View * (FRotator(0.0, 0.0, Lean) + Nudge).Quaternion());
	Drawn = W->Camera->GetComponentTransform();
	// With a weapon the light sits ahead of it, as if on the chest, so a swung bat does not glare; not inside a wall.
	const FVector LightAt(15.0, -6.0, -8.0);
	FHitResult H;
	FCollisionQueryParams Q(TEXT("Beam"), false, W);
	const FVector From = W->Camera->GetComponentTransform().TransformPosition(LightAt), Dir = W->Camera->GetForwardVector();
	const double Free = GetWorld()->LineTraceSingleByObjectType(H, From, From + Dir * 260.0, FCollisionObjectQueryParams(ECC_WorldStatic), Q) ? H.Distance : 260.0;
	const double Ahead = bTorch ? 0.0 : FMath::Clamp(Free - 35.0, 0.0, 55.0);
	Dim = FMath::FInterpTo(Dim, (float)FMath::Max(0.05, FMath::Square((Free - Ahead) / (260.0 - Ahead))), Dt, 8.0f);
	W->Flashlight->SetRelativeLocation(LightAt + FVector(Ahead, 0.0, 0.0));
	Fov = FMath::FInterpTo(Fov, bRun ? RunFov : StillFov, Dt, 5.0);
	W->BodycamFov = AimFov > 0.0 ? AimFov : Fov;

	if (const APlayerController* PC = Cast<APlayerController>(W->GetController()))
	{
		// Each of these runs out after a quarter second and is wound up again while it applies, as in the kit.
		TSubclassOf<UCameraShakeBase> Shake = bRun ? RunShake : bWalk ? WalkShake : IdleShake;
		if (Shake && PC->PlayerCameraManager) { PC->PlayerCameraManager->StartCameraShake(Shake, (bWalk ? 1.2f : 2.0f) * (1.0f - Steady)); }
	}
	if (UHabershamSequenceAnim* A = bTorch ? ArmsAnim() : nullptr)
	{
		UAnimSequence* Seq = bRun && ArmsRun ? ArmsRun.Get() : bWalk && ArmsWalk ? ArmsWalk.Get() : ArmsIdle.Get();
		A->Play(Seq, true, 1.0f, 0.3f);
	}
}

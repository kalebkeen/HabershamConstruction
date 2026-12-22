#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "BodyPiece.generated.h"

class AHabershamHitMarks;
class UCapsuleComponent;
class USkeletalMesh;
class USkeletalMeshComponent;

/** A head or a limb that came off a zombie: flies, tumbles, bleeds and comes to lie. */
UCLASS()
class HABERSHAM4D_API AHabershamPiece : public AActor
{
	GENERATED_BODY()

public:
	AHabershamPiece();
	/** The part of Mesh from Bone on, where that bone is now. */
	void Make(USkeletalMesh* Mesh, FName Bone, const FTransform& At, const FVector& Speed, const FVector& Spin, double StumpSize, AHabershamHitMarks* InMarks);
	virtual void Tick(float DeltaSeconds) override;
	float Age() const { return Old; }

	/** The torn end put on whatever is left: along Along in the space of To's bone. */
	static class UStaticMeshComponent* Stump(USceneComponent* To, FName Bone, const FVector& At, const FVector& Along, double Size);

private:
	UPROPERTY()
	TObjectPtr<UCapsuleComponent> Hull;
	UPROPERTY()
	TObjectPtr<USkeletalMeshComponent> Body;
	UPROPERTY()
	TObjectPtr<AHabershamHitMarks> Marks;
	float Old = 0.0f, Bleeds = 0.0f;
	bool bLies = false;
};

#pragma once

#include "CoreMinimal.h"

class USkeletalMesh;
class USkeletalMeshComponent;

/** Where the joints are that say how far a body is bent, in the space of the mesh (x left, y ahead, z up). */
struct FZombieJoints
{
	FVector Pelvis = FVector::ZeroVector, Spine2 = FVector::ZeroVector, Spine4 = FVector::ZeroVector, Neck = FVector::ZeroVector;
	FVector ThighL = FVector::ZeroVector, ThighR = FVector::ZeroVector, CalfL = FVector::ZeroVector, CalfR = FVector::ZeroVector;
	/** Degrees from the lower spine to the upper, more when it arches backward. It is not zero standing: compare with the rest pose. */
	double Bend() const;
	/** Degrees between the thighs, sideways only. */
	double Spread() const;
};

/**
 * Two corrective shapes of the High zombies, driven by the pose: BellyFlat draws the belly in when the back arches backward (it
 * hung down like a sack), CrotchLift raises the crotch of the trousers when the legs are apart (it stretched to a flap).
 * Models without the shapes are left alone.
 */
struct HABERSHAM4D_API FZombieShapes
{
	/** Every frame, once the mesh has a pose. Does nothing while it is out of sight. */
	void Update(USkeletalMeshComponent* Mesh);

	/** 0 to 1. Arch: Bend() less that of the rest pose. */
	static float BellyFlat(double Arch) { return (float)FMath::Clamp((Arch - 8.0) / 52.0, 0.0, 1.0); }
	static float CrotchLift(double Spread) { return (float)FMath::Clamp((Spread - 22.0) / 50.0, 0.0, 1.0); }
	/** The joints in the pose At gives for a bone. False when a bone is missing. */
	static bool Joints(TFunctionRef<bool(FName, FVector&)> At, FZombieJoints& Out);
	/** Those of the model's rest pose. */
	static bool RestJoints(const USkeletalMesh* Model, FZombieJoints& Out);

private:
	TWeakObjectPtr<const USkeletalMesh> Of;
	float Belly = -1.0f, Crotch = -1.0f;    // as last set; below 0: not yet
};

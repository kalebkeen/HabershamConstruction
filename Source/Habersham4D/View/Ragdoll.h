#pragma once

#include "CoreMinimal.h"

class UPhysicsAsset;
class USkeletalMesh;

/** A body for the physics to throw about: capsules and joints worked out from where the bones of any mannequin-boned model are, so no asset has to be made for it. */
namespace HabershamRagdoll
{
	/** The bones that have a body, the pelvis first. */
	HABERSHAM4D_API TConstArrayView<FName> Bones();
	/** Made once for each model. Null when it lacks one of the bones. */
	HABERSHAM4D_API UPhysicsAsset* For(USkeletalMesh* Mesh);
}

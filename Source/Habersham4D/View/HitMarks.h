#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "HitMarks.generated.h"

class UInstancedStaticMeshComponent;

/** What shots and blows leave behind in zombie mode: drops of blood and chips that fly and fall, and the marks that stay (the oldest go first). */
UCLASS()
class HABERSHAM4D_API AHabershamHitMarks : public AActor
{
	GENERATED_BODY()

public:
	AHabershamHitMarks();
	virtual void Tick(float DeltaSeconds) override;
	/** Blood out of a body at At, away along Dir; some lands on the floor. */
	void Bleed(const FVector& At, const FVector& Dir, int32 Drops);
	/** A bullet in a wall: chips and a hole. A blow leaves only the chips. */
	void Chip(const FVector& At, const FVector& Normal, bool bHole);
	void Clear();
	TFunction<double(const FVector&)> DrawnZ;       // the floor as drawn over the one collided with
	int32 NumMarks() const { return Marked; }

private:
	static constexpr int32 MaxBits = 160;
	static constexpr int32 MaxMarks = 120;
	struct FBit { FVector At, Speed; float Left = 0.0f, Size = 1.0f; bool bBlood = false; };
	void Mark(const FVector& At, const FVector& Normal, double Size, const FLinearColor& C);
	void Fly(const FVector& At, const FVector& Speed, float Life, float Size, bool bBlood);

	UPROPERTY()
	TObjectPtr<UInstancedStaticMeshComponent> BitMesh;
	UPROPERTY()
	TObjectPtr<UInstancedStaticMeshComponent> MarkMesh;
	TArray<FBit> Bits;
	int32 NextBit = 0, NextMark = 0, Marked = 0;
};

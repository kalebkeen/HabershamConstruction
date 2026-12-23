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
	/** Blood out of a body at At, away along Dir: on the wall behind it if there is one, and on the floor. */
	void Bleed(const FVector& At, const FVector& Dir, int32 Drops);
	/** A few drops that leave a spot where they land. */
	void Drip(const FVector& At, const FVector& Speed, int32 Drops);
	/** Blood that spreads on the floor under At, up to Size cm across. */
	void Pool(const FVector& At, double Size);
	/** Bits of flesh that fly and come to lie about. */
	void Burst(const FVector& At, const FVector& Dir, int32 Pieces, double Speed);
	/** A bullet in a wall: chips and a hole. A blow leaves only the chips. */
	void Chip(const FVector& At, const FVector& Normal, bool bHole);
	void Clear();
	/** Takes away the marks on a wall that is no longer there. */
	void Wipe(TFunctionRef<bool(const FVector&)> Gone);
	TFunction<double(const FVector&)> DrawnZ;       // the floor as drawn over the one collided with
	int32 NumMarks() const { return Marked; }
	int32 NumStains() const { return Stained; }

private:
	static constexpr int32 MaxBits = 420;
	static constexpr int32 MaxMarks = 120;
	static constexpr int32 MaxStains = 260;
	static constexpr int32 MaxChunks = 90;
	enum ESplat : int32 { Round, Splat, Spray, Runs };      // in T_Blood
	struct FChunk { FVector At, Speed, Axis; double Turn = 0.0, Size = 1.0; float Left = 0.0f; };
	struct FSpread { int32 Stain = 0; float Age = 0.0f, Over = 6.0f, Dark = 0.0f; };
	void Stain(ESplat What, const FVector& At, const FVector& Normal, const FVector& Along, double Size, float Spread = 1.0f);
	int32 NextStain = 0, Stained = 0, NextChunk = 0;
	struct FBit { FVector At, Speed; float Left = 0.0f, Size = 1.0f; bool bBlood = false, bLands = false; };
	void Mark(const FVector& At, const FVector& Normal, double Size, const FLinearColor& C);
	void Fly(const FVector& At, const FVector& Speed, float Life, float Size, bool bBlood, bool bLands = false);

	UPROPERTY()
	TObjectPtr<UInstancedStaticMeshComponent> BitMesh;
	UPROPERTY()
	TObjectPtr<UInstancedStaticMeshComponent> MarkMesh;
	UPROPERTY()
	TObjectPtr<UInstancedStaticMeshComponent> StainMesh;
	UPROPERTY()
	TObjectPtr<UInstancedStaticMeshComponent> ChunkMesh;
	TArray<FBit> Bits;
	TArray<FChunk> Chunks;
	TArray<FSpread> Spreads;
	int32 NextBit = 0, NextMark = 0, Marked = 0;
};

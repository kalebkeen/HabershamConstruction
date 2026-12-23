#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Rubble.generated.h"

class UInstancedStaticMeshComponent;
class UMaterialInstanceDynamic;
struct FHabershamBreak;

/** What a hole in a building leaves: pieces of board, wood, insulation and glass that fly, bounce and lie about (the oldest go first), and dust that hangs in the air. */
UCLASS()
class HABERSHAM4D_API AHabershamRubble : public AActor
{
	GENERATED_BODY()

public:
	AHabershamRubble();
	virtual void Tick(float DeltaSeconds) override;
	/** Pieces out of a hole at At, mostly along Out. */
	void Throw(const FHabershamBreak& B, const FVector& At, const FVector& Out, double Spread, double Speed);
	void Dust(const FVector& At, const FVector& Out, int32 Count, double Size, double Speed);
	/** Fire for a moment, and what is left of it as smoke. */
	void Fireball(const FVector& At);
	void Clear();
	int32 NumLying() const;

private:
	static constexpr int32 MaxPieces = 420;
	static constexpr int32 MaxPuffs = 110;
	struct FPiece { FVector At, Speed, Axis, Size; double Turn = 0.0, Spin = 8.0; float Left = 0.0f; bool bUsed = false, bWedge = false; };
	struct FPuff { FVector At, Speed; double Size = 40.0, Grows = 60.0; float Age = 0.0f, Over = 0.0f, Alpha = 0.2f; FLinearColor Color; };
	void Load();
	void Puff(const FVector& At, const FVector& Speed, double Size, double Grows, float Over, float Alpha, const FLinearColor& C);

	UPROPERTY()
	TObjectPtr<UInstancedStaticMeshComponent> Boxes;
	UPROPERTY()
	TObjectPtr<UInstancedStaticMeshComponent> Wedges;
	UPROPERTY()
	TObjectPtr<UInstancedStaticMeshComponent> Puffs;
	TArray<FPiece> Pieces;
	TArray<FPuff> Clouds;
	int32 NextPiece = 0, NextPuff = 0;
	bool bLoaded = false;
};

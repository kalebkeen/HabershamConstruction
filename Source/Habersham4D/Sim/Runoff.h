#pragma once

#include "CoreMinimal.h"

/**
 * Rain on the site: how deep the water stands and where it runs. A shallow-water model on the
 * terrain grid (the local inertial form used by flood models such as LISFLOOD-FP): water moves from
 * cell to cell down the water surface slope against Manning friction. Heights, depths and lengths in
 * meters, time in seconds of storm.
 */
class FRunoff
{
public:
	/** A slot the water falls through, at one or more cells: its lip, width and height. */
	struct FOpening { TArray<int32> Cells; double Sill = 0.0; double Width = 0.0; double Height = 0.0; };
	struct FOutfall { int32 Cell = -1; FString Name; };
	/** A box in the storm drain. Its water leaves by its pipe to the next box (To), an outfall, or off the site. */
	struct FInlet
	{
		FString Name;
		TArray<FOpening> Openings;
		double CapM3s = 0.0;        // the pipe out, full flow; 0 = not known, no limit
		int32 To = -1;
		int32 Outfall = -1;
		double TakenM3 = 0.0;
		double Budget = 0.0;
		double FullSeconds = 0.0;   // how long its pipe ran full
	};
	struct FSpout { int32 Cell = -1; double AreaM2 = 0.0; };   // roof water let out here

	void Setup(int32 InNx, int32 InNz, double InCell, const FVector2D& InOrigin);
	bool IsReady() const { return Nx > 0; }
	void Clear();
	/** Advances the storm by Seconds with RainMps meters of rain a second. */
	void Run(double Seconds, double RainMps, bool bInletsOpen);

	int32 CellAt(double X, double Z) const;
	FVector2D PosOf(int32 I) const { return FVector2D(Origin.X + (I % Nx) * Cell, Origin.Y + (I / Nx) * Cell); }
	double DepthAt(double X, double Z) const { const int32 I = CellAt(X, Z); return I < 0 ? 0.0 : Depth[I]; }
	/** The lowest open cell within Reach cells, for an inlet or a downspout. */
	int32 LowCellNear(double X, double Z, int32 Reach) const;

	int32 Nx = 0;
	int32 Nz = 0;
	double Cell = 1.0;
	FVector2D Origin = FVector2D::ZeroVector;
	TArray<float> Ground;
	TArray<float> Depth;
	TArray<uint8> Blocked;      // under a building
	TArray<uint8> Paved;        // sheds all its rain: 1 a drive or parking, 2 a walk
	TArray<float> SillX;        // height of a curb along the face to the next cell east, or -1e9
	TArray<float> SillZ;        // and south
	TArray<FInlet> Inlets;
	TArray<FOutfall> Outfalls;
	TArray<FSpout> Spouts;
	double SoilMps = 0.3 * 0.0254 / 3600.0;   // what open ground soaks up (an assumption: no soils report in the plans)

	// Water budget since Clear, cubic meters.
	double RainM3 = 0.0;
	double SoakedM3 = 0.0;
	double DrainedM3 = 0.0;
	double LeftM3 = 0.0;        // ran off the edge of the grid
	double StormSeconds = 0.0;
	double StoredM3() const;

private:
	void Step(double Dt, double RainMps, bool bInletsOpen);
	TArray<float> Share;
	TArray<float> Qx;           // through the face to the next cell east, m2/s
	TArray<float> Qz;           // and south
};

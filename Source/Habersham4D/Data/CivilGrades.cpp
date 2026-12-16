#include "Data/CivilGrades.h"
#include "Habersham4D.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace
{
	struct FGrid
	{
		int32 Nx = 0, Nz = 0;
		double Cell = 1.0, X0 = 0.0, Z0 = 0.0;
		TArray<double> H;

		explicit FGrid(const TSharedPtr<FJsonObject>& T)
		{
			Nx = (int32)T->GetNumberField(TEXT("nx"));
			Nz = (int32)T->GetNumberField(TEXT("nz"));
			Cell = T->GetNumberField(TEXT("cell_m"));
			X0 = T->GetArrayField(TEXT("origin_m"))[0]->AsNumber();
			Z0 = T->GetArrayField(TEXT("origin_m"))[1]->AsNumber();
			for (const TSharedPtr<FJsonValue>& V : T->GetArrayField(TEXT("heights_m"))) { H.Add(V->AsNumber()); }
		}

		double At(double X, double Z) const
		{
			const double Fx = FMath::Clamp((X - X0) / Cell, 0.0, Nx - 1.001), Fz = FMath::Clamp((Z - Z0) / Cell, 0.0, Nz - 1.001);
			const int32 I = (int32)Fx, J = (int32)Fz;
			const double* P = &H[J * Nx + I];
			return FMath::Lerp(FMath::Lerp(P[0], P[1], Fx - I), FMath::Lerp(P[Nx], P[Nx + 1], Fx - I), Fz - J);
		}
	};
}

bool HabershamCivil::Apply(const TSharedPtr<FJsonObject>& Meta, const TArray<TSharedPtr<FJsonObject>>& Records)
{
	const TSharedPtr<FJsonObject>* Ter = nullptr;
	FString Text;
	TSharedPtr<FJsonObject> New;
	if (FParse::Param(FCommandLine::Get(), TEXT("old-grades")) || !Meta.IsValid() || !Meta->TryGetObjectField(TEXT("terrain"), Ter)) { return false; }
	if (!FFileHelper::LoadFileToString(Text, *FPaths::Combine(FPaths::ProjectConfigDir(), TEXT("grading.json"))) || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), New) || !New.IsValid())
	{
		UE_LOG(LogHabersham, Warning, TEXT("Config/grading.json not read: the ground is the model's own (L-1 spot grades)"));
		return false;
	}
	const FGrid Old(*Ter), Fine(New);
	if (Old.H.Num() != Old.Nx * Old.Nz || Fine.H.Num() != Fine.Nx * Fine.Nz) { return false; }

	static const TSet<FString> OnGround = { TEXT("paving"), TEXT("parking_subgrade"), TEXT("curbs"), TEXT("pavement_markings"), TEXT("sidewalks"), TEXT("landscape"),
		TEXT("light_pole_bases"), TEXT("light_poles"), TEXT("wheel_stops"), TEXT("carports"), TEXT("mailboxes") };
	int32 Moved = 0;
	double Sum = 0.0;
	for (const TSharedPtr<FJsonObject>& R : Records)
	{
		FString Building, Cat;
		R->TryGetStringField(TEXT("building"), Building);
		R->TryGetStringField(TEXT("category"), Cat);
		if (Building != TEXT("SITE") || !OnGround.Contains(Cat)) { continue; }
		const TArray<TSharedPtr<FJsonValue>> C = R->GetArrayField(TEXT("center"));
		const double X = C[0]->AsNumber(), Z = C[2]->AsNumber(), D = Fine.At(X, Z) - Old.At(X, Z);
		R->SetArrayField(TEXT("center"), { C[0], MakeShared<FJsonValueNumber>(C[1]->AsNumber() + D), C[2] });
		++Moved;
		Sum += FMath::Abs(D);
	}
	for (const TCHAR* Key : { TEXT("nx"), TEXT("nz"), TEXT("cell_m"), TEXT("origin_m"), TEXT("heights_m"), TEXT("existing_m"), TEXT("lawn"), TEXT("spots") })
	{
		(*Ter)->SetField(Key, New->TryGetField(Key));
	}
	UE_LOG(LogHabersham, Log, TEXT("Civil grades: %d x %d grid; %d site pieces moved to it, %.2f ft on average"), Fine.Nx, Fine.Nz, Moved, Sum / FMath::Max(Moved, 1) / 0.3048);
	return true;
}

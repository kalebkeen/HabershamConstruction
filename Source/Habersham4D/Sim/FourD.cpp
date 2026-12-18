#include "Sim/FourD.h"
#include "View/ElementsActor.h"

FLinearColor FFourD::GodotColor(const FString& Hex)
{
	return FLinearColor(FColor::FromHex(Hex));
}

const FLinearColor FFourD::InProgressColor = FFourD::GodotColor(TEXT("f2a33a"));
const FLinearColor FFourD::BehindColor = FFourD::GodotColor(TEXT("d6453d"));
const FLinearColor FFourD::OnTimeColor = FFourD::GodotColor(TEXT("3fa34d"));
const FLinearColor FFourD::GhostColor = FLinearColor(0.6f, 0.6f, 0.6f, 0.18f);
const FLinearColor FFourD::SelectedColor = FFourD::GodotColor(TEXT("19b5fe"));

void FFourD::Setup(const FScheduleStore* InStore, AHabershamElements* InReg)
{
	Store = InStore;
	Reg = InReg;
	const int32 N = Reg->Num();
	for (int32 M = 0; M < 2; ++M)
	{
		Reveal[M].SetNum(N);
		Finish[M].SetNum(N);
	}
	BaseFinish.SetNum(N);
	Linked.SetNumZeroed(N);
	constexpr double Inf = TNumericLimits<double>::Max();
	for (int32 I = 0; I < N; ++I)
	{
		double Rev[2] = { Inf, Inf };
		double Fin[2] = { -Inf, -Inf };
		bool bAny = false;
		TArray<FPaint> Paints;
		for (const FElementLink& L : Reg->Links[I])
		{
			if (!Store->Has(L.Uid)) { continue; }
			if (L.bBuild)
			{
				bAny = true;
				for (int32 M = 0; M < 2; ++M)
				{
					const FVector2D Sp = Store->Span(L.Uid, (FScheduleStore::EMode)M);
					Rev[M] = FMath::Min(Rev[M], Sp.X + L.Seq * (Sp.Y - Sp.X));
					Fin[M] = FMath::Max(Fin[M], Sp.Y);
				}
			}
			else if (L.bHasColor)
			{
				Paints.Add({ Store->Span(L.Uid, FScheduleStore::EMode::Actual).Y, Store->Span(L.Uid, FScheduleStore::EMode::Baseline).Y, L.Color });
			}
		}
		Linked[I] = bAny ? 1 : 0;
		for (int32 M = 0; M < 2; ++M)
		{
			Reveal[M][I] = Rev[M];
			Finish[M][I] = Fin[M];
		}
		BaseFinish[I] = Fin[1];
		if (Paints.Num() > 0)
		{
			Paint.Add(I, MoveTemp(Paints));
		}
	}
}

bool FFourD::IsBuiltAt(int32 I, double T, FScheduleStore::EMode Mode) const
{
	if (Reg->Existing[I]) { return true; }
	if (!Linked[I]) { return false; }
	const int32 M = Mode == FScheduleStore::EMode::Baseline ? 1 : 0;
	if (T < Reveal[M][I]) { return false; }
	return !(Reg->Temporary[I] && T >= Finish[M][I]);
}

FHabershamStats FFourD::Apply(double T, const FHabershamOptions& O)
{
	FHabershamStats Stats;
	const int32 M = O.Mode == FScheduleStore::EMode::Baseline ? 1 : 0;
	const int32 Lv = O.Level.IsEmpty() ? -2 : Reg->LevelIdOf(O.Level);
	const int32 Bd = O.Building.IsEmpty() ? -2 : Reg->BuildingIdOf(O.Building);
	const bool bCutCeilings = !O.bKeepCeilings && (!O.Level.IsEmpty() || !O.bShowSkin || O.bHideWalls);
	const TArray<double>& Rev = Reveal[M];
	const TArray<double>& Fin = Finish[M];
	for (int32 I = 0; I < Reg->Num(); ++I)
	{
		const bool bFiltered = (Lv != -2 && Reg->LevelId[I] != Lv)
			|| (Bd != -2 && Reg->BuildingId[I] != Bd)
			|| (!O.bShowSkin && Reg->Skin[I])
			|| (O.bHideWalls && Reg->Wall[I])
			|| (O.bHideGround && Reg->Cover[I])
			|| (Reg->Ceiling[I] && bCutCeilings);
		if (Reg->Existing[I])   // streets and ground that are there before the job
		{
			Reg->SetState(I, !bFiltered, Reg->BaseColors[I]);
			continue;
		}
		if (!Linked[I])
		{
			Stats.Unlinked++;
			Reg->SetState(I, O.bShowUnlinked && !bFiltered, GhostColor);
			continue;
		}
		if (T < Rev[I])
		{
			Stats.NotStarted++;
			Reg->SetState(I, false, GhostColor);
			continue;
		}
		if (Reg->Temporary[I])
		{
			if (T >= Fin[I])
			{
				Reg->SetState(I, false, GhostColor);
				continue;
			}
			Stats.Built++;
			const FLinearColor* U = UserColors.Find(I);
			Reg->SetState(I, !bFiltered, I == Selected ? SelectedColor : U ? *U : Reg->BaseColors[I]);
			continue;
		}
		FLinearColor Color = Reg->BaseColors[I];
		if (T < Fin[I])
		{
			Stats.InProgress++;
			const bool bLate = M == 0 && T > BaseFinish[I] + LateTolerance;
			if (bLate) { Stats.Behind++; }
			if (!Reg->Quiet[I]) { Color = bLate ? BehindColor : InProgressColor; }
		}
		else
		{
			Stats.Built++;
			if (const TArray<FPaint>* Ps = Paint.Find(I))
			{
				double Latest = TNumericLimits<double>::Lowest();
				for (const FPaint& P : *Ps)
				{
					const double Fe = M == 0 ? P.FinishActual : P.FinishBaseline;
					if (T >= Fe && Fe > Latest)
					{
						Latest = Fe;
						Color = P.Color;
					}
				}
			}
			if (O.bVariance && M == 0 && !Reg->Quiet[I])
			{
				Color = Fin[I] > BaseFinish[I] + LateTolerance ? BehindColor : OnTimeColor;
			}
		}
		if (T >= Fin[I] && !(O.bVariance && M == 0 && !Reg->Quiet[I]))
		{
			if (const FLinearColor* U = UserColors.Find(I)) { Color = *U; }
		}
		if (I == Selected) { Color = SelectedColor; }
		Reg->SetState(I, !bFiltered, Color);
	}
	Reg->Flush();
	return Stats;
}

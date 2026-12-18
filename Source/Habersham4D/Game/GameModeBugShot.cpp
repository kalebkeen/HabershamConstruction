// Shift+I bug shots: the frame on screen with a red cross at its center, plus a .json of where the
// camera is, which way it looks, the date and options, and the elements under and around the
// cross. Both go to Habersham_4D_Unreal/bug_reports. Port of main.gd save_bug_shot / bug_shot_info.
#include "Game/Habersham4DGameMode.h"
#include "Habersham4D.h"
#include "Data/HabershamCoords.h"
#include "View/ElementsActor.h"
#include "Sim/SiteGround.h"
#include "Pawns/OrbitPawn.h"
#include "Pawns/WalkPawn.h"
#include "Game/HabershamPlayerController.h"
#include "Camera/PlayerCameraManager.h"
#include "Engine/GameViewportClient.h"
#include "Engine/Engine.h"
#include "ImageUtils.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "UnrealClient.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonWriter.h"
#include "Serialization/JsonSerializer.h"

namespace
{
	/** A number rounded to 0.01 (or Step), written as plain decimals. */
	TSharedPtr<FJsonValue> Num(double V, double Step = 0.01)
	{
		return MakeShared<FJsonValueNumberString>(FString::SanitizeFloat(FMath::RoundToDouble(V / Step) * Step, 0));
	}

	TSharedPtr<FJsonValue> Vec(const FVector& P)
	{
		return MakeShared<FJsonValueArray>(TArray<TSharedPtr<FJsonValue>>{ Num(P.X), Num(P.Y), Num(P.Z) });
	}

	FString Str(const TSharedPtr<FJsonObject>& O, const TCHAR* Key)
	{
		const TSharedPtr<FJsonValue> V = O->TryGetField(Key);
		if (!V.IsValid() || V->IsNull()) { return FString(); }
		if (V->Type == EJson::Number) { return FString::SanitizeFloat(V->AsNumber(), 0); }
		FString S;
		V->TryGetString(S);
		return S;
	}

	/** Entry point of a ray (data frame) into a box, or false. */
	bool BoxEntry(const FBox& B, const FVector& From, const FVector& Dir, FVector& Out)
	{
		if (B.IsInside(From)) { Out = From; return true; }
		FVector N;
		float Time = 0.f;
		return FMath::LineExtentBoxIntersection(B, From, From + Dir * 1e6, FVector::ZeroVector, Out, N, Time);
	}

	void DrawCross(TArray<FColor>& Px, int32 W, int32 H)
	{
		const int32 Cx = W / 2, Cy = H / 2;
		for (int32 K = -14; K <= 14; ++K)
		{
			if (FMath::Abs(K) < 4) { continue; }
			for (int32 Wd = -1; Wd <= 1; ++Wd)
			{
				for (const FIntPoint P : { FIntPoint(Cx + K, Cy + Wd), FIntPoint(Cx + Wd, Cy + K) })
				{
					if (P.X >= 0 && P.Y >= 0 && P.X < W && P.Y < H) { Px[P.Y * W + P.X] = FColor(255, 26, 26, 255); }
				}
			}
		}
	}
}

void AHabersham4DGameMode::CameraView(FVector& Eye, FVector& Look, double& VFov) const
{
	const AHabershamPlayerController* PC = Controller();
	Eye = FVector::ZeroVector;
	Look = FVector(0, 0, -1);
	VFov = 75.0;
	if (PC && PC->PlayerCameraManager)
	{
		Eye = HabershamCoords::FromUE(PC->PlayerCameraManager->GetCameraLocation());
		Look = HabershamCoords::DirFromUE(PC->PlayerCameraManager->GetCameraRotation().Vector()).GetSafeNormal();
	}
	if (PC && PC->GetPawn() == Walker)
	{
		VFov = Walker->VerticalFov();
	}
}

TSharedPtr<FJsonObject> AHabersham4DGameMode::RecInfo(int32 I, const FVector& Eye) const
{
	const TSharedPtr<FJsonObject>& Rec = Reg->Records[I];
	const FBox& B = Reg->Boxes[I];
	TSharedPtr<FJsonObject> D = MakeShared<FJsonObject>();
	D->SetNumberField(TEXT("index"), I);
	D->SetStringField(TEXT("id"), Str(Rec, TEXT("id")));
	D->SetStringField(TEXT("category"), Str(Rec, TEXT("category")));
	D->SetStringField(TEXT("label"), Reg->CategoryLabel(I));
	D->SetStringField(TEXT("building"), Str(Rec, TEXT("building")));
	D->SetStringField(TEXT("level"), Str(Rec, TEXT("level")));
	D->SetField(TEXT("box_min_m"), Vec(B.Min));
	D->SetField(TEXT("box_max_m"), Vec(B.Max));
	D->SetField(TEXT("box_size_ft"), Vec(B.GetSize() / HabershamCoords::Ft));
	D->SetField(TEXT("distance_m"), Num(FVector::Dist(B.GetCenter(), Eye)));
	for (const TCHAR* K : { TEXT("unit"), TEXT("fixture"), TEXT("shape"), TEXT("product"), TEXT("source") })
	{
		if (Rec->HasField(K)) { D->SetField(K, Rec->TryGetField(K)); }
	}
	return D;
}

TSharedPtr<FJsonObject> AHabersham4DGameMode::BugShotInfo()
{
	FVector Eye, Look;
	double VFov = 75.0;
	CameraView(Eye, Look, VFov);
	const double Yaw = FMath::RadiansToDegrees(FMath::Atan2(-Look.X, -Look.Z));
	const double Pitch = FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(Look.Y, -1.0, 1.0)));
	FString Mode = TEXT("orbit overview");
	if (Walking >= 0) { Mode = Walker->bFlying ? TEXT("apartment free cam") : TEXT("apartment walk"); }
	else if (bRoaming) { Mode = Walker->bFlying ? TEXT("free cam") : TEXT("walking"); }
	const FString Iso = FScheduleStore::IsoDate(T);

	TSharedPtr<FJsonObject> Info = MakeShared<FJsonObject>();
	Info->SetStringField(TEXT("saved"), FDateTime::Now().ToString(TEXT("%Y-%m-%dT%H:%M:%S")));
	Info->SetStringField(TEXT("viewer"), TEXT("unreal"));
	Info->SetStringField(TEXT("mode"), Mode);
	Info->SetStringField(TEXT("sim_date"), FScheduleStore::DateText(T));
	Info->SetStringField(TEXT("schedule"), Opts.Mode == FScheduleStore::EMode::Baseline ? TEXT("baseline") : TEXT("actual"));
	TSharedPtr<FJsonObject> Cam = MakeShared<FJsonObject>();
	Cam->SetField(TEXT("eye_m"), Vec(Eye));
	Cam->SetField(TEXT("eye_ft"), Vec(Eye / HabershamCoords::Ft));
	Cam->SetField(TEXT("yaw_deg"), Num(Yaw, 0.1));
	Cam->SetField(TEXT("pitch_deg"), Num(Pitch, 0.1));
	Cam->SetField(TEXT("look_dir"), Vec(Look));
	Cam->SetField(TEXT("fov_deg"), Num(VFov, 0.1));
	Info->SetObjectField(TEXT("camera"), Cam);
	TSharedPtr<FJsonObject> O = MakeShared<FJsonObject>();
	O->SetStringField(TEXT("level"), Opts.Level);
	O->SetStringField(TEXT("building"), Opts.Building);
	O->SetBoolField(TEXT("skin"), Opts.bShowSkin);
	O->SetBoolField(TEXT("walls_hidden"), Opts.bHideWalls);
	O->SetBoolField(TEXT("variance"), Opts.bVariance);
	O->SetBoolField(TEXT("evening"), bEvening);
	O->SetBoolField(TEXT("lights"), bLightsOn);
	O->SetStringField(TEXT("assets"), Reg->bUseV2 ? TEXT("v2") : TEXT("v1"));
	Info->SetObjectField(TEXT("options"), O);
	int32 Vx = 0, Vy = 0;
	if (const AHabershamPlayerController* PC = Controller()) { PC->GetViewportSize(Vx, Vy); }
	Info->SetArrayField(TEXT("screen"), { MakeShared<FJsonValueNumber>(Vx), MakeShared<FJsonValueNumber>(Vy) });
	if (Walking >= 0)
	{
		const TSharedPtr<FJsonObject>& A = Apartments[Walking];
		TSharedPtr<FJsonObject> Ap = MakeShared<FJsonObject>();
		for (const TCHAR* K : { TEXT("unit"), TEXT("building"), TEXT("level"), TEXT("type") }) { Ap->SetStringField(K, Str(A, K)); }
		Info->SetObjectField(TEXT("apartment"), Ap);
		const FVector Fp = Walker->FeetPosition();
		Info->SetStringField(TEXT("repro_args_walk"), FString::Printf(TEXT("-date=%s -walk=%s@%s -at=%.2f,%.2f,%.2f -yaw=%.1f -pitch=%.1f"),
			*Iso, *Str(A, TEXT("unit")), *Str(A, TEXT("level")), Fp.X, Fp.Y, Fp.Z, Yaw, Pitch));
	}
	if (Walker->bActive)
	{
		Info->SetField(TEXT("walker_feet_m"), Vec(Walker->FeetPosition()));
	}
	FString Repro;
	if (bRoaming || Walking >= 0)
	{
		Repro = FString::Printf(TEXT("-date=%s -fly=%.2f,%.2f,%.2f,%.1f,%.1f"), *Iso, Eye.X, Eye.Y, Eye.Z, Yaw, Pitch);
	}
	else if (const AHabershamOrbitPawn* Ob = OrbitPawn())
	{
		Repro = FString::Printf(TEXT("-date=%s -orbit=%.2f,%.2f,%.2f,%.2f,%.1f,%.1f"), *Iso, Ob->Target.X, Ob->Target.Y, Ob->Target.Z, Ob->Distance,
			FMath::RadiansToDegrees(Ob->Yaw), FMath::RadiansToDegrees(Ob->Pitch));
	}
	if (!Opts.Level.IsEmpty()) { Repro += TEXT(" -level=") + Opts.Level; }
	Info->SetStringField(TEXT("repro_args"), Repro);

	// What the screen center hits, and everything whose box is near that point (the clipping suspects).
	const int32 HitI = Reg->Pick(Eye, Look, 1e9);
	bool bHitP = false;
	FVector HitP = FVector::ZeroVector;
	if (HitI >= 0)
	{
		bHitP = BoxEntry(Reg->Boxes[HitI], Eye, Look, HitP);
		Info->SetObjectField(TEXT("center_element"), RecInfo(HitI, Eye));
	}
	FVector Gh;
	if (Ground->RayHit(Eye, Look, 3000.0, Gh))
	{
		Info->SetField(TEXT("center_ground_m"), Vec(Gh));
		if (!bHitP || FVector::Dist(Eye, Gh) < FVector::Dist(Eye, HitP))
		{
			HitP = Gh;
			bHitP = true;
		}
	}
	if (bHitP)
	{
		Info->SetField(TEXT("center_point_m"), Vec(HitP));
		Info->SetField(TEXT("center_distance_m"), Num(FVector::Dist(Eye, HitP)));
		TArray<int32> Near;
		for (int32 I = 0; I < Reg->Num(); ++I)
		{
			if (Reg->IsVisibleRecord(I) && Reg->Boxes[I].ExpandBy(0.4).IsInside(HitP)) { Near.Add(I); }
		}
		Near.Sort([this, &HitP](int32 A, int32 B) { return FVector::Dist(Reg->Boxes[A].GetCenter(), HitP) < FVector::Dist(Reg->Boxes[B].GetCenter(), HitP); });
		TArray<TSharedPtr<FJsonValue>> List;
		for (int32 K = 0; K < FMath::Min(25, Near.Num()); ++K) { List.Add(MakeShared<FJsonValueObject>(RecInfo(Near[K], Eye))); }
		Info->SetArrayField(TEXT("near_center"), List);
		Info->SetNumberField(TEXT("near_center_total"), Near.Num());
	}
	// Elements the camera itself is inside (looking out through a wall or a slab).
	TArray<TSharedPtr<FJsonValue>> Inside;
	for (int32 I = 0; I < Reg->Num() && Inside.Num() < 15; ++I)
	{
		if (Reg->IsVisibleRecord(I) && Reg->Boxes[I].IsInside(Eye)) { Inside.Add(MakeShared<FJsonValueObject>(RecInfo(I, Eye))); }
	}
	Info->SetArrayField(TEXT("camera_inside"), Inside);
	return Info;
}

namespace
{
	/** Godot's layout (two-space indent, one field a line), but arrays of plain values on one line. */
	FString PrettyJson(const TSharedPtr<FJsonValue>& V, int32 Depth)
	{
		auto Scalar = [](const TSharedPtr<FJsonValue>& X) -> FString
		{
			FString Out;
			const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> W = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Out);
			W->WriteArrayStart();
			FJsonSerializer::Serialize(X, FString(), W, false);
			W->WriteArrayEnd();
			W->Close();
			return Out.Mid(1, Out.Len() - 2);
		};
		const FString Pad = FString::ChrN((Depth + 1) * 2, TEXT(' '));
		const FString End = FString::ChrN(Depth * 2, TEXT(' '));
		if (V->Type == EJson::Object)
		{
			const TSharedPtr<FJsonObject> O = V->AsObject();
			if (O->Values.Num() == 0) { return TEXT("{}"); }
			TArray<FString> Parts;
			for (const TPair<FString, TSharedPtr<FJsonValue>>& P : O->Values)
			{
				Parts.Add(Pad + Scalar(MakeShared<FJsonValueString>(P.Key)) + TEXT(": ") + PrettyJson(P.Value, Depth + 1));
			}
			return TEXT("{\n") + FString::Join(Parts, TEXT(",\n")) + TEXT("\n") + End + TEXT("}");
		}
		if (V->Type == EJson::Array)
		{
			const TArray<TSharedPtr<FJsonValue>>& A = V->AsArray();
			if (A.Num() == 0) { return TEXT("[]"); }
			bool bFlat = true;
			for (const TSharedPtr<FJsonValue>& X : A) { bFlat &= X->Type != EJson::Object && X->Type != EJson::Array; }
			TArray<FString> Parts;
			for (const TSharedPtr<FJsonValue>& X : A) { Parts.Add(bFlat ? Scalar(X) : Pad + PrettyJson(X, Depth + 1)); }
			return bFlat ? TEXT("[") + FString::Join(Parts, TEXT(", ")) + TEXT("]")
				: TEXT("[\n") + FString::Join(Parts, TEXT(",\n")) + TEXT("\n") + End + TEXT("]");
		}
		return Scalar(V);
	}
}

void AHabersham4DGameMode::SaveBugShot(bool bAskNote)
{
	const FString Dir = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectDir(), TEXT("bug_reports")));
	IFileManager::Get().MakeDirectory(*Dir, true);
	const FString Stamp = FDateTime::Now().ToString(TEXT("%Y-%m-%d_%H%M%S"));
	FString Base = FPaths::Combine(Dir, TEXT("shot_") + Stamp);
	for (int32 N = 2; FPaths::FileExists(Base + TEXT(".png")) || FPaths::FileExists(Base + TEXT(".json")); ++N)
	{
		Base = FPaths::Combine(Dir, FString::Printf(TEXT("shot_%s_%d"), *Stamp, N));
	}
	TSharedPtr<FJsonObject> Info = BugShotInfo();
	Info->SetStringField(TEXT("image"), FPaths::GetCleanFilename(Base) + TEXT(".png"));
	const FString Json = PrettyJson(MakeShared<FJsonValueObject>(Info), 0) + TEXT("\n");
	FFileHelper::SaveStringToFile(Json, *(Base + TEXT(".json")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	if (bAskNote)
	{
		// The note box: the shot is saved already, and only a shot with a note goes to Claude.
		NoteBase = Base;
		NoteInfo = Info;
		bNoteOpen = true;
		++NoteSerial;
		if (AHabershamPlayerController* PC = Controller())
		{
			if (PC->IsLookCaptured()) { PC->SetLookCaptured(false); }   // the mouse is needed for the buttons
		}
	}

	// The frame comes back from the renderer a frame later; draw the cross on it and save it.
	const FString Png = Base + TEXT(".png");
	if (ShotHandle.IsValid()) { UGameViewportClient::OnScreenshotCaptured().Remove(ShotHandle); }
	ShotHandle = UGameViewportClient::OnScreenshotCaptured().AddLambda([this, Png](int32 W, int32 H, const TArray<FColor>& Colors)
	{
		TArray<FColor> Px = Colors;
		DrawCross(Px, W, H);
		TArray64<uint8> Out;
		FImageUtils::PNGCompressImageArray(W, H, TArrayView64<const FColor>(Px.GetData(), Px.Num()), Out);
		FFileHelper::SaveArrayToFile(Out, *Png);
		UE_LOG(LogHabersham, Log, TEXT("bug shot: %s"), *Png);
		ShowToast(FString::Printf(TEXT("Bug shot saved: %s"), *FPaths::GetBaseFilename(Png)));
		UGameViewportClient::OnScreenshotCaptured().Remove(ShotHandle);
		ShotHandle.Reset();
	});
	FScreenshotRequest::RequestScreenshot(Png, true, false);
}

void AHabersham4DGameMode::SubmitBugNote(const FString& Note)
{
	const FString Text = Note.TrimStartAndEnd();
	if (!bNoteOpen || Text.IsEmpty())
	{
		CancelBugNote();
		return;
	}
	bNoteOpen = false;
	const FString Path = NoteBase + TEXT(".json");
	const TSharedPtr<FJsonObject> Info = NoteInfo;
	NoteInfo.Reset();
	if (!Info.IsValid() || !FPaths::FileExists(Path))
	{
		ShowToast(TEXT("Could not add the note: ") + Path + TEXT(" is missing"));
		return;
	}
	Info->SetStringField(TEXT("note"), Text);
	// Written beside it and moved over, so the helper never reads half a file.
	const FString Tmp = NoteBase + TEXT(".json.tmp");
	if (!FFileHelper::SaveStringToFile(PrettyJson(MakeShared<FJsonValueObject>(Info), 0) + TEXT("\n"), *Tmp, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM)
		|| !IFileManager::Get().Move(*Path, *Tmp, true, true))
	{
		ShowToast(TEXT("Could not add the note to ") + Path);
		return;
	}
	FBugRow Row;
	Row.Base = NoteBase;
	Row.Note = Text;
	BugRows.Insert(Row, 0);
	++BugSerial;
	BugPollLeft = 0.0;
	ShowToast(TEXT("Note sent to Claude"));
}

void AHabersham4DGameMode::CancelBugNote()
{
	if (bNoteOpen) { ShowToast(FString::Printf(TEXT("Bug shot saved without a note: %s"), *FPaths::GetBaseFilename(NoteBase))); }
	bNoteOpen = false;
	NoteInfo.Reset();
}

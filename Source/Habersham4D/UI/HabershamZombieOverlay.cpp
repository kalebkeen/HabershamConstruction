#include "UI/HabershamZombieOverlay.h"
#include "Game/Habersham4DGameMode.h"
#include "Engine/Texture2D.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "Misc/PackageName.h"
#include "Rendering/DrawElements.h"
#include "Styling/CoreStyle.h"

void SHabershamZombieOverlay::Construct(const FArguments& Args)
{
	Mode = Args._GameMode;
	SetVisibility(EVisibility::HitTestInvisible);
	SetCanTick(false);
	ForceVolatile(true);
	Plain.DrawAs = ESlateBrushDrawType::Image;
}

int32 SHabershamZombieOverlay::OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Clip, FSlateWindowElementList& Out, int32 Layer, const FWidgetStyle& Style, bool bEnabled) const
{
	const AHabersham4DGameMode* GM = Mode.Get();
	if (!GM || !GM->bZombies || !GM->OnFootForZombies()) { return Layer; }
	if (!bLooked)
	{
		bLooked = true;
		const TCHAR* Package = TEXT("/Game/FirstPersonHorrorKit/Widget/Icons/T_blood_screen");
		if (FPackageName::DoesPackageExist(Package)) { BloodTexture.Reset(LoadObject<UTexture2D>(nullptr, TEXT("/Game/FirstPersonHorrorKit/Widget/Icons/T_blood_screen.T_blood_screen"))); }
		Blood.DrawAs = ESlateBrushDrawType::Image;
		if (BloodTexture) { Blood.SetResourceObject(BloodTexture.Get()); }
	}
	const FVector2f Full(Geometry.GetLocalSize());
	auto Box = [&](const FVector2f& At, const FVector2f& Size, const FLinearColor& C, const FSlateBrush* B) { FSlateDrawElement::MakeBox(Out, Layer, Geometry.ToPaintGeometry(Size, FSlateLayoutTransform(At)), B, ESlateDrawEffect::None, C); };
	if (GM->IsScoped())
	{
		if (!ScopeTexture)      // black with a round hole
		{
			constexpr int32 N = 512;
			UTexture2D* X = UTexture2D::CreateTransient(N, N, PF_B8G8R8A8);
			FColor* Px = static_cast<FColor*>(X->GetPlatformData()->Mips[0].BulkData.Lock(LOCK_READ_WRITE));
			for (int32 I = 0; I < N * N; ++I)
			{
				const double R = FVector2D((I % N) - N / 2 + 0.5, (I / N) - N / 2 + 0.5).Size() / (N / 2);
				Px[I] = FColor(0, 0, 0, (uint8)(255.0 * FMath::SmoothStep(0.86, 0.97, R)));
			}
			X->GetPlatformData()->Mips[0].BulkData.Unlock();
			X->UpdateResource();
			ScopeTexture.Reset(X);
			Scope.DrawAs = ESlateBrushDrawType::Image;
			Scope.SetResourceObject(X);
		}
		const float Side = Full.Y, Left = (Full.X - Side) * 0.5f;
		++Layer;
		Box(FVector2f(Left, 0), FVector2f(Side, Side), FLinearColor::White, &Scope);
		Box(FVector2f(0, 0), FVector2f(Left + 1.0f, Side), FLinearColor::Black, &Plain);
		Box(FVector2f(Left + Side - 1.0f, 0), FVector2f(Left + 2.0f, Side), FLinearColor::Black, &Plain);
		Box(FVector2f(Left, Full.Y * 0.5f - 0.75f), FVector2f(Side, 1.5f), FLinearColor(0, 0, 0, 0.85f), &Plain);
		Box(FVector2f(Full.X * 0.5f - 0.75f, 0), FVector2f(1.5f, Side), FLinearColor(0, 0, 0, 0.85f), &Plain);
	}
	if (GM->HitShown > 0.0f)
	{
		++Layer;
		const FVector2f Mid = Full * 0.5f;
		const FLinearColor C = GM->bHitHead ? FLinearColor(1.0f, 0.15f, 0.1f, GM->HitShown) : FLinearColor(1.0f, 1.0f, 1.0f, GM->HitShown);
		for (const FVector2f& D : { FVector2f(1, 1), FVector2f(-1, 1), FVector2f(1, -1), FVector2f(-1, -1) })
		{
			FSlateDrawElement::MakeLines(Out, Layer, Geometry.ToPaintGeometry(), TArray<FVector2f>{ Mid + D * 8.0f, Mid + D * 16.0f }, ESlateDrawEffect::None, C, true, 2.0f);
		}
	}
	if (const FString Held = GM->WeaponText(); !Held.IsEmpty())
	{
		++Layer;
		auto Right = [&](const FString& Text, int32 Points, float Up, const FLinearColor& C)
		{
			if (Text.IsEmpty()) { return; }
			const FSlateFontInfo Font = FCoreStyle::GetDefaultFontStyle("Bold", Points);
			const FVector2f Size(FSlateApplication::Get().GetRenderer()->GetFontMeasureService()->Measure(Text, Font));
			const FVector2f At(Full.X - Size.X - 28.0f, Full.Y - Up);
			FSlateDrawElement::MakeText(Out, Layer, Geometry.ToPaintGeometry(Size, FSlateLayoutTransform(At + FVector2f(1.5f, 1.5f))), Text, Font, ESlateDrawEffect::None, FLinearColor(0, 0, 0, 0.8f));
			FSlateDrawElement::MakeText(Out, Layer + 1, Geometry.ToPaintGeometry(Size, FSlateLayoutTransform(At)), Text, Font, ESlateDrawEffect::None, C);
		};
		Right(GM->AmmoText(), 24, 96.0f, FLinearColor(1.0f, 0.92f, 0.75f, 0.95f));
		Right(Held, 13, 54.0f, FLinearColor(1, 1, 1, 0.8f));
		if (GM->ZombieKills > 0) { Right(FString::Printf(TEXT("%d down"), GM->ZombieKills), 12, 118.0f, FLinearColor(0.9f, 0.25f, 0.2f, 0.9f)); }
		++Layer;
	}
	const float Hurt = FMath::Clamp(FMath::Max(GM->ZombieHurt, 0.75f * (1.0f - GM->PlayerHealth / 100.0f)), 0.0f, 1.0f);
	if (Hurt > 0.01f && BloodTexture) { FSlateDrawElement::MakeBox(Out, ++Layer, Geometry.ToPaintGeometry(), &Blood, ESlateDrawEffect::None, FLinearColor(1.0f, 1.0f, 1.0f, Hurt)); }
	else if (GM->ZombieHurt > 0.01f) { FSlateDrawElement::MakeBox(Out, ++Layer, Geometry.ToPaintGeometry(), &Plain, ESlateDrawEffect::None, FLinearColor(0.4f, 0.0f, 0.0f, 0.4f * GM->ZombieHurt)); }
	if (GM->ZombieFade > 0.0f)
	{
		FSlateDrawElement::MakeBox(Out, ++Layer, Geometry.ToPaintGeometry(), &Plain, ESlateDrawEffect::None, FLinearColor(0.0f, 0.0f, 0.0f, GM->ZombieFade));
		const FSlateFontInfo Font = FCoreStyle::GetDefaultFontStyle("Bold", 34);
		const FText Text = FText::FromString(TEXT("It got you"));
		const FVector2f Size = FVector2f(FSlateApplication::Get().GetRenderer()->GetFontMeasureService()->Measure(Text, Font));
		const FVector2f At = (FVector2f(Geometry.GetLocalSize()) - Size) * 0.5f;
		FSlateDrawElement::MakeText(Out, ++Layer, Geometry.ToPaintGeometry(Size, FSlateLayoutTransform(At)), Text, Font, ESlateDrawEffect::None, FLinearColor(0.55f, 0.03f, 0.03f, GM->ZombieFade));
	}
	return Layer;
}

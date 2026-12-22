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

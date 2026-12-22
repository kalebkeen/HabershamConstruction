#pragma once

#include "CoreMinimal.h"
#include "Styling/SlateBrush.h"
#include "UObject/StrongObjectPtr.h"
#include "Widgets/SLeafWidget.h"

class AHabersham4DGameMode;
class UTexture2D;

/** Zombie mode's screen: the weapon and its ammo, a cross when you hit, the scope, blood at the edges when struck or badly hurt, and black when it has got you. */
class SHabershamZombieOverlay : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SHabershamZombieOverlay) {}
		SLATE_ARGUMENT(TWeakObjectPtr<AHabersham4DGameMode>, GameMode)
	SLATE_END_ARGS()

	void Construct(const FArguments& Args);
	virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D::ZeroVector; }
	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Clip, FSlateWindowElementList& Out, int32 Layer, const FWidgetStyle& Style, bool bEnabled) const override;

private:
	TWeakObjectPtr<AHabersham4DGameMode> Mode;
	mutable FSlateBrush Blood;
	mutable TStrongObjectPtr<UTexture2D> BloodTexture;
	mutable FSlateBrush Scope;
	mutable TStrongObjectPtr<UTexture2D> ScopeTexture;
	mutable bool bLooked = false;
	FSlateBrush Plain;
};

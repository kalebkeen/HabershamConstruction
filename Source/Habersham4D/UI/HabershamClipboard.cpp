#include "UI/HabershamClipboard.h"
#include "Game/Habersham4DGameMode.h"
#include "Engine/Texture2D.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Styling/CoreStyle.h"
#include "Styling/SlateTypes.h"
#include "Framework/Application/SlateApplication.h"
#include "Rendering/DrawElements.h"
#include "Widgets/SLeafWidget.h"
#include "Widgets/SOverlay.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SWrapBox.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Input/SButton.h"

namespace
{
	FSlateFontInfo BoardFont(int32 Size, bool bBold = false) { return FCoreStyle::GetDefaultFontStyle(bBold ? TEXT("Bold") : TEXT("Regular"), Size); }
	FLinearColor BoardHex(const TCHAR* H) { return FLinearColor(FColor::FromHex(H)); }

	const FSlateBrush* Rounded(const TCHAR* Fill, float Radius, const TCHAR* Edge, float EdgeWidth)
	{
		return new FSlateRoundedBoxBrush(BoardHex(Fill), Radius, BoardHex(Edge), EdgeWidth);   // kept for the whole run
	}
	const FSlateBrush* WoodBrush() { static const FSlateBrush* B = Rounded(TEXT("7a5230"), 14.f, TEXT("4c3019"), 3.f); return B; }
	const FSlateBrush* PaperBrush() { static const FSlateBrush* B = Rounded(TEXT("ffffff"), 2.f, TEXT("b9b4a8"), 1.f); return B; }
	const FSlateBrush* ClipBrush() { static const FSlateBrush* B = Rounded(TEXT("aeb4ba"), 7.f, TEXT("5d646b"), 2.f); return B; }
	const FSlateBrush* ClipShineBrush() { static const FSlateBrush* B = Rounded(TEXT("d9dde0"), 3.f, TEXT("c3c8cc"), 1.f); return B; }
	const FSlateBrush* ClipHoleBrush() { static const FSlateBrush* B = Rounded(TEXT("4c3019"), 8.f, TEXT("5d646b"), 2.f); return B; }

	const FButtonStyle& BoardButton()
	{
		static const FButtonStyle S = []()
		{
			FButtonStyle B = FCoreStyle::Get().GetWidgetStyle<FButtonStyle>("Button");
			B.SetNormal(FSlateRoundedBoxBrush(BoardHex(TEXT("f3ecdd")), 4.f, BoardHex(TEXT("4c3019")), 1.f));
			B.SetHovered(FSlateRoundedBoxBrush(BoardHex(TEXT("ffffff")), 4.f, BoardHex(TEXT("4c3019")), 1.f));
			B.SetPressed(FSlateRoundedBoxBrush(BoardHex(TEXT("d8ccb4")), 4.f, BoardHex(TEXT("4c3019")), 1.f));
			B.SetNormalPadding(FMargin(9, 3));
			B.SetPressedPadding(FMargin(9, 4, 9, 2));
			return B;
		}();
		return S;
	}

	void BackToGame()
	{
		if (FSlateApplication::IsInitialized()) { FSlateApplication::Get().SetAllUserFocusToGameViewport(); }
	}
}

/** The sheet on the board. */
class SPlanPaper : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SPlanPaper) {}
		SLATE_ARGUMENT(TWeakObjectPtr<AHabersham4DGameMode>, GameMode)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs)
	{
		GM = InArgs._GameMode;
		SetClipping(EWidgetClipping::ClipToBounds);
		SetCursor(EMouseCursor::GrabHand);
	}

	virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(1200, 800); }

	virtual void Tick(const FGeometry& G, const double Now, const float Dt) override
	{
		SLeafWidget::Tick(G, Now, Dt);
		if (GM.IsValid() && GM->PlanSerial != SheetSeen)
		{
			SheetSeen = GM->PlanSerial;   // a new sheet is shown whole
			Zoom = 1.f;
			Corner = FVector2D::ZeroVector;
		}
		if (GM.IsValid()) { GM->PlanView = FVector(Zoom, Corner.X, Corner.Y); }
		Invalidate(EInvalidateWidgetReason::Paint);
	}

	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& G, const FSlateRect& Cull, FSlateWindowElementList& Out, int32 Layer, const FWidgetStyle& Style, bool bEnabled) const override
	{
		FSlateDrawElement::MakeBox(Out, Layer, G.ToPaintGeometry(), PaperBrush());
		UTexture2D* Tex = GM.IsValid() ? GM->PlanTexture() : nullptr;
		Picture.SetResourceObject(Tex);
		const FVector2D Size(G.GetLocalSize());
		if (Tex)
		{
			Picture.ImageSize = FVector2f((float)Tex->GetSizeX(), (float)Tex->GetSizeY());
			FSlateDrawElement::MakeBox(Out, Layer + 1, G.ToPaintGeometry(FVector2f(Size * Zoom), FSlateLayoutTransform(FVector2f(Corner))), &Picture);
			return Layer + 1;
		}
		const FString Text = GM.IsValid() && GM->PlanFailed() ? TEXT("This sheet's picture could not be read") : TEXT("Finding the sheet...");
		FSlateDrawElement::MakeText(Out, Layer + 1, G.ToPaintGeometry(FVector2f(Size), FSlateLayoutTransform(FVector2f((float)Size.X * 0.5f - 90.f, (float)Size.Y * 0.5f))),
			Text, BoardFont(14), ESlateDrawEffect::None, FLinearColor(0.2f, 0.2f, 0.2f));
		return Layer + 1;
	}

	virtual FReply OnMouseWheel(const FGeometry& G, const FPointerEvent& E) override
	{
		ZoomAt(G, E, Zoom * FMath::Pow(1.25f, E.GetWheelDelta()));
		return FReply::Handled();
	}

	virtual FReply OnMouseButtonDoubleClick(const FGeometry& G, const FPointerEvent& E) override
	{
		ZoomAt(G, E, Zoom > 1.05f ? 1.f : 3.f);
		return FReply::Handled();
	}

	virtual FReply OnMouseButtonDown(const FGeometry&, const FPointerEvent&) override
	{
		return FReply::Handled().CaptureMouse(SharedThis(this));
	}

	virtual FReply OnMouseButtonUp(const FGeometry&, const FPointerEvent&) override
	{
		return HasMouseCapture() ? FReply::Handled().ReleaseMouseCapture() : FReply::Handled();
	}

	virtual FReply OnMouseMove(const FGeometry& G, const FPointerEvent& E) override
	{
		if (!HasMouseCapture()) { return FReply::Unhandled(); }
		Corner += FVector2D(E.GetCursorDelta()) / G.Scale;
		KeepOnBoard(G);
		return FReply::Handled();
	}

private:
	void ZoomAt(const FGeometry& G, const FPointerEvent& E, float NewZoom)
	{
		// What is under the mouse stays under it.
		NewZoom = FMath::Clamp(NewZoom, 1.f, 10.f);
		const FVector2D At(G.AbsoluteToLocal(E.GetScreenSpacePosition()));
		Corner = At - (At - Corner) * (NewZoom / Zoom);
		Zoom = NewZoom;
		KeepOnBoard(G);
	}

	void KeepOnBoard(const FGeometry& G)
	{
		const FVector2D Least = FVector2D(G.GetLocalSize()) * (1.f - Zoom);
		Corner.X = FMath::Clamp(Corner.X, Least.X, 0.0);
		Corner.Y = FMath::Clamp(Corner.Y, Least.Y, 0.0);
	}

	TWeakObjectPtr<AHabersham4DGameMode> GM;
	mutable FSlateBrush Picture;
	float Zoom = 1.f;
	FVector2D Corner = FVector2D::ZeroVector;
	int32 SheetSeen = -1;
};

TSharedRef<SWidget> SHabershamClipboard::PageButton(const TCHAR* Text, TFunction<void()> Click)
{
	return SNew(SButton).ButtonStyle(&BoardButton()).IsFocusable(false)
		.OnClicked_Lambda([Click]() { Click(); BackToGame(); return FReply::Handled(); })
		[ SNew(STextBlock).Text(FText::FromString(Text)).Font(BoardFont(11, true)).ColorAndOpacity(BoardHex(TEXT("2b1c0f"))) ];
}

void SHabershamClipboard::Construct(const FArguments& InArgs)
{
	GM = InArgs._GameMode;
	TWeakObjectPtr<AHabersham4DGameMode> W = GM;
	const FLinearColor Ink = BoardHex(TEXT("f6eddc"));
	SetVisibility(TAttribute<EVisibility>::CreateLambda([W]() { return W.IsValid() && W->bPlansOpen ? EVisibility::Visible : EVisibility::Collapsed; }));
	ChildSlot
	[
		SNew(SBorder)
		.BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
		.BorderBackgroundColor(FLinearColor(0.f, 0.f, 0.f, 0.45f))
		.HAlign(HAlign_Center).VAlign(VAlign_Center).Padding(0)
		[
			SAssignNew(Board, SOverlay)
			+ SOverlay::Slot().Padding(0, 16, 0, 0)
			[
				SNew(SBorder).BorderImage(WoodBrush()).Padding(FMargin(16, 8, 16, 10))
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight().Padding(2, 0, 2, 12)
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
						[ SNew(STextBlock).Text_Lambda([W]() { return FText::FromString(W.IsValid() ? W->PlanSubject : FString()); }).Font(BoardFont(13, true)).ColorAndOpacity(Ink) ]
						+ SHorizontalBox::Slot().AutoWidth()
						[ PageButton(TEXT("Put away (Tab)"), [W]() { if (W.IsValid()) { W->ClosePlans(); } }) ]
					]
					+ SVerticalBox::Slot().AutoHeight()
					[
						SNew(SBox)
						.WidthOverride_Lambda([this]() { return FOptionalSize((float)PaperSize.X); })
						.HeightOverride_Lambda([this]() { return FOptionalSize((float)PaperSize.Y); })
						[ SNew(SPlanPaper).GameMode(GM) ]
					]
					+ SVerticalBox::Slot().AutoHeight().Padding(2, 8, 2, 0)
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().AutoWidth() [ PageButton(TEXT("<  Back"), [W]() { if (W.IsValid()) { W->StepPlan(-1); } }) ]
						+ SHorizontalBox::Slot().FillWidth(1.f).HAlign(HAlign_Center).VAlign(VAlign_Center)
						[
							SNew(STextBlock).Font(BoardFont(13, true)).ColorAndOpacity(Ink)
							.Text_Lambda([W]() { return FText::FromString(W.IsValid() ? FString::Printf(TEXT("%s   \u00B7   %d of %d"), *W->PlanCaption(), W->PlanAt + 1, W->PlanList.Num()) : FString()); })
						]
						+ SHorizontalBox::Slot().AutoWidth() [ PageButton(TEXT("Next  >"), [W]() { if (W.IsValid()) { W->StepPlan(1); } }) ]
					]
					+ SVerticalBox::Slot().AutoHeight().Padding(0, 6, 0, 0)
					[ SAssignNew(Tabs, SWrapBox).UseAllottedSize(true).HAlign(HAlign_Center).InnerSlotPadding(FVector2D(5, 4)) ]
					+ SVerticalBox::Slot().AutoHeight().Padding(0, 6, 0, 0).HAlign(HAlign_Center)
					[
						SNew(STextBlock).Font(BoardFont(11, true)).ColorAndOpacity(BoardHex(TEXT("ffd38a")))
						.Visibility_Lambda([W]() { return W.IsValid() && !W->PlanNote.IsEmpty() ? EVisibility::HitTestInvisible : EVisibility::Collapsed; })
						.Text_Lambda([W]() { return FText::FromString(W.IsValid() ? W->PlanNote : FString()); })
					]
					+ SVerticalBox::Slot().AutoHeight().Padding(0, 6, 0, 0).HAlign(HAlign_Center)
					[
						SNew(STextBlock).Font(BoardFont(10)).ColorAndOpacity(BoardHex(TEXT("e6d3b3")))
						.Text(FText::FromString(TEXT("Left and Right turn the sheets.  Wheel zooms, drag moves, double-click zooms in or shows the whole sheet.  Tab or Esc puts the clipboard away.")))
					]
				]
			]
			// The metal clip, over the top edge of the board.
			+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Top)
			[
				SNew(SBox).WidthOverride(230).HeightOverride(56).Visibility(EVisibility::HitTestInvisible)
				[
					SNew(SOverlay)
					+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Top) [ SNew(SBox).WidthOverride(84).HeightOverride(34) [ SNew(SBorder).BorderImage(ClipBrush()) ] ]
					+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Top).Padding(0, 6, 0, 0) [ SNew(SBox).WidthOverride(16).HeightOverride(16) [ SNew(SBorder).BorderImage(ClipHoleBrush()) ] ]
					+ SOverlay::Slot().VAlign(VAlign_Bottom) [ SNew(SBox).HeightOverride(30) [ SNew(SBorder).BorderImage(ClipBrush()) ] ]
					+ SOverlay::Slot().VAlign(VAlign_Bottom).Padding(10, 0, 10, 17) [ SNew(SBox).HeightOverride(7) [ SNew(SBorder).BorderImage(ClipShineBrush()) ] ]
				]
			]
		]
	];
}

void SHabershamClipboard::RebuildTabs()
{
	Tabs->ClearChildren();
	TWeakObjectPtr<AHabersham4DGameMode> W = GM;
	for (int32 K = 0; K < GM->PlanList.Num(); ++K)
	{
		const AHabersham4DGameMode::FPlanSheet& S = GM->PlanSheets[GM->PlanList[K]];
		Tabs->AddSlot()
		[
			SNew(SButton).ButtonStyle(&BoardButton()).IsFocusable(false)
			.ToolTipText(FText::FromString(S.Title))
			.ButtonColorAndOpacity_Lambda([W, K]() { return FSlateColor(W.IsValid() && W->PlanAt == K ? FLinearColor(1.f, 0.62f, 0.12f) : FLinearColor::White); })
			.OnClicked_Lambda([W, K]() { if (W.IsValid()) { W->ShowPlan(K); } BackToGame(); return FReply::Handled(); })
			[ SNew(STextBlock).Text(FText::FromString(S.Number)).Font(BoardFont(10, true)).ColorAndOpacity(BoardHex(TEXT("2b1c0f"))) ]
		];
	}
}

void SHabershamClipboard::Tick(const FGeometry& G, const double Now, const float Dt)
{
	SCompoundWidget::Tick(G, Now, Dt);
	if (!GM.IsValid() || !GM->bPlansOpen) { return; }
	if (GM->PlanOpenSerial != OpenSeen)
	{
		OpenSeen = GM->PlanOpenSerial;
		Raise = 0.f;
		RebuildTabs();
	}
	// The sheet is 36 x 24 in.: as large as the window allows beside the board's own parts.
	const FVector2D Room = FVector2D(G.GetLocalSize()) - FVector2D(60.0, GM->PlanNote.IsEmpty() ? 185.0 : 210.0);
	const double Wide = FMath::Max(300.0, FMath::Min(Room.X, Room.Y * 1.5));
	PaperSize = FVector2D(Wide, Wide / 1.5);
	Raise = FMath::Min(1.f, Raise + FMath::Min(Dt, 0.05f) / 0.22f);
	const float Down = FMath::Square(1.f - Raise) * (float)G.GetLocalSize().Y;
	Board->SetRenderTransform(FSlateRenderTransform(FVector2f(0.f, Down)));
}

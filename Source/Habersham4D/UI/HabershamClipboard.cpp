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
#include "Widgets/Input/SMultiLineEditableTextBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Fonts/FontMeasure.h"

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

	const FSlateBrush* NoteBrush() { static const FSlateBrush* B = Rounded(TEXT("ffe680"), 4.f, TEXT("8a6d00"), 1.f); return B; }
	const FSlateBrush* NoteLitBrush() { static const FSlateBrush* B = Rounded(TEXT("ffb347"), 4.f, TEXT("7a3d00"), 2.f); return B; }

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
		SetToolTipText(TAttribute<FText>::CreateLambda([this]()
		{
			// The whole note under the mouse; the sheet shows only its first words.
			return GM.IsValid() && !GM->bPlanNoteOpen && GM->PlanNotes.IsValidIndex(Over) ? FText::FromString(GM->PlanNotes[Over].Text) : FText::GetEmpty();
		}));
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
		if (GM.IsValid() && GM->bPlanGoTo)
		{
			// Until the mouse moves the sheet, so it stays right while the board gets its size.
			Zoom = 2.5f;
			Corner = FVector2D(G.GetLocalSize()) * (FVector2D(0.5, 0.5) - GM->PlanGoTo * Zoom);
			KeepOnBoard(G);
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
			return PaintNotes(G, Out, Layer + 2);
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
		if (GM.IsValid() && (GM->bPlanNoteOpen || GM->bPlanPlacing || NoteAt(G, E) >= 0)) { return FReply::Handled(); }
		ZoomAt(G, E, Zoom > 1.05f ? 1.f : 3.f);
		return FReply::Handled();
	}

	virtual FReply OnMouseButtonDown(const FGeometry& G, const FPointerEvent& E) override
	{
		if (E.GetEffectingButton() == EKeys::RightMouseButton)
		{
			StartNote(G, E);
			return FReply::Handled();
		}
		DownAt = FVector2D(E.GetScreenSpacePosition());
		return FReply::Handled().CaptureMouse(SharedThis(this));
	}

	virtual FReply OnMouseButtonUp(const FGeometry& G, const FPointerEvent& E) override
	{
		if (HasMouseCapture() && GM.IsValid() && E.GetEffectingButton() == EKeys::LeftMouseButton
			&& FVector2D::Distance(DownAt, FVector2D(E.GetScreenSpacePosition())) < 5.0)
		{
			const int32 N = NoteAt(G, E);   // a click, not a drag
			if (GM->bPlanPlacing) { StartNote(G, E); }
			else if (N >= 0) { GM->EditPlanNote(FString(GM->PlanNotes[N].Id)); }
		}
		return HasMouseCapture() ? FReply::Handled().ReleaseMouseCapture() : FReply::Handled();
	}

	virtual FReply OnMouseMove(const FGeometry& G, const FPointerEvent& E) override
	{
		Over = NoteAt(G, E);
		if (!HasMouseCapture()) { return FReply::Unhandled(); }
		if (GM.IsValid()) { GM->bPlanGoTo = false; }
		Corner += FVector2D(E.GetCursorDelta()) / G.Scale;
		KeepOnBoard(G);
		return FReply::Handled();
	}

	virtual void OnMouseLeave(const FPointerEvent& E) override
	{
		SLeafWidget::OnMouseLeave(E);
		Over = -1;
	}

	virtual FCursorReply OnCursorQuery(const FGeometry&, const FPointerEvent&) const override
	{
		return FCursorReply::Cursor(GM.IsValid() && GM->bPlanPlacing ? EMouseCursor::Crosshairs : Over >= 0 ? EMouseCursor::Hand : EMouseCursor::GrabHand);
	}

private:
	/** Where on the sheet, as a part of its width and height. */
	FVector2D OnSheet(const FGeometry& G, const FPointerEvent& E) const
	{
		return (FVector2D(G.AbsoluteToLocal(E.GetScreenSpacePosition())) - Corner) / (FVector2D(G.GetLocalSize()) * Zoom);
	}

	void StartNote(const FGeometry& G, const FPointerEvent& E)
	{
		if (GM.IsValid() && GM->PlanTexture()) { GM->BeginPlanNote(OnSheet(G, E)); }
	}

	static FString FirstWords(const FString& Text)
	{
		FString S = Text.Replace(TEXT("\r"), TEXT("")).Replace(TEXT("\n"), TEXT(" "));
		return S.Len() > 34 ? S.Left(32).TrimEnd() + TEXT("...") : S;
	}

	/** A note's label: its lower left corner is the spot it is about. */
	FSlateRect NoteRect(const FGeometry& G, const FVector2D& At, const FString& Words) const
	{
		const FVector2D P = Corner + At * FVector2D(G.GetLocalSize()) * Zoom;
		const FVector2D T(FSlateApplication::Get().GetRenderer()->GetFontMeasureService()->Measure(Words, BoardFont(9, true)));
		const double W = T.X + 12.0, H = T.Y + 6.0;
		const double X = FMath::Min(P.X, FMath::Max(0.0, Corner.X + G.GetLocalSize().X * Zoom - W));   // not off the sheet's right edge
		const double Y = FMath::Max(P.Y - H, Corner.Y);
		return FSlateRect((float)X, (float)Y, (float)(X + W), (float)(Y + H));
	}

	/** The note under the mouse, the one drawn last first; -1 for none. */
	int32 NoteAt(const FGeometry& G, const FPointerEvent& E) const
	{
		if (!GM.IsValid() || GM->PlanTexture() == nullptr) { return -1; }
		const FVector2f M(G.AbsoluteToLocal(E.GetScreenSpacePosition()));
		const TArray<int32> On = GM->NotesOnSheet();
		for (int32 K = On.Num() - 1; K >= 0; --K)
		{
			const FSlateRect R = NoteRect(G, GM->PlanNotes[On[K]].At, FirstWords(GM->PlanNotes[On[K]].Text));
			if (M.X >= R.Left && M.X <= R.Right && M.Y >= R.Top && M.Y <= R.Bottom) { return On[K]; }
		}
		return -1;
	}

	int32 PaintNotes(const FGeometry& G, FSlateWindowElementList& Out, int32 Layer) const
	{
		auto Label = [&](const FVector2D& At, const FString& Words, bool bLit)
		{
			const FSlateRect R = NoteRect(G, At, Words);
			const FVector2f Size(R.Right - R.Left, R.Bottom - R.Top);
			const FVector2f Spot(Corner + At * FVector2D(G.GetLocalSize()) * Zoom);
			FSlateDrawElement::MakeBox(Out, Layer, G.ToPaintGeometry(Size, FSlateLayoutTransform(FVector2f(R.Left, R.Top))), bLit ? NoteLitBrush() : NoteBrush(),
				ESlateDrawEffect::None, (bLit ? NoteLitBrush() : NoteBrush())->GetTint(FWidgetStyle()));
			FSlateDrawElement::MakeText(Out, Layer + 1, G.ToPaintGeometry(Size, FSlateLayoutTransform(FVector2f(R.Left + 6.f, R.Top + 3.f))),
				Words, BoardFont(9, true), ESlateDrawEffect::None, BoardHex(TEXT("2b1c0f")));
			FSlateDrawElement::MakeBox(Out, Layer + 1, G.ToPaintGeometry(FVector2f(8.f, 8.f), FSlateLayoutTransform(Spot - FVector2f(4.f, 4.f))), NoteLitBrush(),
				ESlateDrawEffect::None, NoteLitBrush()->GetTint(FWidgetStyle()));
			Layer += 2;
		};
		for (const int32 I : GM->NotesOnSheet())
		{
			const AHabersham4DGameMode::FPlanNote& N = GM->PlanNotes[I];
			Label(N.At, FirstWords(N.Text), I == Over || (GM->bPlanNoteOpen && GM->PlanNoteId == N.Id));
		}
		if (GM->bPlanNoteOpen && GM->PlanNoteId.IsEmpty()) { Label(GM->PlanNoteAt, TEXT("New note"), true); }
		return Layer;
	}

	void ZoomAt(const FGeometry& G, const FPointerEvent& E, float NewZoom)
	{
		if (GM.IsValid()) { GM->bPlanGoTo = false; }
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
	int32 Over = -1;                       // the note under the mouse
	FVector2D DownAt = FVector2D::ZeroVector;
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
			SNew(SOverlay)
			+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center) [ NoteList() ]
			+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center)
			[
			SAssignNew(Board, SOverlay)
			.Visibility_Lambda([W]() { return W.IsValid() && W->bNoteListOpen ? EVisibility::Collapsed : EVisibility::SelfHitTestInvisible; })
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
						[ PageButton(TEXT("Add a note"), [W]() { if (W.IsValid() && W->CommitPlanNote()) { W->bPlanPlacing = !W->bPlanPlacing; } }) ]
						+ SHorizontalBox::Slot().AutoWidth().Padding(6, 0)
						[ PageButton(TEXT("All notes (N)"), [W]() { if (W.IsValid()) { W->OpenNoteList(); } }) ]
						+ SHorizontalBox::Slot().AutoWidth()
						[ PageButton(TEXT("Put away (Tab)"), [W]() { if (W.IsValid()) { W->ClosePlans(); } }) ]
					]
					+ SVerticalBox::Slot().AutoHeight()
					[
						SNew(SBox)
						.WidthOverride_Lambda([this]() { return FOptionalSize((float)PaperSize.X); })
						.HeightOverride_Lambda([this]() { return FOptionalSize((float)PaperSize.Y); })
						[
							SNew(SOverlay)
							+ SOverlay::Slot() [ SNew(SPlanPaper).GameMode(GM) ]
							+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Top).Padding(TAttribute<FMargin>::CreateLambda([this]()
							{
								// Over the half of the paper the note is not in.
								const bool bLow = GM.IsValid() && (GM->PlanView.Z + GM->PlanNoteAt.Y * PaperSize.Y * GM->PlanView.X) > PaperSize.Y * 0.5;
								return FMargin(0.f, bLow ? 12.f : FMath::Max(12.f, (float)PaperSize.Y - 190.f), 0.f, 0.f);
							}))
							[ NoteEditor() ]
						]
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
						.Text_Lambda([W]() { return FText::FromString(W.IsValid() && W->bPlanPlacing ? TEXT("Click the spot on the sheet the note is about.  Esc: no note.")
							: TEXT("Right-click the sheet to type a note there, click a note to change it, N lists all notes.  Left and Right turn the sheets.  Wheel zooms, drag moves, double-click zooms.  Tab or Esc puts it away.")); })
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
		]
	];
}

TSharedRef<SWidget> SHabershamClipboard::NoteEditor()
{
	TWeakObjectPtr<AHabersham4DGameMode> W = GM;
	const FLinearColor Ink = BoardHex(TEXT("2b1c0f"));
	return SNew(SBox).WidthOverride(440.f)
		.Visibility_Lambda([W]() { return W.IsValid() && W->bPlanNoteOpen ? EVisibility::Visible : EVisibility::Collapsed; })
		[
			SNew(SBorder).BorderImage(NoteBrush()).Padding(10)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()
				[
					SNew(SBox).HeightOverride(96.f)
					[
						SAssignNew(NoteBox, SMultiLineEditableTextBox)
						.Font(BoardFont(12))
						.HintText(FText::FromString(TEXT("Type the note")))
						.AutoWrapText(true)
						.ModiferKeyForNewLine(EModifierKey::Shift)
						.ClearKeyboardFocusOnCommit(false)
						.RevertTextOnEscape(false)
						.OnTextChanged_Lambda([W](const FText& T) { if (W.IsValid() && W->bPlanNoteOpen) { W->PlanDraft = T.ToString(); } })
						.OnTextCommitted_Lambda([W](const FText&, ETextCommit::Type How)
						{
							if (How == ETextCommit::OnEnter && W.IsValid() && W->CommitPlanNote()) { BackToGame(); }
						})
						.OnKeyDownHandler_Lambda([W](const FGeometry&, const FKeyEvent& E)
						{
							if (E.GetKey() != EKeys::Escape) { return FReply::Unhandled(); }
							if (W.IsValid()) { W->CancelPlanNote(); }
							BackToGame();
							return FReply::Handled();
						})
					]
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 6, 0, 0)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth() [ PageButton(TEXT("Save (Enter)"), [W]() { if (W.IsValid()) { W->CommitPlanNote(); } }) ]
					+ SHorizontalBox::Slot().AutoWidth().Padding(6, 0) [ PageButton(TEXT("Cancel (Esc)"), [W]() { if (W.IsValid()) { W->CancelPlanNote(); } }) ]
					+ SHorizontalBox::Slot().FillWidth(1.f) [ SNew(SBox) ]
					+ SHorizontalBox::Slot().AutoWidth()
					[
						SNew(SButton).ButtonStyle(&BoardButton()).IsFocusable(false)
						.Visibility_Lambda([W]() { return W.IsValid() && !W->PlanNoteId.IsEmpty() ? EVisibility::Visible : EVisibility::Collapsed; })
						.OnClicked_Lambda([this, W]()
						{
							if (!bDeleteAsked) { bDeleteAsked = true; return FReply::Handled(); }   // the second click deletes
							if (W.IsValid()) { W->DeletePlanNote(); }
							BackToGame();
							return FReply::Handled();
						})
						[ SNew(STextBlock).Text_Lambda([this]() { return FText::FromString(bDeleteAsked ? TEXT("Click again to delete") : TEXT("Delete")); }).Font(BoardFont(11, true)).ColorAndOpacity(Ink) ]
					]
				]
			]
		];
}

TSharedRef<SWidget> SHabershamClipboard::NoteList()
{
	TWeakObjectPtr<AHabersham4DGameMode> W = GM;
	const FLinearColor Ink = BoardHex(TEXT("f6eddc"));
	return SNew(SBox)
		.WidthOverride_Lambda([this]() { return FOptionalSize((float)ListSize.X); })
		.MaxDesiredHeight_Lambda([this]() { return FOptionalSize((float)ListSize.Y); })
		.Visibility_Lambda([W]() { return W.IsValid() && W->bNoteListOpen ? EVisibility::Visible : EVisibility::Collapsed; })
		[
			SNew(SBorder).BorderImage(WoodBrush()).Padding(16)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight().Padding(2, 0, 2, 10)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
					[
						SNew(STextBlock).Font(BoardFont(15, true)).ColorAndOpacity(Ink)
						.Text_Lambda([W]() { return FText::FromString(FString::Printf(TEXT("Notes on the plans  \u00B7  %d"), W.IsValid() ? W->PlanNotes.Num() : 0)); })
					]
					+ SHorizontalBox::Slot().AutoWidth() [ PageButton(TEXT("Close (N)"), [W]() { if (W.IsValid()) { W->CloseNoteList(); } }) ]
				]
				+ SVerticalBox::Slot().FillHeight(1.f)
				[ SNew(SScrollBox) + SScrollBox::Slot() [ SAssignNew(NoteRows, SVerticalBox) ] ]
				+ SVerticalBox::Slot().AutoHeight().Padding(2, 8, 2, 0)
				[
					SNew(STextBlock).Font(BoardFont(10)).ColorAndOpacity(BoardHex(TEXT("e6d3b3"))).AutoWrapText(true)
					.Text_Lambda([W]() { return FText::FromString(W.IsValid() && W->PlanNotes.Num() > 0 ? TEXT("Click a note to open its sheet there.  N or Esc closes the list.")
						: TEXT("No notes yet. Look at something, press I and then Tab for its plan sheets, and right-click a sheet to type a note on it.")); })
				]
			]
		];
}

void SHabershamClipboard::RebuildNotes()
{
	NotesSeen = GM->PlanNotesSerial;
	NoteRows->ClearChildren();
	TWeakObjectPtr<AHabersham4DGameMode> W = GM;
	const FLinearColor Ink = BoardHex(TEXT("2b1c0f")), Pale = BoardHex(TEXT("6b5a45"));
	for (const AHabersham4DGameMode::FPlanNote& N : GM->PlanNotes)
	{
		FString Under = N.Subject.IsEmpty() ? FString() : TEXT("Written while looking at: ") + N.Subject + TEXT("  \u00B7  ");
		Under += N.Written + (N.Changed.IsEmpty() ? FString() : TEXT(", changed ") + N.Changed);
		NoteRows->AddSlot().AutoHeight().Padding(0, 0, 8, 6)
		[
			SNew(SButton).ButtonStyle(&BoardButton()).IsFocusable(false).HAlign(HAlign_Fill)
			.OnClicked_Lambda([W, Id = N.Id]() { if (W.IsValid()) { W->GoToPlanNote(Id); } BackToGame(); return FReply::Handled(); })
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight() [ SNew(STextBlock).Text(FText::FromString(GM->PlanNotePlace(N))).Font(BoardFont(10, true)).ColorAndOpacity(Pale).AutoWrapText(true) ]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 2) [ SNew(STextBlock).Text(FText::FromString(N.Text)).Font(BoardFont(13)).ColorAndOpacity(Ink).AutoWrapText(true) ]
				+ SVerticalBox::Slot().AutoHeight() [ SNew(STextBlock).Text(FText::FromString(Under)).Font(BoardFont(9)).ColorAndOpacity(Pale).AutoWrapText(true) ]
			]
		];
	}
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
	ListSize = FVector2D(FMath::Clamp(G.GetLocalSize().X - 80.0, 300.0, 1000.0), FMath::Max(200.0, G.GetLocalSize().Y - 100.0));
	if (GM->PlanNotesSerial != NotesSeen) { RebuildNotes(); }
	if (GM->PlanDraftSerial != DraftSeen)
	{
		DraftSeen = GM->PlanDraftSerial;
		bDeleteAsked = false;
		NoteBox->SetText(FText::FromString(FString(GM->PlanDraft)));
	}
	else if (GM->bPlanNoteOpen && !NoteBox->HasKeyboardFocus() && FSlateApplication::Get().IsActive())
	{
		FSlateApplication::Get().SetAllUserFocus(NoteBox, EFocusCause::SetDirectly);   // a frame after it opens, and after a click beside it
	}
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

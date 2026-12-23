#include "UI/HabershamTools.h"
#include "Game/Habersham4DGameMode.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Brushes/SlateColorBrush.h"
#include "Styling/CoreStyle.h"
#include "Styling/SlateTypes.h"
#include "Framework/Application/SlateApplication.h"
#include "Widgets/SOverlay.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SUniformGridPanel.h"
#include "Widgets/Layout/SDPIScaler.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SSlider.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Colors/SColorWheel.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/UserInterfaceSettings.h"

namespace
{
	FSlateFontInfo ToolFont(float Px, bool bBold = false)
	{
		return FCoreStyle::GetDefaultFontStyle(bBold ? TEXT("Bold") : TEXT("Regular"), FMath::RoundToFloat(Px * 0.75f));
	}

	FLinearColor ToolHex(const TCHAR* H) { return FLinearColor(FColor::FromHex(H)); }

	const FSlateBrush* ToolBrush()
	{
		static const FSlateRoundedBoxBrush B(FLinearColor(FColor(20, 23, 28, 220)), 8.0f);
		return &B;
	}

	const FButtonStyle& ToolButtonStyle(bool bLit)
	{
		auto Make = [](const TCHAR* Normal, const TCHAR* Edge)
		{
			FButtonStyle B = FCoreStyle::Get().GetWidgetStyle<FButtonStyle>("Button");
			B.SetNormal(FSlateRoundedBoxBrush(ToolHex(Normal), 4.0f, ToolHex(Edge), 1.0f));
			B.SetHovered(FSlateRoundedBoxBrush(ToolHex(TEXT("3a404a")), 4.0f, ToolHex(TEXT("5a6270")), 1.0f));
			B.SetPressed(FSlateRoundedBoxBrush(ToolHex(TEXT("1e2126")), 4.0f, ToolHex(Edge), 1.0f));
			B.SetDisabled(FSlateRoundedBoxBrush(ToolHex(TEXT("24272c")), 4.0f, ToolHex(TEXT("2e3238")), 1.0f));
			B.SetNormalForeground(FSlateColor(FLinearColor::White));
			B.SetHoveredForeground(FSlateColor(FLinearColor::White));
			B.SetPressedForeground(FSlateColor(FLinearColor::White));
			B.SetDisabledForeground(FSlateColor(FLinearColor(1, 1, 1, 0.35f)));
			B.SetNormalPadding(FMargin(10, 5));
			B.SetPressedPadding(FMargin(10, 6, 10, 4));
			return B;
		};
		static const FButtonStyle Plain = Make(TEXT("2b2f36"), TEXT("3d434d"));
		static const FButtonStyle Lit = Make(TEXT("2d5a8a"), TEXT("4f86c0"));
		return bLit ? Lit : Plain;
	}

	/** Common Sherwin-Williams colors (screen matches are approximate). */
	struct FSwatch { const TCHAR* Name; const TCHAR* Hex; };
	const FSwatch Swatches[] = {
		{ TEXT("Alabaster SW 7008"), TEXT("EDEAE0") }, { TEXT("Pure White SW 7005"), TEXT("EDECE6") },
		{ TEXT("Agreeable Gray SW 7029"), TEXT("D1CBC1") }, { TEXT("Repose Gray SW 7015"), TEXT("CCC9C0") }, { TEXT("Origami White SW 7636"), TEXT("E5E2DA") },
		{ TEXT("Accessible Beige SW 7036"), TEXT("D1C7B8") }, { TEXT("Sea Salt SW 6204"), TEXT("CDD2CA") },
		{ TEXT("Urbane Bronze SW 7048"), TEXT("54504A") }, { TEXT("Iron Ore SW 7069"), TEXT("434341") },
		{ TEXT("Naval SW 6244"), TEXT("2F3D4C") }, { TEXT("Tricorn Black SW 6258"), TEXT("2F2F30") } };
}

void SHabershamTools::Refocus()
{
	if (FSlateApplication::IsInitialized()) { FSlateApplication::Get().SetAllUserFocusToGameViewport(); }
}

float SHabershamTools::UiScale() const
{
	if (GEngine && GEngine->GameViewport)
	{
		FVector2D Size;
		GEngine->GameViewport->GetViewportSize(Size);
		const float S = GetDefault<UUserInterfaceSettings>()->GetDPIScaleBasedOnSize(FIntPoint(FMath::RoundToInt(Size.X), FMath::RoundToInt(Size.Y)));
		if (S > 0.01f) { return 1.0f / S; }
	}
	return 1.0f;
}

void SHabershamTools::Construct(const FArguments& InArgs)
{
	GM = InArgs._GameMode;
	ChildSlot
	[
		// The whole layer lets clicks through except on its own windows and buttons: it lies over the main
		// panels (the date slider, check boxes) and the view, and a full-screen layer that caught clicks blocked them.
		SNew(SDPIScaler)
		.Visibility(EVisibility::SelfHitTestInvisible)
		.DPIScale_Lambda([this]() { return UiScale(); })
		[
			SNew(SOverlay)
			.Visibility(EVisibility::SelfHitTestInvisible)
			+ SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Center).Padding(0, 0, 420, 0)
			[ ColorWindow() ]
			+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center)
			[ TakeoffWindow() ]
			+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Top).Padding(0, 110, 0, 0)
			[ CameraBar() ]
			+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center)
			[ NoteWindow() ]
			+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Bottom).Padding(0, 0, 0, 56)
			[ BugList() ]
			+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Bottom).Padding(0, 0, 0, 12)
			[ Toolbar() ]
		]
	];
}

void SHabershamTools::Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime)
{
	SCompoundWidget::Tick(AllottedGeometry, InCurrentTime, InDeltaTime);
	if (GM.IsValid() && GM->TakeoffSerial != RowsSerial) { RebuildRows(); }
	if (GM.IsValid() && GM->BugSerial != BugsSerial) { RebuildBugs(); }
	if (GM.IsValid() && GM->NoteSerial != NoteSerialSeen)
	{
		NoteSerialSeen = GM->NoteSerial;
		if (NoteBox.IsValid()) { NoteBox->SetText(FText::GetEmpty()); }
		bNoteWantsFocus = GM->bNoteOpen;
	}
	// The window shows a frame after the box opens; until then it cannot take the keys.
	if (bNoteWantsFocus && NoteBox.IsValid() && FSlateApplication::IsInitialized())
	{
		if (!GM.IsValid() || !GM->bNoteOpen || NoteBox->HasKeyboardFocus()) { bNoteWantsFocus = false; }
		else { FSlateApplication::Get().SetAllUserFocus(NoteBox, EFocusCause::SetDirectly); }
	}
}

TSharedRef<SWidget> SHabershamTools::NoteWindow()
{
	TWeakObjectPtr<AHabersham4DGameMode> W = GM;
	auto Send = [this, W]() { if (W.IsValid()) { W->SubmitBugNote(NoteBox.IsValid() ? NoteBox->GetText().ToString() : FString()); } };
	return Window(520.f,
		SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()
		[ SNew(STextBlock).Text(FText::FromString(TEXT("Bug shot saved. What is wrong?"))).Font(ToolFont(16, true)).ColorAndOpacity(FLinearColor::White) ]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 2, 0, 8)
		[ SNew(STextBlock).Text(FText::FromString(TEXT("Claude starts on it right away and the list below shows how it goes. The red cross marks what you mean."))).Font(ToolFont(12)).ColorAndOpacity(FLinearColor(0.75f, 0.75f, 0.75f)).AutoWrapText(true) ]
		+ SVerticalBox::Slot().AutoHeight()
		[
			SAssignNew(NoteBox, SEditableTextBox)
			.Font(ToolFont(14))
			.HintText(FText::FromString(TEXT("e.g. this outlet floats off the wall")))
			.ClearKeyboardFocusOnCommit(false)
			.RevertTextOnEscape(false)
			.OnKeyDownHandler_Lambda([W](const FGeometry&, const FKeyEvent& E)
			{
				if (E.GetKey() != EKeys::Escape) { return FReply::Unhandled(); }
				if (W.IsValid()) { W->CancelBugNote(); }
				Refocus();
				return FReply::Handled();
			})
			.OnTextCommitted_Lambda([Send](const FText&, ETextCommit::Type How)
			{
				if (How == ETextCommit::OnEnter) { Send(); Refocus(); }
			})
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 10, 0, 0)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth() [ Button([]() { return FString(TEXT("Just keep the shot")); }, [W]() { if (W.IsValid()) { W->CancelBugNote(); } }) ]
			+ SHorizontalBox::Slot().FillWidth(1.f) [ SNew(SBox) ]
			+ SHorizontalBox::Slot().AutoWidth() [ Button([]() { return FString(TEXT("Send to Claude (Enter)")); }, Send) ]
		],
		[W]() { return W.IsValid() && W->bNoteOpen; });
}

TSharedRef<SWidget> SHabershamTools::BugList()
{
	TWeakObjectPtr<AHabersham4DGameMode> W = GM;
	return SNew(SBox)
		.WidthOverride(620.f)
		.Visibility_Lambda([W]() { return W.IsValid() && W->BugRows.Num() > 0 && !W->bNoteOpen ? EVisibility::Visible : EVisibility::Collapsed; })
		[
			SNew(SBorder).BorderImage(ToolBrush()).Padding(FMargin(12, 8))
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
					[ SNew(STextBlock).Text(FText::FromString(TEXT("Bug notes"))).Font(ToolFont(13, true)).ColorAndOpacity(FLinearColor::White) ]
					+ SHorizontalBox::Slot().AutoWidth() [ Button([]() { return FString(TEXT("Clear")); }, [W]() { if (W.IsValid()) { W->ClearBugRows(); } }) ]
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 4, 0, 0) [ SAssignNew(Bugs, SVerticalBox) ]
			]
		];
}

void SHabershamTools::RebuildBugs()
{
	if (!Bugs.IsValid() || !GM.IsValid()) { return; }
	BugsSerial = GM->BugSerial;
	Bugs->ClearChildren();
	for (int32 K = 0; K < FMath::Min(5, GM->BugRows.Num()); ++K)
	{
		const AHabersham4DGameMode::FBugRow& R = GM->BugRows[K];
		const bool bDone = R.State == TEXT("fixed") || R.State == TEXT("fixed_restart");
		const FLinearColor C = bDone ? FLinearColor(0.5f, 0.9f, 0.5f) : R.State == TEXT("needs_you") ? FLinearColor(1.0f, 0.7f, 0.3f) : FLinearColor(0.75f, 0.75f, 0.75f);
		FString State = AHabersham4DGameMode::BugStateLabel(R.State);
		if (!R.Summary.IsEmpty() && (bDone || R.State == TEXT("needs_you") || R.Summary.Contains(TEXT("limit")))) { State += TEXT(" - ") + R.Summary; }
		Bugs->AddSlot().AutoHeight().Padding(0, 2)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()
			[ SNew(STextBlock).Text(FText::FromString(TEXT("\x201C") + R.Note.Left(90) + (R.Note.Len() > 90 ? TEXT("...") : TEXT("")) + TEXT("\x201D"))).Font(ToolFont(13)).ColorAndOpacity(FLinearColor::White) ]
			+ SVerticalBox::Slot().AutoHeight()
			[ SNew(STextBlock).Text(FText::FromString(State)).Font(ToolFont(12)).ColorAndOpacity(C).AutoWrapText(true) ]
		];
	}
}

TSharedRef<SWidget> SHabershamTools::Window(float Width, TSharedRef<SWidget> Content, TFunction<bool()> Shown)
{
	return SNew(SBox)
		.WidthOverride(Width)
		.Visibility_Lambda([Shown]() { return Shown() ? EVisibility::Visible : EVisibility::Collapsed; })
		[
			SNew(SBorder).BorderImage(ToolBrush()).Padding(14)
			[ Content ]
		];
}

TSharedRef<SWidget> SHabershamTools::Button(TFunction<FString()> Text, TFunction<void()> Click, TFunction<bool()> Enabled, TFunction<bool()> Lit)
{
	return SNew(SButton)
		.ButtonStyle(&ToolButtonStyle(false))
		.ButtonColorAndOpacity_Lambda([Lit]() { return FSlateColor(Lit && Lit() ? FLinearColor(0.45f, 0.75f, 1.5f) : FLinearColor::White); })
		.IsFocusable(false)
		.IsEnabled_Lambda([Enabled]() { return !Enabled || Enabled(); })
		.OnClicked_Lambda([Click]() { Click(); Refocus(); return FReply::Handled(); })
		[
			SNew(STextBlock).Text_Lambda([Text]() { return FText::FromString(Text()); }).Font(ToolFont(13)).ColorAndOpacity(FLinearColor::White)
		];
}

void SHabershamTools::SetHsv(const FLinearColor& Hsv)
{
	if (!GM.IsValid()) { return; }
	FLinearColor H = Hsv;
	H.A = 1.f;
	GM->ApplyColor(H.HSVToLinearRGB(), H);
}

TSharedRef<SWidget> SHabershamTools::HsvSlider(int32 Channel)
{
	TWeakObjectPtr<AHabersham4DGameMode> W = GM;
	const TCHAR* Names[] = { TEXT("Hue"), TEXT("Color"), TEXT("Light") };
	return SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
		[ SNew(SBox).WidthOverride(46) [ SNew(STextBlock).Text(FText::FromString(Names[Channel])).Font(ToolFont(12)).ColorAndOpacity(FLinearColor(0.8f, 0.8f, 0.8f)) ] ]
		+ SHorizontalBox::Slot().FillWidth(1.f)
		[
			SNew(SSlider).IsFocusable(false)
			.Value_Lambda([W, Channel]()
			{
				if (!W.IsValid()) { return 0.f; }
				const FLinearColor& H = W->ColorHsv;
				return Channel == 0 ? H.R / 360.f : Channel == 1 ? H.G : H.B;
			})
			.OnValueChanged_Lambda([this, W, Channel](float V)
			{
				if (!W.IsValid()) { return; }
				FLinearColor H = W->ColorHsv;
				if (Channel == 0) { H.R = V * 360.f; } else if (Channel == 1) { H.G = V; } else { H.B = V; }
				SetHsv(H);
			})
		];
}

TSharedRef<SWidget> SHabershamTools::ColorWindow()
{
	TWeakObjectPtr<AHabersham4DGameMode> W = GM;
	TSharedRef<SUniformGridPanel> Grid = SNew(SUniformGridPanel).SlotPadding(FMargin(3));
	int32 K = 0;
	for (const FSwatch& S : Swatches)
	{
		const FLinearColor C = ToolHex(S.Hex);
		Grid->AddSlot(K % 5, K / 5)
		[
			SNew(SButton).IsFocusable(false).ButtonStyle(&ToolButtonStyle(false)).ContentPadding(FMargin(2))
			.ToolTipText(FText::FromString(FString(S.Name) + TEXT(" (screen match is approximate)")))
			.OnClicked_Lambda([this, C]() { FLinearColor H = C.LinearRGBToHSV(); SetHsv(H); return FReply::Handled(); })
			[ SNew(SBox).HeightOverride(26) [ SNew(SImage).Image(FCoreStyle::Get().GetBrush("WhiteBrush")).ColorAndOpacity(C) ] ]
		];
		++K;
	}
	TSharedRef<SVerticalBox> Scopes = SNew(SVerticalBox);
	for (int32 Sc = 0; Sc < 4; ++Sc)
	{
		Scopes->AddSlot().AutoHeight().Padding(0, 2)
		[
			Button([W, Sc]() { return W.IsValid() ? W->ColorScopeLabel(Sc) + (W->ColorScope == Sc ? FString::Printf(TEXT("   (%d)"), W->ColorTargets) : FString()) : FString(); },
				[W, Sc]() { if (W.IsValid()) { W->SetColorScope(Sc); } },
				[W, Sc]() { return W.IsValid() && W->ColorScopeAvailable(Sc); },
				[W, Sc]() { return W.IsValid() && W->ColorScope == Sc; })
		];
	}
	return Window(360.f,
		SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()
		[ SNew(STextBlock).Text(FText::FromString(TEXT("Change color"))).Font(ToolFont(16, true)).ColorAndOpacity(FLinearColor::White) ]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 2, 0, 8)
		[ SNew(STextBlock).Text_Lambda([W]() { return FText::FromString(W.IsValid() ? W->ColorTitle : FString()); }).Font(ToolFont(12)).ColorAndOpacity(FLinearColor(0.75f, 0.75f, 0.75f)).AutoWrapText(true) ]
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth()
			[
				SNew(SBox).WidthOverride(150).HeightOverride(150)
				[
					SNew(SColorWheel)
					.SelectedColor_Lambda([W]() { return W.IsValid() ? W->ColorHsv : FLinearColor::White; })
					.OnValueChanged_Lambda([this, W](FLinearColor Hsv) { if (W.IsValid()) { Hsv.B = W->ColorHsv.B; SetHsv(Hsv); } })
				]
			]
			+ SHorizontalBox::Slot().FillWidth(1.f).Padding(12, 0, 0, 0).VAlign(VAlign_Center)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 8)
				[
					SNew(SBox).HeightOverride(46)
					[ SNew(SImage).Image(FCoreStyle::Get().GetBrush("WhiteBrush")).ColorAndOpacity_Lambda([W]() { return W.IsValid() ? FSlateColor(W->ColorHsv.HSVToLinearRGB()) : FSlateColor(FLinearColor::White); }) ]
				]
				+ SVerticalBox::Slot().AutoHeight() [ HsvSlider(0) ]
				+ SVerticalBox::Slot().AutoHeight() [ HsvSlider(1) ]
				+ SVerticalBox::Slot().AutoHeight() [ HsvSlider(2) ]
			]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 10, 0, 0)
		[ SNew(STextBlock).Text(FText::FromString(TEXT("Sherwin-Williams"))).Font(ToolFont(12)).ColorAndOpacity(FLinearColor(0.75f, 0.75f, 0.75f)) ]
		+ SVerticalBox::Slot().AutoHeight() [ Grid ]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 10, 0, 4)
		[ SNew(STextBlock).Text(FText::FromString(TEXT("Apply to"))).Font(ToolFont(12)).ColorAndOpacity(FLinearColor(0.75f, 0.75f, 0.75f)) ]
		+ SVerticalBox::Slot().AutoHeight() [ Scopes ]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 10, 0, 0)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth() [ Button([]() { return FString(TEXT("Back to the plans' color")); }, [W]() { if (W.IsValid()) { W->ResetColor(); } }) ]
			+ SHorizontalBox::Slot().FillWidth(1.f) [ SNew(SBox) ]
			+ SHorizontalBox::Slot().AutoWidth() [ Button([]() { return FString(TEXT("Done")); }, [W]() { if (W.IsValid()) { W->CloseColor(); } }) ]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 8, 0, 0)
		[ SNew(STextBlock).Text(FText::FromString(TEXT("Shows once the item is built or finished. Saved with the job data."))).Font(ToolFont(11)).ColorAndOpacity(FLinearColor(0.6f, 0.6f, 0.6f)).AutoWrapText(true) ],
		[W]() { return W.IsValid() && W->bColorOpen; });
}

TSharedRef<SWidget> SHabershamTools::TakeoffWindow()
{
	TWeakObjectPtr<AHabersham4DGameMode> W = GM;
	const TCHAR* Names[] = { TEXT("Apartment"), TEXT("Building"), TEXT("Whole site") };
	TSharedRef<SHorizontalBox> Scope = SNew(SHorizontalBox);
	for (int32 Sc = 0; Sc < 3; ++Sc)
	{
		const FString N = Names[Sc];
		Scope->AddSlot().AutoWidth().Padding(0, 0, 6, 0)
		[
			Button([W, N, Sc]() { return !W.IsValid() ? N : Sc == 0 && !W->TakeoffUnit.IsEmpty() ? N + TEXT(" ") + W->TakeoffUnit : Sc == 1 && !W->TakeoffBuilding.IsEmpty() ? N + TEXT(" ") + W->TakeoffBuilding : N; },
				[W, Sc]() { if (W.IsValid()) { W->SetTakeoffScope(Sc); } },
				[W, Sc]() { return W.IsValid() && (Sc == 2 || (Sc == 1 && !W->TakeoffBuilding.IsEmpty()) || (Sc == 0 && !W->TakeoffUnit.IsEmpty())); },
				[W, Sc]() { return W.IsValid() && W->TakeoffScope == Sc; })
		];
	}
	auto Header = [](const TCHAR* T, float Wd, bool bRight)
	{
		return SNew(SBox).WidthOverride(Wd)
			[ SNew(STextBlock).Text(FText::FromString(T)).Font(ToolFont(12, true)).ColorAndOpacity(FLinearColor(0.75f, 0.75f, 0.75f)).Justification(bRight ? ETextJustify::Right : ETextJustify::Left) ];
	};
	return Window(560.f,
		SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.f)
			[ SNew(STextBlock).Text(FText::FromString(TEXT("Quantities"))).Font(ToolFont(16, true)).ColorAndOpacity(FLinearColor::White) ]
			+ SHorizontalBox::Slot().AutoWidth() [ Button([]() { return FString(TEXT("Close")); }, [W]() { if (W.IsValid()) { W->ToggleTakeoff(); } }) ]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 2, 0, 8)
		[ SNew(STextBlock).Text_Lambda([W]() { return FText::FromString(W.IsValid() ? W->TakeoffTitle : FString()); }).Font(ToolFont(12)).ColorAndOpacity(FLinearColor(0.75f, 0.75f, 0.75f)) ]
		+ SVerticalBox::Slot().AutoHeight() [ Scope ]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 6)
		[
			SNew(SCheckBox).IsFocusable(false)
			.IsChecked_Lambda([W]() { return W.IsValid() && W->bTakeoffBuiltOnly ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
			.OnCheckStateChanged_Lambda([W](ECheckBoxState S) { if (W.IsValid()) { W->SetTakeoffBuiltOnly(S == ECheckBoxState::Checked); } Refocus(); })
			[ SNew(STextBlock).Text(FText::FromString(TEXT("Only what is built by the date shown"))).Font(ToolFont(13)).ColorAndOpacity(FLinearColor::White) ]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 4, 0, 2)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.f) [ Header(TEXT("Category"), 300.f, false) ]
			+ SHorizontalBox::Slot().AutoWidth() [ Header(TEXT("Count"), 70.f, true) ]
			+ SHorizontalBox::Slot().AutoWidth() [ Header(TEXT("Quantity"), 130.f, true) ]
		]
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SBox).MaxDesiredHeight(420.f)
			[ SNew(SScrollBox) + SScrollBox::Slot() [ SAssignNew(Rows, SVerticalBox) ] ]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 10, 0, 0)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
			[ SNew(STextBlock).Text(FText::FromString(TEXT("From the model, not a takeoff checked against the drawings."))).Font(ToolFont(11)).ColorAndOpacity(FLinearColor(0.6f, 0.6f, 0.6f)).AutoWrapText(true) ]
			+ SHorizontalBox::Slot().AutoWidth() [ Button([]() { return FString(TEXT("Export to spreadsheet")); }, [W]() { if (W.IsValid()) { W->ExportTakeoff(); } }) ]
		],
		[W]() { return W.IsValid() && W->bTakeoffOpen; });
}

void SHabershamTools::RebuildRows()
{
	if (!Rows.IsValid() || !GM.IsValid()) { return; }
	RowsSerial = GM->TakeoffSerial;
	Rows->ClearChildren();
	for (const AHabersham4DGameMode::FTakeoffRow& R : GM->TakeoffRows)
	{
		const FString Amount = R.Unit.IsEmpty() ? FString() : FText::AsNumber(FMath::RoundToInt(R.Amount)).ToString() + TEXT(" ") + R.Unit;
		Rows->AddSlot().AutoHeight().Padding(0, 1)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.f)
			[ SNew(STextBlock).Text(FText::FromString(R.Label)).Font(ToolFont(13)).ColorAndOpacity(FLinearColor(0.92f, 0.92f, 0.92f)) ]
			+ SHorizontalBox::Slot().AutoWidth()
			[ SNew(SBox).WidthOverride(70) [ SNew(STextBlock).Text(FText::AsNumber(R.Count)).Font(ToolFont(13)).ColorAndOpacity(FLinearColor::White).Justification(ETextJustify::Right) ] ]
			+ SHorizontalBox::Slot().AutoWidth()
			[ SNew(SBox).WidthOverride(130) [ SNew(STextBlock).Text(FText::FromString(Amount)).Font(ToolFont(13)).ColorAndOpacity(FLinearColor::White).Justification(ETextJustify::Right) ] ]
		];
	}
}

TSharedRef<SWidget> SHabershamTools::CameraBar()
{
	TWeakObjectPtr<AHabersham4DGameMode> W = GM;
	return SNew(SBox)
		.Visibility_Lambda([W]() { return W.IsValid() && W->CamViewing >= 0 ? EVisibility::Visible : EVisibility::Collapsed; })
		[
			SNew(SBorder).BorderImage(ToolBrush()).Padding(FMargin(14, 8))
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
				[ SNew(STextBlock).Text_Lambda([W]() { return FText::FromString(W.IsValid() ? W->CamLabel : FString()); }).Font(ToolFont(15, true)).ColorAndOpacity(FLinearColor::White) ]
				+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0, 6, 0, 0)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 8, 0)
					[ Button([]() { return FString(TEXT("Next camera")); }, [W]() { if (W.IsValid()) { W->NextCamera(); } }) ]
					+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 8, 0)
					[ Button([]() { return FString(TEXT("Back to my view")); }, [W]() { if (W.IsValid()) { W->ViewCamera(-1); } }) ]
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
					[
						SNew(SCheckBox).IsFocusable(false)
						.IsChecked_Lambda([W]() { return W.IsValid() && W->bCamCoverage ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
						.OnCheckStateChanged_Lambda([W](ECheckBoxState S) { if (W.IsValid()) { W->SetCamCoverage(S == ECheckBoxState::Checked); } Refocus(); })
						[ SNew(STextBlock).Text(FText::FromString(TEXT("Show coverage on the ground"))).Font(ToolFont(13)).ColorAndOpacity(FLinearColor::White) ]
					]
				]
			]
		];
}

TSharedRef<SWidget> SHabershamTools::Toolbar()
{
	TWeakObjectPtr<AHabersham4DGameMode> W = GM;
	return SNew(SBox)
		.Visibility_Lambda([W]() { return W.IsValid() && W->bLeftPanel && W->LoadError.IsEmpty() ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed; })
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().Padding(4, 0)
			[
				SNew(SBox).Visibility_Lambda([W]() { return W.IsValid() && !W->IsWalkingOrFree() && W->SelectedRecord() >= 0 && !W->bColorOpen ? EVisibility::Visible : EVisibility::Collapsed; })
				[ Button([]() { return FString(TEXT("Change color")); }, [W]() { if (W.IsValid()) { W->OpenColorFor(W->SelectedRecord()); } }) ]
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(4, 0)
			[
				SNew(SBox).Visibility_Lambda([W]() { return W.IsValid() && W->PlanSheets.Num() > 0 && W->HasInspected() ? EVisibility::Visible : EVisibility::Collapsed; })
				[ Button([]() { return FString(TEXT("Plans (Tab)")); }, [W]() { if (W.IsValid()) { W->OpenPlans(); } }) ]
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(4, 0)
			[ Button([]() { return FString(TEXT("Quantities (L)")); }, [W]() { if (W.IsValid()) { W->ToggleTakeoff(); } }, nullptr, [W]() { return W.IsValid() && W->bTakeoffOpen; }) ]
			+ SHorizontalBox::Slot().AutoWidth().Padding(4, 0)
			[
				SNew(SBox).Visibility_Lambda([W]() { return W.IsValid() && !W->bZombies && W->Driving < 0 ? EVisibility::Visible : EVisibility::Collapsed; })
				[ Button([]() { return FString(TEXT("Move things (G)")); }, [W]() { if (W.IsValid()) { W->SetMoving(!W->IsMoving()); } }, nullptr, [W]() { return W.IsValid() && W->IsMoving(); }) ]
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(4, 0)
			[
				SNew(SBox).Visibility_Lambda([W]() { return W.IsValid() && W->NumCameras() > 0 ? EVisibility::Visible : EVisibility::Collapsed; })
				[ Button([]() { return FString(TEXT("Security cameras (Z)")); }, [W]() { if (W.IsValid()) { W->NextCamera(); } }, nullptr, [W]() { return W.IsValid() && W->CamViewing >= 0; }) ]
			]
		];
}

#include "UI/HabershamPanels.h"
#include "Game/Habersham4DGameMode.h"
#include "View/WeatherActor.h"
#include "Sim/FourD.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Brushes/SlateColorBrush.h"
#include "Styling/CoreStyle.h"
#include "Styling/SlateStyle.h"
#include "Styling/SlateTypes.h"
#include "Framework/Application/SlateApplication.h"
#include "Widgets/SOverlay.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SGridPanel.h"
#include "Widgets/Layout/SSeparator.h"
#include "Widgets/Layout/SDPIScaler.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Text/SRichTextBlock.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SSlider.h"
#include "Widgets/Input/SComboBox.h"
#include "Widgets/Images/SImage.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/UserInterfaceSettings.h"

namespace
{
	/** Godot sizes are pixels; Slate font sizes are points at 96 dpi. */
	FSlateFontInfo Font(float Px, bool bBold = false)
	{
		return FCoreStyle::GetDefaultFontStyle(bBold ? TEXT("Bold") : TEXT("Regular"), FMath::RoundToFloat(Px * 0.75f));
	}

	FLinearColor Srgb(float R, float G, float B, float A = 1.f)
	{
		return FLinearColor(FColor(FMath::RoundToInt(R * 255), FMath::RoundToInt(G * 255), FMath::RoundToInt(B * 255), FMath::RoundToInt(A * 255)));
	}

	FLinearColor Hex(const TCHAR* H) { return FLinearColor(FColor::FromHex(H)); }

	const FSlateBrush* PanelBrush()
	{
		static const FSlateRoundedBoxBrush B(Srgb(0.08f, 0.09f, 0.11f, 0.82f), 8.0f);
		return &B;
	}

	const FButtonStyle& DarkButton()
	{
		static FButtonStyle S = []()
		{
			FButtonStyle B = FCoreStyle::Get().GetWidgetStyle<FButtonStyle>("Button");
			B.SetNormal(FSlateRoundedBoxBrush(Hex(TEXT("2b2f36")), 4.0f, Hex(TEXT("3d434d")), 1.0f));
			B.SetHovered(FSlateRoundedBoxBrush(Hex(TEXT("3a404a")), 4.0f, Hex(TEXT("5a6270")), 1.0f));
			B.SetPressed(FSlateRoundedBoxBrush(Hex(TEXT("1e2126")), 4.0f, Hex(TEXT("3d434d")), 1.0f));
			B.SetDisabled(FSlateRoundedBoxBrush(Hex(TEXT("24272c")), 4.0f, Hex(TEXT("2e3238")), 1.0f));
			B.SetNormalForeground(FSlateColor(FLinearColor::White));
			B.SetHoveredForeground(FSlateColor(FLinearColor::White));
			B.SetPressedForeground(FSlateColor(FLinearColor::White));
			B.SetDisabledForeground(FSlateColor(FLinearColor(1, 1, 1, 0.35f)));
			B.SetNormalPadding(FMargin(10, 6));
			B.SetPressedPadding(FMargin(10, 7, 10, 5));
			return B;
		}();
		return S;
	}

	const FComboBoxStyle& DarkCombo()
	{
		static FComboBoxStyle S = []()
		{
			FComboBoxStyle C = FCoreStyle::Get().GetWidgetStyle<FComboBoxStyle>("ComboBox");
			C.ComboButtonStyle.SetButtonStyle(DarkButton());
			C.ComboButtonStyle.SetMenuBorderBrush(FSlateColorBrush(Hex(TEXT("1b1e23"))));
			return C;
		}();
		return S;
	}

	FTextBlockStyle TextStyle(float Px, bool bBold, const FLinearColor& Color)
	{
		FTextBlockStyle S = FCoreStyle::Get().GetWidgetStyle<FTextBlockStyle>("NormalText");
		S.SetFont(Font(Px, bBold));
		S.SetColorAndOpacity(FSlateColor(Color));
		return S;
	}

	const FTextBlockStyle& RichNormal()
	{
		static const FTextBlockStyle S = TextStyle(13, false, FLinearColor(0.88f, 0.88f, 0.88f));
		return S;
	}
}

void SHabershamPanels::Refocus()
{
	if (FSlateApplication::IsInitialized())
	{
		FSlateApplication::Get().SetAllUserFocusToGameViewport();
	}
}

float SHabershamPanels::UiScale() const
{
	// Undo Unreal's DPI curve so the panels keep Godot's pixel sizes.
	if (GEngine && GEngine->GameViewport)
	{
		FVector2D Size;
		GEngine->GameViewport->GetViewportSize(Size);
		const float S = GetDefault<UUserInterfaceSettings>()->GetDPIScaleBasedOnSize(FIntPoint(FMath::RoundToInt(Size.X), FMath::RoundToInt(Size.Y)));
		if (S > 0.01f) { return 1.0f / S; }
	}
	return 1.0f;
}

void SHabershamPanels::Construct(const FArguments& InArgs)
{
	GM = InArgs._GameMode;
	TSharedRef<FSlateStyleSet> S = MakeShared<FSlateStyleSet>(TEXT("HabershamPanels"));
	S->Set("b", TextStyle(14, true, FLinearColor::White));
	S->Set("grey", TextStyle(13, false, Hex(TEXT("9aa4ad"))));
	S->Set("orange", TextStyle(13, false, Hex(TEXT("f2a33a"))));
	S->Set("cut", TextStyle(13, false, Hex(TEXT("ff9a8a"))));
	S->Set("fill", TextStyle(13, false, Hex(TEXT("9ab8ff"))));
	S->Set("help", TextStyle(13, false, Hex(TEXT("bbbbbb"))));
	Styles = S;

	for (const TPair<FString, double>& Sp : AHabersham4DGameMode::Speeds()) { SpeedItems.Add(MakeShared<FString>(Sp.Key)); }
	ModeItems = { MakeShared<FString>(TEXT("Actual dates + forecast")), MakeShared<FString>(TEXT("Baseline dates")) };
	for (const TPair<FString, FString>& L : AHabersham4DGameMode::Levels()) { LevelItems.Add(MakeShared<FString>(L.Key)); }
	if (AHabersham4DGameMode* G = GM.Get())
	{
		for (const FString& B : G->BuildingLabels) { BuildingItems.Add(MakeShared<FString>(B)); }
		for (const FString& A : G->ApartmentLabels) { ApartmentItems.Add(MakeShared<FString>(A)); }
	}
	TWeakObjectPtr<AHabersham4DGameMode> W = GM;
	auto Shadowed = [](TFunction<FString()> Text, float Px, const FLinearColor& Color) -> TSharedRef<SWidget>
	{
		return SNew(STextBlock)
			.Text_Lambda([Text]() { return FText::FromString(Text()); })
			.Font(Font(Px, true))
			.ColorAndOpacity(Color)
			.ShadowOffset(FVector2D(1, 1))
			.ShadowColorAndOpacity(FLinearColor(0, 0, 0, 0.85f))
			.Justification(ETextJustify::Center);
	};

	ChildSlot
	[
		SNew(SDPIScaler)
		.DPIScale_Lambda([this]() { return UiScale(); })
		[
			SNew(SOverlay)
			.Visibility(EVisibility::SelfHitTestInvisible)
			// Left panel: the controls.
			+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Top).Padding(12)
			[
				SNew(SHorizontalBox)
				.Visibility(EVisibility::SelfHitTestInvisible)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Top)
				[
					Panel(380.f, LeftPanel(), [W]() { return W.IsValid() && W->bLeftPanel && W->LoadError.IsEmpty(); })
				]
				// FPS counter: beside the panel, or in the corner when the panel is hidden.
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Top)
				.Padding(TAttribute<FMargin>::CreateLambda([W]() { return FMargin(W.IsValid() && W->bLeftPanel ? 8.f : 0.f, 0.f, 0.f, 0.f); }))
				[
					SNew(SBorder)
					.BorderImage(PanelBrush())
					.Padding(FMargin(10, 5))
					.Visibility_Lambda([W]() { return W.IsValid() && W->bShowFps && W->LoadError.IsEmpty() ? EVisibility::HitTestInvisible : EVisibility::Collapsed; })
					[
						SNew(STextBlock)
						.Text_Lambda([this]() { return FText::FromString(FpsText); })
						.Font(Font(16, true))
						.ColorAndOpacity(FLinearColor::White)
					]
				]
			]
			// Right panel: what is under way.
			+ SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Top).Padding(12)
			[
				Panel(390.f, Rich([W]() { return W.IsValid() ? W->ActiveText : FString(); }, 366.f),
					[W]() { return W.IsValid() && W->bRightPanel && W->LoadError.IsEmpty(); })
			]
			// Bottom panel: help, or what was inspected.
			+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Bottom).Padding(12)
			[
				Panel(560.f, Rich([W]() { return W.IsValid() ? W->InfoText : FString(); }, 536.f),
					[W]() { return W.IsValid() && (!W->InRounds() || W->bLeftPanel) && W->LoadError.IsEmpty(); })
			]
			// Bottom right panel: time of day and weather.
			+ SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Bottom).Padding(12)
			[
				Panel(390.f, ConditionsPanel(), [W]() { return W.IsValid() && W->bRightPanel && W->LoadError.IsEmpty(); })
			]
			// Load error.
			+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Top).Padding(12)
			[
				Panel(900.f, Label([W]() { return W.IsValid() ? TEXT("Could not load the data\n") + W->LoadError : FString(); }, 16, false),
					[W]() { return W.IsValid() && !W->LoadError.IsEmpty(); })
			]
			// Walk label.
			+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Top).Padding(0, 14, 0, 0)
			[
				SNew(SBox)
				.Visibility_Lambda([W]() { return W.IsValid() && W->bWalkLabel && !W->InRounds() ? EVisibility::HitTestInvisible : EVisibility::Collapsed; })
				[
					SNew(SBorder)
					.BorderImage(PanelBrush())
					.Padding(FMargin(16, 7))
					[
						SNew(SVerticalBox)
						+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
						[ Shadowed([W]() { return W.IsValid() ? W->WalkLabel : FString(); }, 19, FLinearColor::White) ]
						+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0, 2, 0, 0)
						[ Shadowed([W]() { return W.IsValid() ? W->WalkDetail : FString(); }, 13, FLinearColor(0.8f, 0.8f, 0.8f)) ]
						+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
						[
							SNew(SBox)
							.Visibility_Lambda([W]() { return W.IsValid() && !W->WalkWork.IsEmpty() ? EVisibility::HitTestInvisible : EVisibility::Collapsed; })
							.Padding(FMargin(0, 2, 0, 0))
							[ Shadowed([W]() { return W.IsValid() ? W->WalkWork : FString(); }, 13, Hex(TEXT("f2a33a"))) ]
						]
					]
				]
			]
			// Crosshair.
			+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center)
			[
				SNew(SBox)
				.Padding(FMargin(0, 0, 0, 4))
				.Visibility_Lambda([W]() { return W.IsValid() && W->bCrosshair && !W->IsAiming() && !W->DrivingForZombies() && W->Game.Phase != AHabersham4DGameMode::ERound::Over ? EVisibility::HitTestInvisible : EVisibility::Collapsed; })
				[
					SNew(STextBlock).Text(FText::FromString(TEXT("+"))).Font(Font(20)).ColorAndOpacity(FLinearColor(1, 1, 1, 0.7f))
				]
			]
			// Door prompt, just under the crosshair.
			+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center).Padding(0, 70, 0, 0)
			[
				SNew(SBox)
				.Visibility_Lambda([W]() { return W.IsValid() && W->bCrosshair && !W->DoorHint.IsEmpty() ? EVisibility::HitTestInvisible : EVisibility::Collapsed; })
				[
					Shadowed([W]() { return W.IsValid() ? W->DoorHint : FString(); }, 14, FLinearColor::White)
				]
			]
			// Toast.
			+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Bottom).Padding(0, 0, 0, 68)
			[
				SNew(SBox)
				.Visibility_Lambda([W]() { return W.IsValid() && !W->ToastText.IsEmpty() ? EVisibility::HitTestInvisible : EVisibility::Collapsed; })
				[
					Shadowed([W]() { return W.IsValid() ? W->ToastText : FString(); }, 16, Hex(TEXT("ffe08a")))
				]
			]
		]
	];
}

void SHabershamPanels::Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime)
{
	SCompoundWidget::Tick(AllottedGeometry, InCurrentTime, InDeltaTime);
	// Once a frame. Wall clock, so it is right with a fixed time step too.
	const double Now = FPlatformTime::Seconds();
	if (FpsStart <= 0.0) { FpsStart = Now; return; }
	++FpsFrames;
	if (Now - FpsStart >= 0.5)
	{
		FpsText = FString::Printf(TEXT("%d FPS"), FMath::RoundToInt(FpsFrames / (Now - FpsStart)));
		FpsStart = Now;
		FpsFrames = 0;
	}
}

TSharedRef<SWidget> SHabershamPanels::Panel(float Width, TSharedRef<SWidget> Content, TFunction<bool()> Shown)
{
	return SNew(SBox)
		.WidthOverride(Width)
		.Visibility_Lambda([Shown]() { return Shown() ? EVisibility::Visible : EVisibility::Collapsed; })
		[
			SNew(SBorder)
			.BorderImage(PanelBrush())
			.Padding(12)
			[
				Content
			]
		];
}

TSharedRef<SWidget> SHabershamPanels::Label(TFunction<FString()> Text, float Px, bool bBold, FLinearColor Color)
{
	return SNew(STextBlock)
		.Text_Lambda([Text]() { return FText::FromString(Text()); })
		.Font(Font(Px, bBold))
		.ColorAndOpacity(Color)
		.AutoWrapText(true);
}

TSharedRef<SWidget> SHabershamPanels::Rich(TFunction<FString()> Text, float Width)
{
	return SNew(SBox)
		.WidthOverride(Width)
		[
			SNew(SRichTextBlock)
			.Text_Lambda([Text]() { return FText::FromString(Text()); })
			.TextStyle(&RichNormal())
			.DecoratorStyleSet(Styles.Get())
			.AutoWrapText(true)
			.LineHeightPercentage(1.05f)
		];
}

TSharedRef<SWidget> SHabershamPanels::Check(const FString& Text, TFunction<bool()> Get, TFunction<void(bool)> Set)
{
	return SNew(SBox)
		.Padding(FMargin(0, 3))
		[
		SNew(SCheckBox)
		.IsFocusable(false)
		.IsChecked_Lambda([Get]() { return Get() ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
		.OnCheckStateChanged_Lambda([Set](ECheckBoxState State) { Set(State == ECheckBoxState::Checked); Refocus(); })
		[
			SNew(STextBlock)
			.Text(FText::FromString(Text))
			.Font(Font(16))
			.ColorAndOpacity(FLinearColor(0.88f, 0.88f, 0.88f))
			.AutoWrapText(true)
		]
		];
}

TSharedRef<SWidget> SHabershamPanels::Button(TFunction<FString()> Text, TFunction<void()> Click, TFunction<bool()> Enabled, float MinWidth)
{
	return SNew(SBox)
		.MinDesiredWidth(MinWidth)
		[
			SNew(SButton)
			.ButtonStyle(&DarkButton())
			.IsFocusable(false)
			.HAlign(HAlign_Center)
			.IsEnabled_Lambda([Enabled]() { return Enabled ? Enabled() : true; })
			.OnClicked_Lambda([Click]() { Click(); Refocus(); return FReply::Handled(); })
			[
				SNew(STextBlock)
				.Text_Lambda([Text]() { return FText::FromString(Text()); })
				.Font(Font(16))
			]
		];
}

TSharedRef<SWidget> SHabershamPanels::Picker(TArray<TSharedPtr<FString>>& Items, TFunction<int32()> Get, TFunction<void(int32)> Set, float Width)
{
	TArray<TSharedPtr<FString>>* List = &Items;
	return SNew(SBox)
		.MinDesiredWidth(Width)
		.MaxDesiredWidth(Width > 0.f ? Width : FOptionalSize())
		[
			SNew(SComboBox<TSharedPtr<FString>>)
			.ComboBoxStyle(&DarkCombo())
			.ItemStyle(&FCoreStyle::Get().GetWidgetStyle<FTableRowStyle>("TableView.Row"))
			.OptionsSource(List)
			.IsFocusable(false)
			.MaxListHeight(420.f)
			.OnGenerateWidget_Lambda([](TSharedPtr<FString> Item)
			{
				return SNew(STextBlock).Text(FText::FromString(Item.IsValid() ? *Item : FString())).Font(Font(14)).ColorAndOpacity(FLinearColor::White);
			})
			.OnSelectionChanged_Lambda([List, Set](TSharedPtr<FString> Item, ESelectInfo::Type Info)
			{
				if (Info == ESelectInfo::Direct || !Item.IsValid()) { return; }
				Set(List->IndexOfByKey(Item));
				Refocus();
			})
			[
				SNew(STextBlock)
				.Text_Lambda([List, Get]() { const int32 I = Get(); return FText::FromString(List->IsValidIndex(I) ? *(*List)[I] : FString()); })
				.Font(Font(16))
				.ColorAndOpacity(FLinearColor::White)
				.OverflowPolicy(ETextOverflowPolicy::Ellipsis)
			]
		];
}

TSharedRef<SWidget> SHabershamPanels::Legend()
{
	TSharedRef<SGridPanel> Grid = SNew(SGridPanel);
	const TPair<FLinearColor, FString> Items[] = {
		{ FFourD::InProgressColor, TEXT("In progress") },
		{ FFourD::BehindColor, TEXT("In progress past its baseline finish") },
		{ FFourD::OnTimeColor, TEXT("Variance view: finished on or before baseline") },
		{ FFourD::BehindColor, TEXT("Variance view: finished after baseline") } };
	int32 Row = 0;
	for (const TPair<FLinearColor, FString>& It : Items)
	{
		Grid->AddSlot(0, Row).Padding(0, 2, 6, 2).VAlign(VAlign_Center)
		[
			SNew(SBox).WidthOverride(14).HeightOverride(14)
			[
				SNew(SImage).Image(FCoreStyle::Get().GetBrush("WhiteBrush")).ColorAndOpacity(It.Key)
			]
		];
		Grid->AddSlot(1, Row).Padding(0, 2).VAlign(VAlign_Center)
		[
			SNew(STextBlock).Text(FText::FromString(It.Value)).Font(Font(12)).ColorAndOpacity(FLinearColor(0.88f, 0.88f, 0.88f))
		];
		++Row;
	}
	return Grid;
}

/** The ground map's color key; the colors match Bands in GameModeLights.cpp. */
TSharedRef<SWidget> SHabershamPanels::FcLegend()
{
	const TPair<const TCHAR*, FColor> Key[] = { { TEXT("0"), FColor(10, 10, 14) }, { TEXT("0.2"), FColor(60, 20, 90) }, { TEXT("0.5"), FColor(30, 60, 190) }, { TEXT("1"), FColor(0, 140, 170) },
		{ TEXT("2"), FColor(40, 170, 60) }, { TEXT("5"), FColor(235, 205, 40) }, { TEXT("10"), FColor(225, 60, 30) }, { TEXT("20+"), FColor(255, 235, 225) } };
	TSharedRef<SHorizontalBox> Row = SNew(SHorizontalBox);
	for (const TPair<const TCHAR*, FColor>& K : Key)
	{
		const FString Name = K.Key;
		Row->AddSlot().AutoWidth().Padding(0, 2, 8, 2)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 3, 0)
			[ SNew(SBox).WidthOverride(14).HeightOverride(14) [ SNew(SImage).Image(FCoreStyle::Get().GetBrush("GenericWhiteBox")).ColorAndOpacity(FLinearColor(K.Value)) ] ]
			+ SHorizontalBox::Slot().AutoWidth()
			[ Label([Name]() { return Name; }, 12, false, FLinearColor(0.88f, 0.88f, 0.88f)) ]
		];
	}
	return Row;
}

TSharedRef<SWidget> SHabershamPanels::ConditionsPanel()
{
	TWeakObjectPtr<AHabersham4DGameMode> W = GM;
	auto Gm = [W]() { return W.Get(); };
	return SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()
		[ Label([]() { return FString(TEXT("Time of day")); }, 14, true) ]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 3)
		[ Label([Gm]() { return Gm() ? Gm()->TimeLine : FString(); }, 13, false, FLinearColor(0.88f, 0.88f, 0.88f)) ]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 3)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center).Padding(0, 0, 8, 0)
			[
				SNew(SSlider)
				.IsFocusable(false)
				.Value_Lambda([Gm]() { return Gm() ? (float)(Gm()->Hour / 24.0) : 0.f; })
				.OnValueChanged_Lambda([Gm](float V) { if (Gm()) { Gm()->SetHour(FMath::Min(V * 24.0, 23.99)); } })
				.OnMouseCaptureEnd_Lambda([]() { Refocus(); })
				.SliderBarColor(FLinearColor(0.25f, 0.27f, 0.3f))
				.SliderHandleColor(FLinearColor::White)
			]
			+ SHorizontalBox::Slot().AutoWidth()
			[ Button([]() { return FString(TEXT("Standard")); }, [Gm]() { if (Gm()) { Gm()->UseStandardLight(); } }, [Gm]() { return Gm() && Gm()->bSunClock; }) ]
		]
		+ SVerticalBox::Slot().AutoHeight()
		[ Check(TEXT("Day and night pass while the timelapse plays"), [Gm]() { return Gm() && Gm()->bCycleDay; }, [Gm](bool B) { if (Gm()) { Gm()->bCycleDay = B; } }) ]
		+ SVerticalBox::Slot().AutoHeight()
		[ Check(TEXT("Faster picture, a little softer (R)"), [Gm]() { return Gm() && Gm()->bFastPicture; }, [Gm](bool B) { if (Gm()) { Gm()->SetFastPicture(B); } }) ]
		+ SVerticalBox::Slot().AutoHeight()
		[ Check(TEXT("Footstep sounds when walking (Y)"), [Gm]() { return Gm() && Gm()->bFootsteps; }, [Gm](bool B) { if (Gm()) { Gm()->SetFootsteps(B); } }) ]
		+ SVerticalBox::Slot().AutoHeight()
		[ Check(TEXT("Workers' radios in the units (M)"), [Gm]() { return Gm() && Gm()->bRadios; }, [Gm](bool B) { if (Gm()) { Gm()->SetRadios(B); } }) ]
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
			[ Check(TEXT("Zombie mode (bodycam view)"), [Gm]() { return Gm() && Gm()->bZombies; }, [Gm](bool B) { if (Gm()) { Gm()->SetZombieMode(B); } }) ]
			+ SHorizontalBox::Slot().AutoWidth()
			[ Button([Gm]() { return FString(Gm() && Gm()->InRounds() ? TEXT("Stop the game") : TEXT("Start the game")); }, [Gm]() { if (Gm()) { if (Gm()->InRounds()) { Gm()->StopRounds(); } else { Gm()->StartRounds(); } } }) ]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 4)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 10, 0)
			[ Label([]() { return FString(TEXT("Doors")); }, 14, true) ]
			+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 4, 0)
			[ Button([]() { return FString(TEXT("Open all")); }, [Gm]() { if (Gm()) { Gm()->SetAllDoors(true); } }) ]
			+ SHorizontalBox::Slot().AutoWidth()
			[ Button([]() { return FString(TEXT("Close all")); }, [Gm]() { if (Gm()) { Gm()->SetAllDoors(false); } }) ]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 4, 0, 0)
		[ Label([]() { return FString(TEXT("Light on the ground (footcandles)")); }, 14, true) ]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 3)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 4, 0)
			[ Button([]() { return FString(TEXT("Off")); }, [Gm]() { if (Gm()) { Gm()->SetFcMap(0); } }, [Gm]() { return Gm() && Gm()->FcMap != 0; }) ]
			+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 4, 0)
			[ Button([]() { return FString(TEXT("Installed fixtures")); }, [Gm]() { if (Gm()) { Gm()->SetFcMap(1); } }, [Gm]() { return Gm() && Gm()->FcMap != 1; }) ]
		]
		+ SVerticalBox::Slot().AutoHeight()
		[ SNew(SBox).Visibility_Lambda([Gm]() { return Gm() && Gm()->FcMap != 0 ? EVisibility::Visible : EVisibility::Collapsed; }) [ FcLegend() ] ]
		+ SVerticalBox::Slot().AutoHeight()
		[ SNew(SBox).WidthOverride(360.f).Visibility_Lambda([Gm]() { return Gm() && Gm()->FcMap != 0 ? EVisibility::Visible : EVisibility::Collapsed; })
			[ Label([Gm]() { return Gm() ? Gm()->FcLine : FString(); }, 12, false, FLinearColor(0.88f, 0.88f, 0.88f)) ] ]
		+ SVerticalBox::Slot().AutoHeight()
		[ Label([Gm]() { return Gm() ? Gm()->LightLine : FString(); }, 12, false, FLinearColor(0.88f, 0.88f, 0.88f)) ]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 4, 0, 0)
		[ WeatherControls() ];
}

TSharedRef<SWidget> SHabershamPanels::WeatherControls()
{
	TWeakObjectPtr<AHabersham4DGameMode> W = GM;
	auto We = [W]() -> AHabershamWeather* { return W.IsValid() ? W->Weather.Get() : nullptr; };
	auto Gm = [W]() { return W.Get(); };
	const FLinearColor Soft(0.88f, 0.88f, 0.88f);
	// A line of text that takes no room while it is empty.
	auto Line = [Soft](TFunction<FString()> Text) -> TSharedRef<SWidget>
	{
		return SNew(SBox).WidthOverride(360.f).Visibility_Lambda([Text]() { return Text().IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible; })
			[ SNew(STextBlock).Text_Lambda([Text]() { return FText::FromString(Text()); }).Font(Font(12)).ColorAndOpacity(Soft).WrapTextAt(355.f) ];
	};
	auto Slide = [](TFunction<float()> Get, TFunction<void(float)> Set) -> TSharedRef<SWidget>
	{
		return SNew(SSlider).IsFocusable(false)
			.Value_Lambda([Get]() { return Get(); }).OnValueChanged_Lambda([Set](float V) { Set(V); }).OnMouseCaptureEnd_Lambda([]() { Refocus(); })
			.SliderBarColor(FLinearColor(0.25f, 0.27f, 0.3f)).SliderHandleColor(FLinearColor::White);
	};
	auto Rain = [We](double V) { return [We, V]() { if (We()) { We()->SetRain(V); } }; };
	return SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
			[ Label([We]() { return We() ? FString::Printf(TEXT("Rain   %.1f in/hr"), We()->RainInHr) : FString(); }, 14, true) ]
			+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 4, 0)
			[ Button([]() { return FString(TEXT("10-yr")); }, Rain(2.90)) ]
			+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 4, 0)
			[ Button([]() { return FString(TEXT("100-yr")); }, Rain(4.29)) ]
			+ SHorizontalBox::Slot().AutoWidth()
			[ Button([]() { return FString(TEXT("Stop")); }, Rain(0.0), [We]() { return We() && We()->RainInHr > 0.0; }) ]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 3)
		[ Slide([We]() { return We() ? (float)(We()->RainInHr / 8.0) : 0.f; }, [We](float V) { if (We()) { We()->SetRain(V < 0.01f ? 0.0 : V * 8.0); } }) ]
		+ SVerticalBox::Slot().AutoHeight()
		[ Line([We]() { return We() ? We()->RainLine : FString(); }) ]
		+ SVerticalBox::Slot().AutoHeight()
		[ Line([We]() { return We() ? We()->DrainLine : FString(); }) ]
		+ SVerticalBox::Slot().AutoHeight()
		[ Check(TEXT("Color water by depth: 1, 3, 6, 12 in"), [We]() { return We() && We()->bDepthMap; }, [We](bool B) { if (We()) { We()->SetDepthMap(B); } }) ]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 4, 0, 0)
		[ Label([We]() { return We() ? FString::Printf(TEXT("Wind   %.0f mph"), We()->WindMph) : FString(); }, 14, true) ]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 3)
		[ Slide([We]() { return We() ? (float)(We()->WindMph / 200.0) : 0.f; }, [We](float V) { if (We()) { We()->SetWind(V < 0.01f ? 0.0 : V * 200.0); } }) ]
		+ SVerticalBox::Slot().AutoHeight()
		[ Line([We]() { return We() ? We()->WindLine : FString(); }) ]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 4)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 4, 0)
			[ Button([Gm]() { return Gm() ? FString::Printf(TEXT("EF%d"), Gm()->TornadoPick) : FString(); }, [Gm]() { if (Gm()) { Gm()->TornadoPick = (Gm()->TornadoPick + 1) % 6; } }) ]
			+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 10, 0)
			[ Button([]() { return FString(TEXT("Tornado")); }, [Gm]() { if (Gm()) { Gm()->SendTornado(Gm()->TornadoPick); } }, [We]() { return We() && !We()->bTornado; }) ]
			+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 4, 0)
			[ Button([]() { return FString(TEXT("Fire at crosshair")); }, [Gm]() { if (Gm()) { Gm()->LightFire(); } }) ]
		]
		+ SVerticalBox::Slot().AutoHeight()
		[ Line([We]() { return We() ? We()->TornadoLine : FString(); }) ]
		+ SVerticalBox::Slot().AutoHeight()
		[ Line([We]() { return We() ? We()->FireLine : FString(); }) ]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 4, 0, 0)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 4, 0)
			[ Button([]() { return FString(TEXT("Clear skies, undo damage")); }, [We]() { if (We()) { We()->Reset(); } }, [We]() { return We() && We()->bSetBack; }) ]
			+ SHorizontalBox::Slot().AutoWidth()
			[ Button([]() { return FString(TEXT("Put out")); }, [We]() { if (We()) { We()->PutOut(); } }, [We]() { return We() && We()->Burning() > 0; }) ]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 3, 0, 0)
		[ Line([]() { return FString(TEXT("Wind damage follows EF-scale averages and fire is a rough picture: neither is an engineering model.")); }) ];
}

TSharedRef<SWidget> SHabershamPanels::LeftPanel()
{
	TWeakObjectPtr<AHabersham4DGameMode> W = GM;
	auto Gm = [W]() { return W.Get(); };
	const FLinearColor Body(0.88f, 0.88f, 0.88f);
	return SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 3)
		[ Label([Gm]() { return Gm() ? Gm()->Title : FString(); }, 17, true) ]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 3)
		[ Label([Gm]() { return Gm() ? Gm()->DateLine : FString(); }, 26, true) ]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 3)
		[ Label([Gm]() { return Gm() ? Gm()->SubLine : FString(); }, 13, false, FLinearColor(Body.R, Body.G, Body.B, 0.75f)) ]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 3)
		[
			SNew(SBox).HeightOverride(22)
			[
				SNew(SSlider)
				.IsFocusable(false)
				.Value_Lambda([Gm]() { return Gm() ? (float)Gm()->TimeFraction() : 0.f; })
				.OnValueChanged_Lambda([Gm](float V) { if (AHabersham4DGameMode* G = Gm()) { G->Scrub(G->T0 + V * (G->T1 - G->T0)); } })
				.OnMouseCaptureEnd_Lambda([]() { Refocus(); })
				.SliderBarColor(FLinearColor(0.25f, 0.27f, 0.3f))
				.SliderHandleColor(FLinearColor::White)
			]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 3)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 4, 0)
			[ Button([Gm]() { return Gm() && Gm()->bPlaying ? FString(TEXT("Pause")) : FString(TEXT("Play")); }, [Gm]() { if (Gm()) { Gm()->SetPlaying(!Gm()->bPlaying); } }, nullptr, 70.f) ]
			+ SHorizontalBox::Slot().AutoWidth()
			[ Picker(SpeedItems, [Gm]() { return Gm() ? Gm()->SpeedIndex : 0; }, [Gm](int32 I) { if (Gm()) { Gm()->SetSpeed(I); } }) ]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 3)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.f)
			[ Picker(ModeItems, [Gm]() { return Gm() && Gm()->Opts.Mode == FScheduleStore::EMode::Baseline ? 1 : 0; }, [Gm](int32 I) { if (Gm()) { Gm()->SetModeIndex(I); } }) ]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 3)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.f).Padding(0, 0, 4, 0)
			[ Picker(LevelItems, [Gm]() { return Gm() ? Gm()->LevelIndex() : 0; }, [Gm](int32 I) { if (Gm()) { Gm()->SetLevelIndex(I); } }) ]
			+ SHorizontalBox::Slot().FillWidth(1.f)
			[ Picker(BuildingItems, [Gm]() { return Gm() ? Gm()->BuildingIndex() : 0; }, [Gm](int32 I) { if (Gm()) { Gm()->SetBuildingIndex(I); } }) ]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 3)
		[ Check(TEXT("Show exterior skin and roof"), [Gm]() { return Gm() && Gm()->Opts.bShowSkin; }, [Gm](bool B) { if (Gm()) { Gm()->Opts.bShowSkin = B; Gm()->MarkDirty(); } }) ]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 3)
		[ Check(TEXT("Hide walls and finishes (see ducts, pipes, wiring)"), [Gm]() { return Gm() && Gm()->Opts.bHideWalls; }, [Gm](bool B) { if (Gm()) { Gm()->Opts.bHideWalls = B; Gm()->MarkDirty(); } }) ]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 3)
		[ Check(TEXT("Hide ground and slabs (see underground pipes)"), [Gm]() { return Gm() && Gm()->Opts.bHideGround; }, [Gm](bool B) { if (Gm()) { Gm()->Opts.bHideGround = B; Gm()->MarkDirty(); } }) ]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 3)
		[ Check(TEXT("Color finished work by variance to baseline"), [Gm]() { return Gm() && Gm()->Opts.bVariance; }, [Gm](bool B) { if (Gm()) { Gm()->Opts.bVariance = B; Gm()->MarkDirty(); } }) ]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 3)
		[ Check(TEXT("Show elements with no schedule link (ghosted)"), [Gm]() { return Gm() && Gm()->Opts.bShowUnlinked; }, [Gm](bool B) { if (Gm()) { Gm()->Opts.bShowUnlinked = B; Gm()->MarkDirty(); } }) ]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 3)
		[ Label([Gm]() { return Gm() ? Gm()->StatsLine : FString(); }, 13, false, Body) ]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 3)
		[ Legend() ]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 4)
		[ SNew(SSeparator).Orientation(Orient_Horizontal).Thickness(1.f).ColorAndOpacity(FLinearColor(1, 1, 1, 0.2f)) ]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 3)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 4, 0)
			[ Button([]() { return FString(TEXT("Free cam (C)")); }, [Gm]() { if (Gm()) { Gm()->EnterFree(true); } }, [Gm]() { return Gm() && Gm()->bFreeEnabled; }) ]
			+ SHorizontalBox::Slot().AutoWidth()
			[ Button([]() { return FString(TEXT("Overview")); }, [Gm]() { if (Gm()) { Gm()->LeaveWalk(); } }, [Gm]() { return Gm() && Gm()->bOverviewEnabled; }) ]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 3)
		[ Label([]() { return FString(TEXT("Walk through an apartment")); }, 14, true) ]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 3)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 4, 0)
			[ Picker(ApartmentItems, [Gm]() { return Gm() ? Gm()->WalkPick : 0; }, [Gm](int32 I) { if (Gm()) { Gm()->WalkPick = I; } }, 270.f) ]
			+ SHorizontalBox::Slot().AutoWidth()
			[ Button([]() { return FString(TEXT("Walk")); }, [Gm]() { if (Gm()) { Gm()->EnterWalk(Gm()->WalkPick, true); } }) ]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 3)
		[ Check(TEXT("Light fixtures on (as installed by this date)"), [Gm]() { return Gm() && Gm()->bLightsOn; }, [Gm](bool B) { if (Gm() && !Gm()->IsNight()) { Gm()->bLightsOn = B; Gm()->MarkDirty(); } }) ]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 3)
		[ Check(TEXT("Evening light"), [Gm]() { return Gm() && Gm()->bEvening; }, [Gm](bool B) { if (Gm()) { Gm()->SetEvening(B); } }) ]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 3)
		[ Check(TEXT("Design grades (contours, spot grades, floor levels)"), [Gm]() { return Gm() && Gm()->bGrades; }, [Gm](bool B) { if (Gm()) { Gm()->bGrades = B; Gm()->MarkDirty(); } }) ]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 3)
		[ Check(TEXT("Cut/fill colors while grading"), [Gm]() { return Gm() && Gm()->bCutFill; }, [Gm](bool B) { if (Gm()) { Gm()->bCutFill = B; Gm()->MarkDirty(); } }) ];
}

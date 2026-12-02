#include "UI/SinkMonitorInteractWidget.h"

#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "FGCentralStorageSubsystem.h"
#include "FGResourceSinkSubsystem.h"
#include "GameFramework/Actor.h"
#include "Input/Reply.h"
#include "InputCoreTypes.h"
#include "Resources/FGItemDescriptor.h"
#include "SinkMonitorSubsystem.h"
#include "SinkRateTracker.h"
#include "TimerManager.h"

#if !UE_SERVER
#include "Brushes/SlateColorBrush.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Styling/CoreStyle.h"
#include "Styling/SlateTypes.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Notifications/SProgressBar.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"
#endif

#if !UE_SERVER
namespace
{
const FLinearColor BackdropDimColor(0.01f, 0.015f, 0.02f, 0.72f);
const FLinearColor CardBgColor(0.055f, 0.068f, 0.09f, 0.97f);
const FLinearColor PanelBgColor(0.085f, 0.105f, 0.138f, 0.96f);
const FLinearColor RowBgEvenColor(0.072f, 0.088f, 0.115f, 0.92f);
const FLinearColor RowBgOddColor(0.085f, 0.104f, 0.135f, 0.92f);
const FLinearColor RowSelectedBgColor(0.24f, 0.145f, 0.055f, 0.96f);
const FLinearColor FicsitOrangeColor(0.98f, 0.58f, 0.14f, 1.0f);
const FLinearColor CyanAccentColor(0.20f, 0.84f, 0.96f, 1.0f);
const FLinearColor ActiveMintColor(0.18f, 0.90f, 0.62f, 1.0f);
const FLinearColor PrimaryTextColor(0.94f, 0.96f, 0.98f, 1.0f);
const FLinearColor MutedTextColor(0.58f, 0.64f, 0.72f, 1.0f);
const FLinearColor InactiveBtnColor(0.12f, 0.15f, 0.20f, 0.95f);
const FLinearColor ActiveBtnColor(0.88f, 0.46f, 0.10f, 0.96f);
const FLinearColor DangerBtnColor(0.32f, 0.10f, 0.10f, 0.95f);
const FLinearColor DividerColor(0.16f, 0.21f, 0.28f, 1.0f);
const FLinearColor UnderMaxAmberColor(0.98f, 0.78f, 0.22f, 1.0f);
const FLinearColor DepotVioletColor(0.68f, 0.46f, 0.98f, 1.0f);
const FLinearColor DepotFullCyanColor(0.32f, 0.72f, 0.82f, 1.0f);

ESinkMonitorAvgWindow GLastSelectedAvgWindow = ESinkMonitorAvgWindow::FiveMinutes;

int32 GetWindowSeconds(ESinkMonitorAvgWindow Window)
{
	switch (Window)
	{
	case ESinkMonitorAvgWindow::FiveMinutes:
		return 300;
	case ESinkMonitorAvgWindow::TenMinutes:
		return 600;
	case ESinkMonitorAvgWindow::OneMinute:
	default:
		return 60;
	}
}

const TCHAR* GetWindowShortLabel(ESinkMonitorAvgWindow Window)
{
	switch (Window)
	{
	case ESinkMonitorAvgWindow::FiveMinutes:
		return TEXT("5m");
	case ESinkMonitorAvgWindow::TenMinutes:
		return TEXT("10m");
	case ESinkMonitorAvgWindow::OneMinute:
	default:
		return TEXT("1m");
	}
}

FString FormatElapsedCompact(int32 Seconds)
{
	const int32 Clamped = FMath::Max(0, Seconds);
	if (Clamped < 60)
	{
		return FString::Printf(TEXT("%ds"), Clamped);
	}
	return FString::Printf(TEXT("%dm %02ds"), Clamped / 60, Clamped % 60);
}

FLinearColor MakeTintBg(const FLinearColor& Accent, float Factor = 0.24f)
{
	return FLinearColor(Accent.R * Factor, Accent.G * Factor, Accent.B * Factor, 0.95f);
}

FString FormatIntWithCommas(int64 Value)
{
	const bool bNegative = Value < 0;
	uint64 AbsVal = bNegative ? static_cast<uint64>(-Value) : static_cast<uint64>(Value);
	FString Digits = FString::Printf(TEXT("%llu"), AbsVal);

	FString Out;
	Out.Reserve(Digits.Len() + Digits.Len() / 3);
	int32 Count = 0;
	for (int32 i = Digits.Len() - 1; i >= 0; --i)
	{
		if (Count > 0 && (Count % 3) == 0)
		{
			Out.InsertAt(0, TEXT(','));
		}
		Out.InsertAt(0, Digits[i]);
		++Count;
	}
	if (bNegative)
	{
		Out.InsertAt(0, TEXT('-'));
	}
	return Out;
}

FString FormatRatePerMin(float Rate)
{
	if (FMath::Abs(Rate - FMath::RoundToFloat(Rate)) < 0.05f)
	{
		return FString::Printf(TEXT("%s / min"), *FormatIntWithCommas(FMath::RoundToInt64(Rate)));
	}
	return FString::Printf(TEXT("%.1f / min"), Rate);
}

float GetDisplayRatePerMin(float RawRate)
{
	return static_cast<float>(SinkMonitorCore::SnapDisplayRatePerMin(static_cast<double>(RawRate)));
}

FString FormatCompactNumber(float Value)
{
	if (FMath::Abs(Value - FMath::RoundToFloat(Value)) < 0.05f)
	{
		return FormatIntWithCommas(FMath::RoundToInt64(Value));
	}
	return FString::Printf(TEXT("%.1f"), Value);
}

FString FormatDetailRatePerMin(float RawRate)
{
	const float DisplayRate = GetDisplayRatePerMin(RawRate);
	if (FMath::Abs(DisplayRate - RawRate) >= 0.05f)
	{
		return FString::Printf(TEXT("%s  (raw %s)"), *FormatRatePerMin(DisplayRate), *FormatCompactNumber(RawRate));
	}
	return FormatRatePerMin(DisplayRate);
}

bool IsSinkRateUnderMax(float DisplayRate, float MaxSinkRate)
{
	return MaxSinkRate > 0.0f && DisplayRate < (MaxSinkRate - 0.5f);
}

FString FormatSinkVsMaxCell(float DisplayRate, float MaxSinkRate)
{
	if (MaxSinkRate > 0.0f)
	{
		return FString::Printf(TEXT("%s / %s"), *FormatCompactNumber(DisplayRate), *FormatCompactNumber(MaxSinkRate));
	}
	return FormatRatePerMin(DisplayRate);
}

FString FormatDetailSinkRateWithMax(float RawRate, float MaxSinkRate)
{
	const float DisplayRate = GetDisplayRatePerMin(RawRate);
	const bool bSnapped = FMath::Abs(DisplayRate - RawRate) >= 0.05f;
	if (RawRate > 0.0f && MaxSinkRate > 0.0f)
	{
		const float Pct = FMath::Clamp((DisplayRate / MaxSinkRate) * 100.0f, 0.0f, 999.0f);
		if (bSnapped)
		{
			return FString::Printf(
				TEXT("%s / %s / min  (%.0f%% • raw %s)"),
				*FormatCompactNumber(DisplayRate),
				*FormatCompactNumber(MaxSinkRate),
				Pct,
				*FormatCompactNumber(RawRate));
		}
		return FString::Printf(
			TEXT("%s / %s / min  (%.0f%%)"),
			*FormatCompactNumber(DisplayRate),
			*FormatCompactNumber(MaxSinkRate),
			Pct);
	}
	return FormatDetailRatePerMin(RawRate);
}

FString FormatPointsPerMin(float PointsPerMin)
{
	return FString::Printf(TEXT("%s pts/min"), *FormatIntWithCommas(FMath::RoundToInt64(PointsPerMin)));
}

FString FormatCouponEta(int64 PointsRemaining, float PointsPerMin)
{
	if (PointsRemaining <= 0)
	{
		return TEXT("Ready");
	}
	if (PointsPerMin <= 0.01f)
	{
		return TEXT("Idle");
	}

	const double TotalSeconds = (static_cast<double>(PointsRemaining) / static_cast<double>(PointsPerMin)) * 60.0;
	if (TotalSeconds < 60.0)
	{
		return FString::Printf(TEXT("~%ds"), FMath::Max(1, FMath::RoundToInt(TotalSeconds)));
	}
	if (TotalSeconds < 3600.0)
	{
		const int32 WholeSec = FMath::RoundToInt(TotalSeconds);
		return FString::Printf(TEXT("~%dm %02ds"), WholeSec / 60, WholeSec % 60);
	}
	if (TotalSeconds < 86400.0)
	{
		const int32 WholeMin = FMath::RoundToInt(TotalSeconds / 60.0);
		return FString::Printf(TEXT("~%dh %02dm"), WholeMin / 60, WholeMin % 60);
	}
	return TEXT(">24h");
}

void UpdateCouponTrackWidgets(
	AFGResourceSinkSubsystem* SinkSub,
	EResourceSinkTrack Track,
	float TrackPtsPerMin,
	const TSharedPtr<STextBlock>& PtsText,
	const TSharedPtr<STextBlock>& MetaText,
	const TSharedPtr<SProgressBar>& ProgressBar)
{
	if (!SinkSub)
	{
		if (PtsText.IsValid())
		{
			PtsText->SetText(FText::FromString(TEXT("-- pts")));
		}
		if (MetaText.IsValid())
		{
			MetaText->SetText(FText::FromString(TEXT("0%  •  --")));
		}
		if (ProgressBar.IsValid())
		{
			ProgressBar->SetPercent(TOptional<float>(0.0f));
		}
		return;
	}

	const int64 PointsLeft = SinkSub->GetNumPointsToNextCoupon(Track);
	const float Fraction = FMath::Clamp(SinkSub->GetProgressionTowardsNextCoupon(Track), 0.0f, 1.0f);
	const FString EtaStr = FormatCouponEta(PointsLeft, TrackPtsPerMin);

	if (PtsText.IsValid())
	{
		PtsText->SetText(FText::FromString(FString::Printf(
			TEXT("%s pts"),
			*FormatIntWithCommas(PointsLeft))));
	}
	if (MetaText.IsValid())
	{
		MetaText->SetText(FText::FromString(FString::Printf(
			TEXT("%.1f%%  •  %s"),
			Fraction * 100.0f,
			*EtaStr)));
	}
	if (ProgressBar.IsValid())
	{
		ProgressBar->SetPercent(TOptional<float>(Fraction));
	}
}

void SyncBrushToTexture(
	const TSharedPtr<FSlateBrush>& Brush,
	const TSharedPtr<SImage>& ImageWidget,
	UTexture2D* Texture,
	float IconSize,
	TArray<TObjectPtr<UTexture2D>>& OutCachedTextures)
{
	if (!Brush.IsValid() || !ImageWidget.IsValid())
	{
		return;
	}

	if (Texture)
	{
		OutCachedTextures.AddUnique(Texture);
		Brush->SetResourceObject(Texture);
		Brush->DrawAs = ESlateBrushDrawType::Image;
		Brush->ImageType = ESlateBrushImageType::FullColor;
		Brush->SetImageSize(FVector2f(IconSize, IconSize));
		Brush->TintColor = FSlateColor(FLinearColor::White);
		ImageWidget->SetVisibility(EVisibility::HitTestInvisible);
	}
	else
	{
		Brush->SetResourceObject(nullptr);
		Brush->DrawAs = ESlateBrushDrawType::NoDrawType;
		ImageWidget->SetVisibility(EVisibility::Hidden);
	}
}
} // namespace

struct USinkMonitorInteractWidget::FSlateBrushes
{
	TSharedPtr<FSlateBrush> WhiteBrush;
	TSharedPtr<FSlateBrush> CardBrush;
	TSharedPtr<FSlateBrush> PanelBrush;
	TSharedPtr<FSlateBrush> RowBrush;
	TSharedPtr<FSlateBrush> PillBrush;
	FButtonStyle TransparentButtonStyle;
	FProgressBarStyle ProgressBarStyle;

	void Initialize()
	{
		WhiteBrush = MakeShared<FSlateColorBrush>(FLinearColor::White);
		CardBrush = MakeShared<FSlateRoundedBoxBrush>(FLinearColor::White, 8.0f);
		PanelBrush = MakeShared<FSlateRoundedBoxBrush>(FLinearColor::White, 5.0f);
		RowBrush = MakeShared<FSlateRoundedBoxBrush>(FLinearColor::White, 4.0f);
		PillBrush = MakeShared<FSlateRoundedBoxBrush>(FLinearColor::White, 4.0f);

		FSlateBrush EmptyBrush;
		EmptyBrush.DrawAs = ESlateBrushDrawType::NoDrawType;
		TransparentButtonStyle = FCoreStyle::Get().GetWidgetStyle<FButtonStyle>("Button");
		TransparentButtonStyle.SetNormal(EmptyBrush);
		TransparentButtonStyle.SetHovered(FSlateRoundedBoxBrush(FLinearColor(1.0f, 1.0f, 1.0f, 0.06f), 4.0f));
		TransparentButtonStyle.SetPressed(FSlateRoundedBoxBrush(FLinearColor(1.0f, 1.0f, 1.0f, 0.12f), 4.0f));
		TransparentButtonStyle.SetNormalPadding(FMargin(0.0f));
		TransparentButtonStyle.SetPressedPadding(FMargin(0.0f));

		ProgressBarStyle = FProgressBarStyle();
		ProgressBarStyle.SetBackgroundImage(FSlateRoundedBoxBrush(FLinearColor(0.04f, 0.052f, 0.07f, 1.0f), 3.0f));
		ProgressBarStyle.SetFillImage(FSlateRoundedBoxBrush(FLinearColor::White, 3.0f));
		ProgressBarStyle.SetEnableFillAnimation(false);
	}

	void Reset()
	{
		PillBrush.Reset();
		RowBrush.Reset();
		PanelBrush.Reset();
		CardBrush.Reset();
		WhiteBrush.Reset();
	}
};

struct USinkMonitorInteractWidget::FItemRowWidgets
{
	TSubclassOf<UFGItemDescriptor> ItemClass;
	int32 RowIndex = 0;
	TSharedPtr<SBorder> RowBorder;
	TSharedPtr<FSlateBrush> IconBrush;
	TSharedPtr<SImage> IconImage;
	TSharedPtr<STextBlock> PinText;
	TSharedPtr<STextBlock> NameText;
	TSharedPtr<SBorder> TrackTagBorder;
	TSharedPtr<STextBlock> TrackTagText;
	TSharedPtr<STextBlock> PointValueText;
	TSharedPtr<STextBlock> RateText;
	TSharedPtr<STextBlock> DepotRateText;
	TSharedPtr<STextBlock> PointsPerMinText;
};
#endif // !UE_SERVER

USinkMonitorInteractWidget::USinkMonitorInteractWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	mUseKeyboard = true;
	mUseMouse = true;
	mCaptureInput = true;
	mMouseLockMode = EMouseLockMode::DoNotLock;
	mDisablePlayerActions = true;
	mDisableBuildGunActions = true;
	mDisablePlayerEquipmentManagement = true;
	mDisableVisualizationModeActions = true;
	mRestoreFocusWhenLost = false;
	mSupportsStacking = false;
	mSupportsCaching = false;
	mDesiredHorizontalAlignment = HAlign_Fill;
	mDesiredVerticalAlignment = VAlign_Fill;
	mDesiredAlignmentSize = FSlateChildSize(ESlateSizeRule::Fill);
}

void USinkMonitorInteractWidget::ReleaseSlateResources(bool bReleaseChildren)
{
	Super::ReleaseSlateResources(bReleaseChildren);

#if !UE_SERVER
	RowWidgets.Reset();
	CachedIconTextures.Reset();

	SearchTextBox.Reset();
	ActiveOnlyCheckBox.Reset();
	ItemListScrollBox.Reset();
	ActiveSinksScrollBox.Reset();
	HeaderSummaryText.Reset();
	StandardCouponPtsText.Reset();
	StandardCouponMetaText.Reset();
	StandardCouponProgressBar.Reset();
	DnaCouponPtsText.Reset();
	DnaCouponMetaText.Reset();
	DnaCouponProgressBar.Reset();
	CouponsReadyText.Reset();
	ItemCountStatusText.Reset();

	for (int32 i = 0; i < 3; ++i)
	{
		TrackBtnBorders[i].Reset();
		TrackBtnTexts[i].Reset();
		AvgWindowBtnBorders[i].Reset();
		AvgWindowBtnTexts[i].Reset();
	}
	for (int32 i = 0; i < 6; ++i)
	{
		SortBtnBorders[i].Reset();
		SortBtnTexts[i].Reset();
	}
	RateColumnHeaderText.Reset();
	DepotColumnHeaderText.Reset();

	DetailIconImage.Reset();
	DetailIconBrush.Reset();
	DetailItemNameText.Reset();
	DetailTrackBadgeBorder.Reset();
	DetailTrackBadgeText.Reset();
	PinButtonBorder.Reset();
	PinButtonText.Reset();
	DetailPointValueText.Reset();
	DetailRateLabelText.Reset();
	DetailRatePerMinText.Reset();
	DetailPointsLabelText.Reset();
	DetailPointsPerMinText.Reset();
	DetailDepotRateLabelText.Reset();
	DetailDepotRateText.Reset();
	DetailDepotStorageText.Reset();
	DetailSessionTotalText.Reset();
	DetailLifetimeTotalText.Reset();
	DetailActiveSinksHeaderText.Reset();

	if (Brushes.IsValid())
	{
		Brushes->Reset();
		Brushes.Reset();
	}
#endif
}

TSharedRef<SWidget> USinkMonitorInteractWidget::RebuildWidget()
{
	TSharedRef<SWidget> BaseWidget = Super::RebuildWidget();
#if UE_SERVER
	return BaseWidget;
#else
	if (!Brushes.IsValid())
	{
		Brushes = MakeShared<FSlateBrushes>();
		Brushes->Initialize();
	}

	RowWidgets.Reset();
	CachedIconTextures.Reset();
	DetailIconBrush = MakeShared<FSlateBrush>();
	DetailIconBrush->DrawAs = ESlateBrushDrawType::NoDrawType;

	auto MakeToolbarButton = [&](
		const FText& Label,
		TSharedPtr<SBorder>& OutBorder,
		TSharedPtr<STextBlock>& OutText,
		FOnClicked OnClickedDelegate,
		const FLinearColor& DefaultBg = InactiveBtnColor) -> TSharedRef<SWidget>
	{
		return SNew(SButton)
			.ButtonStyle(&Brushes->TransparentButtonStyle)
			.OnClicked(OnClickedDelegate)
			[
				SAssignNew(OutBorder, SBorder)
				.BorderImage(Brushes->PillBrush.Get())
				.BorderBackgroundColor(DefaultBg)
				.Padding(FMargin(10.0f, 5.0f))
				[
					SAssignNew(OutText, STextBlock)
					.Font(FCoreStyle::GetDefaultFontStyle("Bold", 9))
					.ColorAndOpacity(PrimaryTextColor)
					.Text(Label)
				]
			];
	};

	auto MakeDetailMetricRow = [&](
		const FText& Label,
		TSharedPtr<STextBlock>& OutValueText,
		const FLinearColor& ValueColor,
		TSharedPtr<STextBlock>* OutLabelText = nullptr) -> TSharedRef<SWidget>
	{
		TSharedPtr<STextBlock> LocalLabel;
		TSharedRef<SWidget> RowWidget = SNew(SBorder)
			.BorderImage(Brushes->RowBrush.Get())
			.BorderBackgroundColor(RowBgEvenColor)
			.Padding(FMargin(12.0f, 5.0f))
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.FillWidth(1.0f)
				.VAlign(VAlign_Center)
				[
					SAssignNew(LocalLabel, STextBlock)
					.Font(FCoreStyle::GetDefaultFontStyle("Regular", 10))
					.ColorAndOpacity(MutedTextColor)
					.Text(Label)
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				[
					SAssignNew(OutValueText, STextBlock)
					.Font(FCoreStyle::GetDefaultFontStyle("Bold", 11))
					.ColorAndOpacity(ValueColor)
					.Text(FText::FromString(TEXT("0")))
				]
			];
		if (OutLabelText)
		{
			*OutLabelText = LocalLabel;
		}
		return RowWidget;
	};

	auto MakeCouponTrackCard = [&](
		const FText& TrackLabel,
		const FLinearColor& AccentColor,
		TSharedPtr<STextBlock>& OutPtsText,
		TSharedPtr<STextBlock>& OutMetaText,
		TSharedPtr<SProgressBar>& OutProgressBar) -> TSharedRef<SWidget>
	{
		return SNew(SBorder)
			.BorderImage(Brushes->PanelBrush.Get())
			.BorderBackgroundColor(PanelBgColor)
			.Padding(FMargin(12.0f, 8.0f))
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(FMargin(0.0f, 0.0f, 0.0f, 6.0f))
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.FillWidth(1.0f)
					.VAlign(VAlign_Center)
					[
						SNew(STextBlock)
						.Font(FCoreStyle::GetDefaultFontStyle("Bold", 8))
						.ColorAndOpacity(AccentColor)
						.Text(TrackLabel)
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					.Padding(FMargin(8.0f, 0.0f, 8.0f, 0.0f))
					[
						SAssignNew(OutPtsText, STextBlock)
						.Font(FCoreStyle::GetDefaultFontStyle("Bold", 10))
						.ColorAndOpacity(PrimaryTextColor)
						.Text(FText::FromString(TEXT("-- pts")))
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					[
						SAssignNew(OutMetaText, STextBlock)
						.Font(FCoreStyle::GetDefaultFontStyle("Regular", 9))
						.ColorAndOpacity(MutedTextColor)
						.Text(FText::FromString(TEXT("0.0%  •  Idle")))
					]
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				[
					SNew(SBox)
					.HeightOverride(7.0f)
					[
						SAssignNew(OutProgressBar, SProgressBar)
						.Style(&Brushes->ProgressBarStyle)
						.BarFillType(EProgressBarFillType::LeftToRight)
						.FillColorAndOpacity(AccentColor)
						.BorderPadding(FVector2D::ZeroVector)
						.Percent(TOptional<float>(0.0f))
					]
				]
			];
	};

	TSharedPtr<SBorder> ResetBtnBorder;
	TSharedPtr<STextBlock> ResetBtnText;
	TSharedPtr<SBorder> CloseBtnBorder;
	TSharedPtr<STextBlock> CloseBtnText;
	TSharedPtr<SBorder> ClearSearchBorder;
	TSharedPtr<STextBlock> ClearSearchText;

	return SNew(SOverlay)
		// Dimmed full-screen background
		+ SOverlay::Slot()
		[
			SNew(SBorder)
			.BorderImage(Brushes->WhiteBrush.Get())
			.BorderBackgroundColor(BackdropDimColor)
		]
		// Centered terminal card
		+ SOverlay::Slot()
		.HAlign(HAlign_Center)
		.VAlign(VAlign_Center)
		[
			SNew(SBox)
			.WidthOverride(1320.0f)
			.HeightOverride(780.0f)
			[
				SNew(SBorder)
				.BorderImage(Brushes->CardBrush.Get())
				.BorderBackgroundColor(CardBgColor)
				.Padding(0.0f)
				[
					SNew(SVerticalBox)
					// Top FICSIT accent bar
					+ SVerticalBox::Slot()
					.AutoHeight()
					[
						SNew(SBorder)
						.BorderImage(Brushes->WhiteBrush.Get())
						.BorderBackgroundColor(FicsitOrangeColor)
						.Padding(0.0f)
						[
							SNew(SBox)
							.HeightOverride(4.0f)
						]
					]
					// Header Bar
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(FMargin(20.0f, 14.0f, 20.0f, 12.0f))
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot()
						.FillWidth(1.0f)
						.VAlign(VAlign_Center)
						[
							SNew(SVerticalBox)
							+ SVerticalBox::Slot()
							.AutoHeight()
							[
								SNew(STextBlock)
								.Font(FCoreStyle::GetDefaultFontStyle("Bold", 9))
								.ColorAndOpacity(FicsitOrangeColor)
								.Text(NSLOCTEXT("SinkMonitor", "TerminalHeaderSub", "FICSIT INC. // AWESOME SINK TELEMETRY"))
							]
							+ SVerticalBox::Slot()
							.AutoHeight()
							.Padding(FMargin(0.0f, 2.0f, 0.0f, 0.0f))
							[
								SNew(STextBlock)
								.Font(FCoreStyle::GetDefaultFontStyle("Bold", 16))
								.ColorAndOpacity(PrimaryTextColor)
								.Text(NSLOCTEXT("SinkMonitor", "TerminalHeaderTitle", "AWESOME Sink Monitor Terminal"))
							]
						]
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.VAlign(VAlign_Center)
						.Padding(FMargin(0.0f, 0.0f, 16.0f, 0.0f))
						[
							SNew(SBorder)
							.BorderImage(Brushes->PanelBrush.Get())
							.BorderBackgroundColor(PanelBgColor)
							.Padding(FMargin(14.0f, 8.0f))
							[
								SAssignNew(HeaderSummaryText, STextBlock)
								.Font(FCoreStyle::GetDefaultFontStyle("Bold", 10))
								.ColorAndOpacity(ActiveMintColor)
								.Text(FText::FromString(TEXT("0 pts/min  •  0 Active Items  •  0 Sinks")))
							]
						]
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.VAlign(VAlign_Center)
						.Padding(FMargin(0.0f, 0.0f, 8.0f, 0.0f))
						[
							MakeToolbarButton(
								NSLOCTEXT("SinkMonitor", "ResetSessionBtn", "Reset Session"),
								ResetBtnBorder,
								ResetBtnText,
								FOnClicked::CreateUObject(this, &USinkMonitorInteractWidget::HandleResetSessionClicked),
								DangerBtnColor)
						]
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.VAlign(VAlign_Center)
						[
							MakeToolbarButton(
								NSLOCTEXT("SinkMonitor", "CloseBtn", "Close [ESC]"),
								CloseBtnBorder,
								CloseBtnText,
								FOnClicked::CreateUObject(this, &USinkMonitorInteractWidget::HandleCloseClicked),
								InactiveBtnColor)
						]
					]
					// Divider
					+ SVerticalBox::Slot()
					.AutoHeight()
					[
						SNew(SBorder)
						.BorderImage(Brushes->WhiteBrush.Get())
						.BorderBackgroundColor(DividerColor)
						.Padding(0.0f)
						[
							SNew(SBox)
							.HeightOverride(1.0f)
						]
					]
					// Coupon Status Strip
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(FMargin(20.0f, 10.0f, 20.0f, 10.0f))
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot()
						.FillWidth(1.0f)
						.VAlign(VAlign_Center)
						[
							MakeCouponTrackCard(
								NSLOCTEXT("SinkMonitor", "StandardCouponTitle", "STANDARD TRACK • NEXT COUPON"),
								FicsitOrangeColor,
								StandardCouponPtsText,
								StandardCouponMetaText,
								StandardCouponProgressBar)
						]
						+ SHorizontalBox::Slot()
						.FillWidth(1.0f)
						.VAlign(VAlign_Center)
						.Padding(FMargin(10.0f, 0.0f, 10.0f, 0.0f))
						[
							MakeCouponTrackCard(
								NSLOCTEXT("SinkMonitor", "DnaCouponTitle", "DNA TRACK • NEXT COUPON"),
								CyanAccentColor,
								DnaCouponPtsText,
								DnaCouponMetaText,
								DnaCouponProgressBar)
						]
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.VAlign(VAlign_Fill)
						[
							SNew(SBox)
							.MinDesiredWidth(132.0f)
							[
								SNew(SBorder)
								.BorderImage(Brushes->PanelBrush.Get())
								.BorderBackgroundColor(MakeTintBg(FicsitOrangeColor, 0.22f))
								.Padding(FMargin(14.0f, 6.0f))
								.HAlign(HAlign_Center)
								.VAlign(VAlign_Center)
								[
									SNew(SVerticalBox)
									+ SVerticalBox::Slot()
									.AutoHeight()
									.HAlign(HAlign_Center)
									[
										SNew(STextBlock)
										.Font(FCoreStyle::GetDefaultFontStyle("Bold", 8))
										.ColorAndOpacity(FicsitOrangeColor)
										.Text(NSLOCTEXT("SinkMonitor", "CouponsReadyTitle", "COUPONS READY"))
									]
									+ SVerticalBox::Slot()
									.AutoHeight()
									.HAlign(HAlign_Center)
									.Padding(FMargin(0.0f, 2.0f, 0.0f, 0.0f))
									[
										SAssignNew(CouponsReadyText, STextBlock)
										.Font(FCoreStyle::GetDefaultFontStyle("Bold", 14))
										.ColorAndOpacity(PrimaryTextColor)
										.Text(FText::FromString(TEXT("0")))
									]
								]
							]
						]
					]
					// Divider
					+ SVerticalBox::Slot()
					.AutoHeight()
					[
						SNew(SBorder)
						.BorderImage(Brushes->WhiteBrush.Get())
						.BorderBackgroundColor(DividerColor)
						.Padding(0.0f)
						[
							SNew(SBox)
							.HeightOverride(1.0f)
						]
					]
					// Filter & Sort Toolbar
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(FMargin(20.0f, 10.0f, 20.0f, 10.0f))
					[
						SNew(SVerticalBox)
						+ SVerticalBox::Slot()
						.AutoHeight()
						[
							SNew(SHorizontalBox)
							// Search Box
							+ SHorizontalBox::Slot()
							.FillWidth(1.0f)
							.VAlign(VAlign_Center)
							.Padding(FMargin(0.0f, 0.0f, 8.0f, 0.0f))
							[
								SNew(SBorder)
								.BorderImage(Brushes->PanelBrush.Get())
								.BorderBackgroundColor(PanelBgColor)
								.Padding(FMargin(8.0f, 4.0f))
								[
									SAssignNew(SearchTextBox, SEditableTextBox)
									.HintText(NSLOCTEXT("SinkMonitor", "SearchHint", "Search sinkable items..."))
									.OnTextChanged(FOnTextChanged::CreateUObject(this, &USinkMonitorInteractWidget::HandleSearchTextChanged))
								]
							]
							+ SHorizontalBox::Slot()
							.AutoWidth()
							.VAlign(VAlign_Center)
							.Padding(FMargin(0.0f, 0.0f, 14.0f, 0.0f))
							[
								MakeToolbarButton(
									NSLOCTEXT("SinkMonitor", "ClearSearchBtn", "Clear"),
									ClearSearchBorder,
									ClearSearchText,
									FOnClicked::CreateUObject(this, &USinkMonitorInteractWidget::HandleClearSearchClicked))
							]
							// Active Only Toggle
							+ SHorizontalBox::Slot()
							.AutoWidth()
							.VAlign(VAlign_Center)
							.Padding(FMargin(0.0f, 0.0f, 14.0f, 0.0f))
							[
								SNew(SBorder)
								.BorderImage(Brushes->PanelBrush.Get())
								.BorderBackgroundColor(PanelBgColor)
								.Padding(FMargin(10.0f, 5.0f))
								[
									SAssignNew(ActiveOnlyCheckBox, SCheckBox)
									.OnCheckStateChanged(FOnCheckStateChanged::CreateUObject(this, &USinkMonitorInteractWidget::HandleActiveOnlyChanged))
									[
										SNew(STextBlock)
										.Font(FCoreStyle::GetDefaultFontStyle("Bold", 9))
										.ColorAndOpacity(PrimaryTextColor)
										.Text(NSLOCTEXT("SinkMonitor", "ActiveOnlyLabel", "Active Only (> 0/min)"))
									]
								]
							]
							// Track Filter Buttons
							+ SHorizontalBox::Slot()
							.AutoWidth()
							.VAlign(VAlign_Center)
							.Padding(FMargin(0.0f, 0.0f, 4.0f, 0.0f))
							[
								MakeToolbarButton(
									NSLOCTEXT("SinkMonitor", "TrackAll", "All Tracks"),
									TrackBtnBorders[0],
									TrackBtnTexts[0],
									FOnClicked::CreateUObject(this, &USinkMonitorInteractWidget::HandleSetTrackFilter, ESinkMonitorTrackFilter::All))
							]
							+ SHorizontalBox::Slot()
							.AutoWidth()
							.VAlign(VAlign_Center)
							.Padding(FMargin(0.0f, 0.0f, 4.0f, 0.0f))
							[
								MakeToolbarButton(
									NSLOCTEXT("SinkMonitor", "TrackDefault", "Standard"),
									TrackBtnBorders[1],
									TrackBtnTexts[1],
									FOnClicked::CreateUObject(this, &USinkMonitorInteractWidget::HandleSetTrackFilter, ESinkMonitorTrackFilter::DefaultOnly))
							]
							+ SHorizontalBox::Slot()
							.AutoWidth()
							.VAlign(VAlign_Center)
							[
								MakeToolbarButton(
									NSLOCTEXT("SinkMonitor", "TrackDna", "DNA"),
									TrackBtnBorders[2],
									TrackBtnTexts[2],
									FOnClicked::CreateUObject(this, &USinkMonitorInteractWidget::HandleSetTrackFilter, ESinkMonitorTrackFilter::ExplorationOnly))
							]
						]
						// Sort Row
						+ SVerticalBox::Slot()
						.AutoHeight()
						.Padding(FMargin(0.0f, 8.0f, 0.0f, 0.0f))
						[
							SNew(SHorizontalBox)
							+ SHorizontalBox::Slot()
							.AutoWidth()
							.VAlign(VAlign_Center)
							.Padding(FMargin(0.0f, 0.0f, 8.0f, 0.0f))
							[
								SNew(STextBlock)
								.Font(FCoreStyle::GetDefaultFontStyle("Bold", 9))
								.ColorAndOpacity(MutedTextColor)
								.Text(NSLOCTEXT("SinkMonitor", "SortByLabel", "SORT BY:"))
							]
							+ SHorizontalBox::Slot()
							.AutoWidth()
							.Padding(FMargin(0.0f, 0.0f, 4.0f, 0.0f))
							[
								MakeToolbarButton(
									NSLOCTEXT("SinkMonitor", "SortRate", "Sink Rate"),
									SortBtnBorders[0],
									SortBtnTexts[0],
									FOnClicked::CreateUObject(this, &USinkMonitorInteractWidget::HandleSetSortMode, ESinkMonitorSortMode::RateDesc))
							]
							+ SHorizontalBox::Slot()
							.AutoWidth()
							.Padding(FMargin(0.0f, 0.0f, 4.0f, 0.0f))
							[
								MakeToolbarButton(
									NSLOCTEXT("SinkMonitor", "SortPtsMin", "Points/m"),
									SortBtnBorders[1],
									SortBtnTexts[1],
									FOnClicked::CreateUObject(this, &USinkMonitorInteractWidget::HandleSetSortMode, ESinkMonitorSortMode::PointsPerMinDesc))
							]
							+ SHorizontalBox::Slot()
							.AutoWidth()
							.Padding(FMargin(0.0f, 0.0f, 4.0f, 0.0f))
							[
								MakeToolbarButton(
									NSLOCTEXT("SinkMonitor", "SortValue", "Pts/ea"),
									SortBtnBorders[2],
									SortBtnTexts[2],
									FOnClicked::CreateUObject(this, &USinkMonitorInteractWidget::HandleSetSortMode, ESinkMonitorSortMode::PointValueDesc))
							]
							+ SHorizontalBox::Slot()
							.AutoWidth()
							.Padding(FMargin(0.0f, 0.0f, 4.0f, 0.0f))
							[
								MakeToolbarButton(
									NSLOCTEXT("SinkMonitor", "SortName", "Name"),
									SortBtnBorders[3],
									SortBtnTexts[3],
									FOnClicked::CreateUObject(this, &USinkMonitorInteractWidget::HandleSetSortMode, ESinkMonitorSortMode::NameAsc))
							]
							+ SHorizontalBox::Slot()
							.AutoWidth()
							.Padding(FMargin(0.0f, 0.0f, 4.0f, 0.0f))
							[
								MakeToolbarButton(
									NSLOCTEXT("SinkMonitor", "SortTotal", "Lifetime"),
									SortBtnBorders[4],
									SortBtnTexts[4],
									FOnClicked::CreateUObject(this, &USinkMonitorInteractWidget::HandleSetSortMode, ESinkMonitorSortMode::TotalSunkDesc))
							]
							+ SHorizontalBox::Slot()
							.AutoWidth()
							.Padding(FMargin(0.0f, 0.0f, 12.0f, 0.0f))
							[
								MakeToolbarButton(
									NSLOCTEXT("SinkMonitor", "SortDepotRate", "Depot Rate"),
									SortBtnBorders[5],
									SortBtnTexts[5],
									FOnClicked::CreateUObject(this, &USinkMonitorInteractWidget::HandleSetSortMode, ESinkMonitorSortMode::DepotRateDesc))
							]
							+ SHorizontalBox::Slot()
							.AutoWidth()
							.VAlign(VAlign_Center)
							.Padding(FMargin(0.0f, 0.0f, 6.0f, 0.0f))
							[
								SNew(STextBlock)
								.Font(FCoreStyle::GetDefaultFontStyle("Bold", 9))
								.ColorAndOpacity(MutedTextColor)
								.Text(NSLOCTEXT("SinkMonitor", "AvgWindowLabel", "AVG:"))
							]
							+ SHorizontalBox::Slot()
							.AutoWidth()
							.Padding(FMargin(0.0f, 0.0f, 4.0f, 0.0f))
							[
								MakeToolbarButton(
									NSLOCTEXT("SinkMonitor", "AvgWindow1m", "1m"),
									AvgWindowBtnBorders[0],
									AvgWindowBtnTexts[0],
									FOnClicked::CreateUObject(this, &USinkMonitorInteractWidget::HandleSetAvgWindow, ESinkMonitorAvgWindow::OneMinute))
							]
							+ SHorizontalBox::Slot()
							.AutoWidth()
							.Padding(FMargin(0.0f, 0.0f, 4.0f, 0.0f))
							[
								MakeToolbarButton(
									NSLOCTEXT("SinkMonitor", "AvgWindow5m", "5m"),
									AvgWindowBtnBorders[1],
									AvgWindowBtnTexts[1],
									FOnClicked::CreateUObject(this, &USinkMonitorInteractWidget::HandleSetAvgWindow, ESinkMonitorAvgWindow::FiveMinutes))
							]
							+ SHorizontalBox::Slot()
							.AutoWidth()
							.Padding(FMargin(0.0f, 0.0f, 12.0f, 0.0f))
							[
								MakeToolbarButton(
									NSLOCTEXT("SinkMonitor", "AvgWindow10m", "10m"),
									AvgWindowBtnBorders[2],
									AvgWindowBtnTexts[2],
									FOnClicked::CreateUObject(this, &USinkMonitorInteractWidget::HandleSetAvgWindow, ESinkMonitorAvgWindow::TenMinutes))
							]
							+ SHorizontalBox::Slot()
							.FillWidth(1.0f)
							.HAlign(HAlign_Right)
							.VAlign(VAlign_Center)
							[
								SAssignNew(ItemCountStatusText, STextBlock)
								.Font(FCoreStyle::GetDefaultFontStyle("Regular", 9))
								.ColorAndOpacity(MutedTextColor)
								.Text(FText::FromString(TEXT("Showing 0 / 0 items")))
							]
						]
					]
					// Main Split Body
					+ SVerticalBox::Slot()
					.FillHeight(1.0f)
					.Padding(FMargin(20.0f, 0.0f, 20.0f, 18.0f))
					[
						SNew(SHorizontalBox)
						// Left Pane: Scrollable Item List
						+ SHorizontalBox::Slot()
						.FillWidth(0.64f)
						.Padding(FMargin(0.0f, 0.0f, 12.0f, 0.0f))
						[
							SNew(SBorder)
							.BorderImage(Brushes->PanelBrush.Get())
							.BorderBackgroundColor(PanelBgColor)
							.Padding(FMargin(8.0f, 8.0f))
							[
								SNew(SVerticalBox)
								// Column Headers
								+ SVerticalBox::Slot()
								.AutoHeight()
								.Padding(FMargin(8.0f, 2.0f, 14.0f, 6.0f))
								[
									SNew(SHorizontalBox)
									+ SHorizontalBox::Slot()
									.FillWidth(1.0f)
									[
										SNew(STextBlock)
										.Font(FCoreStyle::GetDefaultFontStyle("Bold", 8))
										.ColorAndOpacity(MutedTextColor)
										.Text(NSLOCTEXT("SinkMonitor", "ColItem", "ITEM"))
									]
									+ SHorizontalBox::Slot()
									.AutoWidth()
									.Padding(FMargin(6.0f, 0.0f))
									[
										SNew(SBox)
										.WidthOverride(68.0f)
										.HAlign(HAlign_Right)
										[
											SNew(STextBlock)
											.Font(FCoreStyle::GetDefaultFontStyle("Bold", 8))
											.ColorAndOpacity(MutedTextColor)
											.Text(NSLOCTEXT("SinkMonitor", "ColValue", "PTS / EA"))
										]
									]
									+ SHorizontalBox::Slot()
									.AutoWidth()
									.Padding(FMargin(6.0f, 0.0f))
									[
										SNew(SBox)
										.WidthOverride(136.0f)
										.HAlign(HAlign_Right)
										[
											SAssignNew(RateColumnHeaderText, STextBlock)
											.Font(FCoreStyle::GetDefaultFontStyle("Bold", 8))
											.ColorAndOpacity(MutedTextColor)
											.Text(NSLOCTEXT("SinkMonitor", "ColRate", "SINK / MAX (5m)"))
										]
									]
									+ SHorizontalBox::Slot()
									.AutoWidth()
									.Padding(FMargin(6.0f, 0.0f))
									[
										SNew(SBox)
										.WidthOverride(96.0f)
										.HAlign(HAlign_Right)
										[
											SAssignNew(DepotColumnHeaderText, STextBlock)
											.Font(FCoreStyle::GetDefaultFontStyle("Bold", 8))
											.ColorAndOpacity(MutedTextColor)
											.Text(NSLOCTEXT("SinkMonitor", "ColDepotRate", "DEPOT (5m)"))
										]
									]
									+ SHorizontalBox::Slot()
									.AutoWidth()
									[
										SNew(SBox)
										.WidthOverride(108.0f)
										.HAlign(HAlign_Right)
										[
											SNew(STextBlock)
											.Font(FCoreStyle::GetDefaultFontStyle("Bold", 8))
											.ColorAndOpacity(MutedTextColor)
											.Text(NSLOCTEXT("SinkMonitor", "ColPtsMin", "PTS / MIN"))
										]
									]
								]
								+ SVerticalBox::Slot()
								.FillHeight(1.0f)
								[
									SAssignNew(ItemListScrollBox, SScrollBox)
								]
							]
						]
						// Right Pane: Detail Inspector
						+ SHorizontalBox::Slot()
						.FillWidth(0.36f)
						[
							SNew(SBorder)
							.BorderImage(Brushes->PanelBrush.Get())
							.BorderBackgroundColor(PanelBgColor)
							.Padding(FMargin(16.0f, 14.0f))
							[
								SNew(SVerticalBox)
								// Selected Item Header
								+ SVerticalBox::Slot()
								.AutoHeight()
								[
									SNew(SHorizontalBox)
									+ SHorizontalBox::Slot()
									.AutoWidth()
									.VAlign(VAlign_Center)
									.Padding(FMargin(0.0f, 0.0f, 14.0f, 0.0f))
									[
										SNew(SBorder)
										.BorderImage(Brushes->RowBrush.Get())
										.BorderBackgroundColor(RowBgEvenColor)
										.Padding(FMargin(6.0f))
										[
											SNew(SBox)
											.WidthOverride(68.0f)
											.HeightOverride(68.0f)
											[
												SAssignNew(DetailIconImage, SImage)
												.Image(DetailIconBrush.Get())
											]
										]
									]
									+ SHorizontalBox::Slot()
									.FillWidth(1.0f)
									.VAlign(VAlign_Center)
									[
										SNew(SVerticalBox)
										+ SVerticalBox::Slot()
										.AutoHeight()
										[
											SAssignNew(DetailItemNameText, STextBlock)
											.Font(FCoreStyle::GetDefaultFontStyle("Bold", 14))
											.ColorAndOpacity(PrimaryTextColor)
											.AutoWrapText(true)
											.Text(NSLOCTEXT("SinkMonitor", "SelectItemPrompt", "Select a sinkable item"))
										]
										+ SVerticalBox::Slot()
										.AutoHeight()
										.Padding(FMargin(0.0f, 6.0f, 0.0f, 0.0f))
										[
											SNew(SHorizontalBox)
											+ SHorizontalBox::Slot()
											.AutoWidth()
											.Padding(FMargin(0.0f, 0.0f, 8.0f, 0.0f))
											[
												SAssignNew(DetailTrackBadgeBorder, SBorder)
												.BorderImage(Brushes->PillBrush.Get())
												.BorderBackgroundColor(MakeTintBg(FicsitOrangeColor))
												.Padding(FMargin(8.0f, 3.0f))
												[
													SAssignNew(DetailTrackBadgeText, STextBlock)
													.Font(FCoreStyle::GetDefaultFontStyle("Bold", 8))
													.ColorAndOpacity(FicsitOrangeColor)
													.Text(FText::FromString(TEXT("STANDARD TRACK")))
												]
											]
											+ SHorizontalBox::Slot()
											.AutoWidth()
											[
												MakeToolbarButton(
													NSLOCTEXT("SinkMonitor", "PinToggleBtn", "Pin Item"),
													PinButtonBorder,
													PinButtonText,
													FOnClicked::CreateUObject(this, &USinkMonitorInteractWidget::HandlePinSelectedClicked),
													InactiveBtnColor)
											]
										]
									]
								]
								// Metrics Grid
								+ SVerticalBox::Slot()
								.AutoHeight()
								.Padding(FMargin(0.0f, 10.0f, 0.0f, 3.0f))
								[
									MakeDetailMetricRow(NSLOCTEXT("SinkMonitor", "MetricPointVal", "Point Value"), DetailPointValueText, PrimaryTextColor)
								]
								+ SVerticalBox::Slot()
								.AutoHeight()
								.Padding(FMargin(0.0f, 0.0f, 0.0f, 3.0f))
								[
									MakeDetailMetricRow(
										NSLOCTEXT("SinkMonitor", "MetricRateMin", "Sinking Rate (5m avg)"),
										DetailRatePerMinText,
										ActiveMintColor,
										&DetailRateLabelText)
								]
								+ SVerticalBox::Slot()
								.AutoHeight()
								.Padding(FMargin(0.0f, 0.0f, 0.0f, 3.0f))
								[
									MakeDetailMetricRow(
										NSLOCTEXT("SinkMonitor", "MetricPtsMin", "Points Contributed (5m avg)"),
										DetailPointsPerMinText,
										FicsitOrangeColor,
										&DetailPointsLabelText)
								]
								+ SVerticalBox::Slot()
								.AutoHeight()
								.Padding(FMargin(0.0f, 0.0f, 0.0f, 3.0f))
								[
									MakeDetailMetricRow(
										NSLOCTEXT("SinkMonitor", "MetricDepotRate", "Depot Upload (5m avg)"),
										DetailDepotRateText,
										DepotVioletColor,
										&DetailDepotRateLabelText)
								]
								+ SVerticalBox::Slot()
								.AutoHeight()
								.Padding(FMargin(0.0f, 0.0f, 0.0f, 3.0f))
								[
									MakeDetailMetricRow(
										NSLOCTEXT("SinkMonitor", "MetricDepotStorage", "Depot Storage"),
										DetailDepotStorageText,
										CyanAccentColor)
								]
								+ SVerticalBox::Slot()
								.AutoHeight()
								.Padding(FMargin(0.0f, 0.0f, 0.0f, 3.0f))
								[
									MakeDetailMetricRow(NSLOCTEXT("SinkMonitor", "MetricSessionTotal", "Session Total Sunk"), DetailSessionTotalText, PrimaryTextColor)
								]
								+ SVerticalBox::Slot()
								.AutoHeight()
								.Padding(FMargin(0.0f, 0.0f, 0.0f, 10.0f))
								[
									MakeDetailMetricRow(NSLOCTEXT("SinkMonitor", "MetricLifetimeTotal", "Lifetime Total Sunk"), DetailLifetimeTotalText, CyanAccentColor)
								]
								// Active Sinks Header
								+ SVerticalBox::Slot()
								.AutoHeight()
								.Padding(FMargin(2.0f, 0.0f, 2.0f, 6.0f))
								[
									SAssignNew(DetailActiveSinksHeaderText, STextBlock)
									.Font(FCoreStyle::GetDefaultFontStyle("Bold", 9))
									.ColorAndOpacity(FicsitOrangeColor)
									.Text(FText::FromString(TEXT("ACTIVE AWESOME SINKS (0)")))
								]
								// Active Sinks Scroll Box
								+ SVerticalBox::Slot()
								.FillHeight(1.0f)
								[
									SNew(SBorder)
									.BorderImage(Brushes->RowBrush.Get())
									.BorderBackgroundColor(RowBgEvenColor)
									.Padding(FMargin(8.0f, 6.0f))
									[
										SAssignNew(ActiveSinksScrollBox, SScrollBox)
									]
								]
							]
						]
					]
				]
			]
		];
#endif // UE_SERVER
}

void USinkMonitorInteractWidget::NativeConstruct()
{
	Super::NativeConstruct();

#if !UE_SERVER
	if (IsRunningDedicatedServer())
	{
		return;
	}

	if (ASinkMonitorSubsystem* Sub = ResolveSubsystem())
	{
		Sub->OnSinkStatsUpdated.AddUniqueDynamic(this, &USinkMonitorInteractWidget::HandleSubsystemStatsUpdated);
		Sub->RequestStatsSync();
	}

	AvgWindow = GLastSelectedAvgWindow;
	UpdateFilterAndSortVisuals();
	RefreshData();

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().SetTimer(
			RefreshTimerHandle,
			this,
			&USinkMonitorInteractWidget::RefreshData,
			1.0f,
			true);
	}
#endif
}

void USinkMonitorInteractWidget::NativeDestruct()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(RefreshTimerHandle);
	}

#if !UE_SERVER
	if (ASinkMonitorSubsystem* Sub = BoundSubsystem.Get())
	{
		Sub->OnSinkStatsUpdated.RemoveDynamic(this, &USinkMonitorInteractWidget::HandleSubsystemStatsUpdated);
	}
#endif
	BoundSubsystem.Reset();

	Super::NativeDestruct();
}

FReply USinkMonitorInteractWidget::NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	if (InKeyEvent.GetKey() == EKeys::Escape)
	{
		OnEscapePressed();
		return FReply::Handled();
	}
	return Super::NativeOnKeyDown(InGeometry, InKeyEvent);
}

#if !UE_SERVER
ASinkMonitorSubsystem* USinkMonitorInteractWidget::ResolveSubsystem()
{
	if (ASinkMonitorSubsystem* Existing = BoundSubsystem.Get())
	{
		return Existing;
	}
	if (UWorld* World = GetWorld())
	{
		ASinkMonitorSubsystem* Sub = ASinkMonitorSubsystem::Get(World);
		BoundSubsystem = Sub;
		return Sub;
	}
	return nullptr;
}

void USinkMonitorInteractWidget::HandleSubsystemStatsUpdated()
{
	RefreshData();
}

void USinkMonitorInteractWidget::HandleSearchTextChanged(const FText& NewText)
{
	CurrentSearchQuery = NewText.ToString().TrimStartAndEnd();
	RefreshData();
}

void USinkMonitorInteractWidget::HandleActiveOnlyChanged(ECheckBoxState NewState)
{
	bShowActiveOnly = (NewState == ECheckBoxState::Checked);
	RefreshData();
}

FReply USinkMonitorInteractWidget::HandleClearSearchClicked()
{
	CurrentSearchQuery.Empty();
	if (SearchTextBox.IsValid())
	{
		SearchTextBox->SetText(FText::GetEmpty());
	}
	RefreshData();
	return FReply::Handled();
}

FReply USinkMonitorInteractWidget::HandleSetTrackFilter(ESinkMonitorTrackFilter NewFilter)
{
	TrackFilter = NewFilter;
	UpdateFilterAndSortVisuals();
	RefreshData();
	return FReply::Handled();
}

FReply USinkMonitorInteractWidget::HandleSetSortMode(ESinkMonitorSortMode NewMode)
{
	SortMode = NewMode;
	UpdateFilterAndSortVisuals();
	RefreshData();
	return FReply::Handled();
}

FReply USinkMonitorInteractWidget::HandleSetAvgWindow(ESinkMonitorAvgWindow NewWindow)
{
	AvgWindow = NewWindow;
	GLastSelectedAvgWindow = NewWindow;
	UpdateFilterAndSortVisuals();
	RefreshData();
	return FReply::Handled();
}

FReply USinkMonitorInteractWidget::HandleRowClicked(TSubclassOf<UFGItemDescriptor> ClickedItemClass)
{
	SelectedItemClass = ClickedItemClass;
	RefreshData();
	return FReply::Handled();
}

FReply USinkMonitorInteractWidget::HandlePinSelectedClicked()
{
	if (SelectedItemClass)
	{
		if (ASinkMonitorSubsystem* Sub = ResolveSubsystem())
		{
			Sub->TogglePinItem(SelectedItemClass);
			RefreshData();
		}
	}
	return FReply::Handled();
}

FReply USinkMonitorInteractWidget::HandleResetSessionClicked()
{
	if (ASinkMonitorSubsystem* Sub = ResolveSubsystem())
	{
		Sub->RequestResetSessionStats();
		RefreshData();
	}
	return FReply::Handled();
}

FReply USinkMonitorInteractWidget::HandleCloseClicked()
{
	OnEscapePressed();
	return FReply::Handled();
}

void USinkMonitorInteractWidget::UpdateFilterAndSortVisuals()
{
	for (int32 i = 0; i < 3; ++i)
	{
		const bool bActive = static_cast<int32>(TrackFilter) == i;
		if (TrackBtnBorders[i].IsValid())
		{
			TrackBtnBorders[i]->SetBorderBackgroundColor(bActive ? ActiveBtnColor : InactiveBtnColor);
		}
	}
	for (int32 i = 0; i < 6; ++i)
	{
		const bool bActive = static_cast<int32>(SortMode) == i;
		if (SortBtnBorders[i].IsValid())
		{
			SortBtnBorders[i]->SetBorderBackgroundColor(bActive ? ActiveBtnColor : InactiveBtnColor);
		}
	}
	for (int32 i = 0; i < 3; ++i)
	{
		const bool bActive = static_cast<int32>(AvgWindow) == i;
		if (AvgWindowBtnBorders[i].IsValid())
		{
			AvgWindowBtnBorders[i]->SetBorderBackgroundColor(bActive ? ActiveBtnColor : InactiveBtnColor);
		}
	}

	const TCHAR* WindowLabel = GetWindowShortLabel(AvgWindow);
	if (RateColumnHeaderText.IsValid())
	{
		RateColumnHeaderText->SetText(FText::FromString(FString::Printf(
			TEXT("SINK / MAX (%s)"),
			WindowLabel)));
	}
	if (DepotColumnHeaderText.IsValid())
	{
		DepotColumnHeaderText->SetText(FText::FromString(FString::Printf(
			TEXT("DEPOT (%s)"),
			WindowLabel)));
	}
	if (DetailRateLabelText.IsValid())
	{
		DetailRateLabelText->SetText(FText::FromString(FString::Printf(
			TEXT("Sinking Rate (%s avg)"),
			WindowLabel)));
	}
	if (DetailPointsLabelText.IsValid())
	{
		DetailPointsLabelText->SetText(FText::FromString(FString::Printf(
			TEXT("Points Contributed (%s avg)"),
			WindowLabel)));
	}
	if (DetailDepotRateLabelText.IsValid())
	{
		DetailDepotRateLabelText->SetText(FText::FromString(FString::Printf(
			TEXT("Depot Upload (%s avg)"),
			WindowLabel)));
	}
}

void USinkMonitorInteractWidget::RefreshData()
{
	ASinkMonitorSubsystem* Sub = ResolveSubsystem();
	if (!Sub)
	{
		return;
	}

	const TArray<FSinkableItemEntry> AllItems = Sub->GetAllSinkableItems();

	float TotalPtsPerMin = 0.0f;
	int32 ActiveItemCount = 0;
	int32 TotalActiveSinks = 0;
	Sub->GetGlobalSummaryForWindow(AvgWindow, TotalPtsPerMin, ActiveItemCount, TotalActiveSinks);

	float DisplayTotalPtsPerMin = 0.0f;
	float StandardPtsPerMin = 0.0f;
	float DnaPtsPerMin = 0.0f;
	for (const FSinkableItemEntry& Entry : AllItems)
	{
		const float RawItemRate = Entry.GetItemsPerMin(AvgWindow);
		if (RawItemRate > 0.0f)
		{
			DisplayTotalPtsPerMin += GetDisplayRatePerMin(RawItemRate) * static_cast<float>(Entry.PointValue);
			const float ItemPts = Entry.GetPointsPerMin(AvgWindow);
			if (Entry.SinkTrack == EResourceSinkTrack::RST_Exploration)
			{
				DnaPtsPerMin += ItemPts;
			}
			else
			{
				StandardPtsPerMin += ItemPts;
			}
		}
	}

	AFGResourceSinkSubsystem* SinkSub = GetWorld() ? AFGResourceSinkSubsystem::Get(GetWorld()) : nullptr;
	UpdateCouponTrackWidgets(
		SinkSub,
		EResourceSinkTrack::RST_Default,
		StandardPtsPerMin,
		StandardCouponPtsText,
		StandardCouponMetaText,
		StandardCouponProgressBar);
	UpdateCouponTrackWidgets(
		SinkSub,
		EResourceSinkTrack::RST_Exploration,
		DnaPtsPerMin,
		DnaCouponPtsText,
		DnaCouponMetaText,
		DnaCouponProgressBar);
	if (CouponsReadyText.IsValid())
	{
		CouponsReadyText->SetText(SinkSub
			? FText::FromString(FormatIntWithCommas(SinkSub->GetNumCoupons()))
			: FText::FromString(TEXT("0")));
	}

	if (HeaderSummaryText.IsValid())
	{
		HeaderSummaryText->SetText(FText::FromString(FString::Printf(
			TEXT("%s  •  %d Active %s  •  %d Active %s"),
			*FormatPointsPerMin(DisplayTotalPtsPerMin),
			ActiveItemCount,
			ActiveItemCount == 1 ? TEXT("Item") : TEXT("Items"),
			TotalActiveSinks,
			TotalActiveSinks == 1 ? TEXT("Sink") : TEXT("Sinks"))));
	}

	TArray<FSinkableItemEntry> Filtered;
	Filtered.Reserve(AllItems.Num());
	int32 VisibleCatalogCount = 0;
	for (const FSinkableItemEntry& Entry : AllItems)
	{
		const float RawSinkRate = Entry.GetItemsPerMin(AvgWindow);
		const float RawDepotRate = Entry.GetDepotItemsPerMin(AvgWindow);
		const bool bSinkable = Entry.PointValue > 0;

		if (!bSinkable)
		{
			if (RawDepotRate <= 0.0f)
			{
				continue;
			}
			++VisibleCatalogCount;
			if (TrackFilter != ESinkMonitorTrackFilter::All)
			{
				continue;
			}
		}
		else
		{
			++VisibleCatalogCount;
			if (TrackFilter == ESinkMonitorTrackFilter::DefaultOnly && Entry.SinkTrack != EResourceSinkTrack::RST_Default)
			{
				continue;
			}
			if (TrackFilter == ESinkMonitorTrackFilter::ExplorationOnly && Entry.SinkTrack != EResourceSinkTrack::RST_Exploration)
			{
				continue;
			}
		}

		if (bShowActiveOnly && RawSinkRate <= 0.0f && RawDepotRate <= 0.0f)
		{
			continue;
		}
		if (!CurrentSearchQuery.IsEmpty() && !Entry.DisplayName.ToString().Contains(CurrentSearchQuery, ESearchCase::IgnoreCase))
		{
			continue;
		}
		Filtered.Add(Entry);
	}

	Filtered.Sort([this](const FSinkableItemEntry& A, const FSinkableItemEntry& B)
	{
		if (A.bIsPinned != B.bIsPinned)
		{
			return A.bIsPinned;
		}

		switch (SortMode)
		{
		case ESinkMonitorSortMode::RateDesc:
		{
			const float RateA = GetDisplayRatePerMin(A.GetItemsPerMin(AvgWindow));
			const float RateB = GetDisplayRatePerMin(B.GetItemsPerMin(AvgWindow));
			if (!FMath::IsNearlyEqual(RateA, RateB, 0.05f))
			{
				return RateA > RateB;
			}
			break;
		}
		case ESinkMonitorSortMode::PointsPerMinDesc:
		{
			const float PtsA = GetDisplayRatePerMin(A.GetItemsPerMin(AvgWindow)) * static_cast<float>(A.PointValue);
			const float PtsB = GetDisplayRatePerMin(B.GetItemsPerMin(AvgWindow)) * static_cast<float>(B.PointValue);
			if (!FMath::IsNearlyEqual(PtsA, PtsB, 0.5f))
			{
				return PtsA > PtsB;
			}
			break;
		}
		case ESinkMonitorSortMode::PointValueDesc:
			if (A.PointValue != B.PointValue)
			{
				return A.PointValue > B.PointValue;
			}
			break;
		case ESinkMonitorSortMode::TotalSunkDesc:
			if (A.LifetimeTotalSunk != B.LifetimeTotalSunk)
			{
				return A.LifetimeTotalSunk > B.LifetimeTotalSunk;
			}
			break;
		case ESinkMonitorSortMode::DepotRateDesc:
		{
			const float DepotA = GetDisplayRatePerMin(A.GetDepotItemsPerMin(AvgWindow));
			const float DepotB = GetDisplayRatePerMin(B.GetDepotItemsPerMin(AvgWindow));
			if (!FMath::IsNearlyEqual(DepotA, DepotB, 0.05f))
			{
				return DepotA > DepotB;
			}
			break;
		}
		case ESinkMonitorSortMode::NameAsc:
		default:
			break;
		}
		return A.DisplayName.ToString() < B.DisplayName.ToString();
	});

	if (ItemCountStatusText.IsValid())
	{
		const int32 ElapsedSec = Sub->GetSessionElapsedSeconds();
		const int32 TargetSec = GetWindowSeconds(AvgWindow);
		const TCHAR* WindowLabel = GetWindowShortLabel(AvgWindow);
		if (ElapsedSec < TargetSec)
		{
			ItemCountStatusText->SetText(FText::FromString(FString::Printf(
				TEXT("%s avg (%s/%s)  •  %d / %d items"),
				WindowLabel,
				*FormatElapsedCompact(ElapsedSec),
				WindowLabel,
				Filtered.Num(),
				VisibleCatalogCount)));
		}
		else
		{
			ItemCountStatusText->SetText(FText::FromString(FString::Printf(
				TEXT("%s avg  •  %d / %d items"),
				WindowLabel,
				Filtered.Num(),
				VisibleCatalogCount)));
		}
	}

	// Auto-select first item if current selection is missing/hidden or unset.
	const bool bSelectionPresent = SelectedItemClass != nullptr && AllItems.ContainsByPredicate(
		[this](const FSinkableItemEntry& Entry)
		{
			return Entry.ItemClass == SelectedItemClass
				&& (Entry.PointValue > 0 || Entry.GetDepotItemsPerMin(AvgWindow) > 0.0f);
		});
	if (!bSelectionPresent && !Filtered.IsEmpty())
	{
		SelectedItemClass = Filtered[0].ItemClass;
	}

	RebuildOrUpdateRows(Filtered);
	UpdateDetailPanel(AllItems);
}

bool USinkMonitorInteractWidget::DoesRowOrderMatch(const TArray<FSinkableItemEntry>& FilteredItems) const
{
	if (RowWidgets.Num() != FilteredItems.Num())
	{
		return false;
	}
	for (int32 i = 0; i < FilteredItems.Num(); ++i)
	{
		if (RowWidgets[i].ItemClass != FilteredItems[i].ItemClass)
		{
			return false;
		}
	}
	return true;
}

void USinkMonitorInteractWidget::UpdateRowVisuals(
	FItemRowWidgets& Row,
	const FSinkableItemEntry& Entry,
	bool bSelected,
	AFGCentralStorageSubsystem* CentralSub)
{
	const bool bSinkable = Entry.PointValue > 0;
	const float RawRatePerMin = Entry.GetItemsPerMin(AvgWindow);
	const float DisplayRatePerMin = GetDisplayRatePerMin(RawRatePerMin);
	const float MaxSinkRate = Entry.GetMaxSinkItemsPerMin(AvgWindow);
	const float DisplayPointsPerMin = DisplayRatePerMin * static_cast<float>(Entry.PointValue);
	const bool bSinkActive = bSinkable && RawRatePerMin > 0.0f;

	const float RawDepotRate = Entry.GetDepotItemsPerMin(AvgWindow);
	const float DisplayDepotRate = GetDisplayRatePerMin(RawDepotRate);
	const bool bDepotActive = RawDepotRate > 0.0f;
	const bool bAnyActive = bSinkActive || bDepotActive;

	const FLinearColor BaseRowColor = (Row.RowIndex % 2 == 0) ? RowBgEvenColor : RowBgOddColor;

	if (Row.RowBorder.IsValid())
	{
		Row.RowBorder->SetBorderBackgroundColor(bSelected ? RowSelectedBgColor : BaseRowColor);
	}
	if (Row.PinText.IsValid())
	{
		Row.PinText->SetText(FText::FromString(Entry.bIsPinned ? TEXT("*") : TEXT("")));
		Row.PinText->SetColorAndOpacity(Entry.bIsPinned ? FicsitOrangeColor : MutedTextColor);
	}
	if (Row.NameText.IsValid())
	{
		Row.NameText->SetText(Entry.DisplayName);
		Row.NameText->SetColorAndOpacity(bAnyActive || bSelected ? PrimaryTextColor : FLinearColor(0.82f, 0.85f, 0.90f, 1.0f));
	}
	if (Row.TrackTagBorder.IsValid())
	{
		if (!bSinkable)
		{
			Row.TrackTagBorder->SetVisibility(EVisibility::Visible);
			Row.TrackTagBorder->SetBorderBackgroundColor(MakeTintBg(DepotVioletColor));
			if (Row.TrackTagText.IsValid())
			{
				Row.TrackTagText->SetColorAndOpacity(DepotVioletColor);
				Row.TrackTagText->SetText(FText::FromString(TEXT("DEPOT")));
			}
		}
		else
		{
			const bool bDna = Entry.SinkTrack == EResourceSinkTrack::RST_Exploration;
			Row.TrackTagBorder->SetVisibility(bDna ? EVisibility::Visible : EVisibility::Collapsed);
			Row.TrackTagBorder->SetBorderBackgroundColor(MakeTintBg(CyanAccentColor));
			if (Row.TrackTagText.IsValid())
			{
				Row.TrackTagText->SetColorAndOpacity(CyanAccentColor);
				Row.TrackTagText->SetText(FText::FromString(TEXT("DNA")));
			}
		}
	}
	if (Row.PointValueText.IsValid())
	{
		Row.PointValueText->SetText(bSinkable
			? FText::FromString(FormatIntWithCommas(Entry.PointValue))
			: FText::FromString(TEXT("—")));
	}
	if (Row.RateText.IsValid())
	{
		if (!bSinkable)
		{
			Row.RateText->SetText(FText::FromString(TEXT("—")));
			Row.RateText->SetColorAndOpacity(MutedTextColor);
		}
		else if (bSinkActive)
		{
			Row.RateText->SetText(FText::FromString(FormatSinkVsMaxCell(DisplayRatePerMin, MaxSinkRate)));
			Row.RateText->SetColorAndOpacity(
				IsSinkRateUnderMax(DisplayRatePerMin, MaxSinkRate) ? UnderMaxAmberColor : ActiveMintColor);
		}
		else
		{
			Row.RateText->SetText(FText::FromString(TEXT("0 / min")));
			Row.RateText->SetColorAndOpacity(MutedTextColor);
		}
	}
	if (Row.DepotRateText.IsValid())
	{
		if (bDepotActive)
		{
			Row.DepotRateText->SetText(FText::FromString(FormatRatePerMin(DisplayDepotRate)));
			Row.DepotRateText->SetColorAndOpacity(DepotVioletColor);
		}
		else
		{
			bool bDepotFull = false;
			if (CentralSub && Entry.ItemClass)
			{
				const int32 Stored = CentralSub->GetNumItemsFromCentralStorage(Entry.ItemClass);
				const int32 Limit = CentralSub->GetCentralStorageItemLimit(Entry.ItemClass);
				bDepotFull = (Limit > 0 && Stored >= Limit);
			}
			if (bDepotFull)
			{
				Row.DepotRateText->SetText(FText::FromString(TEXT("FULL")));
				Row.DepotRateText->SetColorAndOpacity(DepotFullCyanColor);
			}
			else
			{
				Row.DepotRateText->SetText(FText::FromString(TEXT("0 / min")));
				Row.DepotRateText->SetColorAndOpacity(MutedTextColor);
			}
		}
	}
	if (Row.PointsPerMinText.IsValid())
	{
		if (!bSinkable)
		{
			Row.PointsPerMinText->SetText(FText::FromString(TEXT("—")));
			Row.PointsPerMinText->SetColorAndOpacity(MutedTextColor);
		}
		else
		{
			Row.PointsPerMinText->SetText(FText::FromString(
				bSinkActive ? FormatIntWithCommas(FMath::RoundToInt64(DisplayPointsPerMin)) : TEXT("0")));
			Row.PointsPerMinText->SetColorAndOpacity(bSinkActive ? FicsitOrangeColor : MutedTextColor);
		}
	}
}

void USinkMonitorInteractWidget::RebuildOrUpdateRows(const TArray<FSinkableItemEntry>& FilteredItems)
{
	if (!ItemListScrollBox.IsValid() || !Brushes.IsValid())
	{
		return;
	}

	AFGCentralStorageSubsystem* CentralSub = GetWorld() ? AFGCentralStorageSubsystem::Get(GetWorld()) : nullptr;

	if (DoesRowOrderMatch(FilteredItems))
	{
		for (int32 i = 0; i < FilteredItems.Num(); ++i)
		{
			UpdateRowVisuals(RowWidgets[i], FilteredItems[i], FilteredItems[i].ItemClass == SelectedItemClass, CentralSub);
		}
		return;
	}

	ItemListScrollBox->ClearChildren();
	RowWidgets.Reset();
	RowWidgets.Reserve(FilteredItems.Num());

	for (int32 i = 0; i < FilteredItems.Num(); ++i)
	{
		const FSinkableItemEntry& Entry = FilteredItems[i];

		FItemRowWidgets Row;
		Row.ItemClass = Entry.ItemClass;
		Row.RowIndex = i;
		Row.IconBrush = MakeShared<FSlateBrush>();
		Row.IconBrush->DrawAs = ESlateBrushDrawType::NoDrawType;

		TSharedRef<SWidget> RowWidget = SNew(SButton)
			.ButtonStyle(&Brushes->TransparentButtonStyle)
			.OnClicked(FOnClicked::CreateUObject(this, &USinkMonitorInteractWidget::HandleRowClicked, Entry.ItemClass))
			[
				SAssignNew(Row.RowBorder, SBorder)
				.BorderImage(Brushes->RowBrush.Get())
				.BorderBackgroundColor(RowBgEvenColor)
				.Padding(FMargin(8.0f, 6.0f))
				[
					SNew(SHorizontalBox)
					// Pin badge
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					[
						SNew(SBox)
						.WidthOverride(16.0f)
						.HAlign(HAlign_Center)
						[
							SAssignNew(Row.PinText, STextBlock)
							.Font(FCoreStyle::GetDefaultFontStyle("Bold", 11))
							.ColorAndOpacity(FicsitOrangeColor)
						]
					]
					// Icon
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					.Padding(FMargin(4.0f, 0.0f, 10.0f, 0.0f))
					[
						SNew(SBox)
						.WidthOverride(28.0f)
						.HeightOverride(28.0f)
						[
							SAssignNew(Row.IconImage, SImage)
							.Image(Row.IconBrush.Get())
						]
					]
					// Item Name + Optional DNA tag
					+ SHorizontalBox::Slot()
					.FillWidth(1.0f)
					.VAlign(VAlign_Center)
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.VAlign(VAlign_Center)
						[
							SAssignNew(Row.NameText, STextBlock)
							.Font(FCoreStyle::GetDefaultFontStyle("Bold", 10))
							.ColorAndOpacity(PrimaryTextColor)
						]
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.VAlign(VAlign_Center)
						.Padding(FMargin(8.0f, 0.0f, 0.0f, 0.0f))
						[
							SAssignNew(Row.TrackTagBorder, SBorder)
							.BorderImage(Brushes->PillBrush.Get())
							.BorderBackgroundColor(MakeTintBg(CyanAccentColor))
							.Padding(FMargin(5.0f, 1.0f))
							[
								SAssignNew(Row.TrackTagText, STextBlock)
								.Font(FCoreStyle::GetDefaultFontStyle("Bold", 7))
								.ColorAndOpacity(CyanAccentColor)
								.Text(FText::FromString(TEXT("DNA")))
							]
						]
					]
					// Point Value
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					.Padding(FMargin(6.0f, 0.0f))
					[
						SNew(SBox)
						.WidthOverride(68.0f)
						.HAlign(HAlign_Right)
						[
							SAssignNew(Row.PointValueText, STextBlock)
							.Font(FCoreStyle::GetDefaultFontStyle("Regular", 9))
							.ColorAndOpacity(MutedTextColor)
						]
					]
					// Sink / Max Items / min
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					.Padding(FMargin(6.0f, 0.0f))
					[
						SNew(SBox)
						.WidthOverride(136.0f)
						.HAlign(HAlign_Right)
						[
							SAssignNew(Row.RateText, STextBlock)
							.Font(FCoreStyle::GetDefaultFontStyle("Bold", 10))
						]
					]
					// Depot Items / min
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					.Padding(FMargin(6.0f, 0.0f))
					[
						SNew(SBox)
						.WidthOverride(96.0f)
						.HAlign(HAlign_Right)
						[
							SAssignNew(Row.DepotRateText, STextBlock)
							.Font(FCoreStyle::GetDefaultFontStyle("Bold", 10))
						]
					]
					// Points / min
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					[
						SNew(SBox)
						.WidthOverride(108.0f)
						.HAlign(HAlign_Right)
						[
							SAssignNew(Row.PointsPerMinText, STextBlock)
							.Font(FCoreStyle::GetDefaultFontStyle("Bold", 9))
						]
					]
				]
			];

		UTexture2D* SmallIcon = Entry.ItemClass ? UFGItemDescriptor::GetSmallIcon(Entry.ItemClass) : nullptr;
		SyncBrushToTexture(Row.IconBrush, Row.IconImage, SmallIcon, 28.0f, CachedIconTextures);
		UpdateRowVisuals(Row, Entry, Entry.ItemClass == SelectedItemClass, CentralSub);

		ItemListScrollBox->AddSlot()
			.Padding(FMargin(0.0f, 0.0f, 0.0f, 3.0f))
			[
				RowWidget
			];

		RowWidgets.Add(MoveTemp(Row));
	}
}

void USinkMonitorInteractWidget::UpdateDetailPanel(const TArray<FSinkableItemEntry>& AllItems)
{
	const FSinkableItemEntry* SelectedEntry = AllItems.FindByPredicate(
		[this](const FSinkableItemEntry& Entry) { return Entry.ItemClass == SelectedItemClass; });

	if (!SelectedEntry)
	{
		if (DetailItemNameText.IsValid())
		{
			DetailItemNameText->SetText(NSLOCTEXT("SinkMonitor", "NoItemSelected", "Select a sinkable item"));
		}
		if (ActiveSinksScrollBox.IsValid())
		{
			ActiveSinksScrollBox->ClearChildren();
		}
		return;
	}

	UTexture2D* IconTex = UFGItemDescriptor::GetBigIcon(SelectedEntry->ItemClass);
	if (!IconTex)
	{
		IconTex = UFGItemDescriptor::GetSmallIcon(SelectedEntry->ItemClass);
	}
	SyncBrushToTexture(DetailIconBrush, DetailIconImage, IconTex, 68.0f, CachedIconTextures);

	if (DetailItemNameText.IsValid())
	{
		DetailItemNameText->SetText(SelectedEntry->DisplayName);
	}

	const bool bSinkable = SelectedEntry->PointValue > 0;
	const bool bDna = bSinkable && SelectedEntry->SinkTrack == EResourceSinkTrack::RST_Exploration;
	const FLinearColor TrackAccent = !bSinkable
		? DepotVioletColor
		: (bDna ? CyanAccentColor : FicsitOrangeColor);
	if (DetailTrackBadgeBorder.IsValid())
	{
		DetailTrackBadgeBorder->SetBorderBackgroundColor(MakeTintBg(TrackAccent));
	}
	if (DetailTrackBadgeText.IsValid())
	{
		DetailTrackBadgeText->SetColorAndOpacity(TrackAccent);
		DetailTrackBadgeText->SetText(FText::FromString(
			!bSinkable
				? TEXT("DIMENSIONAL DEPOT ONLY")
				: (bDna ? TEXT("EXPLORATION / DNA") : TEXT("STANDARD TRACK"))));
	}

	if (PinButtonBorder.IsValid())
	{
		PinButtonBorder->SetBorderBackgroundColor(SelectedEntry->bIsPinned ? ActiveBtnColor : InactiveBtnColor);
	}
	if (PinButtonText.IsValid())
	{
		PinButtonText->SetText(FText::FromString(SelectedEntry->bIsPinned ? TEXT("Pinned to Top") : TEXT("Pin to Top")));
	}

	const float SelectedRawRate = SelectedEntry->GetItemsPerMin(AvgWindow);
	const float SelectedDisplayRate = GetDisplayRatePerMin(SelectedRawRate);
	const float SelectedMaxSink = SelectedEntry->GetMaxSinkItemsPerMin(AvgWindow);
	const float SelectedDisplayPoints = SelectedDisplayRate * static_cast<float>(SelectedEntry->PointValue);
	const bool bSelectedActive = bSinkable && SelectedRawRate > 0.0f;

	if (DetailPointValueText.IsValid())
	{
		DetailPointValueText->SetText(bSinkable
			? FText::FromString(FString::Printf(TEXT("%s pts"), *FormatIntWithCommas(SelectedEntry->PointValue)))
			: FText::FromString(TEXT("—")));
		DetailPointValueText->SetColorAndOpacity(bSinkable ? PrimaryTextColor : MutedTextColor);
	}
	if (DetailRatePerMinText.IsValid())
	{
		if (!bSinkable)
		{
			DetailRatePerMinText->SetText(FText::FromString(TEXT("—")));
			DetailRatePerMinText->SetColorAndOpacity(MutedTextColor);
		}
		else
		{
			DetailRatePerMinText->SetText(FText::FromString(FormatDetailSinkRateWithMax(SelectedRawRate, SelectedMaxSink)));
			const FLinearColor RateColor = bSelectedActive
				? (IsSinkRateUnderMax(SelectedDisplayRate, SelectedMaxSink) ? UnderMaxAmberColor : ActiveMintColor)
				: MutedTextColor;
			DetailRatePerMinText->SetColorAndOpacity(RateColor);
		}
	}
	if (DetailPointsPerMinText.IsValid())
	{
		if (!bSinkable)
		{
			DetailPointsPerMinText->SetText(FText::FromString(TEXT("—")));
			DetailPointsPerMinText->SetColorAndOpacity(MutedTextColor);
		}
		else
		{
			DetailPointsPerMinText->SetText(FText::FromString(FormatPointsPerMin(SelectedDisplayPoints)));
			DetailPointsPerMinText->SetColorAndOpacity(bSelectedActive ? FicsitOrangeColor : MutedTextColor);
		}
	}

	AFGCentralStorageSubsystem* CentralSub = GetWorld() ? AFGCentralStorageSubsystem::Get(GetWorld()) : nullptr;
	const int32 StoredCount = (CentralSub && SelectedEntry->ItemClass)
		? CentralSub->GetNumItemsFromCentralStorage(SelectedEntry->ItemClass)
		: 0;
	const int32 DepotLimit = (CentralSub && SelectedEntry->ItemClass)
		? CentralSub->GetCentralStorageItemLimit(SelectedEntry->ItemClass)
		: 0;
	const float TimeToUpload = CentralSub ? CentralSub->GetCentralStorageTimeToUpload() : 0.0f;
	const float SelectedRawDepotRate = SelectedEntry->GetDepotItemsPerMin(AvgWindow);

	if (DetailDepotRateText.IsValid())
	{
		if (SelectedRawDepotRate > 0.0f)
		{
			DetailDepotRateText->SetText(FText::FromString(FormatDetailRatePerMin(SelectedRawDepotRate)));
			DetailDepotRateText->SetColorAndOpacity(DepotVioletColor);
		}
		else if (DepotLimit > 0 && StoredCount >= DepotLimit)
		{
			DetailDepotRateText->SetText(FText::FromString(TEXT("0 / min  (Depot Full)")));
			DetailDepotRateText->SetColorAndOpacity(CyanAccentColor);
		}
		else
		{
			DetailDepotRateText->SetText(FText::FromString(TEXT("0 / min")));
			DetailDepotRateText->SetColorAndOpacity(MutedTextColor);
		}
	}

	if (DetailDepotStorageText.IsValid())
	{
		const float PerUploaderRate = (TimeToUpload > 0.0f) ? (60.0f / TimeToUpload) : 0.0f;
		const float MaxUploadRate = static_cast<float>(SelectedEntry->DepotUploaderCount) * PerUploaderRate;
		if (DepotLimit > 0 && SelectedEntry->DepotUploaderCount > 0 && MaxUploadRate > 0.0f)
		{
			DetailDepotStorageText->SetText(FText::FromString(FString::Printf(
				TEXT("%s / %s  •  %d× (max %s/m)"),
				*FormatIntWithCommas(StoredCount),
				*FormatIntWithCommas(DepotLimit),
				SelectedEntry->DepotUploaderCount,
				*FormatCompactNumber(MaxUploadRate))));
			DetailDepotStorageText->SetColorAndOpacity(StoredCount >= DepotLimit ? DepotFullCyanColor : CyanAccentColor);
		}
		else if (DepotLimit > 0)
		{
			DetailDepotStorageText->SetText(FText::FromString(FString::Printf(
				TEXT("%s / %s%s"),
				*FormatIntWithCommas(StoredCount),
				*FormatIntWithCommas(DepotLimit),
				StoredCount >= DepotLimit ? TEXT("  (FULL)") : TEXT(""))));
			DetailDepotStorageText->SetColorAndOpacity(StoredCount >= DepotLimit ? DepotFullCyanColor : CyanAccentColor);
		}
		else
		{
			DetailDepotStorageText->SetText(FText::FromString(TEXT("Not Unlocked / N/A")));
			DetailDepotStorageText->SetColorAndOpacity(MutedTextColor);
		}
	}
	if (DetailSessionTotalText.IsValid())
	{
		DetailSessionTotalText->SetText(FText::FromString(
			FString::Printf(TEXT("%s items"), *FormatIntWithCommas(SelectedEntry->SessionTotalSunk))));
	}
	if (DetailLifetimeTotalText.IsValid())
	{
		DetailLifetimeTotalText->SetText(FText::FromString(
			FString::Printf(TEXT("%s items"), *FormatIntWithCommas(SelectedEntry->LifetimeTotalSunk))));
	}

	if (!ActiveSinksScrollBox.IsValid() || !Brushes.IsValid())
	{
		return;
	}

	TArray<FSinkActiveSourceInfo> Sources;
	if (ASinkMonitorSubsystem* Sub = ResolveSubsystem())
	{
		Sources = Sub->GetActiveSinksForItem(SelectedEntry->ItemClass);
	}

	Sources.RemoveAll([this](const FSinkActiveSourceInfo& Info)
	{
		return Info.GetItemsPerMin(AvgWindow) <= 0.0f;
	});
	Sources.Sort([this](const FSinkActiveSourceInfo& A, const FSinkActiveSourceInfo& B)
	{
		const float RateA = GetDisplayRatePerMin(A.GetItemsPerMin(AvgWindow));
		const float RateB = GetDisplayRatePerMin(B.GetItemsPerMin(AvgWindow));
		if (!FMath::IsNearlyEqual(RateA, RateB, 0.05f))
		{
			return RateA > RateB;
		}
		return A.WorldLocation.X < B.WorldLocation.X;
	});

	if (DetailActiveSinksHeaderText.IsValid())
	{
		DetailActiveSinksHeaderText->SetText(FText::FromString(
			FString::Printf(TEXT("ACTIVE AWESOME SINKS (%d)"), Sources.Num())));
	}

	ActiveSinksScrollBox->ClearChildren();
	if (Sources.IsEmpty())
	{
		ActiveSinksScrollBox->AddSlot()
			.Padding(FMargin(4.0f, 6.0f))
			[
				SNew(STextBlock)
				.Font(FCoreStyle::GetDefaultFontStyle("Regular", 9))
				.ColorAndOpacity(MutedTextColor)
				.AutoWrapText(true)
				.Text(NSLOCTEXT("SinkMonitor", "NoActiveSinks", "No AWESOME Sinks are currently consuming this item."))
			];
		return;
	}

	const AActor* TerminalActor = Cast<AActor>(mInteractObject.Get());
	const bool bHasTerminalLoc = TerminalActor != nullptr;
	const FVector TerminalLoc = bHasTerminalLoc ? TerminalActor->GetActorLocation() : FVector::ZeroVector;

	for (int32 i = 0; i < Sources.Num(); ++i)
	{
		const FSinkActiveSourceInfo& Info = Sources[i];
		const float SourceRatePerMin = Info.GetItemsPerMin(AvgWindow);
		const float DisplaySrcRate = GetDisplayRatePerMin(SourceRatePerMin);
		const bool bUnderMax = IsSinkRateUnderMax(DisplaySrcRate, Info.MaxSinkItemsPerMin);
		const FString SinkRateStr = Info.MaxSinkItemsPerMin > 0.0f
			? FString::Printf(
				TEXT("%s / min  (%.0f%%)"),
				*FormatSinkVsMaxCell(DisplaySrcRate, Info.MaxSinkItemsPerMin),
				FMath::Clamp((DisplaySrcRate / Info.MaxSinkItemsPerMin) * 100.0f, 0.0f, 999.0f))
			: FormatRatePerMin(DisplaySrcRate);
		const float DistMeters = bHasTerminalLoc
			? FVector::Dist(TerminalLoc, Info.WorldLocation) * 0.01f
			: 0.0f;

		const FString CoordLine = bHasTerminalLoc
			? FString::Printf(
				TEXT("%.0f m away  (X: %.0fm, Y: %.0fm, Z: %.0fm)"),
				DistMeters,
				Info.WorldLocation.X * 0.01f,
				Info.WorldLocation.Y * 0.01f,
				Info.WorldLocation.Z * 0.01f)
			: FString::Printf(
				TEXT("X: %.0fm, Y: %.0fm, Z: %.0fm"),
				Info.WorldLocation.X * 0.01f,
				Info.WorldLocation.Y * 0.01f,
				Info.WorldLocation.Z * 0.01f);

		ActiveSinksScrollBox->AddSlot()
			.Padding(FMargin(0.0f, 0.0f, 0.0f, 6.0f))
			[
				SNew(SBorder)
				.BorderImage(Brushes->PanelBrush.Get())
				.BorderBackgroundColor(PanelBgColor)
				.Padding(FMargin(10.0f, 6.0f))
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot()
					.AutoHeight()
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot()
						.FillWidth(1.0f)
						[
							SNew(STextBlock)
							.Font(FCoreStyle::GetDefaultFontStyle("Bold", 9))
							.ColorAndOpacity(PrimaryTextColor)
							.Text(FText::FromString(FString::Printf(TEXT("AWESOME Sink #%d"), i + 1)))
						]
						+ SHorizontalBox::Slot()
						.AutoWidth()
						[
							SNew(STextBlock)
							.Font(FCoreStyle::GetDefaultFontStyle("Bold", 9))
							.ColorAndOpacity(bUnderMax ? UnderMaxAmberColor : ActiveMintColor)
							.Text(FText::FromString(SinkRateStr))
						]
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(FMargin(0.0f, 2.0f, 0.0f, 0.0f))
					[
						SNew(STextBlock)
						.Font(FCoreStyle::GetDefaultFontStyle("Regular", 8))
						.ColorAndOpacity(MutedTextColor)
						.Text(FText::FromString(CoordLine))
					]
				]
			];
	}
}
#else
void USinkMonitorInteractWidget::HandleSubsystemStatsUpdated()
{
}
#endif // !UE_SERVER

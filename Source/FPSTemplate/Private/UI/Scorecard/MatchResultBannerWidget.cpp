#include "UI/Scorecard/MatchResultBannerWidget.h"

#include "Components/Border.h"
#include "Components/TextBlock.h"
#include "Rendering/DrawElements.h"

FMatchResultPresentation MatchResult::Resolve(const FPostMatchResults& Results, int32 LocalPlayerId)
{
    FMatchResultPresentation View;
    if (!Results.bFinalized) return View;
    View.bVisible = true;
    View.Title = NSLOCTEXT("MatchResult", "Complete", "MATCH COMPLETE");
    View.Detail = NSLOCTEXT("MatchResult", "FinalResults", "FINAL RESULTS");

    int32 WinnerCount = 0;
    const FScorecardPlayerRow* Winner = nullptr;
    const FScorecardPlayerRow* Local = nullptr;
    bool bAllNoContest = true;
    for (const FScorecardPlayerRow& Row : Results.Players)
    {
        bAllNoContest &= Row.Outcome == EScorecardOutcome::NoContest;
        if (Row.Outcome == EScorecardOutcome::Win) { ++WinnerCount; Winner = &Row; }
        if (LocalPlayerId != INDEX_NONE && Row.PlayerId == LocalPlayerId) Local = &Row;
    }
    View.Outcome = bAllNoContest ? EScorecardOutcome::NoContest
        : Local ? Local->Outcome : EScorecardOutcome::Unfinalized;
    switch (View.Outcome)
    {
    case EScorecardOutcome::Win:
        View.Title = NSLOCTEXT("MatchResult", "Victory", "VICTORY");
        View.Detail = WinnerCount > 1 ? NSLOCTEXT("MatchResult", "SharedVictory", "SHARED VICTORY")
            : NSLOCTEXT("MatchResult", "TopScoreboard", "TOP OF THE SCOREBOARD");
        break;
    case EScorecardOutcome::Loss:
        View.Title = NSLOCTEXT("MatchResult", "GameOver", "GAME OVER");
        if (WinnerCount > 1)
            View.Detail = FText::Format(NSLOCTEXT("MatchResult", "SharedWinners", "SHARED WIN: {0} PLAYERS"), FText::AsNumber(WinnerCount));
        else if (Winner && !Winner->Username.IsEmpty())
            View.Detail = FText::Format(NSLOCTEXT("MatchResult", "Winner", "WINNER: {0}"), FText::FromString(Winner->Username));
        break;
    case EScorecardOutcome::NoContest:
        View.Title = NSLOCTEXT("MatchResult", "NoContest", "NO CONTEST");
        View.Detail = NSLOCTEXT("MatchResult", "NoWinner", "NO WINNER THIS MATCH");
        break;
    default:
        break;
    }
    return View;
}

void UMatchResultBannerWidget::ShowResults(const FPostMatchResults& Results, int32 LocalPlayerId)
{
    Presentation = MatchResult::Resolve(Results, LocalPlayerId);
    RefreshPresentation();
}

void UMatchResultBannerWidget::HideResult()
{
    Presentation = {};
    RefreshPresentation();
}

FLinearColor UMatchResultBannerWidget::GetAccentColor() const
{
    const EScorecardOutcome Outcome = IsDesignTime() ? PreviewOutcome : Presentation.Outcome;
    return Outcome == EScorecardOutcome::Win ? VictoryAccentColor
        : Outcome == EScorecardOutcome::Loss ? GameOverAccentColor : NeutralAccentColor;
}

void UMatchResultBannerWidget::SetAccentColors(FLinearColor VictoryColor, FLinearColor GameOverColor)
{
    VictoryAccentColor = VictoryColor;
    GameOverAccentColor = GameOverColor;
    RefreshPresentation();
}

void UMatchResultBannerWidget::RefreshPresentation()
{
    FMatchResultPresentation View = Presentation;
    if (IsDesignTime())
    {
        FPostMatchResults Preview;
        Preview.bFinalized = true;
        FScorecardPlayerRow& Row = Preview.Players.AddDefaulted_GetRef();
        Row.PlayerId = 1;
        Row.Outcome = PreviewOutcome;
        View = MatchResult::Resolve(Preview, 1);
    }
    if (TextBlock_ResultTitle)
    {
        TextBlock_ResultTitle->SetText(View.Title);
        TextBlock_ResultTitle->SetColorAndOpacity(TitleColor);
    }
    if (TextBlock_ResultDetail)
    {
        TextBlock_ResultDetail->SetText(View.Detail);
        TextBlock_ResultDetail->SetColorAndOpacity(DetailColor);
    }
    if (Border_ResultRule) Border_ResultRule->SetBrushColor(GetAccentColor());
    SetIsFocusable(false);
    SetVisibility(View.bVisible ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
    InvalidateLayoutAndVolatility();
}

void UMatchResultBannerWidget::SynchronizeProperties()
{
    Super::SynchronizeProperties();
    RefreshPresentation();
}

void UMatchResultBannerWidget::NativePreConstruct()
{
    Super::NativePreConstruct();
    RefreshPresentation();
}

void UMatchResultBannerWidget::NativeDestruct()
{
    HideResult();
    Super::NativeDestruct();
}

int32 UMatchResultBannerWidget::NativePaint(const FPaintArgs& Args, const FGeometry& Geometry,
    const FSlateRect& CullingRect, FSlateWindowElementList& Elements, int32 LayerId,
    const FWidgetStyle& Style, bool bParentEnabled) const
{
    const int32 TopLayer = Super::NativePaint(Args, Geometry, CullingRect, Elements, LayerId, Style, bParentEnabled);
    if (!bShowSideMarkings) return TopLayer;
    const FVector2D Size = Geometry.GetLocalSize();
    const float Inset = Size.X * FMath::Clamp(SideInsetFraction, .02f, .25f);
    const float CenterY = FMath::Min(62.f, static_cast<float>(Size.Y) * .5f);
    const float HalfHeight = FMath::Min(FMath::Clamp(MarkingHeight, 2.f, 64.f) * .5f, CenterY);
    const float Width = FMath::Min(FMath::Clamp(MarkingWidth, 1.f, 32.f), static_cast<float>(Size.X) * .1f);
    const FLinearColor Tint = GetAccentColor() * Style.GetColorAndOpacityTint();
    for (int32 Side = 0; Side < 2; ++Side)
    {
        const float TipX = Side == 0 ? Inset : Size.X - Inset;
        const float EndX = TipX + (Side == 0 ? Width : -Width);
        TArray<FVector2D> Points = { {EndX, CenterY - HalfHeight}, {TipX, CenterY}, {EndX, CenterY + HalfHeight} };
        FSlateDrawElement::MakeLines(Elements, TopLayer + 1, Geometry.ToPaintGeometry(), Points,
            ESlateDrawEffect::None, Tint, true, FMath::Clamp(MarkingThickness, .5f, 4.f));
    }
    return TopLayer + 1;
}

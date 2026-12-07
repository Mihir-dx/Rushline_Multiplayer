#include "UI/Match/MatchPreparationWidget.h"

#include "Components/TextBlock.h"
#include "Player/DSPlayerController.h"

namespace
{
    void SetPreparationText(UTextBlock* Block, const FText& Text)
    {
        if (!Block->GetText().EqualTo(Text)) Block->SetText(Text);
    }
}

void UMatchPreparationWidget::NativeOnInitialized()
{
    Super::NativeOnInitialized();
    bBindingsReady = TextBlock_Status && TextBlock_Countdown && TextBlock_PlayerCount;
    if (!bBindingsReady)
        UE_LOG(LogTemp, Error, TEXT("MatchPreparationWidget requires TextBlock_Status, TextBlock_Countdown and TextBlock_PlayerCount in its Widget Blueprint."));
}

void UMatchPreparationWidget::RefreshTiming()
{
    if (!bBindingsReady) return;
    ADSPlayerController* PC = GetOwningPlayer<ADSPlayerController>();
    AMatchTimingState* State = PC ? PC->GetMatchTimingState() : nullptr;
    if (!State || !State->GetSnapshot().MatchId.IsValid())
    {
        SetVisibility(ESlateVisibility::HitTestInvisible);
        TextBlock_Countdown->SetVisibility(ESlateVisibility::Collapsed);
        TextBlock_PlayerCount->SetVisibility(ESlateVisibility::Collapsed);
        SetPreparationText(TextBlock_Status, SynchronizingText);
        return;
    }

    // Acknowledgement is sent by the controller only after this bound widget is on screen,
    // the pawn is possessed, and a fresh clock sample for this match has been accepted.
    PC->SetMatchPreparationWidget(this, true);
    const FMatchTimingSnapshot& Timing = State->GetSnapshot();
    const bool bShow = Timing.bPreparationFailed || Timing.Phase == EMatchStatus::WaitingForPlayers
        || Timing.Phase == EMatchStatus::PreMatch;
    SetVisibility(bShow ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
    if (!bShow) return;
    TextBlock_PlayerCount->SetVisibility(!Timing.bPreparationFailed && Timing.Phase == EMatchStatus::WaitingForPlayers
        ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
    double ServerNow = 0.0;
    const bool bShowCountdown = (Timing.Phase == EMatchStatus::PreMatch || Timing.bPreparationFailed)
        && Timing.Deadline > 0.0
        && PC->GetMatchServerTime(ServerNow);
    TextBlock_Countdown->SetVisibility(bShowCountdown ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
    if (Timing.bPreparationFailed)
    {
        const FText* Reason = &LoadingTimedOutText;
        switch (Timing.FailureReason)
        {
        case EMatchPreparationFailure::NotEnoughPlayers: Reason = &NotEnoughPlayersText; break;
        case EMatchPreparationFailure::InvalidConfiguration: Reason = &InvalidConfigurationText; break;
        case EMatchPreparationFailure::TravelFailed: Reason = &TravelFailedText; break;
        default: break;
        }
        SetPreparationText(TextBlock_Status, Timing.bReturningToMainMenu ? ReturningToMainMenuText : *Reason);
        if (bShowCountdown)
        {
            FFormatNamedArguments Args;
            Args.Add(TEXT("Seconds"), FText::AsNumber(FMath::CeilToInt(Timing.Remaining(ServerNow))));
            const FText Countdown = Timing.bReturningToMainMenu ? FText::Format(MainMenuCountdownFormat, Args)
                : Timing.FailureReason == EMatchPreparationFailure::TravelFailed ? FText::Format(RetryCountdownFormat, Args)
                : FText::AsNumber(FMath::CeilToInt(Timing.Remaining(ServerNow)));
            SetPreparationText(TextBlock_Countdown, Countdown);
        }
    }
    else if (Timing.Phase == EMatchStatus::WaitingForPlayers)
    {
        SetPreparationText(TextBlock_Status, WaitingForPlayersText);
        FFormatNamedArguments Args;
        Args.Add(TEXT("Ready"), FText::AsNumber(Timing.ReadyPlayers));
        Args.Add(TEXT("Expected"), FText::AsNumber(Timing.ExpectedPlayers));
        SetPreparationText(TextBlock_PlayerCount, FText::Format(PlayerCountFormat, Args));
    }
    else if (Timing.Phase == EMatchStatus::PreMatch)
    {
        if (bShowCountdown)
        {
            SetPreparationText(TextBlock_Status, GetReadyText);
            SetPreparationText(TextBlock_Countdown, FText::AsNumber(FMath::CeilToInt(Timing.Remaining(ServerNow))));
        }
        else SetPreparationText(TextBlock_Status, SynchronizingText);
    }
}

void UMatchPreparationWidget::NativeDestruct()
{
    if (ADSPlayerController* PC = GetOwningPlayer<ADSPlayerController>())
        PC->SetMatchPreparationWidget(this, false);
    Super::NativeDestruct();
}

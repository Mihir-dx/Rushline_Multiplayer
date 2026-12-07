#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Game/MatchTimingState.h"
#include "MatchPreparationWidget.generated.h"

class UTextBlock;

/* Blueprint owns the entire layout */
UCLASS(Abstract, meta=(DisableNativeTick))
class FPSTEMPLATE_API UMatchPreparationWidget : public UUserWidget
{
    GENERATED_BODY()
public:
    void RefreshTiming();

protected:
    virtual void NativeOnInitialized() override;
    virtual void NativeDestruct() override;

    UPROPERTY(meta=(BindWidget)) TObjectPtr<UTextBlock> TextBlock_Status;
    UPROPERTY(meta=(BindWidget)) TObjectPtr<UTextBlock> TextBlock_Countdown;
    UPROPERTY(meta=(BindWidget)) TObjectPtr<UTextBlock> TextBlock_PlayerCount;

    UPROPERTY(EditDefaultsOnly, Category="Match Preparation|Text")
    FText WaitingForPlayersText = NSLOCTEXT("MatchPreparation", "Waiting", "Waiting for players...");
    UPROPERTY(EditDefaultsOnly, Category="Match Preparation|Text")
    FText GetReadyText = NSLOCTEXT("MatchPreparation", "GetReady", "GET READY");
    UPROPERTY(EditDefaultsOnly, Category="Match Preparation|Text")
    FText SynchronizingText = NSLOCTEXT("MatchPreparation", "Synchronizing", "Synchronizing match...");
    UPROPERTY(EditDefaultsOnly, Category="Match Preparation|Text")
    FText PlayerCountFormat = NSLOCTEXT("MatchPreparation", "PlayerCount", "{Ready} / {Expected} players ready");
    UPROPERTY(EditDefaultsOnly, Category="Match Preparation|Text")
    FText NotEnoughPlayersText = NSLOCTEXT("MatchPreparation", "NotEnoughPlayers", "Not enough players. Returning to lobby...");
    UPROPERTY(EditDefaultsOnly, Category="Match Preparation|Text")
    FText LoadingTimedOutText = NSLOCTEXT("MatchPreparation", "LoadingTimedOut", "Players took too long to load. Returning to lobby...");
    UPROPERTY(EditDefaultsOnly, Category="Match Preparation|Text")
    FText InvalidConfigurationText = NSLOCTEXT("MatchPreparation", "InvalidConfiguration", "Match settings are invalid. Returning to lobby...");
    UPROPERTY(EditDefaultsOnly, Category="Match Preparation|Text")
    FText TravelFailedText = NSLOCTEXT("MatchPreparation", "TravelFailed", "Unable to load the lobby. Retrying...");
    UPROPERTY(EditDefaultsOnly, Category="Match Preparation|Text")
    FText RetryCountdownFormat = NSLOCTEXT("MatchPreparation", "RetryCountdown", "Retrying in {Seconds}...");
    UPROPERTY(EditDefaultsOnly, Category="Match Preparation|Text")
    FText ReturningToMainMenuText = NSLOCTEXT("MatchPreparation", "ReturningToMainMenu", "Lobby unavailable. Returning to main menu...");
    UPROPERTY(EditDefaultsOnly, Category="Match Preparation|Text")
    FText MainMenuCountdownFormat = NSLOCTEXT("MatchPreparation", "MainMenuCountdown", "Main menu in {Seconds}...");

private:
    bool bBindingsReady = false;
    friend class FMatchTimingWidgetTest;
};

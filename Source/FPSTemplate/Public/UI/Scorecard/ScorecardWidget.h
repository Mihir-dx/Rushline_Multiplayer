#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "ShooterTypes/ScorecardTypes.h"
#include "ScorecardWidget.generated.h"

class AMatchGameState;
class AMatchPlayerState;
class UListView;
class UMatchResultBannerWidget;
class UTextBlock;
class UScorecardEntryObject;

UCLASS(Abstract, meta=(DisableNativeTick))
class FPSTEMPLATE_API UScorecardWidget : public UUserWidget
{
    GENERATED_BODY()
public:
    void ShowLive(AMatchGameState* GameState);
    void ShowFinal(AMatchGameState* GameState);
    void HideScorecard();
    void RefreshLocalIdentity();
    void RefreshCountdown();
    void ScrollPage(int32 Direction);
    bool IsShowingFinal() const { return bFinalMode; }

protected:
    virtual void NativeOnInitialized() override;
    virtual void NativeDestruct() override;
    virtual FReply NativeOnKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override;

    UPROPERTY(meta=(BindWidget)) TObjectPtr<UListView> ListView_Players;
    UPROPERTY(meta=(BindWidget)) TObjectPtr<UTextBlock> TextBlock_Status;
    UPROPERTY(meta=(BindWidget)) TObjectPtr<UTextBlock> TextBlock_ReturnCountdown;
    UPROPERTY(meta=(BindWidgetOptional)) TObjectPtr<UMatchResultBannerWidget> MatchResultBanner;

    UPROPERTY(EditDefaultsOnly, Category="Scorecard|Text")
    FText ReturnCountdownFormat = NSLOCTEXT("Scorecard", "ReturnCountdownFormat", "Returning to lobby in {Seconds}s");
    UPROPERTY(EditDefaultsOnly, Category="Scorecard|Text")
    FText SynchronizingCountdownText = NSLOCTEXT("Scorecard", "SynchronizingCountdown", "Synchronizing return timer...");

private:
    void StopLiveUpdates();
    void OnRosterChanged();
    void OnPlayerChanged(AMatchPlayerState* Player, bool bOrderMayChange);
    void QueueRefresh();
    void RefreshLiveRows();
    void UpdateListOrder();
    void OnFinalIdentityChanged(AMatchPlayerState* Player, bool bOrderMayChange);
    UPROPERTY() TArray<TObjectPtr<UScorecardEntryObject>> Entries;
    UPROPERTY() FPostMatchResults FinalResults;
    TArray<TWeakObjectPtr<AMatchPlayerState>> SubscribedPlayers;
    TWeakObjectPtr<AMatchGameState> SourceGameState;
    TWeakObjectPtr<AMatchPlayerState> FinalIdentityPlayer;
    FTimerHandle RefreshTimer;
    int32 LastCountdownSeconds = INDEX_NONE;
    bool bCountdownClockReady = false;
    bool bLiveMode = false;
    bool bFinalMode = false;
    bool bRosterDirty = false;
    bool bOrderDirty = false;
    friend class FMatchTimingWidgetTest;
};

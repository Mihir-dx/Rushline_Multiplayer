#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "LobbyControlWidget.generated.h"

class ALobbyState;
class ADSPlayerController;
class UButton;
class UTextBlock;

/** Working native layout, with optional named bindings for a styled Widget Blueprint. */
UCLASS(meta=(DisableNativeTick))
class DEDICATEDSERVERS_API ULobbyControlWidget : public UUserWidget
{
    GENERATED_BODY()
public:
    virtual void NativePreConstruct() override;
    virtual void NativeConstruct() override;
    virtual void NativeDestruct() override;
protected:

    UPROPERTY(meta=(BindWidgetOptional)) TObjectPtr<UButton> Button_StartMatch;
    UPROPERTY(meta=(BindWidgetOptional)) TObjectPtr<UButton> Button_PauseCountdown;
    UPROPERTY(meta=(BindWidgetOptional)) TObjectPtr<UButton> Button_ResumeCountdown;
    UPROPERTY(meta=(BindWidgetOptional)) TObjectPtr<UTextBlock> TextBlock_LobbyStatus;
    UPROPERTY(meta=(BindWidgetOptional)) TObjectPtr<UTextBlock> TextBlock_LobbyLeader;
    UPROPERTY(meta=(BindWidgetOptional)) TObjectPtr<UTextBlock> TextBlock_LobbyPlayerCount;
    UPROPERTY(meta=(BindWidgetOptional)) TObjectPtr<UTextBlock> TextBlock_LobbyCountdown;
    UPROPERTY(meta=(BindWidgetOptional)) TObjectPtr<UTextBlock> TextBlock_LobbyActionError;

    // Fonts, brush/button styles and all geometry remain owned by the Widget Blueprint.
    UPROPERTY(EditDefaultsOnly, Category="Lobby Presentation|Text")
    FText LeaderFormat = NSLOCTEXT("LobbyUI", "Leader", "LOBBY LEADER: {Leader}{You}");
    UPROPERTY(EditDefaultsOnly, Category="Lobby Presentation|Text")
    FText LocalLeaderSuffix = NSLOCTEXT("LobbyUI", "LocalLeader", " [YOU]");
    UPROPERTY(EditDefaultsOnly, Category="Lobby Presentation|Text")
    FText WaitingForLeaderText = NSLOCTEXT("LobbyUI", "NoLeader", "WAITING FOR A LOBBY LEADER");
    UPROPERTY(EditDefaultsOnly, Category="Lobby Presentation|Text")
    FText PlayerCountFormat = NSLOCTEXT("LobbyUI", "Count", "{Count} / {Max} PLAYERS - MINIMUM {Min}");
    UPROPERTY(EditDefaultsOnly, Category="Lobby Presentation|Text")
    FText CountdownText = NSLOCTEXT("LobbyUI", "Countdown", "MATCH STARTS IN");
    UPROPERTY(EditDefaultsOnly, Category="Lobby Presentation|Text")
    FText PausedText = NSLOCTEXT("LobbyUI", "Paused", "COUNTDOWN PAUSED");
    UPROPERTY(EditDefaultsOnly, Category="Lobby Presentation|Text")
    FText PreparingMatchText = NSLOCTEXT("LobbyUI", "PreparingMatch", "PREPARING MATCH - WAITING FOR CONNECTING PLAYERS");
    UPROPERTY(EditDefaultsOnly, Category="Lobby Presentation|Text")
    FText LoadingMatchText = NSLOCTEXT("LobbyUI", "Loading", "LOADING MATCH...");
    UPROPERTY(EditDefaultsOnly, Category="Lobby Presentation|Text")
    FText PreparingLobbyText = NSLOCTEXT("LobbyUI", "PreparingLobby", "PREPARING LOBBY...");
    UPROPERTY(EditDefaultsOnly, Category="Lobby Presentation|Text")
    FText WaitingForPlayersText = NSLOCTEXT("LobbyUI", "Waiting", "WAITING FOR MORE PLAYERS");
    UPROPERTY(EditDefaultsOnly, Category="Lobby Presentation|Text")
    FText ReadyLeaderText = NSLOCTEXT("LobbyUI", "ReadyLeader", "READY - START WHEN EVERYONE IS HERE");
    UPROPERTY(EditDefaultsOnly, Category="Lobby Presentation|Text")
    FText ReadyMemberText = NSLOCTEXT("LobbyUI", "ReadyMember", "WAITING FOR THE LOBBY LEADER");
    UPROPERTY(EditDefaultsOnly, Category="Lobby Presentation|Text")
    FText IdleCountdownText = FText::FromString(TEXT("--"));

    /** Opt in on the styled Blueprint; existing widgets retain their Designer colors. */
    UPROPERTY(EditDefaultsOnly, Category="Lobby Presentation|Colors")
    bool bApplyStateColors = false;
    UPROPERTY(EditDefaultsOnly, Category="Lobby Presentation|Colors")
    FLinearColor StatusColor = FLinearColor::FromSRGBColor(FColor(242, 242, 242));
    UPROPERTY(EditDefaultsOnly, Category="Lobby Presentation|Colors")
    FLinearColor CountdownColor = FLinearColor::FromSRGBColor(FColor(242, 242, 242));
    UPROPERTY(EditDefaultsOnly, Category="Lobby Presentation|Colors")
    FLinearColor PausedColor = FLinearColor::FromSRGBColor(FColor(222, 177, 91));
    UPROPERTY(EditDefaultsOnly, Category="Lobby Presentation|Colors")
    FLinearColor ErrorColor = FLinearColor::FromSRGBColor(FColor(239, 144, 144));
private:
    void ApplyStateColors(bool bPaused);
    friend class FLobbyPresentationTest;
    TWeakObjectPtr<ALobbyState> BoundState;
    TWeakObjectPtr<ADSPlayerController> BoundController;
    FTimerHandle RefreshTimer;
    int32 DisplayedRevision = INDEX_NONE;
    bool bRequestPending = false;
    double RequestSentAt = 0.0;
    UFUNCTION() void Refresh();
    UFUNCTION() void StartClicked();
    UFUNCTION() void PauseClicked();
    UFUNCTION() void ResumeClicked();
    UFUNCTION() void ActionRejected(const FString& Message);
    bool BeginRequest();

};

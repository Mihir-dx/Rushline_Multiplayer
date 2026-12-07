#include "UI/Lobby/LobbyControlWidget.h"
#include "Engine/LocalPlayer.h"
#include "Components/Button.h"
#include "Components/TextBlock.h"
#include "Game/DS_GameState.h"
#include "GameFramework/PlayerState.h"
#include "Lobby/LobbyState.h"
#include "Player/DSPlayerController.h"
#include "TimerManager.h"

namespace
{
    void SetTextIfChanged(UTextBlock* Block, const FText& Value)
    {
        if (Block && !Block->GetText().EqualTo(Value)) Block->SetText(Value);
    }
}

void ULobbyControlWidget::NativePreConstruct()
{
    Super::NativePreConstruct();
    ApplyStateColors(false);
}

void ULobbyControlWidget::ApplyStateColors(bool bPaused)
{
    if (!bApplyStateColors) return;
    if (TextBlock_LobbyStatus) TextBlock_LobbyStatus->SetColorAndOpacity(bPaused ? PausedColor : StatusColor);
    if (TextBlock_LobbyCountdown) TextBlock_LobbyCountdown->SetColorAndOpacity(bPaused ? PausedColor : CountdownColor);
    if (TextBlock_LobbyActionError) TextBlock_LobbyActionError->SetColorAndOpacity(ErrorColor);
}

void ULobbyControlWidget::NativeConstruct()
{
    Super::NativeConstruct();
    if (Button_StartMatch) Button_StartMatch->OnClicked.AddUniqueDynamic(this, &ThisClass::StartClicked);
    if (Button_PauseCountdown) Button_PauseCountdown->OnClicked.AddUniqueDynamic(this, &ThisClass::PauseClicked);
    if (Button_ResumeCountdown) Button_ResumeCountdown->OnClicked.AddUniqueDynamic(this, &ThisClass::ResumeClicked);
    BoundController = Cast<ADSPlayerController>(GetOwningPlayer());
    if (BoundController.IsValid()) BoundController->OnLobbyActionRejected.AddUniqueDynamic(this, &ThisClass::ActionRejected);
    GetWorld()->GetTimerManager().SetTimer(RefreshTimer, this, &ThisClass::Refresh, .1f, true);
    Refresh();
}

void ULobbyControlWidget::NativeDestruct()
{
    if (GetWorld()) GetWorld()->GetTimerManager().ClearTimer(RefreshTimer);
    if (BoundState.IsValid()) BoundState->OnLobbyControlChanged.RemoveDynamic(this, &ThisClass::Refresh);
    if (BoundController.IsValid()) BoundController->OnLobbyActionRejected.RemoveDynamic(this, &ThisClass::ActionRejected);
    if (Button_StartMatch) Button_StartMatch->OnClicked.RemoveDynamic(this, &ThisClass::StartClicked);
    if (Button_PauseCountdown) Button_PauseCountdown->OnClicked.RemoveDynamic(this, &ThisClass::PauseClicked);
    if (Button_ResumeCountdown) Button_ResumeCountdown->OnClicked.RemoveDynamic(this, &ThisClass::ResumeClicked);
    BoundState.Reset();
    BoundController.Reset();
    bRequestPending = false;
    Super::NativeDestruct();
}

void ULobbyControlWidget::Refresh()
{
    const ADS_GameState* GameState = GetWorld() ? GetWorld()->GetGameState<ADS_GameState>() : nullptr;
    ALobbyState* State = GameState ? GameState->LobbyState.Get() : nullptr;
    if (BoundState.Get() != State)
    {
        if (BoundState.IsValid()) BoundState->OnLobbyControlChanged.RemoveDynamic(this, &ThisClass::Refresh);
        BoundState = State;
        if (State) State->OnLobbyControlChanged.AddUniqueDynamic(this, &ThisClass::Refresh);
    }
    const FLobbyControlState Control = State ? State->GetControlState() : FLobbyControlState();
    if (DisplayedRevision != Control.Revision)
    {
        DisplayedRevision = Control.Revision;
        bRequestPending = false;
        SetTextIfChanged(TextBlock_LobbyActionError, FText::GetEmpty());
    }
    if (bRequestPending && FPlatformTime::Seconds() - RequestSentAt > 2.0) bRequestPending = false;
    const bool bLeader = BoundController.IsValid() && Control.Leader != nullptr
        && BoundController->GetPlayerState<APlayerState>() == Control.Leader;
    const bool bCanStart = bLeader && Control.CanStart() && !bRequestPending;
    if (Button_StartMatch) Button_StartMatch->SetIsEnabled(bCanStart && Control.Status == ELobbyStatus::WaitingForPlayers);
    if (Button_PauseCountdown) Button_PauseCountdown->SetIsEnabled(bLeader && !bRequestPending && Control.Status == ELobbyStatus::CountdownToSeamlessTravel);
    if (Button_ResumeCountdown) Button_ResumeCountdown->SetIsEnabled(bCanStart && Control.Status == ELobbyStatus::Paused);
    FFormatNamedArguments LeaderArgs;
    LeaderArgs.Add(TEXT("Leader"), FText::FromString(Control.LeaderUsername));
    LeaderArgs.Add(TEXT("You"), bLeader ? LocalLeaderSuffix : FText::GetEmpty());
    SetTextIfChanged(TextBlock_LobbyLeader, Control.LeaderUsername.IsEmpty() ? WaitingForLeaderText : FText::Format(LeaderFormat, LeaderArgs));
    FFormatNamedArguments CountArgs;
    CountArgs.Add(TEXT("Count"), FText::AsNumber(Control.PlayerCount));
    CountArgs.Add(TEXT("Max"), FText::AsNumber(Control.MaxPlayers));
    CountArgs.Add(TEXT("Min"), FText::AsNumber(Control.MinPlayers));
    SetTextIfChanged(TextBlock_LobbyPlayerCount, FText::Format(PlayerCountFormat, CountArgs));
    FText Status;
    switch (Control.Status)
    {
    case ELobbyStatus::CountdownToSeamlessTravel: Status = CountdownText; break;
    case ELobbyStatus::Paused: Status = PausedText; break;
    case ELobbyStatus::PreparingMatch: Status = PreparingMatchText; break;
    case ELobbyStatus::SeamlessTravelling: Status = LoadingMatchText; break;
    default:
        Status = !Control.bRosterReady || !Control.bAdmissionReady ? PreparingLobbyText
            : Control.PlayerCount < Control.MinPlayers ? WaitingForPlayersText
            : bLeader ? ReadyLeaderText : ReadyMemberText;
        if (!Control.StatusMessage.IsEmpty()) Status = FText::FromString(Control.StatusMessage);
        break;
    }
    SetTextIfChanged(TextBlock_LobbyStatus, Status);
    const bool bShowTime = State && (Control.Status == ELobbyStatus::CountdownToSeamlessTravel || Control.Status == ELobbyStatus::Paused);
    SetTextIfChanged(TextBlock_LobbyCountdown, bShowTime ? FText::AsNumber(FMath::CeilToInt(State->GetCountdownRemaining())) : IdleCountdownText);
    ApplyStateColors(Control.Status == ELobbyStatus::Paused);
}

bool ULobbyControlWidget::BeginRequest()
{
    if (!BoundController.IsValid() || !BoundState.IsValid() || bRequestPending) return false;
    bRequestPending = true;
    RequestSentAt = FPlatformTime::Seconds();
    SetTextIfChanged(TextBlock_LobbyActionError, FText::GetEmpty());
    Refresh();
    return true;
}

void ULobbyControlWidget::StartClicked() { if (BeginRequest()) BoundController->Server_RequestLobbyStart(DisplayedRevision); }
void ULobbyControlWidget::PauseClicked() { if (BeginRequest()) BoundController->Server_RequestLobbyPause(DisplayedRevision); }
void ULobbyControlWidget::ResumeClicked() { if (BeginRequest()) BoundController->Server_RequestLobbyResume(DisplayedRevision); }

void ULobbyControlWidget::ActionRejected(const FString& Message)
{
    bRequestPending = false;
    Refresh();
    SetTextIfChanged(TextBlock_LobbyActionError, FText::FromString(Message));
}

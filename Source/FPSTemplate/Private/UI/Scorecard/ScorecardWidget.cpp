#include "UI/Scorecard/ScorecardWidget.h"
#include "Components/ListView.h"
#include "Components/TextBlock.h"
#include "Game/MatchGameState.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"
#include "Player/MatchPlayerState.h"
#include "Player/DSPlayerController.h"
#include "TimerManager.h"
#include "UI/Scorecard/ScorecardEntryObject.h"
#include "UI/Scorecard/MatchResultBannerWidget.h"
#include "Engine/LocalPlayer.h"
#include "Player/DSLocalPlayerSubsystem.h"

void UScorecardWidget::NativeOnInitialized()
{
    Super::NativeOnInitialized();
    SetIsFocusable(true);
    ListView_Players->SetSelectionMode(ESelectionMode::None);
}

void UScorecardWidget::ShowLive(AMatchGameState* GameState)
{
    if (!IsValid(GameState) || bFinalMode) return;
    if (GameState->GetPostMatchResults().bFinalized) { ShowFinal(GameState); return; }
    if (bLiveMode && SourceGameState == GameState) return;
    if (MatchResultBanner) MatchResultBanner->HideResult();
    StopLiveUpdates();
    SourceGameState = GameState;
    bLiveMode = true;
    bRosterDirty = bOrderDirty = true;
    GameState->OnScorecardRosterChanged.AddUObject(this, &ThisClass::OnRosterChanged);
    SetVisibility(ESlateVisibility::HitTestInvisible);
    TextBlock_ReturnCountdown->SetVisibility(ESlateVisibility::Collapsed);
    RefreshLiveRows();
}

void UScorecardWidget::OnRosterChanged()
{
    bRosterDirty = bOrderDirty = true;
    QueueRefresh();
}

void UScorecardWidget::OnPlayerChanged(AMatchPlayerState* Player, bool bOrderMayChange)
{
    bOrderDirty |= bOrderMayChange;
    // Includes inactive-state changes; roster reconciliation is only six entries initially.
    bRosterDirty |= bOrderMayChange && (!AMatchGameState::IsScorecardParticipant(Player)
        || !Entries.ContainsByPredicate([Player](const TObjectPtr<UScorecardEntryObject>& Item)
            { return Item->SourcePlayer == Player; }));
    QueueRefresh();
}

void UScorecardWidget::QueueRefresh()
{
    if (!bLiveMode || !GetWorld() || GetWorld()->GetTimerManager().IsTimerActive(RefreshTimer)) return;
    GetWorld()->GetTimerManager().SetTimer(RefreshTimer, this, &ThisClass::RefreshLiveRows, 0.1f, false);
}

void UScorecardWidget::RefreshLiveRows()
{
    AMatchGameState* State = SourceGameState.Get();
    if (!bLiveMode || !State) return;
    if (State->GetPostMatchResults().bFinalized) return; // Controller switches to the snapshot.
    const APlayerController* PC = GetOwningPlayer();
    const AMatchPlayerState* LocalPlayer = PC ? PC->GetPlayerState<AMatchPlayerState>() : nullptr;

    if (bRosterDirty)
    {
        for (auto& Player : SubscribedPlayers)
            if (Player.IsValid()) Player->OnScorecardPlayerChanged.RemoveAll(this);
        SubscribedPlayers.Reset();
        TArray<AMatchPlayerState*> Participants;
        for (APlayerState* PlayerState : State->PlayerArray)
        {
            AMatchPlayerState* Player = Cast<AMatchPlayerState>(PlayerState);
            if (!Player) continue;
            SubscribedPlayers.Add(Player);
            Player->OnScorecardPlayerChanged.AddUObject(this, &ThisClass::OnPlayerChanged);
            if (AMatchGameState::IsScorecardParticipant(Player)) Participants.Add(Player);
        }
        Entries.RemoveAll([&Participants](const TObjectPtr<UScorecardEntryObject>& Item)
        {
            return !Item || !Participants.Contains(Item->SourcePlayer.Get());
        });
        for (AMatchPlayerState* Player : Participants)
        {
            if (!Entries.ContainsByPredicate([Player](const TObjectPtr<UScorecardEntryObject>& Item)
                { return Item->SourcePlayer == Player; }))
            {
                UScorecardEntryObject* Item = NewObject<UScorecardEntryObject>(this);
                Item->SourcePlayer = Player;
                Entries.Add(Item);
            }
        }
        bRosterDirty = false;
        bOrderDirty = true;
    }

    for (UScorecardEntryObject* Item : Entries)
    {
        const AMatchPlayerState* Player = Item->SourcePlayer.Get();
        if (!Player) continue;
        FScorecardPlayerRow Row;
        Row.PlayerId = Player->GetPlayerId();
        Row.Username = Player->GetPlayerName();
        Row.Stats = Player->GetScorecardStats();
        Item->Update(Row, Player == LocalPlayer, Item->bAlternateStripe);
    }
    if (bOrderDirty)
    {
        Entries.Sort([](const TObjectPtr<UScorecardEntryObject>& A, const TObjectPtr<UScorecardEntryObject>& B)
            { return Scorecard::IsBefore(A->Row, B->Row); });
        UpdateListOrder();
        bOrderDirty = false;
    }
    TextBlock_Status->SetText(Entries.IsEmpty() ? NSLOCTEXT("Scorecard", "Waiting", "Waiting for players...") : FText::GetEmpty());
    TextBlock_Status->SetVisibility(Entries.IsEmpty() ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
}

void UScorecardWidget::UpdateListOrder()
{
    TArray<UObject*> Items;
    for (int32 Index = 0; Index < Entries.Num(); ++Index)
    {
        UScorecardEntryObject* Item = Entries[Index];
        Item->Update(Item->Row, Item->bLocalPlayer, (Index % 2) != 0);
        Items.Add(Item);
    }
    if (ListView_Players->GetListItems() != Items) ListView_Players->SetListItems(Items);
}

void UScorecardWidget::StopLiveUpdates()
{
    bLiveMode = false;
    if (GetWorld()) GetWorld()->GetTimerManager().ClearTimer(RefreshTimer);
    if (SourceGameState.IsValid()) SourceGameState->OnScorecardRosterChanged.RemoveAll(this);
    for (auto& Player : SubscribedPlayers)
        if (Player.IsValid()) Player->OnScorecardPlayerChanged.RemoveAll(this);
    SubscribedPlayers.Reset();
}

void UScorecardWidget::ShowFinal(AMatchGameState* GameState)
{
    if (!IsValid(GameState) || !GameState->GetPostMatchResults().bFinalized) return;
    if (bFinalMode && SourceGameState == GameState) { RefreshLocalIdentity(); RefreshCountdown(); return; }
    StopLiveUpdates();
    SourceGameState = GameState;
    FinalResults = GameState->GetPostMatchResults();
    bFinalMode = true;
    TArray<TObjectPtr<UScorecardEntryObject>> FinalEntries;
    for (const FScorecardPlayerRow& Row : FinalResults.Players)
    {
        auto* Existing = Entries.FindByPredicate([&Row](const TObjectPtr<UScorecardEntryObject>& Item)
            { return Item->Row.PlayerId == Row.PlayerId; });
        UScorecardEntryObject* Item = Existing ? Existing->Get() : NewObject<UScorecardEntryObject>(this);
        Item->SourcePlayer.Reset();
        Item->Update(Row, false, false);
        FinalEntries.Add(Item);
    }
    Entries = MoveTemp(FinalEntries);
    RefreshLocalIdentity();
    UpdateListOrder();
    SetVisibility(ESlateVisibility::Visible);
    const bool bNoContest = FinalResults.Players.IsEmpty()
        || FinalResults.Players[0].Outcome == EScorecardOutcome::NoContest;
    TextBlock_Status->SetText(bNoContest ? NSLOCTEXT("Scorecard", "NoContest", "No contest")
        : NSLOCTEXT("Scorecard", "FinalResults", "Final results"));
    TextBlock_Status->SetVisibility(ESlateVisibility::HitTestInvisible);
    TextBlock_ReturnCountdown->SetVisibility(ESlateVisibility::HitTestInvisible);
    LastCountdownSeconds = INDEX_NONE;
    bCountdownClockReady = false;
    RefreshCountdown();
}

void UScorecardWidget::RefreshLocalIdentity()
{
    const APlayerController* PC = GetOwningPlayer();
    AMatchPlayerState* Local = PC ? PC->GetPlayerState<AMatchPlayerState>() : nullptr;
    if (bLiveMode) { QueueRefresh(); return; }
    if (!bFinalMode) return;
    if (FinalIdentityPlayer.Get() != Local)
    {
        if (FinalIdentityPlayer.IsValid()) FinalIdentityPlayer->OnScorecardPlayerChanged.RemoveAll(this);
        FinalIdentityPlayer = Local;
        if (Local) Local->OnScorecardPlayerChanged.AddUObject(this, &ThisClass::OnFinalIdentityChanged);
    }
    for (UScorecardEntryObject* Item : Entries)
        Item->Update(Item->Row, Local && Local->GetPlayerId() == Item->Row.PlayerId, Item->bAlternateStripe);
    if (MatchResultBanner) MatchResultBanner->ShowResults(FinalResults, Local ? Local->GetPlayerId() : INDEX_NONE);
}

void UScorecardWidget::OnFinalIdentityChanged(AMatchPlayerState* Player, bool bOrderMayChange)
{
    // Local identity can resolve the highlight/banner; final values stay frozen.
    RefreshLocalIdentity();
}

void UScorecardWidget::RefreshCountdown()
{
    if (!bFinalMode || !SourceGameState.IsValid()) return;
    if (const auto* Local = ULocalPlayer::GetSubsystem<UDSLocalPlayerSubsystem>(GetOwningLocalPlayer()))
    {
        const FString SaveStatus = Local->GetMatchSaveStatus(FinalResults.MatchId.ToString(EGuidFormats::Digits).ToLower());
        if (!SaveStatus.IsEmpty()) TextBlock_Status->SetText(FText::FromString(TEXT("Final results\n") + SaveStatus));
    }
    ADSPlayerController* PC = GetOwningPlayer<ADSPlayerController>();
    const AMatchTimingState* TimingState = PC ? PC->GetMatchTimingState() : nullptr;
    double ServerNow = 0.0;
    if (!TimingState || !FinalResults.MatchId.IsValid()
        || TimingState->GetSnapshot().MatchId != FinalResults.MatchId || !PC->GetMatchServerTime(ServerNow))
    {
        if (bCountdownClockReady || LastCountdownSeconds == INDEX_NONE)
            TextBlock_ReturnCountdown->SetText(SynchronizingCountdownText);
        bCountdownClockReady = false;
        LastCountdownSeconds = -2;
        return;
    }
    const int32 Seconds = FMath::Max(0, FMath::CeilToInt32(FinalResults.ReturnToLobbyServerTime - ServerNow));
    if (bCountdownClockReady && LastCountdownSeconds == Seconds) return;
    bCountdownClockReady = true;
    LastCountdownSeconds = Seconds;
    FFormatNamedArguments Args;
    Args.Add(TEXT("Seconds"), FText::AsNumber(Seconds));
    TextBlock_ReturnCountdown->SetText(FText::Format(ReturnCountdownFormat, Args));
}

void UScorecardWidget::HideScorecard()
{
    if (MatchResultBanner) MatchResultBanner->HideResult();
    StopLiveUpdates();
    if (FinalIdentityPlayer.IsValid()) FinalIdentityPlayer->OnScorecardPlayerChanged.RemoveAll(this);
    FinalIdentityPlayer.Reset();
    LastCountdownSeconds = INDEX_NONE;
    bCountdownClockReady = false;
    bFinalMode = false;
    SetVisibility(ESlateVisibility::Collapsed);
}

void UScorecardWidget::ScrollPage(int32 Direction)
{
    if (!bLiveMode && !bFinalMode) return;
    const float MaxOffset = FMath::Max(0, Entries.Num() - 6);
    ListView_Players->SetScrollOffset(FMath::Clamp(ListView_Players->GetScrollOffset() + Direction * 6.f, 0.f, MaxOffset));
}

FReply UScorecardWidget::NativeOnKeyDown(const FGeometry& Geometry, const FKeyEvent& Event)
{
    if (bFinalMode)
    {
        if (Event.GetKey() == EKeys::PageUp) { ScrollPage(-1); return FReply::Handled(); }
        if (Event.GetKey() == EKeys::PageDown) { ScrollPage(1); return FReply::Handled(); }
        if (Event.GetKey() == EKeys::Tab) return FReply::Handled();
    }
    return Super::NativeOnKeyDown(Geometry, Event);
}

void UScorecardWidget::NativeDestruct()
{
    HideScorecard();
    Super::NativeDestruct();
}

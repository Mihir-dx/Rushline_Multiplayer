#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Blueprint/WidgetTree.h"
#include "Components/TextBlock.h"
#include "Engine/Engine.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "Game/MatchGameState.h"
#include "Game/ShooterGameModeBase.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Player/DSPlayerController.h"
#include "Player/MatchPlayerState.h"
#include "UI/Match/MatchPreparationWidget.h"
#include "UI/Scorecard/ScorecardWidget.h"
#include "UI/ShooterHUD.h"
#include "UObject/UnrealType.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMatchTimingWidgetTest, "FPSTemplate.MatchTiming.WidgetStatesAndScorecardDeadline",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMatchTimingWidgetTest::RunTest(const FString& Parameters)
{
    struct FTestWorld
    {
        UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
        FTestWorld() { GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World); }
        ~FTestWorld() { World->DestroyWorld(false); GEngine->DestroyWorldContext(World); }
    } Context;
    AMatchGameState* State = Context.World->SpawnActor<AMatchGameState>();
    Context.World->SetGameState(State);
    AShooterGameModeBase* Mode = Context.World->SpawnActor<AShooterGameModeBase>();
    Mode->GameState = State;
    Mode->Timing.MatchId = FGuid::NewGuid();
    Mode->Timing.ExpectedPlayers = 3;
    Mode->Timing.ReadyPlayers = 1;
    Mode->TimingState = Context.World->SpawnActor<AMatchTimingState>();
    Mode->PublishTiming();
    ADSPlayerController* PC = Context.World->SpawnActor<ADSPlayerController>();
    PC->bAutoShowLobbyControls = false;
    ULocalPlayer* LocalPlayer = NewObject<ULocalPlayer>(GEngine);
    PC->Player = LocalPlayer;
    LocalPlayer->PlayerController = PC;
    Context.World->AddController(PC);
    PC->SetPlayerState(Context.World->SpawnActor<AMatchPlayerState>());

    // Only the test supplies transient controls; production requires the user's Widget Blueprint.
    FScopedAllowAbstractClassAllocation AllowAbstractForTest;
    UMatchPreparationWidget* Preparation = NewObject<UMatchPreparationWidget>(Context.World);
    Preparation->TextBlock_Status = NewObject<UTextBlock>(Preparation);
    Preparation->TextBlock_Countdown = NewObject<UTextBlock>(Preparation);
    Preparation->TextBlock_PlayerCount = NewObject<UTextBlock>(Preparation);
    Preparation->SetOwningPlayer(PC);
    if (!TestTrue(TEXT("Widget has a valid local player context"), Preparation->GetOwningPlayer() == PC)) return false;
    Preparation->Initialize();
    if (!TestTrue(TEXT("Bound controls initialized"), Preparation->bBindingsReady)) return false;
    Preparation->RefreshTiming();
    TestEqual(TEXT("Waiting status is configurable Blueprint text"), Preparation->TextBlock_Status->GetText().ToString(), Preparation->WaitingForPlayersText.ToString());
    TestEqual(TEXT("Readiness count uses the captured roster"), Preparation->TextBlock_PlayerCount->GetText().ToString(), FString(TEXT("1 / 3 players ready")));
    TestTrue(TEXT("Waiting does not display an already-running timer"), Preparation->TextBlock_Countdown->GetVisibility() == ESlateVisibility::Collapsed);
    Mode->StartTimedPhase(EMatchStatus::PreMatch, 5.f);
    Preparation->RefreshTiming();
    TestEqual(TEXT("Get Ready is displayed when the server starts the phase"), Preparation->TextBlock_Status->GetText().ToString(), Preparation->GetReadyText.ToString());
    TestEqual(TEXT("Initial whole-second display is five"), Preparation->TextBlock_Countdown->GetText().ToString(), FString(TEXT("5")));
    Mode->Timing.Deadline = FPlatformTime::Seconds() - .1;
    Mode->PublishTiming();
    Preparation->RefreshTiming();
    TestEqual(TEXT("Expired warm-up clamps to zero"), Preparation->TextBlock_Countdown->GetText().ToString(), FString(TEXT("0")));
    Mode->Timing.bPreparationFailed = true;
    Mode->Timing.FailureReason = EMatchPreparationFailure::LoadingTimedOut;
    Mode->PublishTiming();
    Preparation->RefreshTiming();
    TestEqual(TEXT("Loading failure has a clear, editable message"), Preparation->TextBlock_Status->GetText().ToString(), Preparation->LoadingTimedOutText.ToString());
    Mode->Timing.FailureReason = EMatchPreparationFailure::TravelFailed;
    Mode->Timing.Phase = EMatchStatus::SeamlessTravelling;
    Mode->Timing.Deadline = FPlatformTime::Seconds() + 4.9;
    Mode->PublishTiming();
    Preparation->RefreshTiming();
    TestTrue(TEXT("Retry countdown is visible even in the travelling phase"), Preparation->TextBlock_Countdown->GetVisibility() != ESlateVisibility::Collapsed);
    TestEqual(TEXT("Retry tells the player how long to wait"), Preparation->TextBlock_Countdown->GetText().ToString(), FString(TEXT("Retrying in 5...")));
    TestTrue(TEXT("Readiness count stays hidden during recovery"), Preparation->TextBlock_PlayerCount->GetVisibility() == ESlateVisibility::Collapsed);
    Mode->Timing.Deadline = FPlatformTime::Seconds() - .1;
    Mode->PublishTiming();
    Preparation->RefreshTiming();
    TestEqual(TEXT("Retry display clamps after a client stall"), Preparation->TextBlock_Countdown->GetText().ToString(), FString(TEXT("Retrying in 0...")));
    Mode->Timing.bReturningToMainMenu = true;
    Mode->Timing.Deadline = FPlatformTime::Seconds() + 2.9;
    Mode->PublishTiming();
    Preparation->RefreshTiming();
    TestEqual(TEXT("Exhaustion explains where the player is going"), Preparation->TextBlock_Status->GetText().ToString(), Preparation->ReturningToMainMenuText.ToString());
    TestEqual(TEXT("Main menu fallback has a countdown"), Preparation->TextBlock_Countdown->GetText().ToString(), FString(TEXT("Main menu in 3...")));
    Mode->Timing.bReturningToMainMenu = false;
    Mode->Timing.bPreparationFailed = false;
    Mode->Timing.FailureReason = EMatchPreparationFailure::None;
    Mode->Timing.Phase = Mode->MatchStatus = EMatchStatus::Match;
    Mode->PublishTiming();
    Preparation->RefreshTiming();
    TestTrue(TEXT("Preparation panel disappears during gameplay"), Preparation->GetVisibility() == ESlateVisibility::Collapsed);

    UClass* ScorecardClass = LoadClass<UScorecardWidget>(nullptr, TEXT("/Game/Blueprints/UI/Scorecard/WBP_Scorecard.WBP_Scorecard_C"));
    if (!TestNotNull(TEXT("Existing scorecard Blueprint loads with new native code"), ScorecardClass)) return false;
    UScorecardWidget* Scorecard = NewObject<UScorecardWidget>(Context.World, ScorecardClass);
    Scorecard->SetOwningPlayer(PC);
    Scorecard->Initialize();
    Mode->PostMatchTimer.CountdownTime = 15.f;
    Mode->OnCountdownTimerFinished(ECountdownTimerType::Match);
    TestEqual(TEXT("Frozen scorecard uses the actual server travel deadline"), State->GetPostMatchResults().ReturnToLobbyServerTime, Mode->GetReturnToLobbyDeadline());
    TestTrue(TEXT("Results retain the same match identity as timing"), State->GetPostMatchResults().MatchId == Mode->Timing.MatchId);
    Scorecard->ShowFinal(State);
    TestEqual(TEXT("Existing return label uses the synchronized countdown"), Scorecard->TextBlock_ReturnCountdown->GetText().ToString(), FString(TEXT("Returning to lobby in 15s")));
    Scorecard->FinalResults.ReturnToLobbyServerTime = FPlatformTime::Seconds() - 10.0;
    Scorecard->RefreshCountdown();
    TestEqual(TEXT("Post-match label never bounces after expiry"), Scorecard->TextBlock_ReturnCountdown->GetText().ToString(), FString(TEXT("Returning to lobby in 0s")));
    FActorSpawnParameters HUDParams;
    HUDParams.Owner = PC;
    AShooterHUD* HUD = Context.World->SpawnActor<AShooterHUD>(HUDParams);
    if (!HUD->IsActorInitialized()) HUD->PostInitializeComponents();
    HUD->MatchPresentationWorld = Context.World;
    HUD->bMatchPresentationTravelling = true;
    HUD->MatchPreparationWidget = Preparation;
    HUD->MatchPreparationWidgetClass = Preparation->GetClass();
    HUD->ScorecardWidget = Scorecard;
    Mode->Timing.bPreparationFailed = true;
    Mode->Timing.FailureReason = EMatchPreparationFailure::TravelFailed;
    Mode->Timing.Phase = EMatchStatus::SeamlessTravelling;
    Mode->Timing.Deadline = FPlatformTime::Seconds() + 4.9;
    Mode->PublishTiming();
    HUD->RefreshMatchTiming();
    TestFalse(TEXT("Failed travel releases the HUD's travel latch"), HUD->bMatchPresentationTravelling);
    TestTrue(TEXT("The final scorecard cannot obscure recovery"), Scorecard->GetVisibility() == ESlateVisibility::Collapsed);
    TestTrue(TEXT("The preparation panel is restored"), Preparation->GetVisibility() != ESlateVisibility::Collapsed);
    TestEqual(TEXT("HUD refresh drives the visible retry countdown"), Preparation->TextBlock_Countdown->GetText().ToString(), FString(TEXT("Retrying in 5...")));
    Mode->Timing.bPreparationFailed = false;
    Mode->PublishTiming();
    HUD->RefreshMatchTiming();
    TestTrue(TEXT("Successful retry removes the recovery display"), Preparation->GetVisibility() == ESlateVisibility::Collapsed);
    HUD->MatchPreparationWidget = nullptr;
    HUD->ScorecardWidget = nullptr;
    Mode->Timing.MatchId = FGuid::NewGuid();
    Mode->PublishTiming();
    Scorecard->RefreshCountdown();
    TestEqual(TEXT("A different travel cycle cannot supply time to old results"), Scorecard->TextBlock_ReturnCountdown->GetText().ToString(), Scorecard->SynchronizingCountdownText.ToString());
    Scorecard->HideScorecard();
    Preparation->NativeDestruct();

    // Read the existing assets to make the editor guide specific to this project.
    FString Inspection;
    if (UClass* ModeClass = LoadClass<ADS_MatchGameMode>(nullptr, TEXT("/Game/Blueprints/Game/BP_ShooterGameModeBase.BP_ShooterGameModeBase_C")))
    {
        const ADS_MatchGameMode* Defaults = ModeClass->GetDefaultObject<ADS_MatchGameMode>();
        Inspection += FString::Printf(TEXT("PreMatch=%.3f Match=%.3f PostMatch=%.3f LoadingTimeout=%.3f\n"),
            Defaults->PreMatchTimer.CountdownTime, Defaults->MatchTimer.CountdownTime,
            Defaults->PostMatchTimer.CountdownTime, Defaults->PlayerLoadingTimeout);
        Inspection += FString::Printf(TEXT("HUD=%s Controller=%s GameState=%s Lobby=%s\n"),
            *GetPathNameSafe(Defaults->HUDClass), *GetPathNameSafe(Defaults->PlayerControllerClass),
            *GetPathNameSafe(Defaults->GameStateClass), *Defaults->LobbyMap.ToString());
    }
    if (UClass* HUDClass = LoadClass<AShooterHUD>(nullptr, TEXT("/Game/Blueprints/UI/BP_ShooterHUD.BP_ShooterHUD_C")))
    {
        const FClassProperty* Property = FindFProperty<FClassProperty>(HUDClass, TEXT("MatchPreparationWidgetClass"));
        Inspection += FString::Printf(TEXT("MatchPreparationWidgetClass=%s\n"),
            Property ? *GetPathNameSafe(Property->GetObjectPropertyValue_InContainer(HUDClass->GetDefaultObject())) : TEXT("missing property"));
    }
    if (UClass* OverlayClass = LoadClass<UUserWidget>(nullptr, TEXT("/Game/Blueprints/UI/WBP_ShooterOverlay.WBP_ShooterOverlay_C")))
    {
        UUserWidget* Overlay = NewObject<UUserWidget>(Context.World, OverlayClass);
        Overlay->Initialize();
        TFunction<void(UUserWidget*, const FString&)> InspectWidget;
        InspectWidget = [&](UUserWidget* Widget, const FString& Prefix)
        {
            if (!Widget->WidgetTree) return;
            Widget->WidgetTree->ForEachWidget([&](UWidget* Child)
            {
                const UTextBlock* Text = Cast<UTextBlock>(Child);
                Inspection += FString::Printf(TEXT("%s%s : %s%s\n"), *Prefix, *Child->GetName(),
                    *Child->GetClass()->GetName(), Text ? *FString::Printf(TEXT(" text=\"%s\""), *Text->GetText().ToString()) : TEXT(""));
                if (UUserWidget* Nested = Cast<UUserWidget>(Child)) InspectWidget(Nested, Prefix + TEXT("  "));
            });
        };
        InspectWidget(Overlay, TEXT(""));
    }
    const FString OutputDir = FPaths::ProjectSavedDir() / TEXT("MatchTiming-20261006");
    IFileManager::Get().MakeDirectory(*OutputDir, true);
    FFileHelper::SaveStringToFile(Inspection, *(OutputDir / TEXT("asset-inspection.txt")));
    return true;
}

#endif

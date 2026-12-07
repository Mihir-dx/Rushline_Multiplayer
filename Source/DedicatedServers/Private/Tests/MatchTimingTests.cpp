#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Game/DS_GameInstanceSubsystem.h"
#include "Game/DS_MatchGameMode.h"
#include "Game/MatchTimingState.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/GameState.h"
#include "Player/DSPlayerController.h"
#include "UI/Timers/TimerWidget.h"
#include <limits>

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMatchClockTest, "DedicatedServers.MatchTiming.ClockStallsLatencyAndTravel",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMatchClockTest::RunTest(const FString& Parameters)
{
    const FGuid MatchId = FGuid::NewGuid();
    FMatchClock A, B;
    A.Reset(MatchId);
    B.Reset(MatchId);
    TestFalse(TEXT("No estimate before the first fresh sample"), A.IsValid());
    TestTrue(TEXT("First client synchronizes"), A.ApplySample(MatchId, 100.0, 100.04, 1000.02));
    TestTrue(TEXT("Second client has an independent local clock and latency"), B.ApplySample(MatchId, 200.0, 200.12, 1000.06));
    TestTrue(TEXT("Both clients agree at the same server instant"), FMath::IsNearlyEqual(A.Now(107.0), B.Now(207.0), .00001));
    TestTrue(TEXT("A seven-second rendering stall does not slow the clock"), FMath::IsNearlyEqual(A.Now(107.0), 1007.0, .00001));
    FMatchTimingSnapshot Snapshot;
    Snapshot.Deadline = 1015.0;
    TestEqual(TEXT("Countdown catches up on the first resumed frame"), FMath::CeilToInt32(Snapshot.Remaining(A.Now(107.0))), 8);
    TestFalse(TEXT("Reply queued through a stall is rejected"), A.ApplySample(MatchId, 100.1, 107.0, 1000.12));
    TestTrue(TEXT("Rejected sample leaves the good anchor intact"), FMath::IsNearlyEqual(A.Now(107.0), 1007.0, .00001));
    TestTrue(TEXT("Fresh post-stall sample recovers"), A.ApplySample(MatchId, 108.0, 108.04, 1008.02));
    TestFalse(TEXT("Out-of-order response cannot replace the clock"), A.ApplySample(MatchId, 107.9, 108.06, 1007.98));
    TestFalse(TEXT("Latency outlier is rejected"), A.ApplySample(MatchId, 108.1, 108.8, 1008.12));
    TestFalse(TEXT("Non-finite timestamp is rejected"), A.ApplySample(MatchId, 109.0, 109.04, std::numeric_limits<double>::quiet_NaN()));
    TestFalse(TEXT("Negative round-trip is rejected"), A.ApplySample(MatchId, 109.0, 108.9, 1009.0));
    TestEqual(TEXT("Expired countdown cannot become positive again"), Snapshot.Remaining(A.Now(130.0)), 0.0);
    const FGuid NextMatchId = FGuid::NewGuid();
    A.Reset(NextMatchId);
    TestFalse(TEXT("Travel discards the previous estimate"), A.IsValid());
    TestFalse(TEXT("Reply from the old match cannot initialize the new one"), A.ApplySample(MatchId, 140.0, 140.04, 1040.02));
    TestTrue(TEXT("The next match synchronizes independently"), A.ApplySample(NextMatchId, 140.1, 140.14, 1040.12));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPreMatchTickTest, "DedicatedServers.MatchTiming.PreMatchAudio",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPreMatchTickTest::RunTest(const FString& Parameters)
{
    FPreMatchCountdownAudio Audio;
    FMatchTimingSnapshot State;
    State.Phase = EMatchStatus::PreMatch;
    State.Deadline = 10.;
    TestFalse(TEXT("Silent above three"), Audio.Consume(State, 6.99));
    for (int32 Time = 7; Time <= 9; ++Time)
    {
        TestTrue(TEXT("One tick at the visible second"), Audio.Consume(State, Time + .02));
        TestFalse(TEXT("No duplicate on a later frame"), Audio.Consume(State, Time + .04));
        TestFalse(TEXT("Clock correction cannot repeat tick"), Audio.Consume(State, Time - .02));
    }
    TestFalse(TEXT("No start hit at zero"), Audio.Consume(State, 10.));
    State.Deadline = 20.;
    TestFalse(TEXT("Skip expired onset after stall"), Audio.Consume(State, 18.8));
    TestTrue(TEXT("Recover on next beat"), Audio.Consume(State, 19.01));
    State.Deadline = 30.;
    State.bPreparationFailed = true;
    TestFalse(TEXT("Failed preparation is quiet"), Audio.Consume(State, 27.));
    State.bPreparationFailed = false;
    State.Phase = EMatchStatus::Match;
    TestFalse(TEXT("Gameplay is quiet"), Audio.Consume(State, 27.));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCountdownFormattingTest, "DedicatedServers.MatchTiming.CountdownFormattingBoundaries",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCountdownFormattingTest::RunTest(const FString& Parameters)
{
    UTimerWidget* Widget = NewObject<UTimerWidget>();
    Widget->bShowCentiSeconds = false;
    TestEqual(TEXT("Five seconds remains five until the boundary"), Widget->FormatTimeAsString(4.9f), FString(TEXT("00:05")));
    TestEqual(TEXT("Positive fraction displays one"), Widget->FormatTimeAsString(.01f), FString(TEXT("00:01")));
    TestEqual(TEXT("Exact zero"), Widget->FormatTimeAsString(0.f), FString(TEXT("00:00")));
    TestEqual(TEXT("Negative time clamps instead of bouncing upward"), Widget->FormatTimeAsString(-1.2f), FString(TEXT("00:00")));
    TestEqual(TEXT("Whole minute carry"), Widget->FormatTimeAsString(59.9f), FString(TEXT("01:00")));
    TestEqual(TEXT("Fraction after a minute"), Widget->FormatTimeAsString(60.1f), FString(TEXT("01:01")));
    TestEqual(TEXT("Carry at an hour"), Widget->FormatTimeAsString(3599.9f), FString(TEXT("60:00")));
    Widget->bCanBeNegative = true;
    TestEqual(TEXT("Opt-in signed timers preserve truncation"), Widget->FormatTimeAsString(-61.9f), FString(TEXT("-01:01")));
    Widget->bCanBeNegative = false;
    Widget->bShowCentiSeconds = true;
    TestEqual(TEXT("Centisecond display still works"), Widget->FormatTimeAsString(61.25f), FString(TEXT("01:01.25")));
    TestEqual(TEXT("Negative centiseconds clamp"), Widget->FormatTimeAsString(-61.25f), FString(TEXT("00:00.00")));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMatchPreparationTest, "DedicatedServers.MatchTiming.ExpectedRosterReadinessTimeoutAndDisconnect",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMatchPreparationTest::RunTest(const FString& Parameters)
{
    struct FTestWorld
    {
        UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
        FTestWorld() { GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World); }
        ~FTestWorld() { World->DestroyWorld(false); GEngine->DestroyWorldContext(World); }
    } Current, Previous;
    UGameInstance* Instance = NewObject<UGameInstance>(GEngine);
    UDS_GameInstanceSubsystem* Subsystem = NewObject<UDS_GameInstanceSubsystem>(Instance);
    ADS_MatchGameMode* Mode = Current.World->SpawnActor<ADS_MatchGameMode>();
    Mode->GameState = Current.World->SpawnActor<AGameState>();
    Current.World->SetGameState(Mode->GameState);
    Mode->MatchSubsystem = Subsystem;
    Mode->TimingState = Current.World->SpawnActor<AMatchTimingState>();
    Mode->MatchTimer.CountdownTime = 60.f;
    Mode->MatchTimer.CountdownUpdateInterval = 1.f;
    Mode->PostMatchTimer.CountdownTime = 15.f;
    Mode->bLifecycleStarted = true;

    auto Join = [&](UWorld* World, bool bPossess)
    {
        ADSPlayerController* PC = World->SpawnActor<ADSPlayerController>();
        PC->bAutoShowLobbyControls = false;
        PC->SetPlayerState(World->SpawnActor<APlayerState>());
        Subsystem->RegisterConnection(PC);
        if (bPossess) PC->Possess(World->SpawnActor<APawn>());
        return PC;
    };
    ADSPlayerController* A = Join(Current.World, true);
    ADSPlayerController* B = Join(Current.World, false);
    ADSPlayerController* Loading = Join(Previous.World, true);
    ADSPlayerController* Spectator = Join(Current.World, false);
    Spectator->GetPlayerState<APlayerState>()->SetIsOnlyASpectator(true);
    Subsystem->CaptureMatchRoster(2);
    int32 Minimum = 0;
    Mode->ExpectedPlayers = Subsystem->ConsumeMatchRoster(Minimum);
    Mode->MinimumMatchPlayers = Minimum;
    Mode->bCapturedLobbyRoster = true;
    TestEqual(TEXT("Captured roster excludes spectators"), Mode->ExpectedPlayers.Num(), 3);
    TestTrue(TEXT("Roster can only be consumed once"), Subsystem->ConsumeMatchRoster(Minimum).IsEmpty());

    auto ResetRound = [&]()
    {
        Mode->Timing = FMatchTimingSnapshot();
        Mode->Timing.MatchId = FGuid::NewGuid();
        Mode->MatchStatus = EMatchStatus::WaitingForPlayers;
        Mode->ReadyAcknowledgements.Reset();
        Mode->LoadingDeadline = FPlatformTime::Seconds() + 30.0;
        Mode->PublishTiming();
    };
    ResetRound();
    const FGuid Id = Mode->Timing.MatchId;
    Mode->ReportClientReady(A, Id);
    Mode->ReportClientReady(B, Id); // Pawn is not ready yet; a retry is required.
    Mode->ReportClientReady(Loading, Id); // Controller has not moved into the match world.
    Mode->UpdatePreparation(FPlatformTime::Seconds());
    TestEqual(TEXT("Only the first arrival is ready"), Mode->Timing.ReadyPlayers, 1);
    TestTrue(TEXT("First arrival cannot start the warm-up"), Mode->MatchStatus == EMatchStatus::WaitingForPlayers);
    TestEqual(TEXT("Player in the previous world is still expected"), Mode->Timing.ExpectedPlayers, 3);
    B->Possess(Current.World->SpawnActor<APawn>());
    Mode->ReportClientReady(B, FGuid::NewGuid());
    TestFalse(TEXT("Wrong match cannot acknowledge readiness"), Mode->ReadyAcknowledgements.Contains(B->LobbyJoinSequence));
    Mode->ReportClientReady(B, Id);
    Mode->UpdatePreparation(FPlatformTime::Seconds());
    TestEqual(TEXT("Retry after possession is accepted"), Mode->Timing.ReadyPlayers, 2);
    TestTrue(TEXT("Still waits for the slower third player"), Mode->MatchStatus == EMatchStatus::WaitingForPlayers);

    ADSPlayerController* Arrived = Current.World->SpawnActor<ADSPlayerController>();
    Arrived->bAutoShowLobbyControls = false;
    Arrived->SetPlayerState(Current.World->SpawnActor<APlayerState>());
    Arrived->LobbyJoinSequence = Loading->LobbyJoinSequence;
    Subsystem->TransferConnection(Loading, Arrived);
    Arrived->Possess(Current.World->SpawnActor<APawn>());
    Mode->ReportClientReady(Arrived, Id);
    Mode->UpdatePreparation(FPlatformTime::Seconds());
    TestTrue(TEXT("Warm-up begins only after all three are ready"), Mode->MatchStatus == EMatchStatus::PreMatch);
    TestEqual(TEXT("Warm-up uses the editable five-second default"), Mode->Timing.Duration, 5.f);
    TestTrue(TEXT("Deadline starts now, not at first arrival"), Mode->Timing.Remaining(FPlatformTime::Seconds()) > 4.8);
    Mode->Tick(100.f);
    TestTrue(TEXT("Large simulation delta cannot skip the real deadline"), Mode->MatchStatus == EMatchStatus::PreMatch);
    Mode->Timing.Deadline = FPlatformTime::Seconds() - .01;
    Mode->Tick(0.f);
    TestTrue(TEXT("Server deadline enables the match"), Mode->MatchStatus == EMatchStatus::Match);
    Mode->OnCountdownTimerFinished(ECountdownTimerType::Match);
    TestTrue(TEXT("Match end publishes the post-match phase"), Mode->MatchStatus == EMatchStatus::PostMatch);
    TestEqual(TEXT("Return travel uses the published deadline"), Mode->GetReturnToLobbyDeadline(), Mode->TimingState->GetSnapshot().Deadline);
    TestTrue(TEXT("Post-match duration begins at match end"), Mode->Timing.Remaining(FPlatformTime::Seconds()) > 14.8);

    ResetRound();
    Mode->ReportClientReady(A, Id);
    TestTrue(TEXT("Previous round readiness does not leak into the next"), Mode->ReadyAcknowledgements.IsEmpty());
    Mode->ReportClientReady(A, Mode->Timing.MatchId);
    Mode->LoadingDeadline = FPlatformTime::Seconds() - .01;
    Mode->UpdatePreparation(FPlatformTime::Seconds());
    TestTrue(TEXT("Loading timeout cancels preparation"), Mode->Timing.bPreparationFailed);
    TestTrue(TEXT("Timeout has a UI reason"), Mode->Timing.FailureReason == EMatchPreparationFailure::LoadingTimedOut);
    TestTrue(TEXT("Timeout never enters match or final-results phase"), Mode->MatchStatus == EMatchStatus::WaitingForPlayers);

    ResetRound();
    Mode->ReportClientReady(A, Mode->Timing.MatchId);
    Mode->ReportClientReady(B, Mode->Timing.MatchId);
    Mode->ReportClientReady(Arrived, Mode->Timing.MatchId);
    Mode->LoadingDeadline = FPlatformTime::Seconds() - .01;
    Mode->UpdatePreparation(FPlatformTime::Seconds());
    TestTrue(TEXT("All-ready reports arriving after the deadline cannot bypass the timeout"), Mode->Timing.bPreparationFailed);

    ResetRound();
    Subsystem->ForgetConnection(Arrived);
    Mode->ReportClientReady(A, Mode->Timing.MatchId);
    Mode->ReportClientReady(B, Mode->Timing.MatchId);
    Mode->PreMatchTimer.CountdownTime = 7.f;
    Mode->UpdatePreparation(FPlatformTime::Seconds());
    TestEqual(TEXT("Actual departure reduces the expected group"), Mode->Timing.ExpectedPlayers, 2);
    TestTrue(TEXT("Two ready survivors can start"), Mode->MatchStatus == EMatchStatus::PreMatch);
    TestEqual(TEXT("Editing GameMode changes the duration without compensation"), Mode->Timing.Duration, 7.f);
    // The minimal world does not initialize duplicated inactive PlayerStates for play.
    // Exercise our real Logout path without the engine's unrelated reconnection cache.
    B->GetPlayerState<APlayerState>()->SetIsFromPreviousLevel(true);
    Mode->Logout(B);
    Mode->Tick(0.f);
    TestTrue(TEXT("Departure below minimum cancels during Get Ready"), Mode->Timing.bPreparationFailed);
    TestTrue(TEXT("Disconnect reason is distinguishable from a timeout"), Mode->Timing.FailureReason == EMatchPreparationFailure::NotEnoughPlayers);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMatchReturnRecoveryTest, "DedicatedServers.MatchTiming.BoundedLobbyReturnRecovery",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMatchReturnRecoveryTest::RunTest(const FString& Parameters)
{
    struct FTestInstance
    {
        UGameInstance* Instance = NewObject<UGameInstance>(GEngine);
        UWorld* World = nullptr;
        FTestInstance()
        {
            Instance->InitializeStandalone();
            World = Instance->GetWorld();
        }
        ~FTestInstance()
        {
            Instance->Shutdown();
            World->DestroyWorld(false);
            GEngine->DestroyWorldContext(World);
        }
    } Context;
    UDS_GameInstanceSubsystem* Subsystem = Context.Instance->GetSubsystem<UDS_GameInstanceSubsystem>();
    if (!TestNotNull(TEXT("Game instance owns the travel watchdog"), Subsystem)) return false;
    ADS_MatchGameMode* Mode = Context.World->SpawnActor<ADS_MatchGameMode>();
    Mode->GameState = Context.World->SpawnActor<AGameState>();
    Context.World->SetGameState(Mode->GameState);
    Mode->MatchSubsystem = Subsystem;
    Mode->TimingState = Context.World->SpawnActor<AMatchTimingState>();
    Mode->Timing.MatchId = FGuid::NewGuid();
    Mode->bLifecycleStarted = true;
    Mode->LobbyMap.Reset();
    AddExpectedError(TEXT("Travel destination is missing or unavailable"), EAutomationExpectedErrorFlags::Contains, 4);
    AddExpectedError(TEXT("lobby return exhausted"), EAutomationExpectedErrorFlags::Contains, 2);

    Mode->ReturnToLobby();
    TestEqual(TEXT("Initial travel counts toward the three-attempt limit"), Mode->ReturnAttempts, 1);
    TestTrue(TEXT("Failed destination publishes a visible retry"), Mode->Timing.bPreparationFailed);
    TestEqual(TEXT("UI and retry share their deadline"), Mode->TimingState->GetSnapshot().Deadline, Mode->RecoveryDeadline);
    TestTrue(TEXT("Retry starts at five seconds"), Mode->Timing.Remaining(FPlatformTime::Seconds()) > 4.8);
    const double OverallDeadline = Subsystem->LobbyReturnDeadline;
    Subsystem->BeginLobbyReturnTimeout(OverallDeadline + 100.0);
    TestEqual(TEXT("Further requests cannot extend the watchdog"), Subsystem->LobbyReturnDeadline, OverallDeadline);
    Mode->Tick(100.f);
    TestEqual(TEXT("Simulation delta cannot advance the retry"), Mode->ReturnAttempts, 1);
    Mode->RecoveryDeadline = FPlatformTime::Seconds() - .01;
    Mode->Tick(0.f);
    TestEqual(TEXT("Second attempt waits for the real deadline"), Mode->ReturnAttempts, 2);
    TestEqual(TEXT("Retry preserves the overall deadline"), Mode->ReturnTimeoutDeadline, OverallDeadline);
    Mode->RecoveryDeadline = FPlatformTime::Seconds() - .01;
    Mode->Tick(0.f);
    TestEqual(TEXT("Third failure ends the retry sequence"), Mode->ReturnAttempts, 3);
    TestTrue(TEXT("Final failure explains the menu fallback"), Mode->Timing.bReturningToMainMenu);
    TestTrue(TEXT("The final notice has a short countdown"), Mode->Timing.Remaining(FPlatformTime::Seconds()) > 2.8);
    Mode->ReturnToLobby();
    TestEqual(TEXT("No fourth attempt while displaying the final notice"), Mode->ReturnAttempts, 3);
    Mode->RecoveryDeadline = FPlatformTime::Seconds() - .01;
    Mode->Tick(0.f);
    TestTrue(TEXT("Exhaustion enters a terminal state"), Mode->bReturnAbandoned);
    TestEqual(TEXT("Fallback uses Unreal's disconnect/default-map path"),
        GEngine->GetWorldContextFromWorldChecked(Context.World).TravelURL, FString(TEXT("?closed")));
    TestEqual(TEXT("Fallback disarms the instance timeout"), Subsystem->LobbyReturnDeadline, 0.0);
    Mode->Tick(0.f);
    Mode->ReturnToLobby();
    TestEqual(TEXT("Terminal fallback never retries again"), Mode->ReturnAttempts, 3);

    // A subsequent recovery may succeed; the old failure must not remain on screen.
    Mode->bReturnAbandoned = false;
    Mode->ReturnAttempts = 0;
    Mode->ReturnTimeoutDeadline = 0.0;
    Mode->Timing = FMatchTimingSnapshot();
    Mode->Timing.MatchId = FGuid::NewGuid();
    Mode->ReturnToLobby();
    Mode->LobbyMap = TSoftObjectPtr<UWorld>(FSoftObjectPath(TEXT("/Game/ThirdPerson/Maps/Lobby.Lobby")));
    Mode->RecoveryDeadline = FPlatformTime::Seconds() - .01;
    Mode->Tick(0.f);
    TestTrue(TEXT("A valid destination queues return travel"), Mode->bReturnRequested);
    TestFalse(TEXT("Successful retry clears the failure presentation"), Mode->Timing.bPreparationFailed);
    TestTrue(TEXT("The queued destination is the real lobby"),
        GEngine->GetWorldContextFromWorldChecked(Context.World).TravelURL.Contains(TEXT("/Game/ThirdPerson/Maps/Lobby")));
    Mode->Tick(0.f);
    TestEqual(TEXT("Accepted travel is not repeatedly reissued"), Mode->ReturnAttempts, 2);
    Mode->HandleReturnTravelFailure(nullptr, ETravelFailure::LoadMapFailure, TEXT("Other PIE world"));
    TestTrue(TEXT("A different PIE world's failure cannot change this mode"), Mode->bReturnRequested);
    AddExpectedError(TEXT("lobby travel failed"), EAutomationExpectedErrorFlags::Contains, 1);
    Mode->HandleReturnTravelFailure(Context.World, ETravelFailure::LoadMapFailure, TEXT("Simulated asynchronous failure"));
    TestFalse(TEXT("A late failure re-enables bounded recovery"), Mode->bReturnRequested);
    TestTrue(TEXT("Late failure publishes a new countdown"), Mode->Timing.Remaining(FPlatformTime::Seconds()) > 4.8);
    Mode->bReturnRequested = true;
    Mode->ReturnTimeoutDeadline = FPlatformTime::Seconds() - .01;
    Mode->Tick(0.f);
    TestTrue(TEXT("An accepted but stalled travel still reaches the timeout"), Mode->bReturnAbandoned);

    // With no authoritative match mode (as in the transition map), the instance still exits.
    Subsystem->BeginLobbyReturnTimeout(FPlatformTime::Seconds() - .01);
    TestFalse(TEXT("Transition-world timeout stops its ticker"), Subsystem->TickLobbyReturnTimeout(0.f));
    TestEqual(TEXT("Transition-world timeout queues the default map"),
        GEngine->GetWorldContextFromWorldChecked(Context.World).TravelURL, FString(TEXT("?closed")));
    Subsystem->BeginLobbyReturnTimeout(FPlatformTime::Seconds() - .01);
    UWorld* DefaultWorld = UWorld::CreateWorld(EWorldType::Game, false);
    DefaultWorld->SetGameInstance(Context.Instance);
    FWorldContext& EngineContext = GEngine->GetWorldContextFromWorldChecked(Context.World);
    EngineContext.SetCurrentWorld(DefaultWorld);
    EngineContext.TravelURL.Reset();
    TestFalse(TEXT("Engine fallback to another completed world cancels the old watchdog"), Subsystem->TickLobbyReturnTimeout(0.f));
    TestTrue(TEXT("The old timeout cannot interrupt sign-in or a later join"), EngineContext.TravelURL.IsEmpty());
    EngineContext.SetCurrentWorld(Context.World);
    DefaultWorld->DestroyWorld(false);
    FURL LobbyURL;
    LobbyURL.AddOption(TEXT("game=/Script/DedicatedServers.DS_LobbyGameMode"));
    Context.World->SetGameMode(LobbyURL);
    GEngine->GetWorldContextFromWorldChecked(Context.World).TravelURL.Reset();
    Subsystem->BeginLobbyReturnTimeout(FPlatformTime::Seconds() - .01);
    TestFalse(TEXT("Arrival in the lobby disarms even an expired watchdog"), Subsystem->TickLobbyReturnTimeout(0.f));
    TestTrue(TEXT("Successful arrival never sends players to the menu"),
        GEngine->GetWorldContextFromWorldChecked(Context.World).TravelURL.IsEmpty());
    TestEqual(TEXT("A later match starts with no old recovery deadline"), Subsystem->LobbyReturnDeadline, 0.0);
    return true;
}

#if WITH_EDITOR && (!defined(WITH_GAMELIFT) || !WITH_GAMELIFT)

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMatchPIEAdmissionTest, "DedicatedServers.MatchTiming.PIEInitialJoinAndAdmissionGuards",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMatchPIEAdmissionTest::RunTest(const FString& Parameters)
{
    struct FTestWorld
    {
        UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
        UGameInstance* Instance = NewObject<UGameInstance>(GEngine);
        FTestWorld()
        {
            FWorldContext& Context = GEngine->CreateNewWorldContext(EWorldType::Game);
            Context.SetCurrentWorld(World);
            Context.OwningGameInstance = Instance;
            World->SetGameInstance(Instance);
        }
        void SetType(EWorldType::Type Type)
        {
            World->WorldType = Type;
            GEngine->GetWorldContextFromWorldChecked(World).WorldType = Type;
        }
        ~FTestWorld()
        {
            SetType(EWorldType::Game);
            World->DestroyWorld(false);
            GEngine->DestroyWorldContext(World);
        }
    } Context;

    FURL URL;
    URL.AddOption(TEXT("game=/Script/DedicatedServers.DS_MatchGameMode"));
    if (!TestTrue(TEXT("Create an authoritative world for real PreLogin validation"), Context.World->SetGameMode(URL))) return false;
    ADS_MatchGameMode* Mode = Context.World->GetAuthGameMode<ADS_MatchGameMode>();
    if (!TestNotNull(TEXT("Match GameMode"), Mode)) return false;
    FString InitializationError;
    Mode->InitGame(TEXT("PIEAdmissionTest"), TEXT(""), InitializationError);
    if (!TestTrue(TEXT("Game session initialized"), InitializationError.IsEmpty())
        || !TestNotNull(TEXT("Game session"), Mode->GameSession.Get())) return false;
    Mode->GameState = Context.World->SpawnActor<AGameState>();
    Context.World->SetGameState(Mode->GameState);
    Mode->MatchSubsystem = NewObject<UDS_GameInstanceSubsystem>(Context.Instance);
    Mode->TimingState = Context.World->SpawnActor<AMatchTimingState>();
    Mode->Timing.MatchId = FGuid::NewGuid();
    Mode->MatchTimer.CountdownTime = 60.f;
    Mode->PostMatchTimer.CountdownTime = 15.f;
    Mode->LoadingDeadline = FPlatformTime::Seconds() + 30.0;

    auto PreLogin = [&](const FString& Options = FString())
    {
        FString Error;
        Mode->PreLogin(Options, TEXT("127.0.0.1"), FUniqueNetIdRepl(), Error);
        return Error;
    };
    TestTrue(TEXT("Ordinary game worlds still require lobby entry"), PreLogin().StartsWith(TEXT("MATCH_IN_PROGRESS")));
    Context.SetType(EWorldType::GamePreview);
    TestTrue(TEXT("Standalone preview is not mistaken for multiplayer PIE"), PreLogin().StartsWith(TEXT("MATCH_IN_PROGRESS")));
    Context.SetType(EWorldType::PIE);
    TestTrue(TEXT("A fresh direct PIE match accepts its initial client"), PreLogin().IsEmpty());

    auto Join = [&](bool bPossess)
    {
        ADSPlayerController* PC = Context.World->SpawnActor<ADSPlayerController>();
        PC->bAutoShowLobbyControls = false;
        PC->SetPlayerState(Context.World->SpawnActor<APlayerState>());
        if (bPossess) PC->Possess(Context.World->SpawnActor<APawn>());
        Mode->RegisterMatchPlayer(PC);
        return PC;
    };
    ADSPlayerController* Host = Join(true);
    Mode->ReportClientReady(Host, Mode->Timing.MatchId);
    Mode->UpdatePreparation(FPlatformTime::Seconds());
    TestEqual(TEXT("The lone host is ready"), Mode->Timing.ReadyPlayers, 1);
    TestTrue(TEXT("The two-player minimum still keeps the host waiting"), Mode->MatchStatus == EMatchStatus::WaitingForPlayers);
    TestTrue(TEXT("The second PIE player can connect after the host is ready"), PreLogin().IsEmpty());
    ADSPlayerController* Client = Join(false);
    Mode->ReportClientReady(Client, Mode->Timing.MatchId);
    Mode->UpdatePreparation(FPlatformTime::Seconds());
    TestEqual(TEXT("The newly admitted client joins the expected roster"), Mode->Timing.ExpectedPlayers, 2);
    TestEqual(TEXT("An unpossessed client is not ready"), Mode->Timing.ReadyPlayers, 1);
    TestTrue(TEXT("Admission does not bypass readiness"), Mode->MatchStatus == EMatchStatus::WaitingForPlayers);
    Client->Possess(Context.World->SpawnActor<APawn>());
    Mode->ReportClientReady(Client, Mode->Timing.MatchId);
    Mode->UpdatePreparation(FPlatformTime::Seconds());
    TestEqual(TEXT("Both PIE players become ready"), Mode->Timing.ReadyPlayers, 2);
    TestTrue(TEXT("The second ready player starts Get Ready"), Mode->MatchStatus == EMatchStatus::PreMatch);
    TestEqual(TEXT("PIE retains the configured five-second warm-up"), Mode->Timing.Duration, 5.f);
    TestTrue(TEXT("Fresh joins are closed once Get Ready begins"), PreLogin().StartsWith(TEXT("MATCH_IN_PROGRESS")));

    for (EMatchStatus Phase : {EMatchStatus::Match, EMatchStatus::PostMatch, EMatchStatus::SeamlessTravelling})
    {
        Mode->MatchStatus = Phase;
        TestTrue(TEXT("Later phases remain closed to fresh clients"), PreLogin().StartsWith(TEXT("MATCH_IN_PROGRESS")));
    }
    Mode->MatchStatus = EMatchStatus::WaitingForPlayers;
    Mode->bCapturedLobbyRoster = true;
    TestTrue(TEXT("PIE travel from a lobby keeps its captured roster closed"), PreLogin().StartsWith(TEXT("MATCH_IN_PROGRESS")));
    Mode->bCapturedLobbyRoster = false;
    Mode->Timing.bPreparationFailed = true;
    TestTrue(TEXT("A cancelled preparation cannot accept a client"), PreLogin().StartsWith(TEXT("MATCH_IN_PROGRESS")));
    Mode->Timing.bPreparationFailed = false;
    Mode->bReturnRequested = true;
    TestTrue(TEXT("A pending return cannot accept a client"), PreLogin().StartsWith(TEXT("MATCH_IN_PROGRESS")));
    Mode->bReturnRequested = false;
    AddExpectedError(TEXT("ApproveLogin: A maximum"), EAutomationExpectedErrorFlags::Contains, 1);
    TestEqual(TEXT("Engine session rejection is preserved"), PreLogin(TEXT("?SplitscreenCount=999")), FString(TEXT("Maximum splitscreen players")));
    return true;
}

#endif

#endif

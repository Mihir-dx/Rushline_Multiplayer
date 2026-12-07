#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Game/DS_GameState.h"
#include "Game/DS_GameInstanceSubsystem.h"
#include "Game/DS_LobbyGameMode.h"
#include "GameFramework/PlayerState.h"
#include "Lobby/LobbyState.h"
#include "Player/DSPlayerController.h"
#include "TimerManager.h"
#include "Components/Button.h"
#include "Components/TextBlock.h"
#include "Blueprint/WidgetTree.h"
#include "UI/API/GameSessions/JoinGame.h"
#include "UI/Portal/Dashboard/GamePage.h"
#include "UI/Lobby/LobbyControlWidget.h"
#include "Player/DSLocalPlayerSubsystem.h"
#include "Engine/LocalPlayer.h"
#include "Engine/GameInstance.h"
#include "GameFramework/PlayerStart.h"
#include "GenericPlatform/GenericPlatformHttp.h"
#include "Misc/Base64.h"
#include "UObject/UnrealType.h"
#include "UI/Rooms/RushlineRoomWidgets.h"

namespace
{
    struct FLobbyTestWorld
    {
        UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
        FLobbyTestWorld() { GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World); }
        ~FLobbyTestWorld()
        {
            World->DestroyWorld(false);
            GEngine->DestroyWorldContext(World);
        }
    };
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLobbyCountdownTest, "DedicatedServers.Lobby.PauseResumeAndLateSnapshot",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLobbyCountdownTest::RunTest(const FString& Parameters)
{
    FLobbyTestWorld Context;
    FLobbyControlState State;
    State.bIsLobby = State.bAdmissionReady = State.bRosterReady = true;
    State.Leader = Context.World->SpawnActor<APlayerState>();
    State.PlayerCount = 1;
    TestFalse(TEXT("One player cannot start"), State.Start(100.0));
    State.PlayerCount = 3;
    TestTrue(TEXT("Three players may manually start"), State.Start(100.0));
    const double Deadline = State.CountdownEndServerTime;
    TestFalse(TEXT("Duplicate start cannot extend the countdown"), State.Start(101.0));
    TestEqual(TEXT("Original deadline preserved"), State.CountdownEndServerTime, Deadline);
    TestTrue(TEXT("Pause during countdown"), State.Pause(102.7));
    TestTrue(TEXT("Fractional remainder retained"), FMath::IsNearlyEqual(State.GetRemaining(500.0), 7.3f, .001f));
    TestFalse(TEXT("Duplicate pause is inert"), State.Pause(103.0));
    FLobbyControlState LateJoin = State;
    TestEqual(TEXT("Late join snapshot shows same paused time"), LateJoin.GetRemaining(900.0), State.GetRemaining(900.0));
    State.PlayerCount = 4;
    TestTrue(TEXT("A join does not resume"), State.Status == ELobbyStatus::Paused);
    TestTrue(TEXT("Resume at much later server time"), State.Resume(500.0));
    TestTrue(TEXT("Resume preserves only remaining duration"), FMath::IsNearlyEqual(State.CountdownEndServerTime, 507.3, .001));
    TestFalse(TEXT("Cannot pause at or after zero"), State.Pause(508.0));
    TestEqual(TEXT("Expired display clamps to zero"), State.GetRemaining(600.0), 0.f);
    State.Reset();
    TestTrue(TEXT("Reset is waiting, not automatically running"), State.Status == ELobbyStatus::WaitingForPlayers);
    TestEqual(TEXT("Reset restores full duration"), State.GetRemaining(600.0), 10.f);
    State.Revision = MAX_int32;
    State.AdvanceRevision();
    TestEqual(TEXT("Revision wraps without signed overflow"), State.Revision, 0);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLobbyAuthorityTest, "DedicatedServers.Lobby.AuthorityLeaderDepartureAndTimers",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLobbyAuthorityTest::RunTest(const FString& Parameters)
{
    FLobbyTestWorld Context;
    ADS_LobbyGameMode* Mode = Context.World->SpawnActor<ADS_LobbyGameMode>();
    ADS_GameState* State = Context.World->SpawnActor<ADS_GameState>();
    if (!TestNotNull(TEXT("Mode"), Mode) || !TestNotNull(TEXT("State"), State)) return false;
    Context.World->SetGameState(State);
    Mode->GameState = State;
    State->EnsureLobbyState();
    Mode->ControlState.bIsLobby = true;
    Mode->DestinationMap = TSoftObjectPtr<UWorld>(FSoftObjectPath(TEXT("/Game/ThirdPerson/Maps/ThirdPersonMap.ThirdPersonMap")));
    auto Join = [&](const FString& Name)
    {
        ADSPlayerController* Player = Context.World->SpawnActor<ADSPlayerController>();
        Player->bAutoShowLobbyControls = false;
        Player->SetPlayerState(Context.World->SpawnActor<APlayerState>());
        Player->Username = Name;
        Mode->RegisterLobbyPlayer(Player);
        Mode->RefreshLobbyRoster();
        return Player;
    };
    ADSPlayerController* A = Join(TEXT("First"));
    ADSPlayerController* B = Join(TEXT("Second"));
    ADSPlayerController* C = Join(TEXT("Third"));
    TestTrue(TEXT("First joined is leader"), Mode->LobbyLeader.Get() == A);
    TestTrue(TEXT("Joins never auto-start"), Mode->ControlState.Status == ELobbyStatus::WaitingForPlayers);
    Mode->RequestLobbyStart(B, Mode->ControlState.Revision);
    TestTrue(TEXT("Nonleader rejected"), Mode->ControlState.Status == ELobbyStatus::WaitingForPlayers);
    Mode->RequestLobbyStart(A, Mode->ControlState.Revision);
    TestTrue(TEXT("Leader can start with three"), Mode->ControlState.Status == ELobbyStatus::CountdownToSeamlessTravel);
    const int32 RunningRevision = Mode->ControlState.Revision;
    Mode->LastActionTimes.Reset();
    Mode->RequestLobbyPause(A, RunningRevision - 1);
    TestTrue(TEXT("Stale pause rejected"), Mode->ControlState.Status == ELobbyStatus::CountdownToSeamlessTravel);
    Mode->LastActionTimes.Reset();
    Mode->RequestLobbyPause(A, Mode->ControlState.Revision);
    TestTrue(TEXT("Server paused"), Mode->ControlState.Status == ELobbyStatus::Paused);
    TestFalse(TEXT("Pause removes finish timer"), Context.World->GetTimerManager().TimerExists(Mode->CountdownFinishedTimer));
    Mode->JoinedPlayers.Remove(C);
    Mode->RefreshLobbyRoster();
    TestEqual(TEXT("Three to two counted exactly once"), Mode->ControlState.PlayerCount, 2);
    TestTrue(TEXT("Nonleader leaving preserves pause with enough players"), Mode->ControlState.Status == ELobbyStatus::Paused);
    ADSPlayerController* D = Join(TEXT("Fourth"));
    TestTrue(TEXT("A late join leaves the countdown paused"), Mode->ControlState.Status == ELobbyStatus::Paused);
    Mode->JoinedPlayers.Remove(A);
    Mode->RefreshLobbyRoster();
    TestEqual(TEXT("Leader departure still leaves enough players"), Mode->ControlState.PlayerCount, 2);
    TestTrue(TEXT("Oldest survivor becomes leader"), Mode->LobbyLeader.Get() == B);
    TestTrue(TEXT("Leader leaving resets to waiting"), Mode->ControlState.Status == ELobbyStatus::WaitingForPlayers);
    TestEqual(TEXT("Reset restores full countdown"), Mode->ControlState.GetRemaining(1000.0), 10.f);
    Mode->LastActionTimes.Reset();
    Mode->RequestLobbyStart(B, Mode->ControlState.Revision);
    TestTrue(TEXT("New leader can start with two survivors"), Mode->ControlState.Status == ELobbyStatus::CountdownToSeamlessTravel);
    Mode->JoinedPlayers.Remove(D);
    Mode->RefreshLobbyRoster();
    TestTrue(TEXT("Nonleader departure below minimum cancels a running timer"), Mode->ControlState.Status == ELobbyStatus::WaitingForPlayers);
    TestFalse(TEXT("Falling below minimum clears finish timer"), Context.World->GetTimerManager().TimerExists(Mode->CountdownFinishedTimer));
    ADSPlayerController* Replacement = Context.World->SpawnActor<ADSPlayerController>();
    A->PlayerSessionId = TEXT("test-reservation");
    A->SeamlessTravelTo(Replacement);
    TestEqual(TEXT("Controller swap preserves identity"), Replacement->Username, A->Username);
    TestEqual(TEXT("Controller swap preserves reservation"), Replacement->PlayerSessionId, A->PlayerSessionId);
    TestEqual(TEXT("Controller swap preserves original join order"), Replacement->LobbyJoinSequence, A->LobbyJoinSequence);
    TestTrue(TEXT("Replaced controller cannot release transferred reservation"), A->bConnectionTransferred);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLobbyRosterTest, "DedicatedServers.Lobby.RosterDeduplication",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLobbyRosterTest::RunTest(const FString& Parameters)
{
    FLobbyTestWorld Context;
    ALobbyState* State = Context.World->SpawnActor<ALobbyState>();
    State->AddPlayerInfo(FLobbyPlayerInfo(TEXT("One")));
    State->AddPlayerInfo(FLobbyPlayerInfo(TEXT("One")));
    State->AddPlayerInfo(FLobbyPlayerInfo(TEXT("Two")));
    TestEqual(TEXT("Repeated registration does not duplicate the row"), State->GetPlayers().Num(), 2);
    State->RemovePlayerInfo(TEXT("One"));
    State->RemovePlayerInfo(TEXT("One"));
    TestEqual(TEXT("Repeated removal keeps survivor"), State->GetPlayers().Num(), 1);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLobbyPreparationTest, "DedicatedServers.Lobby.PreparationCancellationAndPendingConnections",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLobbyPreparationTest::RunTest(const FString& Parameters)
{
    FLobbyTestWorld Context;
    ADS_LobbyGameMode* Mode = Context.World->SpawnActor<ADS_LobbyGameMode>();
    ADS_GameState* State = Context.World->SpawnActor<ADS_GameState>();
    Context.World->SetGameState(State);
    Mode->GameState = State;
    State->EnsureLobbyState();
    Mode->ControlState.bIsLobby = true;
    Mode->DestinationMap = TSoftObjectPtr<UWorld>(FSoftObjectPath(TEXT("/Game/ThirdPerson/Maps/ThirdPersonMap.ThirdPersonMap")));
    for (int32 Index = 0; Index < 2; ++Index)
    {
        ADSPlayerController* Player = Context.World->SpawnActor<ADSPlayerController>();
        Player->bAutoShowLobbyControls = false;
        Player->Username = FString::Printf(TEXT("Player%d"), Index);
        Player->SetPlayerState(Context.World->SpawnActor<APlayerState>());
        Mode->RegisterLobbyPlayer(Player);
    }
    Mode->RefreshLobbyRoster();
    Mode->ControlState.Status = ELobbyStatus::PreparingMatch;
    Mode->PreparationDeadline = FPlatformTime::Seconds() + 15.0;
    FDSReservationSnapshot Snapshot;
    Mode->FinishPreparation(Snapshot, Mode->PreparationGeneration, Mode->ConnectionGeneration);
    TestTrue(TEXT("Failed reservation query cannot travel"), Mode->ControlState.Status == ELobbyStatus::PreparingMatch);
    Snapshot.bSuccess = true;
    Snapshot.Reserved.Add(TEXT("in-flight-reservation"));
    Mode->FinishPreparation(Snapshot, Mode->PreparationGeneration, Mode->ConnectionGeneration);
    TestTrue(TEXT("Reserved slot blocks travel"), Mode->ControlState.Status == ELobbyStatus::PreparingMatch);
    Snapshot.Reserved.Reset();
    Mode->PendingLogins.Add(TEXT("accepted-but-loading"), FPendingLobbyLogin());
    Mode->FinishPreparation(Snapshot, Mode->PreparationGeneration, Mode->ConnectionGeneration);
    TestTrue(TEXT("Accepted login without ready controller blocks travel"), Mode->ControlState.Status == ELobbyStatus::PreparingMatch);
    Mode->PendingLogins.Reset();
    Snapshot.Active.Add(TEXT("untracked-active-player"));
    Mode->FinishPreparation(Snapshot, Mode->PreparationGeneration, Mode->ConnectionGeneration);
    TestTrue(TEXT("Unaccounted ACTIVE session blocks travel"), Mode->ControlState.Status == ELobbyStatus::PreparingMatch);
    Snapshot.Active.Reset();
    Mode->FinishPreparation(Snapshot, Mode->PreparationGeneration, Mode->ConnectionGeneration + 1);
    TestTrue(TEXT("Changed connection generation invalidates snapshot"), Mode->ControlState.Status == ELobbyStatus::PreparingMatch);
    const uint64 OldGeneration = Mode->PreparationGeneration;
    Mode->PreparationDeadline = FPlatformTime::Seconds() - 1.0;
    Mode->PollPreparation();
    TestTrue(TEXT("Grace timeout returns to manual waiting"), Mode->ControlState.Status == ELobbyStatus::WaitingForPlayers);
    TestTrue(TEXT("Timeout invalidates old preparation"), Mode->PreparationGeneration != OldGeneration);
    Mode->FinishPreparation(Snapshot, OldGeneration, Mode->ConnectionGeneration);
    TestTrue(TEXT("Late successful callback cannot travel after cancel"), Mode->ControlState.Status == ELobbyStatus::WaitingForPlayers);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLobbyWidgetTest, "DedicatedServers.Lobby.ExistingPortalWidgetIntegration",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLobbyWidgetTest::RunTest(const FString& Parameters)
{
    FLobbyTestWorld Context;
    UClass* PageClass = LoadClass<UGamePage>(nullptr, TEXT("/Game/DedicatedServers/Portal/Design/WBP_MenuGamePage.WBP_MenuGamePage_C"));
    if (!TestNotNull(TEXT("Active editable Play page loads"), PageClass)) return false;
    UGamePage* Page = NewObject<UGamePage>(Context.World, PageClass);
    Page->Initialize();
    const TSharedRef<SWidget> SlatePage = Page->TakeWidget();
    UJoinGame* Join = Page->JoinGameWidget;
    if (!TestNotNull(TEXT("Existing embedded JoinGame widget"), Join)) return false;
    if (!TestNotNull(TEXT("Original Join Game button"), Join->Button_JoinGame.Get())
        || !TestNotNull(TEXT("Original status text"), Join->TextBlock_StatusMessage.Get())) return false;
    TestEqual(TEXT("Designer button is preserved instead of replacing the layout"), Join->Button_JoinGame->GetFName(), FName(TEXT("Button_JoinGame")));
    if (!TestNotNull(TEXT("Saved Host/Join panel is assigned"), Page->RoomMenu.Get())) return false;
    TestTrue(TEXT("Restored Play button is enabled"), Join->Button_JoinGame->GetIsEnabled());
    TestTrue(TEXT("Saved Blueprint Play event is bound"), Join->Button_JoinGame->OnClicked.IsBound());
    TestTrue(TEXT("Room panel starts closed"), Page->RoomMenu->GetVisibility() == ESlateVisibility::Collapsed);
    Join->Button_JoinGame->OnClicked.Broadcast();
    TestTrue(TEXT("Play opens the saved Host/Join panel"), Page->RoomMenu->GetVisibility() == ESlateVisibility::Visible);
    const auto* ManagerProperty = FindFProperty<FObjectProperty>(UGamePage::StaticClass(), TEXT("GameSessionsManager"));
    if (!TestNotNull(TEXT("GameLift manager property exists"), ManagerProperty)) return false;
    TestNull(TEXT("Play does not create a GameLift request manager"), ManagerProperty->GetObjectPropertyValue_InContainer(Page));
    Page->CloseRoomMenu();
    TestTrue(TEXT("Back restores the Play page"), Page->RoomMenu->GetVisibility() == ESlateVisibility::Collapsed);
    Page->ReleaseSlateResources(true);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPeerPlayerNameTest, "DedicatedServers.PeerRooms.AccountPlayerName",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPeerPlayerNameTest::RunTest(const FString& Parameters)
{
    const FString AccountName = TEXT("Rushline_Player+LongName%20");
    ULocalPlayer* LocalPlayer = NewObject<ULocalPlayer>(GEngine);
    auto* Local = NewObject<UDSLocalPlayerSubsystem>(LocalPlayer);
    Local->Username = TEXT("email-alias@example.com");
    const FString Payload = FString::Printf(TEXT("{\"sub\":\"11111111-2222-3333-4444-555555555555\",\"cognito:username\":\"%s\"}"), *AccountName);
    Local->AuthenticationResult.IdToken = TEXT("header.") + FBase64::Encode(Payload) + TEXT(".signature");
    TestEqual(TEXT("Cognito username wins over the sign-in alias"), Local->GetAccountUsername(), AccountName);
    TestEqual(TEXT("Account subject remains available"), Local->GetAccountId(), FString(TEXT("11111111-2222-3333-4444-555555555555")));
    FLobbyTestWorld Context;
    UGameInstance* Instance = NewObject<UGameInstance>(GEngine);
    Context.World->SetGameInstance(Instance);
    GEngine->GetWorldContextFromWorldChecked(Context.World).OwningGameInstance = Instance;
    FURL URL;
    URL.AddOption(TEXT("game=/Script/DedicatedServers.DS_LobbyGameMode"));
    if (!TestTrue(TEXT("Create lobby world"), Context.World->SetGameMode(URL))) return false;
    auto* Mode = Context.World->GetAuthGameMode<ADS_LobbyGameMode>();
    if (!TestNotNull(TEXT("Lobby GameMode"), Mode)) return false;
    FString Error;
    Mode->InitGame(TEXT("AccountNameTest"), TEXT(""), Error);
    Context.World->SpawnActor<APlayerStart>();
    auto* Player = Context.World->SpawnActor<ADSPlayerController>();
    Player->bAutoShowLobbyControls = false;
    Player->SetPlayerState(Context.World->SpawnActor<APlayerState>());
    Error = Mode->InitNewPlayer(Player, FUniqueNetIdRepl(), TEXT("?Name=LocalMachine?RushlineUsername=") +
        FGenericPlatformHttp::UrlEncode(AccountName), TEXT(""));
    TestTrue(TEXT("Account-named player initializes"), Error.IsEmpty());
    TestEqual(TEXT("Controller uses the account name"), Player->Username, AccountName);
    TestEqual(TEXT("Replicated player name preserves long names and reserved characters"), Player->PlayerState->GetPlayerName(), AccountName);
    Local->AuthenticationResult.IdToken.Reset();
    TestEqual(TEXT("Older sign-ins without the claim keep their known username"), Local->GetAccountUsername(), Local->Username);
    return true;
}
#endif

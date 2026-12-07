#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/ScrollBox.h"
#include "Components/TextBlock.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "Game/DS_GameState.h"
#include "GameFramework/PlayerState.h"
#include "Lobby/LobbyState.h"
#include "Player/DSPlayerController.h"
#include "UI/Lobby/LobbyControlWidget.h"
#include "UI/Lobby/LobbyPlayerBox.h"
#include "UI/Lobby/PlayerLabel.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLobbyPresentationTest, "DedicatedServers.Lobby.EditablePresentationAndRosterIdentity",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLobbyPresentationTest::RunTest(const FString& Parameters)
{
    struct FTestWorld
    {
        UGameInstance* Instance = NewObject<UGameInstance>(GEngine);
        UWorld* World = nullptr;
        FTestWorld() { Instance->InitializeStandalone(); World = Instance->GetWorld(); }
        ~FTestWorld() { Instance->Shutdown(); World->DestroyWorld(false); GEngine->DestroyWorldContext(World); }
    } Context;
    ADS_GameState* GameState = Context.World->SpawnActor<ADS_GameState>();
    Context.World->SetGameState(GameState);
    GameState->EnsureLobbyState();
    ALobbyState* State = GameState->LobbyState;
    ADSPlayerController* PC = Context.World->SpawnActor<ADSPlayerController>();
    PC->bAutoShowLobbyControls = false;
    PC->SetPlayerState(Context.World->SpawnActor<APlayerState>());
    PC->PlayerState->SetPlayerName(TEXT("TestUser"));
    ULocalPlayer* LocalPlayer = NewObject<ULocalPlayer>(GEngine);
    PC->Player = LocalPlayer;
    LocalPlayer->PlayerController = PC;
    Context.World->AddController(PC);
    FLobbyControlState Control;
    Control.bIsLobby = Control.bRosterReady = Control.bAdmissionReady = true;
    Control.PlayerCount = 2;
    Control.Leader = PC->PlayerState;
    Control.LeaderUsername = TEXT("TestUser");
    State->SetControlState(Control);

    ULobbyControlWidget* Widget = NewObject<ULobbyControlWidget>(Context.World);
    Widget->SetOwningPlayer(PC);
    if (!TestTrue(TEXT("Controls have the local player context"), Widget->GetOwningPlayer() == PC)) return false;
    Widget->Initialize();
    Widget->Button_StartMatch = NewObject<UButton>(Widget);
    Widget->Button_PauseCountdown = NewObject<UButton>(Widget);
    Widget->Button_ResumeCountdown = NewObject<UButton>(Widget);
    Widget->TextBlock_LobbyStatus = NewObject<UTextBlock>(Widget);
    Widget->TextBlock_LobbyLeader = NewObject<UTextBlock>(Widget);
    Widget->TextBlock_LobbyPlayerCount = NewObject<UTextBlock>(Widget);
    Widget->TextBlock_LobbyCountdown = NewObject<UTextBlock>(Widget);
    Widget->TextBlock_LobbyActionError = NewObject<UTextBlock>(Widget);
    Widget->bApplyStateColors = true;
    Widget->ReadyLeaderText = FText::FromString(TEXT("CUSTOM READY LABEL"));
    FSlateFontInfo CountdownFont = Widget->TextBlock_LobbyCountdown->GetFont();
    CountdownFont.Size = 57;
    Widget->TextBlock_LobbyCountdown->SetFont(CountdownFont);
    Widget->NativeConstruct();
    TestTrue(TEXT("The existing leader can start"), Widget->Button_StartMatch->GetIsEnabled());
    TestFalse(TEXT("Pause stays disabled before Start"), Widget->Button_PauseCountdown->GetIsEnabled());
    TestEqual(TEXT("Editable ready label is used"), Widget->TextBlock_LobbyStatus->GetText().ToString(), FString(TEXT("CUSTOM READY LABEL")));
    TestEqual(TEXT("Leader label includes local identity"), Widget->TextBlock_LobbyLeader->GetText().ToString(), FString(TEXT("LOBBY LEADER: TestUser [YOU]")));
    TestEqual(TEXT("Unstarted countdown retains the placeholder"), Widget->TextBlock_LobbyCountdown->GetText().ToString(), FString(TEXT("--")));
    Control.Status = ELobbyStatus::Paused;
    Control.PausedRemainingSeconds = 7.3f;
    Control.AdvanceRevision();
    State->SetControlState(Control);
    TestEqual(TEXT("Paused time is the existing preserved remainder"), Widget->TextBlock_LobbyCountdown->GetText().ToString(), FString(TEXT("8")));
    TestTrue(TEXT("Only resume is available when paused"), Widget->Button_ResumeCountdown->GetIsEnabled() && !Widget->Button_StartMatch->GetIsEnabled());
    TestEqual(TEXT("Paused state uses the exposed color"), Widget->TextBlock_LobbyCountdown->GetColorAndOpacity().GetSpecifiedColor(), Widget->PausedColor);
    TestEqual(TEXT("Runtime refresh preserves the Designer font size"), Widget->TextBlock_LobbyCountdown->GetFont().Size, 57.f);
    Control.Leader = Context.World->SpawnActor<APlayerState>();
    Control.Leader->SetPlayerName(TEXT("JoeUser"));
    Control.LeaderUsername = TEXT("JoeUser");
    Control.AdvanceRevision();
    State->SetControlState(Control);
    TestFalse(TEXT("Changing appearance never gives a nonleader controls"), Widget->Button_ResumeCountdown->GetIsEnabled());
    Control.Status = ELobbyStatus::WaitingForPlayers;
    Control.StatusMessage = TEXT("The lobby leader left. Waiting for the new leader.");
    State->SetControlState(Control);
    TestEqual(TEXT("Server explanations remain authoritative"), Widget->TextBlock_LobbyStatus->GetText().ToString(), Control.StatusMessage);
    Widget->ActionRejected(TEXT("Please wait before trying again."));
    TestEqual(TEXT("Rejected actions remain visible"), Widget->TextBlock_LobbyActionError->GetText().ToString(), FString(TEXT("Please wait before trying again.")));
    Widget->NativeDestruct();

    UClass* ExistingRowClass = LoadClass<UPlayerLabel>(nullptr, TEXT("/Game/DedicatedServers/Lobby/LobbyPlayerInfo/WBP_PlayerLabel.WBP_PlayerLabel_C"));
    if (!TestNotNull(TEXT("Existing row asset still loads with optional new bindings"), ExistingRowClass)) return false;
    State->AddPlayerInfo(FLobbyPlayerInfo(TEXT("TestUser")));
    State->AddPlayerInfo(FLobbyPlayerInfo(TEXT("JoeUser")));
    ULobbyPlayerBox* Roster = NewObject<ULobbyPlayerBox>(Context.World);
    Roster->SetOwningPlayer(PC);
    if (!TestTrue(TEXT("Roster has the local player context"), Roster->GetOwningPlayer() == PC)) return false;
    Roster->Initialize();
    Roster->ScrollBox_PlayerInfo = NewObject<UScrollBox>(Roster);
    Roster->TextBlock_RosterCount = NewObject<UTextBlock>(Roster);
    Roster->PlayerLabelClass = ExistingRowClass;
    Roster->bShowOpenSlots = true;
    Roster->NativeConstruct();
    TestEqual(TEXT("Roster reserves six visual slots"), Roster->ScrollBox_PlayerInfo->GetChildrenCount(), 6);
    TestEqual(TEXT("Only two slots represent real players"), State->GetPlayers().Num(), 2);
    TestEqual(TEXT("Capacity title uses replicated player count"), Roster->TextBlock_RosterCount->GetText().ToString(), FString(TEXT("2 / 6")));
    UPlayerLabel* LocalRow = Roster->FindPlayerLabel(TEXT("TestUser"));
    UPlayerLabel* OtherRow = Roster->FindPlayerLabel(TEXT("JoeUser"));
    if (!TestNotNull(TEXT("Local row"), LocalRow) || !TestNotNull(TEXT("Other row"), OtherRow)) return false;
    LocalRow->TextBlock_LocalPlayer = NewObject<UTextBlock>(LocalRow);
    LocalRow->TextBlock_Leader = NewObject<UTextBlock>(LocalRow);
    LocalRow->Border_LeaderMarker = NewObject<UBorder>(LocalRow);
    LocalRow->Border_RowBackground = NewObject<UBorder>(LocalRow);
    LocalRow->bApplyStateColors = true;
    Roster->RefreshPresentation();
    TestTrue(TEXT("Only the owning player has the local marker"), LocalRow->bIsLocalPlayer && !OtherRow->bIsLocalPlayer);
    TestTrue(TEXT("Leadership is independent of local ownership"), OtherRow->bIsLeader && !LocalRow->bIsLeader);
    TestEqual(TEXT("Local badge is separate from the username"), LocalRow->TextBlock_LocalPlayer->GetText().ToString(), FString(TEXT("[YOU]")));
    LocalRow->TextBlock_Username->SetText(FText::FromString(TEXT("Decorated name [YOU]")));
    TestEqual(TEXT("Presentation cannot corrupt roster lookup identity"), LocalRow->GetUsername(), FString(TEXT("TestUser")));
    Roster->TryBindLobbyState();
    TestTrue(TEXT("Periodic identity refresh reuses existing rows"), Roster->FindPlayerLabel(TEXT("TestUser")) == LocalRow);
    PC->PlayerState->SetPlayerName(TEXT("JoeUser"));
    Roster->TryBindLobbyState();
    TestTrue(TEXT("Late local-name replication updates markers"), !LocalRow->bIsLocalPlayer && OtherRow->bIsLocalPlayer);
    Control.LeaderUsername = TEXT("TestUser");
    State->SetControlState(Control);
    TestTrue(TEXT("Leader changes refresh both rows"), LocalRow->bIsLeader && !OtherRow->bIsLeader);
    TestTrue(TEXT("Leader marker becomes visible"), LocalRow->Border_LeaderMarker->GetVisibility() == ESlateVisibility::HitTestInvisible);
    State->RemovePlayerInfo(FLobbyPlayerInfo(TEXT("TestUser")).Username);
    TestNull(TEXT("A styled/decorated player can still be removed"), Roster->FindPlayerLabel(TEXT("TestUser")));
    TestEqual(TEXT("Departure restores an open slot"), Roster->OpenSlots.Num(), 5);
    State->AddPlayerInfo(FLobbyPlayerInfo(TEXT("ThirdPlayer")));
    TestEqual(TEXT("New arrivals replace placeholders rather than adding rows"), Roster->ScrollBox_PlayerInfo->GetChildrenCount(), 6);
    TestTrue(TEXT("Open slots follow the actual players"), Cast<UPlayerLabel>(Roster->ScrollBox_PlayerInfo->GetChildAt(2))->IsEmptySlot());
    Roster->bShowOpenSlots = false;
    Roster->RefreshPresentation();
    TestEqual(TEXT("Old compact lists can opt out of placeholders"), Roster->ScrollBox_PlayerInfo->GetChildrenCount(), 2);
    Roster->NativeDestruct();
    State->AddPlayerInfo(FLobbyPlayerInfo(TEXT("AfterRemoval")));
    TestEqual(TEXT("Removed UI no longer handles roster events"), Roster->ScrollBox_PlayerInfo->GetChildrenCount(), 2);

    // New bindings remain optional for the existing lobby assets.
    for (const TCHAR* Path : {TEXT("/Game/DedicatedServers/Lobby/WBP_LobbyOverlay.WBP_LobbyOverlay_C"),
        TEXT("/Game/DedicatedServers/Lobby/LobbyPlayerInfo/WBP_LobbyPlayerBox.WBP_LobbyPlayerBox_C")})
    {
        UClass* Class = LoadClass<UUserWidget>(nullptr, Path);
        TestNotNull(TEXT("Existing lobby asset loads"), Class);
    }
    return true;
}

#endif

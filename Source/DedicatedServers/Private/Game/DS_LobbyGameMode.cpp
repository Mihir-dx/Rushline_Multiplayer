#include "Game/DS_LobbyGameMode.h"
#include "Engine/NetDriver.h"
#include "Engine/LocalPlayer.h"
#include "Player/DSLocalPlayerSubsystem.h"
#include "Player/RushlineRoomCode.h"
#include "GenericPlatform/GenericPlatformHttp.h"
#include "Game/DS_GameInstanceSubsystem.h"
#include "DedicatedServers/DedicatedServers.h"
#include "Game/DS_GameState.h"
#include "GameFramework/GameSession.h"
#include "GameFramework/PlayerState.h"
#include "Kismet/GameplayStatics.h"
#include "Lobby/LobbyState.h"
#include "Misc/PackageName.h"
#include "Player/DSPlayerController.h"
#include "TimerManager.h"

ADS_LobbyGameMode::ADS_LobbyGameMode()
{
    bUseSeamlessTravel = true;
    GameStateClass = ADS_GameState::StaticClass();
    PlayerControllerClass = ADSPlayerController::StaticClass();
}

void ADS_LobbyGameMode::InitGameState()
{
    Super::InitGameState();
    if (GetGameInstance()) DSGameInstanceSubsystem = GetGameInstance()->GetSubsystem<UDS_GameInstanceSubsystem>();
    bRestoringRoster = DSGameInstanceSubsystem && !DSGameInstanceSubsystem->GetConnectedPlayers().IsEmpty();
    if (ADS_GameState* State = GetGameState<ADS_GameState>()) State->EnsureLobbyState();
    MaxLobbyPlayers = FMath::Clamp(MaxLobbyPlayers, 2, 6);
    MinPlayers = FMath::Clamp(MinPlayers, 2, MaxLobbyPlayers);
    LobbyCountdownSeconds = FMath::IsFinite(LobbyCountdownSeconds) ? FMath::Max(1.f, LobbyCountdownSeconds) : 10.f;
    JoinGraceSeconds = FMath::IsFinite(JoinGraceSeconds) ? FMath::Max(1.f, JoinGraceSeconds) : 15.f;
    ControlState.bIsLobby = true;
    ControlState.MinPlayers = MinPlayers;
    ControlState.MaxPlayers = MaxLobbyPlayers;
    ControlState.CountdownDuration = LobbyCountdownSeconds;
    RestorationDeadline = FPlatformTime::Seconds() + 60.0;
    PublishLobbyControl();
}

void ADS_LobbyGameMode::BeginPlay()
{
    Super::BeginPlay();
    InitGameLift();
    GetWorldTimerManager().SetTimer(MaintenanceTimer, this, &ThisClass::MaintainLobby, .25f, true);
    MaintainLobby();
}

void ADS_LobbyGameMode::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    ++PreparationGeneration;
    GetWorldTimerManager().ClearTimer(CountdownFinishedTimer);
    GetWorldTimerManager().ClearTimer(MaintenanceTimer);
    // PreLogin connections cannot be carried by seamless travel without a controller.
    if (DSGameInstanceSubsystem)
        for (const auto& Pending : PendingLogins) DSGameInstanceSubsystem->ReleasePlayerSession(Pending.Key);
    PendingLogins.Reset();
    Super::EndPlay(EndPlayReason);
}

void ADS_LobbyGameMode::PostLogin(APlayerController* NewPlayer)
{
    Super::PostLogin(NewPlayer);
    RegisterLobbyPlayer(Cast<ADSPlayerController>(NewPlayer));
    RefreshLobbyRoster();
}

void ADS_LobbyGameMode::HandleStartingNewPlayer_Implementation(APlayerController* NewPlayer)
{
    Super::HandleStartingNewPlayer_Implementation(NewPlayer);
    RegisterLobbyPlayer(Cast<ADSPlayerController>(NewPlayer));
    RefreshLobbyRoster();
}

void ADS_LobbyGameMode::InitSeamlessTravelPlayer(AController* NewController)
{
    Super::InitSeamlessTravelPlayer(NewController);
    RegisterLobbyPlayer(Cast<ADSPlayerController>(NewController));
    RefreshLobbyRoster();
}

void ADS_LobbyGameMode::RegisterLobbyPlayer(ADSPlayerController* Player)
{
    if (!IsValid(Player) || Player->bConnectionTransferred || JoinedPlayers.Contains(Player)) return;
    APlayerState* State = Player->GetPlayerState<APlayerState>();
    if (!IsValid(State) || State->IsABot() || State->IsOnlyASpectator()) return;
    if (!Player->HasClientLoadedCurrentWorld())
    {
        JoiningPlayers.AddUnique(Player);
        return;
    }
    if (DSGameInstanceSubsystem) DSGameInstanceSubsystem->RegisterConnection(Player);
    else if (Player->LobbyJoinSequence == 0) Player->LobbyJoinSequence = FallbackJoinSequence++;
    if (Player->Username.IsEmpty()) Player->Username = State->GetPlayerName();
    if (Player->Username.IsEmpty()) Player->Username = FString::Printf(TEXT("Player %d"), State->GetPlayerId());
    State->SetPlayerName(Player->Username);
    JoinedPlayers.Add(Player);
    JoiningPlayers.Remove(Player);
    PendingLogins.Remove(Player->PlayerSessionId);
    ++ConnectionGeneration;
    AddPlayerInfoToLobbyState(Player);
}

void ADS_LobbyGameMode::Logout(AController* Exiting)
{
    ADSPlayerController* Player = Cast<ADSPlayerController>(Exiting);
    if (IsValid(Player) && !Player->bConnectionTransferred)
    {
        RemovePlayerInfoFromLobbyState(Player);
        JoinedPlayers.Remove(Player);
        JoiningPlayers.Remove(Player);
        LastActionTimes.Remove(Player);
        PendingLogins.Remove(Player->PlayerSessionId);
        RemovePlayerSession(Player);
        ++ConnectionGeneration;
    }
    Super::Logout(Exiting); // Engine player count is already decremented after this call.
    RefreshLobbyRoster();
}

bool ADS_LobbyGameMode::HasPendingConnections() const
{
    if (!PendingLogins.IsEmpty() || !JoiningPlayers.IsEmpty()) return true;
    if (DSGameInstanceSubsystem)
        for (ADSPlayerController* Player : DSGameInstanceSubsystem->GetConnectedPlayers())
            if (Player->GetWorld() != GetWorld() || !JoinedPlayers.Contains(Player) || !Player->HasClientLoadedCurrentWorld()) return true;
    return false;
}

void ADS_LobbyGameMode::RefreshLobbyRoster()
{
    JoinedPlayers.RemoveAll([](const TWeakObjectPtr<ADSPlayerController>& Player)
    {
        return !Player.IsValid() || Player->bConnectionTransferred;
    });
    JoiningPlayers.RemoveAll([](const TWeakObjectPtr<ADSPlayerController>& Player) { return !Player.IsValid(); });
    ADSPlayerController* Selected = nullptr;
    int32 Count = 0;
    for (const auto& WeakPlayer : JoinedPlayers)
    {
        ADSPlayerController* Player = WeakPlayer.Get();
        const APlayerState* State = Player->GetPlayerState<APlayerState>();
        if (!IsValid(State) || State->IsABot() || State->IsOnlyASpectator() || !Player->HasClientLoadedCurrentWorld()) continue;
        ++Count;
        if (!Selected || Player->LobbyJoinSequence < Selected->LobbyJoinSequence) Selected = Player;
    }
    const uint64 NewSequence = Selected ? Selected->LobbyJoinSequence : 0;
    const bool bLeaderChanged = LeaderSequence != NewSequence;
    const bool bPreviousLeader = LeaderSequence != 0;
    LobbyLeader = Selected;
    LeaderSequence = NewSequence;
    APlayerState* NewLeaderState = Selected ? Selected->GetPlayerState<APlayerState>() : nullptr;
    const FString NewLeaderName = Selected ? Selected->Username : FString();
    const bool bReady = !HasPendingConnections();
    const bool bAdmissionReady = !DSGameInstanceSubsystem || DSGameInstanceSubsystem->IsAdmissionApplied(true);
    const bool bChanged = ControlState.PlayerCount != Count || ControlState.Leader != NewLeaderState
        || ControlState.LeaderUsername != NewLeaderName || ControlState.bRosterReady != bReady
        || ControlState.bAdmissionReady != bAdmissionReady;
    ControlState.PlayerCount = Count;
    ControlState.Leader = NewLeaderState;
    ControlState.LeaderUsername = NewLeaderName;
    ControlState.bRosterReady = bReady;
    ControlState.bAdmissionReady = bAdmissionReady;
    if (ControlState.Status != ELobbyStatus::SeamlessTravelling
        && ((bLeaderChanged && bPreviousLeader) || (Count < MinPlayers && ControlState.Status != ELobbyStatus::WaitingForPlayers)))
    {
        CancelLobbyStart(bLeaderChanged ? TEXT("The lobby leader left. Waiting for the new leader.") : TEXT("Waiting for more players."));
    }
    else if (bChanged) PublishLobbyControl();
}

void ADS_LobbyGameMode::MaintainLobby()
{
    if (ControlState.Status == ELobbyStatus::SeamlessTravelling) return;
    const double Now = FPlatformTime::Seconds();
    const auto Waiting = JoiningPlayers;
    for (const auto& Player : Waiting) if (Player.IsValid()) RegisterLobbyPlayer(Player.Get());
    TArray<FString> Expired;
    for (const auto& Pending : PendingLogins) if (Now - Pending.Value.AcceptedAt >= 60.0) Expired.Add(Pending.Key);
    for (const FString& Id : Expired)
    {
        PendingLogins.Remove(Id);
        if (DSGameInstanceSubsystem) DSGameInstanceSubsystem->ReleasePlayerSession(Id);
        for (const auto& Player : Waiting)
            if (Player.IsValid() && Player->PlayerSessionId == Id)
            {
                Player->ClientReturnToMainMenuWithTextReason(FText::FromString(TEXT("Lobby connection timed out. Please join again.")));
                Player->Destroy();
            }
        ++ConnectionGeneration;
    }
    if (DSGameInstanceSubsystem)
    {
        // Returning controllers preserve their order, but cannot hold the lobby forever after a failed load.
        if (bRestoringRoster && Now >= RestorationDeadline)
            for (ADSPlayerController* Player : DSGameInstanceSubsystem->GetConnectedPlayers())
                if (!JoinedPlayers.Contains(Player))
                {
                    Player->ClientReturnToMainMenuWithTextReason(FText::FromString(TEXT("Returning to the lobby timed out. Please reconnect.")));
                    RemovePlayerSession(Player);
                    Player->Destroy();
                }
        if (bRestoringRoster && !HasPendingConnections()) bRestoringRoster = false;
        DSGameInstanceSubsystem->RequestAdmission(ControlState.Status != ELobbyStatus::PreparingMatch && !bRestoringRoster);
    }
    RefreshLobbyRoster();
    if (ControlState.Status == ELobbyStatus::PreparingMatch) PollPreparation();
}

void ADS_LobbyGameMode::PublishLobbyControl()
{
    ControlState.AdvanceRevision();
    if (ADS_GameState* State = GetGameState<ADS_GameState>(); IsValid(State) && IsValid(State->LobbyState))
        State->LobbyState->SetControlState(ControlState);
}

double ADS_LobbyGameMode::ServerNow() const
{
    return GameState ? GameState->GetServerWorldTimeSeconds() : GetWorld()->GetTimeSeconds();
}

bool ADS_LobbyGameMode::ValidateRequest(ADSPlayerController* Requester, int32 ExpectedRevision)
{
    if (!HasAuthority() || !IsValid(Requester) || !JoinedPlayers.Contains(Requester)) return false;
    const double Now = FPlatformTime::Seconds();
    if (const double* Last = LastActionTimes.Find(Requester); Last && Now - *Last < .2) return false;
    LastActionTimes.Add(Requester, Now);
    RefreshLobbyRoster();
    if (LobbyLeader.Get() != Requester)
    {
        Requester->Client_LobbyActionRejected(TEXT("Only the lobby leader can control the countdown."));
        return false;
    }
    if (ExpectedRevision != ControlState.Revision)
    {
        Requester->Client_LobbyActionRejected(TEXT("The lobby changed. Please try again."));
        return false;
    }
    return true;
}

bool ADS_LobbyGameMode::ValidateDestination() const
{
    const FString Package = DestinationMap.ToSoftObjectPath().GetLongPackageName();
    return !Package.IsEmpty() && FPackageName::IsValidLongPackageName(Package) && FPackageName::DoesPackageExist(Package);
}

void ADS_LobbyGameMode::RequestLobbyStart(ADSPlayerController* Requester, int32 ExpectedRevision)
{
    if (!ValidateRequest(Requester, ExpectedRevision)) return;
    if (!ValidateDestination())
    {
        Requester->Client_LobbyActionRejected(TEXT("The server's destination map is not configured or cooked."));
        return;
    }
    if (!ControlState.Start(ServerNow()))
    {
        Requester->Client_LobbyActionRejected(TEXT("Wait until the lobby is ready and at least two players have joined."));
        return;
    }
    ScheduleCountdown();
    PublishLobbyControl();
}

void ADS_LobbyGameMode::RequestLobbyPause(ADSPlayerController* Requester, int32 ExpectedRevision)
{
    if (!ValidateRequest(Requester, ExpectedRevision)) return;
    if (!ControlState.Pause(ServerNow()))
    {
        Requester->Client_LobbyActionRejected(TEXT("The countdown is no longer running."));
        return;
    }
    GetWorldTimerManager().ClearTimer(CountdownFinishedTimer);
    PublishLobbyControl();
}

void ADS_LobbyGameMode::RequestLobbyResume(ADSPlayerController* Requester, int32 ExpectedRevision)
{
    if (!ValidateRequest(Requester, ExpectedRevision)) return;
    if (!ValidateDestination() || !ControlState.Resume(ServerNow()))
    {
        Requester->Client_LobbyActionRejected(TEXT("The paused lobby is not ready to resume yet."));
        return;
    }
    ScheduleCountdown();
    PublishLobbyControl();
}

void ADS_LobbyGameMode::ScheduleCountdown()
{
    GetWorldTimerManager().SetTimer(CountdownFinishedTimer, this, &ThisClass::CountdownFinished,
        FMath::Max(.001f, ControlState.GetRemaining(ServerNow())), false);
}

void ADS_LobbyGameMode::CountdownFinished()
{
    RefreshLobbyRoster();
    if (ControlState.Status != ELobbyStatus::CountdownToSeamlessTravel) return;
    if (!ValidateDestination() || ControlState.PlayerCount < MinPlayers || !LobbyLeader.IsValid())
    {
        CancelLobbyStart(TEXT("The lobby is not ready to start."));
        return;
    }
    ControlState.Status = ELobbyStatus::PreparingMatch;
    ControlState.CountdownEndServerTime = 0.0;
    ControlState.bAdmissionReady = false;
    PreparationDeadline = FPlatformTime::Seconds() + JoinGraceSeconds;
    ++PreparationGeneration;
    NextReservationQueryTime = 0.0;
    PublishLobbyControl();
    PollPreparation();
}

void ADS_LobbyGameMode::CancelLobbyStart(const FString& Reason)
{
    GetWorldTimerManager().ClearTimer(CountdownFinishedTimer);
    ++PreparationGeneration;
    ControlState.Reset();
    ControlState.StatusMessage = Reason;
    if (DSGameInstanceSubsystem) DSGameInstanceSubsystem->RequestAdmission(!bRestoringRoster);
    ControlState.bAdmissionReady = !DSGameInstanceSubsystem || DSGameInstanceSubsystem->IsAdmissionApplied(true);
    PublishLobbyControl();
}

void ADS_LobbyGameMode::PollPreparation()
{
    if (ControlState.Status != ELobbyStatus::PreparingMatch) return;
    if (FPlatformTime::Seconds() >= PreparationDeadline)
    {
        CancelLobbyStart(TEXT("A player is still connecting, or admission could not be checked. Start again when ready."));
        return;
    }
    if (DSGameInstanceSubsystem)
    {
        DSGameInstanceSubsystem->RequestAdmission(false);
        if (!DSGameInstanceSubsystem->IsAdmissionApplied(false)) return;
    }
    if (bReservationQueryInFlight || FPlatformTime::Seconds() < NextReservationQueryTime) return;
    bReservationQueryInFlight = true;
    const uint64 Generation = PreparationGeneration;
    const uint64 Connections = ConnectionGeneration;
    const TWeakObjectPtr<ADS_LobbyGameMode> WeakThis(this);
    auto Completion = [WeakThis, Generation, Connections](FDSReservationSnapshot Snapshot)
    {
        if (!WeakThis.IsValid()) return;
        WeakThis->bReservationQueryInFlight = false;
        WeakThis->NextReservationQueryTime = FPlatformTime::Seconds() + 1.0;
        WeakThis->FinishPreparation(Snapshot, Generation, Connections);
    };
    if (DSGameInstanceSubsystem) DSGameInstanceSubsystem->QueryReservations(MoveTemp(Completion));
    else
    {
        FDSReservationSnapshot LocalSnapshot;
        LocalSnapshot.bSuccess = true;
        Completion(MoveTemp(LocalSnapshot));
    }
}

void ADS_LobbyGameMode::FinishPreparation(const FDSReservationSnapshot& Snapshot, uint64 ExpectedGeneration, uint64 ExpectedConnections)
{
    if (ExpectedGeneration != PreparationGeneration || ExpectedConnections != ConnectionGeneration
        || ControlState.Status != ELobbyStatus::PreparingMatch) return;
    RefreshLobbyRoster();
    if (ControlState.Status != ELobbyStatus::PreparingMatch || !Snapshot.bSuccess || !Snapshot.Reserved.IsEmpty()
        || HasPendingConnections()) return;
    if (FPlatformTime::Seconds() >= PreparationDeadline || !ValidateDestination())
    {
        CancelLobbyStart(TEXT("Match preparation timed out or its map is unavailable."));
        return;
    }
    for (const FString& Id : Snapshot.Active)
        if (!JoinedPlayers.ContainsByPredicate([&Id](const TWeakObjectPtr<ADSPlayerController>& Player)
            { return Player.IsValid() && Player->PlayerSessionId == Id && Player->HasClientLoadedCurrentWorld(); })) return;
    if (!LobbyLeader.IsValid() || ControlState.PlayerCount < MinPlayers) return;
    if (DSGameInstanceSubsystem && !DSGameInstanceSubsystem->IsAdmissionApplied(false)) return;
    ControlState.Status = ELobbyStatus::SeamlessTravelling;
    PublishLobbyControl();
    if (DSGameInstanceSubsystem) DSGameInstanceSubsystem->CaptureMatchRoster(MinPlayers);
    if (!TrySeamlessTravel(DestinationMap)) CancelLobbyStart(TEXT("Could not load the match map. Please try again."));
}

void ADS_LobbyGameMode::PreLogin(const FString& Options, const FString& Address, const FUniqueNetIdRepl& UniqueId, FString& ErrorMessage)
{
    Super::PreLogin(Options, Address, UniqueId, ErrorMessage);
    if (!ErrorMessage.IsEmpty()) return;
    if (ControlState.Status == ELobbyStatus::SeamlessTravelling)
    {
        ErrorMessage = TEXT("LOBBY_STARTING: This lobby is loading a match. Please retry this room later.");
        return;
    }
    const UNetDriver* Driver = GetWorld()->GetNetDriver();
    if (GetNetMode() == NM_ListenServer && Driver && Driver->GetClass()->GetFName() == TEXT("NetDriverEOSBase"))
    {
        const ULocalPlayer* Host = GetGameInstance()->GetFirstGamePlayer();
        const auto* Local = Host ? Host->GetSubsystem<UDSLocalPlayerSubsystem>() : nullptr;
        ErrorMessage = RushlineRooms::ValidateInvitation(Local ? Local->PeerHostTicket : FString(), Options);
        if (!ErrorMessage.IsEmpty()) return;
        if (RushlineRooms::IsStarting(ControlState.Status))
        {
            ErrorMessage = TEXT("LOBBY_STARTING: Wait for this room to return to the lobby.");
            return;
        }
    }
    // Count credentials once across the acceptance and controller stages.
    TSet<FString> Occupied;
    for (const auto& Login : PendingLogins) Occupied.Add(Login.Key);
    int32 OfflinePlayers = 0;
    for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
        if (const ADSPlayerController* Player = Cast<ADSPlayerController>(It->Get()); IsValid(Player) && !Player->bConnectionTransferred)
        {
            if (Player->PlayerSessionId.IsEmpty()) ++OfflinePlayers;
            else Occupied.Add(Player->PlayerSessionId);
        }
    if (Occupied.Num() + OfflinePlayers >= MaxLobbyPlayers)
    {
        ErrorMessage = TEXT("LOBBY_FULL: This lobby has reached its player limit.");
        return;
    }
    const FString Id = UGameplayStatics::ParseOption(Options, TEXT("PlayerSessionId"));
    const FString Username = UGameplayStatics::ParseOption(Options, TEXT("Username"));
#if defined(WITH_GAMELIFT) && WITH_GAMELIFT
    if (!DSGameInstanceSubsystem || !DSGameInstanceSubsystem->IsHostedSessionActive())
    {
        ErrorMessage = TEXT("LOBBY_NOT_READY: Hosted session is not active.");
        return;
    }
    if (Occupied.Contains(Id))
    {
        ErrorMessage = TEXT("This reservation is already connecting or connected.");
        return;
    }
    TryAcceptPlayerSession(Id, Username, ErrorMessage);
#else
    // Non-GameLift builds support local multiplayer testing only, not hosted credential validation.
    if (!Id.IsEmpty()) ErrorMessage = TEXT("This build cannot validate GameLift reservations.");
#endif
}

FString ADS_LobbyGameMode::InitNewPlayer(APlayerController* NewPlayerController, const FUniqueNetIdRepl& UniqueId,
    const FString& Options, const FString& Portal)
{
    FString Error = Super::InitNewPlayer(NewPlayerController, UniqueId, Options, Portal);
    const FString Id = UGameplayStatics::ParseOption(Options, TEXT("PlayerSessionId"));
    ADSPlayerController* Player = Cast<ADSPlayerController>(NewPlayerController);
#if defined(WITH_GAMELIFT) && WITH_GAMELIFT
    const FPendingLobbyLogin* Verified = PendingLogins.Find(Id);
    if (Error.IsEmpty() && (!Verified || !IsValid(Player))) Error = TEXT("Player reservation was not accepted.");
    if (Error.IsEmpty())
    {
        Player->Username = Verified->Username;
        Player->PlayerSessionId = Id;
    }
#else
    if (IsValid(Player))
    {
        const FString EncodedName = UGameplayStatics::ParseOption(Options, TEXT("RushlineUsername"));
        if (EncodedName.IsEmpty())
        {
            Player->Username = UGameplayStatics::ParseOption(Options, TEXT("Name"));
        }
        else
        {
            const FString AccountName = FGenericPlatformHttp::UrlDecode(EncodedName);
            const bool bInvalidName = AccountName.IsEmpty() || AccountName.Len() > 128 ||
                AccountName.Contains(TEXT("\n")) || AccountName.Contains(TEXT("\r"));
            if (bInvalidName) Error = TEXT("Invalid Rushline account display name.");
            else
            {
                Player->Username = AccountName;
                ChangeName(NewPlayerController, AccountName, true);
            }
        }
    }
#endif
    if (!Error.IsEmpty())
    {
        if (PendingLogins.Remove(Id) > 0 && DSGameInstanceSubsystem) DSGameInstanceSubsystem->ReleasePlayerSession(Id);
    }
    return Error;
}

void ADS_LobbyGameMode::TryAcceptPlayerSession(const FString& PlayerSessionId, const FString& Username, FString& OutErrorMessage)
{
    OutErrorMessage = TEXT("The player reservation could not be verified.");
#if defined(WITH_GAMELIFT) && WITH_GAMELIFT
    if (PlayerSessionId.IsEmpty() || !DSGameInstanceSubsystem) return;
    Aws::GameLift::Server::Model::DescribePlayerSessionsRequest Request;
    Request.SetPlayerSessionId(TCHAR_TO_UTF8(*PlayerSessionId));
    const auto Outcome = Aws::GameLift::Server::DescribePlayerSessions(Request);
    if (!Outcome.IsSuccess()) return;
    int32 Count = 0;
    const auto* Sessions = Outcome.GetResult().GetPlayerSessions(Count);
    for (int32 Index = 0; Sessions && Index < Count; ++Index)
    {
        const auto& Session = Sessions[Index];
        const FString VerifiedName = UTF8_TO_TCHAR(Session.GetPlayerId());
        if (PlayerSessionId != UTF8_TO_TCHAR(Session.GetPlayerSessionId())
            || DSGameInstanceSubsystem->GetHostedGameSessionId() != UTF8_TO_TCHAR(Session.GetGameSessionId())
            || Session.GetStatus() != Aws::GameLift::Server::Model::PlayerSessionStatus::RESERVED
            || VerifiedName.IsEmpty() || (!Username.IsEmpty() && Username != VerifiedName)) continue;
        for (const auto& Pending : PendingLogins) if (Pending.Value.Username == VerifiedName) return;
        for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
            if (const ADSPlayerController* Existing = Cast<ADSPlayerController>(It->Get());
                IsValid(Existing) && !Existing->bConnectionTransferred && Existing->Username == VerifiedName) return;
        if (!Aws::GameLift::Server::AcceptPlayerSession(TCHAR_TO_UTF8(*PlayerSessionId)).IsSuccess()) return;
        FPendingLobbyLogin Login;
        Login.Username = VerifiedName;
        Login.AcceptedAt = FPlatformTime::Seconds();
        PendingLogins.Add(PlayerSessionId, MoveTemp(Login));
        ++ConnectionGeneration;
        OutErrorMessage.Reset();
        return;
    }
#endif
}

void ADS_LobbyGameMode::AddPlayerInfoToLobbyState(AController* Player) const
{
    ADSPlayerController* Controller = Cast<ADSPlayerController>(Player);
    ADS_GameState* State = GetGameState<ADS_GameState>();
    if (IsValid(State) && IsValid(State->LobbyState) && IsValid(Controller))
        State->LobbyState->AddPlayerInfo(FLobbyPlayerInfo(Controller->Username));
}

void ADS_LobbyGameMode::RemovePlayerInfoFromLobbyState(AController* Player) const
{
    ADSPlayerController* Controller = Cast<ADSPlayerController>(Player);
    ADS_GameState* State = GetGameState<ADS_GameState>();
    if (IsValid(State) && IsValid(State->LobbyState) && IsValid(Controller))
        State->LobbyState->RemovePlayerInfo(Controller->Username);
}

void ADS_LobbyGameMode::InitGameLift()
{
#if defined(WITH_GAMELIFT) && WITH_GAMELIFT
    if (DSGameInstanceSubsystem)
    {
        FServerParameters Parameters;
        SetServerParameters(Parameters);
        DSGameInstanceSubsystem->InitGameLift(Parameters);
    }
#endif
}
#if defined(WITH_GAMELIFT) && WITH_GAMELIFT
void ADS_LobbyGameMode::SetServerParameters(FServerParameters& OutServerParameters)
{
	bool bIsAnywhereActive = FParse::Param(FCommandLine::Get(), TEXT("glAnywhere"));

	if (bIsAnywhereActive)
	{
		UE_LOG(LogDedicatedServers, Log, TEXT("Configuring server parameters for Anywhere..."));

		FString ArgValue;

		if (FParse::Value(FCommandLine::Get(), TEXT("glAnywhereWebSocketUrl="), ArgValue))
			OutServerParameters.m_webSocketUrl = TCHAR_TO_UTF8(*ArgValue);

		if (FParse::Value(FCommandLine::Get(), TEXT("glAnywhereFleetId="), ArgValue))
			OutServerParameters.m_fleetId = TCHAR_TO_UTF8(*ArgValue);

		if (FParse::Value(FCommandLine::Get(), TEXT("glAnywhereHostId="), ArgValue))
			OutServerParameters.m_hostId = TCHAR_TO_UTF8(*ArgValue);

		if (FParse::Value(FCommandLine::Get(), TEXT("glAnywhereAuthToken="), ArgValue))
			OutServerParameters.m_authToken = TCHAR_TO_UTF8(*ArgValue);

		if (FParse::Value(FCommandLine::Get(), TEXT("glAnywhereProcessId="), ArgValue))
		{
			OutServerParameters.m_processId = TCHAR_TO_UTF8(*ArgValue);
		}
		else
		{
			FString PIDString = FString::Printf(TEXT("PID_%d"), FPlatformProcess::GetCurrentProcessId());
			OutServerParameters.m_processId = TCHAR_TO_UTF8(*PIDString);
		}
	}
	else
	{
		FString PIDString = FString::Printf(TEXT("PID_%d"), FPlatformProcess::GetCurrentProcessId());
		OutServerParameters.m_processId = TCHAR_TO_UTF8(*PIDString);
	}
}
#endif

#include "Game/DS_GameInstanceSubsystem.h"
#include "DedicatedServers/DedicatedServers.h"
#include "Async/Async.h"
#include "Containers/Ticker.h"
#include "Player/DSPlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Game/DS_LobbyGameMode.h"
#include "Game/DS_MatchGameMode.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#if defined(WITH_GAMELIFT) && WITH_GAMELIFT
#include "GameLiftServerSDK.h"
#include "Misc/FileHelper.h"
#endif


UDS_GameInstanceSubsystem::UDS_GameInstanceSubsystem()
{
	bGameLiftInitialized = false;	
}

void UDS_GameInstanceSubsystem::Deinitialize()
{
	ClearLobbyReturnTimeout();
	Super::Deinitialize();
}

void UDS_GameInstanceSubsystem::BeginLobbyReturnTimeout(double Deadline)
{
	if (LobbyReturnDeadline > 0.0) return; // Retries cannot extend the overall limit.
	LobbyReturnDeadline = Deadline;
	LobbyReturnOriginWorld = GetWorld();
	LobbyReturnTicker = FTSTicker::GetCoreTicker().AddTicker(
		FTickerDelegate::CreateUObject(this, &ThisClass::TickLobbyReturnTimeout), .1f);
}

void UDS_GameInstanceSubsystem::ClearLobbyReturnTimeout()
{
	FTSTicker::GetCoreTicker().RemoveTicker(LobbyReturnTicker);
	LobbyReturnTicker.Reset();
	LobbyReturnDeadline = 0.0;
	LobbyReturnOriginWorld.Reset();
}

bool UDS_GameInstanceSubsystem::TickLobbyReturnTimeout(float DeltaSeconds)
{
	UWorld* World = GetWorld();
	if (!World || World->GetAuthGameMode<ADS_LobbyGameMode>()
		|| (World != LobbyReturnOriginWorld.Get() && !World->IsInSeamlessTravel()))
	{
		// The lobby already has its own timeout for clients still restoring their roster.
		// Also disarm if Unreal completed its own disconnect/default-map fallback.
		ClearLobbyReturnTimeout();
		return false;
	}
	if (FPlatformTime::Seconds() < LobbyReturnDeadline) return true;
	if (ADS_MatchGameMode* Mode = World->GetAuthGameMode<ADS_MatchGameMode>()) Mode->AbortLobbyReturn();
	else ReturnPlayersToMainMenu(); // Also covers a stalled transition after the match mode was destroyed.
	return false;
}

void UDS_GameInstanceSubsystem::ReturnPlayersToMainMenu()
{
	ClearLobbyReturnTimeout();
	UWorld* World = GetWorld();
	if (!World) return;
	const FText Reason = NSLOCTEXT("MatchPreparation", "ReturnFailed", "Unable to return to the lobby. Please join again.");
	// Notify remote players before the host disconnects and closes its net driver.
	for (ADSPlayerController* Player : GetConnectedPlayers())
	{
		if (!Player->IsLocalController()) Player->ClientReturnToMainMenuWithTextReason(Reason);
		ReleasePlayerSession(Player->PlayerSessionId);
		Player->PlayerSessionId.Reset();
		ForgetConnection(Player);
	}
	World->NextURL.Reset();
	// Unreal's disconnect/default-map path also cancels pending travel during LoadMap.
	// Clients use StartupMap; a dedicated server resets to its configured default map.
	GetGameInstance()->ReturnToMainMenu();
}

#if defined(WITH_GAMELIFT) && WITH_GAMELIFT
void UDS_GameInstanceSubsystem::InitGameLift(const FServerParameters& ServerParams)
{
	if (bGameLiftInitialized) return;
    // The local Anywhere launcher normally observes UE_LOG via -abslog.
    // Shipping compiles those logs out. Publish only the SDK outcome, without credentials.
    auto WriteLauncherStatus = [](const TCHAR* Message)
    {
#if UE_SERVER && UE_BUILD_SHIPPING && !USE_LOGGING_IN_SHIPPING
        FString StatusFile;
        if (FParse::Param(FCommandLine::Get(), TEXT("RushlineAnywhereStatus"))
            && FParse::Param(FCommandLine::Get(), TEXT("glAnywhere"))
            && FParse::Value(FCommandLine::Get(), TEXT("abslog="), StatusFile))
        {
            FFileHelper::SaveStringToFile(Message, *StatusFile, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
        }
#endif
    };
	
	UE_LOG(LogDedicatedServers, Log, TEXT("Initializing GameLift SDK..."));
	FGameLiftServerSDKModule* GameLiftSdkModule = &FModuleManager::LoadModuleChecked<FGameLiftServerSDKModule>(FName("GameLiftServerSDK"));
	
	FGameLiftGenericOutcome InitOutcome = GameLiftSdkModule->InitSDK(ServerParams);
	if (!InitOutcome.IsSuccess())
	{
		WriteLauncherStatus(TEXT("InitSDK Failed: GameLift initialization failed."));
		UE_LOG(LogDedicatedServers, Error, TEXT("InitSDK Failed: %s"), *InitOutcome.GetError().m_errorMessage);
		return;
	}

	ProcessParameters = MakeShared<FProcessParameters>();
	
	ProcessParameters->OnStartGameSession.BindUObject(this, &UDS_GameInstanceSubsystem::OnStartGameSession);
	ProcessParameters->OnTerminate.BindUObject(this, &UDS_GameInstanceSubsystem::OnProcessTerminate);
	ProcessParameters->OnHealthCheck.BindUObject(this, &UDS_GameInstanceSubsystem::OnHealthCheck);

	int32 Port = 7777;
	FParse::Value(FCommandLine::Get(), TEXT("port="), Port);
	ProcessParameters->port = Port;

	TArray<FString> LogFiles;
	LogFiles.Add(FPaths::ProjectLogDir() / TEXT("Server.log"));
	ProcessParameters->logParameters = LogFiles;

	UE_LOG(LogDedicatedServers, Log, TEXT("Calling ProcessReady..."));
	FGameLiftGenericOutcome ReadyOutcome = GameLiftSdkModule->ProcessReady(*ProcessParameters);

	if (ReadyOutcome.IsSuccess())
	{
		WriteLauncherStatus(TEXT("Process Ready Succeeded!"));
		UE_LOG(LogDedicatedServers, Log, TEXT("Process Ready Succeeded!"));
	}
	else
	{
		WriteLauncherStatus(TEXT("Process Ready Failed: GameLift rejected ProcessReady."));
		UE_LOG(LogDedicatedServers, Error, TEXT("Process Ready Failed: %s"), *ReadyOutcome.GetError().m_errorMessage);
	}
	bGameLiftInitialized = ReadyOutcome.IsSuccess();
}
#endif

#if defined(WITH_GAMELIFT) && WITH_GAMELIFT
void UDS_GameInstanceSubsystem::OnStartGameSession(Aws::GameLift::Server::Model::GameSession OnGameSession)
{
	const FString GameSessionId = UTF8_TO_TCHAR(OnGameSession.GetGameSessionId());
	const TWeakObjectPtr<UDS_GameInstanceSubsystem> WeakThis(this);
	AsyncTask(ENamedThreads::GameThread, [WeakThis, GameSessionId]()
	{
		if (!WeakThis.IsValid()) return;
		WeakThis->HostedGameSessionId = GameSessionId;
		const auto Outcome = Aws::GameLift::Server::ActivateGameSession();
		WeakThis->bHostedSessionActive = Outcome.IsSuccess();
		if (!Outcome.IsSuccess())
			UE_LOG(LogDedicatedServers, Error, TEXT("Could not activate hosted game session."));
		WeakThis->RequestAdmission(true);
	});
}

void UDS_GameInstanceSubsystem::OnProcessTerminate()
{
	UE_LOG(LogDedicatedServers, Log, TEXT("Game Server Process is terminating"));

	FGameLiftServerSDKModule* GameLiftSdkModule = &FModuleManager::LoadModuleChecked<FGameLiftServerSDKModule>(FName("GameLiftServerSDK"));
	GameLiftSdkModule->ProcessEnding();
    
	FGenericPlatformMisc::RequestExit(false);
}

bool UDS_GameInstanceSubsystem::OnHealthCheck()
{
	UE_LOG(LogDedicatedServers, Log, TEXT("Performing Health Check"));
	return true;
}
#endif

bool UDS_GameInstanceSubsystem::IsHostedSessionActive() const
{
#if defined(WITH_GAMELIFT) && WITH_GAMELIFT
	return bGameLiftInitialized && bHostedSessionActive;
#else
	return true; // Local Editor/listen-server play has no hosted GameLift session.
#endif
}

bool UDS_GameInstanceSubsystem::IsAdmissionApplied(bool bOpen) const
{
#if defined(WITH_GAMELIFT) && WITH_GAMELIFT
	return IsHostedSessionActive() && bPolicyKnown && !bAdmissionInFlight
		&& bAppliedAdmissionOpen == bOpen && bDesiredAdmissionOpen == bOpen;
#else
	return bDesiredAdmissionOpen == bOpen;
#endif
}

void UDS_GameInstanceSubsystem::RequestAdmission(bool bOpen)
{
	check(IsInGameThread());
	bDesiredAdmissionOpen = bOpen;
#if defined(WITH_GAMELIFT) && WITH_GAMELIFT
	if (!IsHostedSessionActive() || bAdmissionInFlight || (bPolicyKnown && bAppliedAdmissionOpen == bOpen)
		|| FPlatformTime::Seconds() - LastAdmissionFailure < 1.0) return;
	bAdmissionInFlight = true;
	const TWeakObjectPtr<UDS_GameInstanceSubsystem> WeakThis(this);
	Async(EAsyncExecution::ThreadPool, [WeakThis, bOpen]()
	{
		const auto Policy = bOpen ? Aws::GameLift::Server::Model::PlayerSessionCreationPolicy::ACCEPT_ALL
			: Aws::GameLift::Server::Model::PlayerSessionCreationPolicy::DENY_ALL;
		const bool bSuccess = Aws::GameLift::Server::UpdatePlayerSessionCreationPolicy(Policy).IsSuccess();
		AsyncTask(ENamedThreads::GameThread, [WeakThis, bOpen, bSuccess]()
		{
			if (!WeakThis.IsValid()) return;
			auto* Self = WeakThis.Get();
			Self->bAdmissionInFlight = false;
			Self->bPolicyKnown = bSuccess;
			if (bSuccess) Self->bAppliedAdmissionOpen = bOpen;
			else
			{
				Self->LastAdmissionFailure = FPlatformTime::Seconds();
				UE_LOG(LogDedicatedServers, Warning, TEXT("GameLift admission policy update failed; will retry."));
				FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([WeakThis](float)
				{
					if (WeakThis.IsValid()) WeakThis->RequestAdmission(WeakThis->bDesiredAdmissionOpen);
					return false;
				}), 1.1f);
			}
			// A cancelled close may already have succeeded externally. Reconcile, don't just discard it.
			Self->RequestAdmission(Self->bDesiredAdmissionOpen);
		});
	});
#endif
}

void UDS_GameInstanceSubsystem::QueryReservations(TFunction<void(FDSReservationSnapshot)> Completion)
{
#if defined(WITH_GAMELIFT) && WITH_GAMELIFT
	const FString SessionId = HostedGameSessionId;
	Async(EAsyncExecution::ThreadPool, [SessionId, Completion = MoveTemp(Completion)]() mutable
	{
		FDSReservationSnapshot Snapshot;
		FString NextToken;
		TSet<FString> SeenTokens;
		do
		{
			Aws::GameLift::Server::Model::DescribePlayerSessionsRequest Request;
			Request.SetGameSessionId(TCHAR_TO_UTF8(*SessionId));
			// The GameLift Server SDK accepts at most 50 sessions per page.
			Request.SetLimit(50);
			if (!NextToken.IsEmpty()) Request.SetNextToken(TCHAR_TO_UTF8(*NextToken));
			const auto Outcome = Aws::GameLift::Server::DescribePlayerSessions(Request);
			if (!Outcome.IsSuccess())
			{
				UE_LOG(LogDedicatedServers, Warning, TEXT("Lobby reservation query failed (DescribePlayerSessions): %s"),
					UTF8_TO_TCHAR(Outcome.GetError().GetErrorMessage()));
				break;
			}
			int32 Count = 0;
			const auto* Players = Outcome.GetResult().GetPlayerSessions(Count);
			for (int32 Index = 0; Players && Index < Count; ++Index)
			{
				const auto& Player = Players[Index];
				const FString Id = UTF8_TO_TCHAR(Player.GetPlayerSessionId());
				if (Player.GetStatus() == Aws::GameLift::Server::Model::PlayerSessionStatus::RESERVED)
					Snapshot.Reserved.Add(Id);
				if (Player.GetStatus() == Aws::GameLift::Server::Model::PlayerSessionStatus::ACTIVE)
					Snapshot.Active.Add(Id);
			}
			NextToken = UTF8_TO_TCHAR(Outcome.GetResult().GetNextToken());
			if (NextToken.IsEmpty()) { Snapshot.bSuccess = true; break; }
			if (SeenTokens.Contains(NextToken)) break;
			SeenTokens.Add(NextToken);
		} while (SeenTokens.Num() < 100);
		AsyncTask(ENamedThreads::GameThread, [Completion = MoveTemp(Completion), Snapshot = MoveTemp(Snapshot)]() mutable
		{
			Completion(MoveTemp(Snapshot));
		});
	});
#else
	FDSReservationSnapshot Snapshot;
	Snapshot.bSuccess = true;
	Completion(MoveTemp(Snapshot));
#endif
}

uint64 UDS_GameInstanceSubsystem::RegisterConnection(ADSPlayerController* Controller)
{
	check(IsInGameThread());
	if (!IsValid(Controller) || !Controller->HasAuthority()) return 0;
	if (Controller->LobbyJoinSequence == 0) Controller->LobbyJoinSequence = NextJoinSequence++;
	FDSConnectedPlayer& Record = Connections.FindOrAdd(Controller->LobbyJoinSequence);
	Record.Controller = Controller;
	Record.PlayerSessionId = Controller->PlayerSessionId;
	return Controller->LobbyJoinSequence;
}

void UDS_GameInstanceSubsystem::TransferConnection(ADSPlayerController* OldController, ADSPlayerController* NewController)
{
	if (IsValid(OldController) && IsValid(NewController) && OldController->LobbyJoinSequence != 0)
		RegisterConnection(NewController);
}

void UDS_GameInstanceSubsystem::ForgetConnection(ADSPlayerController* Controller)
{
	if (!IsValid(Controller) || Controller->bConnectionTransferred) return;
	if (FDSConnectedPlayer* Record = Connections.Find(Controller->LobbyJoinSequence))
		if (Record->Controller.Get() == Controller) Connections.Remove(Controller->LobbyJoinSequence);
}

TArray<ADSPlayerController*> UDS_GameInstanceSubsystem::GetConnectedPlayers() const
{
	TArray<ADSPlayerController*> Result;
	for (const auto& Pair : Connections)
		if (Pair.Value.Controller.IsValid()) Result.Add(Pair.Value.Controller.Get());
	return Result;
}

void UDS_GameInstanceSubsystem::ReleasePlayerSession(const FString& PlayerSessionId)
{
#if defined(WITH_GAMELIFT) && WITH_GAMELIFT
	if (PlayerSessionId.IsEmpty()) return;
	Async(EAsyncExecution::ThreadPool, [PlayerSessionId]()
	{
		if (!Aws::GameLift::Server::RemovePlayerSession(TCHAR_TO_UTF8(*PlayerSessionId)).IsSuccess())
			UE_LOG(LogDedicatedServers, Warning, TEXT("GameLift could not release a departing player session."));
	});
#endif
}

void UDS_GameInstanceSubsystem::CaptureMatchRoster(int32 MinimumPlayers)
{
	PendingMatchRoster.Reset();
	PendingMatchMinimum = FMath::Max(1, MinimumPlayers);
	for (ADSPlayerController* Player : GetConnectedPlayers())
	{
		const APlayerState* State = IsValid(Player) ? Player->GetPlayerState<APlayerState>() : nullptr;
		if (State && !State->IsABot() && !State->IsOnlyASpectator()
			&& !Player->bConnectionTransferred && Player->LobbyJoinSequence != 0)
			PendingMatchRoster.Add(Player->LobbyJoinSequence);
	}
}

TSet<uint64> UDS_GameInstanceSubsystem::ConsumeMatchRoster(int32& OutMinimumPlayers)
{
	OutMinimumPlayers = PendingMatchMinimum;
	TSet<uint64> Result = MoveTemp(PendingMatchRoster);
	PendingMatchRoster.Reset();
	return Result;
}

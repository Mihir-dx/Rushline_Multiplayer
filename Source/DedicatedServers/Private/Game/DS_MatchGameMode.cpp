#include "Game/DS_MatchGameMode.h"
#include "Player/DSPlayerController.h"
#include "Player/DS_MatchPlayerState.h"
#include "UI/GameStats/GameStatsManager.h"
#include "Game/DS_GameInstanceSubsystem.h"
#include "Engine/World.h"
#include "Engine/Engine.h"
#include "GameFramework/GameSession.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/Pawn.h"
#include "EngineUtils.h"

namespace
{
	constexpr int32 MaxLobbyReturnAttempts = 3;
	constexpr double LobbyReturnRetrySeconds = 5.0;
	constexpr double LobbyReturnTimeoutSeconds = 20.0;
	constexpr double ReturnToMenuNoticeSeconds = 3.0;
}

void ADS_MatchGameMode::BeginPlay()
{
	Super::BeginPlay();
	bLifecycleStarted = true;
	if (GEngine) TravelFailureHandle = GEngine->OnTravelFailure().AddUObject(this, &ThisClass::HandleReturnTravelFailure);
	LoadingDeadline = FPlatformTime::Seconds() + (FMath::IsFinite(PlayerLoadingTimeout) ? FMath::Max(1.f, PlayerLoadingTimeout) : 30.f);
	if (GetGameInstance())
		if (UDS_GameInstanceSubsystem* Subsystem = GetGameInstance()->GetSubsystem<UDS_GameInstanceSubsystem>())
			Subsystem->RequestAdmission(false);
	if (GameStatsManagerClass)
	{
		GameStatsManager = NewObject<UGameStatsManager>(this, GameStatsManagerClass);
		GameStatsManager->OnUpdateLeaderboardSucceeded.AddDynamic(this, &ADS_MatchGameMode::OnLeaderboardUpdated);
	}
}

void ADS_MatchGameMode::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (GEngine) GEngine->OnTravelFailure().Remove(TravelFailureHandle);
	Super::EndPlay(EndPlayReason);
}

ADS_MatchGameMode::ADS_MatchGameMode()
{
	bUseSeamlessTravel = true;
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = true;
	MatchStatus = EMatchStatus::WaitingForPlayers;
	PreMatchTimer.Type = ECountdownTimerType::PreMatch;
	PreMatchTimer.CountdownTime = 5.f;
	MatchTimer.Type = ECountdownTimerType::Match;
	PostMatchTimer.Type = ECountdownTimerType::PostMatch;
}

void ADS_MatchGameMode::PostLogin(APlayerController* NewPlayer)
{
	Super::PostLogin(NewPlayer);
	
	RegisterMatchPlayer(Cast<ADSPlayerController>(NewPlayer));
}

void ADS_MatchGameMode::Logout(AController* Exiting)
{
	if (const ADSPlayerController* Player = Cast<ADSPlayerController>(Exiting); Player && !Player->bConnectionTransferred)
	{
		ExpectedPlayers.Remove(Player->LobbyJoinSequence);
		ReadyAcknowledgements.Remove(Player->LobbyJoinSequence);
	}
	RemovePlayerSession(Exiting);
	Super::Logout(Exiting);
}

void ADS_MatchGameMode::PreLogin(const FString& Options, const FString& Address, const FUniqueNetIdRepl& UniqueId, FString& ErrorMessage)
{
	Super::PreLogin(Options, Address, UniqueId, ErrorMessage);
	if (!ErrorMessage.IsEmpty()) return;

#if WITH_EDITOR && (!defined(WITH_GAMELIFT) || !WITH_GAMELIFT)
	// A direct PIE launch has no departing lobby roster. Let its initial test
	// players connect while waiting; packaged and GameLift builds stay lobby-only.
	const UWorld* World = GetWorld();
	if (World && World->WorldType == EWorldType::PIE && !bCapturedLobbyRoster
		&& MatchStatus == EMatchStatus::WaitingForPlayers
		&& !Timing.bPreparationFailed && !bReturnRequested)
	{
		return;
	}
#endif
	ErrorMessage = TEXT("MATCH_IN_PROGRESS: Wait for this room to return to the lobby.");
}

void ADS_MatchGameMode::InitSeamlessTravelPlayer(AController* NewController)
{
	Super::InitSeamlessTravelPlayer(NewController);
	
	RegisterMatchPlayer(Cast<ADSPlayerController>(NewController));
}

void ADS_MatchGameMode::OnCountdownTimerFinished(ECountdownTimerType Type)
{
	Super::OnCountdownTimerFinished(Type);
	
	if (Type == ECountdownTimerType::PreMatch && MatchStatus == EMatchStatus::PreMatch)
	{
		StopCountdownTimer(PreMatchTimer);
		MatchStatus = EMatchStatus::Match;
		Timing.Phase = MatchStatus;
		Timing.Deadline = 0.0;
		Timing.Duration = 0.f;
		PublishTiming();
		StartCountdownTimer(MatchTimer);
		SetClientInputEnabled(true);
	}
	if (Type == ECountdownTimerType::Match && MatchStatus == EMatchStatus::Match)
	{
		StopCountdownTimer(MatchTimer);
		StartTimedPhase(EMatchStatus::PostMatch, PostMatchTimer.CountdownTime);
		SetClientInputEnabled(false);
		OnMatchEnded();
	}
	if (Type == ECountdownTimerType::PostMatch && MatchStatus == EMatchStatus::PostMatch)
	{
		StopCountdownTimer(PostMatchTimer);
		ReturnToLobby();
	}
}

void ADS_MatchGameMode::SetClientInputEnabled(bool bEnabled)
{
	for (FConstPlayerControllerIterator Iterator = GetWorld()->GetPlayerControllerIterator(); Iterator; ++Iterator)
	{
		ADSPlayerController* DSPlayerController = Cast<ADSPlayerController>(Iterator->Get());
		if (IsValid(DSPlayerController))
		{
			DSPlayerController->Client_SetInputEnabled(bEnabled);
		}
	}
}

void ADS_MatchGameMode::EndMatchForPlayerStates()
{
	for (FConstPlayerControllerIterator Iterator = GetWorld()->GetPlayerControllerIterator(); Iterator; ++Iterator)
	{
		if (ADSPlayerController* DSPlayerController = Cast<ADSPlayerController>(Iterator->Get()); IsValid(DSPlayerController))
		{
			if (ADS_MatchPlayerState* MatchPlayerState = DSPlayerController->GetPlayerState<ADS_MatchPlayerState>(); IsValid(MatchPlayerState))
			{
				MatchPlayerState->OnMatchEnded(DSPlayerController->Username);
			}
		}
	}
}

void ADS_MatchGameMode::OnMatchEnded()
{
	
}

void ADS_MatchGameMode::UpdateLeaderboard(const TArray<FString>& LeaderboardNames)
{
#if !defined(WITH_GAMELIFT) || !WITH_GAMELIFT
    // Clients project the wins recorded in their own authenticated results.
    OnLeaderboardUpdated();
#else
	if (IsValid(GameStatsManager))
	{
		GameStatsManager->UpdateLeaderboard(LeaderboardNames);
	}
#endif
}

void ADS_MatchGameMode::OnLeaderboardUpdated()
{
	EndMatchForPlayerStates();
}

void ADS_MatchGameMode::InitGameState()
{
	Super::InitGameState();
	Timing.MatchId = FGuid::NewGuid();
	if (GetGameInstance()) MatchSubsystem = GetGameInstance()->GetSubsystem<UDS_GameInstanceSubsystem>();
	if (MatchSubsystem)
	{
		int32 CapturedMinimum = MinimumMatchPlayers;
		ExpectedPlayers = MatchSubsystem->ConsumeMatchRoster(CapturedMinimum);
		bCapturedLobbyRoster = !ExpectedPlayers.IsEmpty();
		if (bCapturedLobbyRoster) MinimumMatchPlayers = CapturedMinimum;
	}
	MinimumMatchPlayers = FMath::Max(1, MinimumMatchPlayers);
	Timing.ExpectedPlayers = ExpectedPlayers.Num();
	TimingState = GetWorld()->SpawnActor<AMatchTimingState>();
	PublishTiming();
}

void ADS_MatchGameMode::RegisterMatchPlayer(ADSPlayerController* Player)
{
	if (!IsValid(Player) || Player->bConnectionTransferred) return;
	const APlayerState* State = Player->GetPlayerState<APlayerState>();
	if (!State || State->IsABot() || State->IsOnlyASpectator()) return;
	if (MatchSubsystem) MatchSubsystem->RegisterConnection(Player);
	if (!bCapturedLobbyRoster && MatchStatus == EMatchStatus::WaitingForPlayers)
		ExpectedPlayers.Add(Player->LobbyJoinSequence);
	if (MatchStatus != EMatchStatus::Match) Player->Client_SetInputEnabled(false);
}

void ADS_MatchGameMode::ReportClientReady(ADSPlayerController* Player, const FGuid& MatchId)
{
	if (!IsValid(Player) || MatchId != Timing.MatchId || Timing.bPreparationFailed
		|| MatchStatus != EMatchStatus::WaitingForPlayers || Player->GetWorld() != GetWorld()
		|| !ExpectedPlayers.Contains(Player->LobbyJoinSequence) || !Player->HasClientLoadedCurrentWorld()
		|| !IsValid(Player->GetPawn()) || Player->GetPawn()->GetController() != Player) return;
	ReadyAcknowledgements.Add(Player->LobbyJoinSequence, MatchId);
}

void ADS_MatchGameMode::UpdatePreparation(double Now)
{
	TMap<uint64, ADSPlayerController*> Connected;
	if (MatchSubsystem)
	{
		for (ADSPlayerController* Player : MatchSubsystem->GetConnectedPlayers())
			Connected.Add(Player->LobbyJoinSequence, Player);
	}
	else
	{
		for (TActorIterator<ADSPlayerController> It(GetWorld()); It; ++It)
			Connected.Add(It->LobbyJoinSequence, *It);
	}
	// Controllers still in the old world remain expected. Only actual departures remove them.
	for (auto It = ExpectedPlayers.CreateIterator(); It; ++It)
		if (!Connected.Contains(*It)) { ReadyAcknowledgements.Remove(*It); It.RemoveCurrent(); }
	int32 Ready = 0;
	for (uint64 Sequence : ExpectedPlayers)
	{
		ADSPlayerController* Player = Connected.FindRef(Sequence);
		const FGuid* Ack = ReadyAcknowledgements.Find(Sequence);
		if (Player && Ack && *Ack == Timing.MatchId && Player->GetWorld() == GetWorld()
			&& Player->HasClientLoadedCurrentWorld() && IsValid(Player->GetPawn())
			&& Player->GetPawn()->GetController() == Player) ++Ready;
	}
	if (Timing.ExpectedPlayers != ExpectedPlayers.Num() || Timing.ReadyPlayers != Ready)
	{
		Timing.ExpectedPlayers = ExpectedPlayers.Num();
		Timing.ReadyPlayers = Ready;
		PublishTiming();
	}
	if (bCapturedLobbyRoster && ExpectedPlayers.Num() < MinimumMatchPlayers)
	{
		CancelPreparation(EMatchPreparationFailure::NotEnoughPlayers);
		return;
	}
	if (Now >= LoadingDeadline)
	{
		CancelPreparation(EMatchPreparationFailure::LoadingTimedOut);
		return;
	}
	if (ExpectedPlayers.Num() >= MinimumMatchPlayers && Ready == ExpectedPlayers.Num())
	{
		if (!FMath::IsFinite(PreMatchTimer.CountdownTime) || PreMatchTimer.CountdownTime <= 0.f
			|| !FMath::IsFinite(MatchTimer.CountdownTime) || MatchTimer.CountdownTime <= 0.f
			|| !FMath::IsFinite(PostMatchTimer.CountdownTime) || PostMatchTimer.CountdownTime <= 0.f)
		{
			UE_LOG(LogTemp, Error, TEXT("MatchTiming: all three GameMode countdown durations must be positive."));
			CancelPreparation(EMatchPreparationFailure::InvalidConfiguration);
			return;
		}
		StartTimedPhase(EMatchStatus::PreMatch, PreMatchTimer.CountdownTime);
	}
}

void ADS_MatchGameMode::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!bLifecycleStarted || bReturnAbandoned) return;
	const double Now = FPlatformTime::Seconds();
	if (ReturnTimeoutDeadline > 0.0 && Now >= ReturnTimeoutDeadline)
	{
		AbortLobbyReturn();
		return;
	}
	if (bReturnRequested) return;
	if (Timing.bPreparationFailed)
	{
		if (Now >= RecoveryDeadline)
		{
			if (Timing.bReturningToMainMenu) AbortLobbyReturn();
			else ReturnToLobby();
		}
		return;
	}
	if (MatchStatus == EMatchStatus::WaitingForPlayers && Now >= NextPreparationPoll)
	{
		NextPreparationPoll = Now + 0.1;
		UpdatePreparation(Now);
	}
	else if (MatchStatus == EMatchStatus::PreMatch)
	{
		if (ExpectedPlayers.Num() < MinimumMatchPlayers) CancelPreparation(EMatchPreparationFailure::NotEnoughPlayers);
		else if (Now >= Timing.Deadline) OnCountdownTimerFinished(ECountdownTimerType::PreMatch);
	}
	else if (MatchStatus == EMatchStatus::PostMatch && Now >= Timing.Deadline)
		OnCountdownTimerFinished(ECountdownTimerType::PostMatch);
}

void ADS_MatchGameMode::StartTimedPhase(EMatchStatus Phase, float Duration)
{
	MatchStatus = Phase;
	Timing.Phase = Phase;
	Timing.Duration = Duration;
	Timing.Deadline = FPlatformTime::Seconds() + Duration;
	PublishTiming();
	UE_LOG(LogTemp, Log, TEXT("MatchTiming: phase=%d match=%s duration=%.3f deadline=%.6f"),
		static_cast<int32>(Phase), *Timing.MatchId.ToString(), Duration, Timing.Deadline);
}

void ADS_MatchGameMode::CancelPreparation(EMatchPreparationFailure Reason)
{
	if (Timing.bPreparationFailed) return;
	Timing.bPreparationFailed = true;
	Timing.FailureReason = Reason;
	MatchStatus = Timing.Phase = EMatchStatus::WaitingForPlayers;
	Timing.Duration = FMath::IsFinite(CancellationDisplaySeconds) ? FMath::Max(0.f, CancellationDisplaySeconds) : 3.f;
	Timing.Deadline = RecoveryDeadline = FPlatformTime::Seconds() + Timing.Duration;
	SetClientInputEnabled(false);
	PublishTiming();
	UE_LOG(LogTemp, Log, TEXT("MatchTiming: preparation cancelled, reason=%d ready=%d expected=%d; returning to lobby without recording a match."),
		static_cast<int32>(Reason), Timing.ReadyPlayers, Timing.ExpectedPlayers);
}

void ADS_MatchGameMode::ReturnToLobby()
{
	if (bReturnRequested || bReturnAbandoned || Timing.bReturningToMainMenu) return;
	const double Now = FPlatformTime::Seconds();
	if (ReturnAttempts == 0)
	{
		ReturnTimeoutDeadline = Now + LobbyReturnTimeoutSeconds;
		// The instance timer survives destruction of this mode in the transition map.
		if (MatchSubsystem) MatchSubsystem->BeginLobbyReturnTimeout(ReturnTimeoutDeadline);
	}
	if (ReturnAttempts >= MaxLobbyReturnAttempts || Now >= ReturnTimeoutDeadline)
	{
		AbortLobbyReturn();
		return;
	}
	++ReturnAttempts;
	bReturnRequested = true; // Set before travel: a failure delegate may run synchronously.
	Timing.bPreparationFailed = false;
	Timing.FailureReason = EMatchPreparationFailure::None;
	Timing.Deadline = 0.0;
	Timing.Duration = 0.f;
	MatchStatus = Timing.Phase = EMatchStatus::SeamlessTravelling;
	PublishTiming();
	UE_LOG(LogTemp, Log, TEXT("MatchTiming: return travel match=%s attempt=%d/%d timeout=%.6f"),
		*Timing.MatchId.ToString(), ReturnAttempts, MaxLobbyReturnAttempts, ReturnTimeoutDeadline);
	if (!TrySeamlessTravel(LobbyMap) && bReturnRequested) ScheduleLobbyReturnRetry();
}

void ADS_MatchGameMode::HandleReturnTravelFailure(UWorld* World, ETravelFailure::Type FailureType, const FString& Error)
{
	// In multi-world PIE, another player's failure must not alter this server's state.
	if (World != GetWorld() || !bReturnRequested || bReturnAbandoned) return;
	UE_LOG(LogTemp, Warning, TEXT("MatchTiming: lobby travel failed (%d): %s"), static_cast<int32>(FailureType), *Error);
	ScheduleLobbyReturnRetry();
}

void ADS_MatchGameMode::ScheduleLobbyReturnRetry()
{
	bReturnRequested = false;
	Timing.bPreparationFailed = true;
	Timing.FailureReason = EMatchPreparationFailure::TravelFailed;
	Timing.bReturningToMainMenu = ReturnAttempts >= MaxLobbyReturnAttempts;
	const double Now = FPlatformTime::Seconds();
	RecoveryDeadline = FMath::Min(ReturnTimeoutDeadline,
		Now + (Timing.bReturningToMainMenu ? ReturnToMenuNoticeSeconds : LobbyReturnRetrySeconds));
	Timing.Deadline = RecoveryDeadline;
	Timing.Duration = static_cast<float>(FMath::Max(0.0, RecoveryDeadline - Now));
	PublishTiming();
}

void ADS_MatchGameMode::AbortLobbyReturn()
{
	if (bReturnAbandoned) return;
	bReturnAbandoned = true;
	bReturnRequested = false;
	Timing.bPreparationFailed = Timing.bReturningToMainMenu = true;
	Timing.FailureReason = EMatchPreparationFailure::TravelFailed;
	Timing.Deadline = RecoveryDeadline = 0.0;
	Timing.Duration = 0.f;
	PublishTiming();
	UE_LOG(LogTemp, Warning, TEXT("MatchTiming: lobby return exhausted after %d attempt(s); returning players to the main menu."), ReturnAttempts);
	if (MatchSubsystem) MatchSubsystem->ReturnPlayersToMainMenu();
	else
	{
		if (GameSession) GameSession->ReturnToMainMenuHost();
		if (GEngine && GetWorld()) GEngine->HandleDisconnect(GetWorld(), GetWorld()->GetNetDriver());
	}
}

void ADS_MatchGameMode::PublishTiming()
{
	if (IsValid(TimingState)) TimingState->Publish(Timing);
}

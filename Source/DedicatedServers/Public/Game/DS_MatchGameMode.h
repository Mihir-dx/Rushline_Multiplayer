#pragma once

#include "CoreMinimal.h"
#include "DS_GameModeBase.h"
#include "Game/MatchTimingState.h"
#include "DS_MatchGameMode.generated.h"


class UGameStatsManager;
class ADSPlayerController;
class UDS_GameInstanceSubsystem;
namespace SettingsRuntime { class FFlow; }
namespace ReleaseValidation { class FFlow; }

UCLASS()
class DEDICATEDSERVERS_API ADS_MatchGameMode : public ADS_GameModeBase
{
	GENERATED_BODY()
	friend class SettingsRuntime::FFlow;
	friend class ReleaseValidation::FFlow;
	
public:
	
	ADS_MatchGameMode();
	virtual void InitGameState() override;
	virtual void Tick(float DeltaSeconds) override;
	void ReportClientReady(ADSPlayerController* Player, const FGuid& MatchId);
	void AbortLobbyReturn();
	AMatchTimingState* GetMatchTimingState() const { return TimingState; }
	double GetReturnToLobbyDeadline() const { return Timing.Deadline; }
	
	virtual void PostLogin(APlayerController* NewPlayer) override;
	virtual void Logout(AController* Exiting) override;
	virtual void PreLogin(const FString& Options, const FString& Address, const FUniqueNetIdRepl& UniqueId, FString& ErrorMessage) override;
	virtual void InitSeamlessTravelPlayer(AController* NewController) override;
	
	UPROPERTY()
	EMatchStatus MatchStatus;	
	
	UPROPERTY(EditDefaultsOnly)
	TSubclassOf<UGameStatsManager> GameStatsManagerClass;
	
protected:
	
	virtual void OnCountdownTimerFinished(ECountdownTimerType Type) override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	void SetClientInputEnabled(bool bEnabled);
	void EndMatchForPlayerStates();
	virtual void OnMatchEnded();
	void UpdateLeaderboard(const TArray<FString>& LeaderboardNames);
	
	UPROPERTY(EditDefaultsOnly)
	FCountdownTimerHandle PreMatchTimer;
	/** Separate from the editable Pre Match Timer.Countdown Time. */
	UPROPERTY(EditDefaultsOnly, Category="Match Preparation", meta=(ClampMin="1.0"))
	float PlayerLoadingTimeout = 30.f;
	/** Used only when launching the match map directly, without a captured lobby roster. */
	UPROPERTY(EditDefaultsOnly, Category="Match Preparation", meta=(ClampMin="1"))
	int32 MinimumMatchPlayers = 2;
	UPROPERTY(EditDefaultsOnly, Category="Match Preparation", meta=(ClampMin="0.0"))
	float CancellationDisplaySeconds = 3.f;
	
	UPROPERTY(EditDefaultsOnly)
	FCountdownTimerHandle MatchTimer;
	
	UPROPERTY(EditDefaultsOnly)
	FCountdownTimerHandle PostMatchTimer;
	
	UPROPERTY(EditDefaultsOnly)
	TSoftObjectPtr<UWorld> LobbyMap;
	
	UFUNCTION()
	void OnLeaderboardUpdated();
	
private:
	void RegisterMatchPlayer(ADSPlayerController* Player);
	void UpdatePreparation(double Now);
	void StartTimedPhase(EMatchStatus Phase, float Duration);
	void CancelPreparation(EMatchPreparationFailure Reason);
	void ReturnToLobby();
	void ScheduleLobbyReturnRetry();
	void HandleReturnTravelFailure(UWorld* World, ETravelFailure::Type FailureType, const FString& Error);
	void PublishTiming();
	UPROPERTY(Transient) TObjectPtr<AMatchTimingState> TimingState;
	UPROPERTY(Transient) TObjectPtr<UDS_GameInstanceSubsystem> MatchSubsystem;
	FMatchTimingSnapshot Timing;
	TSet<uint64> ExpectedPlayers;
	TMap<uint64, FGuid> ReadyAcknowledgements;
	bool bCapturedLobbyRoster = false;
	bool bLifecycleStarted = false;
	bool bReturnRequested = false;
	double LoadingDeadline = 0.0;
	double NextPreparationPoll = 0.0;
	double RecoveryDeadline = 0.0;
	double ReturnTimeoutDeadline = 0.0;
	int32 ReturnAttempts = 0;
	bool bReturnAbandoned = false;
	FDelegateHandle TravelFailureHandle;
	friend class FMatchPreparationTest;
	friend class FMatchPIEAdmissionTest;
	friend class FMatchTimingWidgetTest;
	friend class FMatchReturnRecoveryTest;
	
	UPROPERTY()
	TObjectPtr<UGameStatsManager> GameStatsManager;
};

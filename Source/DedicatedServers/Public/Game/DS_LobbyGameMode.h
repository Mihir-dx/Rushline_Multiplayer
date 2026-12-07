#pragma once

#include "CoreMinimal.h"
#include "DS_GameModeBase.h"
#include "Lobby/LobbyControlState.h"
#if defined(WITH_GAMELIFT) && WITH_GAMELIFT
#include "GameLiftServerSDK.h"
#endif
#include "DS_LobbyGameMode.generated.h"

class UDS_GameInstanceSubsystem;
class ADSPlayerController;
struct FDSReservationSnapshot;

struct FPendingLobbyLogin
{
	FString Username;
	double AcceptedAt = 0.0;
};

UCLASS()
class DEDICATEDSERVERS_API ADS_LobbyGameMode : public ADS_GameModeBase
{
	GENERATED_BODY()
	
public:
	ADS_LobbyGameMode();
	virtual void InitGameState() override;
	virtual void PostLogin(APlayerController* NewPlayer) override;
	void RequestLobbyStart(ADSPlayerController* Requester, int32 ExpectedRevision);
	void RequestLobbyPause(ADSPlayerController* Requester, int32 ExpectedRevision);
	void RequestLobbyResume(ADSPlayerController* Requester, int32 ExpectedRevision);
	
protected:
	
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void InitSeamlessTravelPlayer(AController* NewController) override;
	virtual void HandleStartingNewPlayer_Implementation(APlayerController* NewPlayer) override;
	virtual void Logout(AController* Exiting) override;
	virtual void PreLogin(const FString& Options, const FString& Address, const FUniqueNetIdRepl& UniqueId, FString& ErrorMessage) override;
	virtual FString InitNewPlayer(APlayerController* NewPlayerController, const FUniqueNetIdRepl& UniqueId, const FString& Options, const FString& Portal = L"") override;
	
	UPROPERTY(EditDefaultsOnly, Category="Lobby", meta=(ClampMin="2"))
	int32 MinPlayers = 2;

	UPROPERTY(EditDefaultsOnly, Category="Lobby", meta=(ClampMin="2", ClampMax="6"))
	int32 MaxLobbyPlayers = 6;

	UPROPERTY(EditDefaultsOnly, Category="Lobby", meta=(ClampMin="1.0"))
	float LobbyCountdownSeconds = 10.f;

	UPROPERTY(EditDefaultsOnly, Category="Lobby", meta=(ClampMin="1.0"))
	float JoinGraceSeconds = 15.f;
	
	UPROPERTY(EditDefaultsOnly)
	TSoftObjectPtr<UWorld> DestinationMap;	//Pointer To Map's Address
	
private:
	
	UPROPERTY()
	TObjectPtr<UDS_GameInstanceSubsystem> DSGameInstanceSubsystem;
	
	UPROPERTY()
	FLobbyControlState ControlState;
	TArray<TWeakObjectPtr<ADSPlayerController>> JoinedPlayers;
	TArray<TWeakObjectPtr<ADSPlayerController>> JoiningPlayers;
	TMap<FString, FPendingLobbyLogin> PendingLogins;
	TMap<TWeakObjectPtr<ADSPlayerController>, double> LastActionTimes;
	TWeakObjectPtr<ADSPlayerController> LobbyLeader;
	uint64 LeaderSequence = 0;
	uint64 FallbackJoinSequence = 1;
	uint64 PreparationGeneration = 0;
	uint64 ConnectionGeneration = 0;
	bool bReservationQueryInFlight = false;
	bool bRestoringRoster = false;
	double PreparationDeadline = 0.0;
	double NextReservationQueryTime = 0.0;
	double RestorationDeadline = 0.0;
	FTimerHandle CountdownFinishedTimer;
	FTimerHandle MaintenanceTimer;
	
#if defined(WITH_GAMELIFT) && WITH_GAMELIFT
	void SetServerParameters(FServerParameters& OutServerParameters);
#endif
	
	void InitGameLift();
	void TryAcceptPlayerSession(const FString& PlayerSessionId, const FString& Username, FString& OutErrorMessage);
	void RegisterLobbyPlayer(ADSPlayerController* Player);
	void RefreshLobbyRoster();
	void MaintainLobby();
	void PublishLobbyControl();
	double ServerNow() const;
	bool ValidateRequest(ADSPlayerController* Requester, int32 ExpectedRevision);
	bool ValidateDestination() const;
	void ScheduleCountdown();
	void CountdownFinished();
	void CancelLobbyStart(const FString& Reason);
	void PollPreparation();
	void FinishPreparation(const FDSReservationSnapshot& Snapshot, uint64 ExpectedGeneration, uint64 ExpectedConnections);
	bool HasPendingConnections() const;
	void AddPlayerInfoToLobbyState(AController* Player) const;
	void RemovePlayerInfoFromLobbyState(AController* Player) const;
	friend class FLobbyAuthorityTest;
	friend class FLobbyPreparationTest;
    friend class FPeerPlayerNameTest;
};

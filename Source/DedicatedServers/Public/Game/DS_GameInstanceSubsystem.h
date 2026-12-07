#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Subsystems/GameInstanceSubsystem.h"
#if defined(WITH_GAMELIFT) && WITH_GAMELIFT
#include "GameLiftServerSDK.h"
#endif
#include "DS_GameInstanceSubsystem.generated.h"

class ADSPlayerController;

struct FDSConnectedPlayer
{
	TWeakObjectPtr<ADSPlayerController> Controller;
	FString PlayerSessionId;
};

struct FDSReservationSnapshot
{
	bool bSuccess = false;
	TArray<FString> Reserved;
	TArray<FString> Active;
};

UCLASS()
class DEDICATEDSERVERS_API UDS_GameInstanceSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()
	
public:
	UDS_GameInstanceSubsystem();
	virtual void Deinitialize() override;
	void BeginLobbyReturnTimeout(double Deadline);
	void ClearLobbyReturnTimeout();
	void ReturnPlayersToMainMenu();
	
#if defined(WITH_GAMELIFT) && WITH_GAMELIFT
	void InitGameLift(const FServerParameters& ServerParams);
#endif
	
	UPROPERTY(BlueprintReadOnly)
	bool bGameLiftInitialized;

	bool IsHostedSessionActive() const;
	bool IsAdmissionApplied(bool bOpen) const;
	void RequestAdmission(bool bOpen);
	void QueryReservations(TFunction<void(FDSReservationSnapshot)> Completion);
	const FString& GetHostedGameSessionId() const { return HostedGameSessionId; }
	uint64 RegisterConnection(ADSPlayerController* Controller);
	void TransferConnection(ADSPlayerController* OldController, ADSPlayerController* NewController);
	void ForgetConnection(ADSPlayerController* Controller);
	TArray<ADSPlayerController*> GetConnectedPlayers() const;
	/** Snapshot taken at the lobby's existing travel commit, not on first match arrival. */
	void CaptureMatchRoster(int32 MinimumPlayers);
	TSet<uint64> ConsumeMatchRoster(int32& OutMinimumPlayers);

	/** Server-only credential cleanup, also used when PreLogin never reaches PostLogin. */
	void ReleasePlayerSession(const FString& PlayerSessionId);
	
private:
	bool TickLobbyReturnTimeout(float DeltaSeconds);
	double LobbyReturnDeadline = 0.0;
	TWeakObjectPtr<UWorld> LobbyReturnOriginWorld;
	FTSTicker::FDelegateHandle LobbyReturnTicker;
	friend class FMatchReturnRecoveryTest;
	FString HostedGameSessionId;
	bool bHostedSessionActive = false;
	bool bDesiredAdmissionOpen = true;
	bool bAppliedAdmissionOpen = false;
	bool bPolicyKnown = false;
	bool bAdmissionInFlight = false;
	double LastAdmissionFailure = -100.0;
	uint64 NextJoinSequence = 1;
	TMap<uint64, FDSConnectedPlayer> Connections;
	TSet<uint64> PendingMatchRoster;
	int32 PendingMatchMinimum = 2;
#if defined(WITH_GAMELIFT) && WITH_GAMELIFT
	TSharedPtr<FProcessParameters> ProcessParameters;
#endif
	
protected:
#if defined(WITH_GAMELIFT) && WITH_GAMELIFT
	void OnStartGameSession(Aws::GameLift::Server::Model::GameSession OnGameSession);
	void OnProcessTerminate();
	bool OnHealthCheck();
#endif
};

#pragma once

#include "CoreMinimal.h"
#include "Types/DSTypes.h"
#include "Game/MatchTimingState.h"
#include "GameFramework/PlayerController.h"
#include "DSPlayerController.generated.h"

class USoundBase;
class ULobbyControlWidget;
class URushlineSettingsLauncher;
class UUserWidget;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnTimerStateChangedDelegate, float, Time, ECountdownTimerType, Type);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnLobbyActionRejected, const FString&, Message);

namespace SettingsRuntime { class FFlow; }
namespace ReleaseValidation { class FFlow; }

UCLASS()
class DEDICATEDSERVERS_API ADSPlayerController : public APlayerController
{
	GENERATED_BODY()
    friend class SettingsRuntime::FFlow;
    friend class ReleaseValidation::FFlow;
	
public:
	ADSPlayerController();
    void SetSettingsBlockedByRoomDialog(bool bBlocked);
    virtual bool UsesGameplayFrameRateLimit() const { return false; }
	virtual void ReceivedPlayer() override;
	virtual void OnRep_PlayerState() override;
	virtual void PostSeamlessTravel() override;
	virtual void ReceivedGameModeClass(TSubclassOf<AGameModeBase> GameModeClass) override;
	virtual void BeginPlay() override;
	virtual void SeamlessTravelTo(APlayerController* NewPC) override;
	virtual void PreClientTravel(const FString& PendingURL, ETravelType TravelType, bool bIsSeamlessTravel) override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Tick(float DeltaSeconds) override;
	AMatchTimingState* GetMatchTimingState();
	bool GetMatchServerTime(double& OutSeconds) const;
	void SetMatchPreparationWidget(UUserWidget* Widget, bool bReady);
	void RefreshLobbyPresentation();

	UFUNCTION(Server, Reliable, BlueprintCallable, Category="Lobby")
	void Server_RequestLobbyStart(int32 ExpectedRevision);
	UFUNCTION(Server, Reliable, BlueprintCallable, Category="Lobby")
	void Server_RequestLobbyPause(int32 ExpectedRevision);
	UFUNCTION(Server, Reliable, BlueprintCallable, Category="Lobby")
	void Server_RequestLobbyResume(int32 ExpectedRevision);
	UFUNCTION(Client, Reliable)
	void Client_LobbyActionRejected(const FString& Message);
	UPROPERTY(BlueprintAssignable, Category="Lobby")
	FOnLobbyActionRejected OnLobbyActionRejected;

	/** Server-only connection identity, preserved across controller replacement. */
	uint64 LobbyJoinSequence = 0;
	bool bConnectionTransferred = false;
	UPROPERTY(EditDefaultsOnly, Category="Lobby")
	bool bAutoShowLobbyControls = true;
	UPROPERTY(EditDefaultsOnly, Category="Lobby")
	TSubclassOf<ULobbyControlWidget> LobbyControlWidgetClass;
	
	UFUNCTION(Client, Reliable)
	void Client_TimerUpdated(float CountdownTimeLeft, ECountdownTimerType Type) const;
	
	UFUNCTION(Client, Reliable)
	void Client_TimerStopped(float CountdownTimeLeft, ECountdownTimerType Type) const;
	
	UFUNCTION(Client, Reliable)
	void Client_SetInputEnabled(bool Enabled);
	
	UPROPERTY(BlueprintAssignable)
	FOnTimerStateChangedDelegate OnTimerUpdated;
	
	UPROPERTY(BlueprintAssignable)
	FOnTimerStateChangedDelegate OnTimerStopped;
	
	UPROPERTY(BlueprintReadOnly)
	FString Username;

	UPROPERTY(BlueprintReadOnly)
	FString PlayerSessionId;
	
protected:
	UFUNCTION(Server, Unreliable)
	void Server_RequestMatchClock(FGuid MatchId, uint32 RequestId);
	UFUNCTION(Client, Unreliable)
	void Client_ReceiveMatchClock(FGuid MatchId, uint32 RequestId, double ServerSeconds);
	UFUNCTION(Server, Reliable)
	void Server_ReportMatchReady(FGuid MatchId);
	UFUNCTION(Server, Reliable)				//RPC
	void Server_Ping(float TimeOfRequest);
	
	UFUNCTION(Client, Reliable)				//RPC
	void Client_Pong(float TimeOfRequest);
	
private:
    UPROPERTY(EditDefaultsOnly, Category="Audio|Pre-Match")
    TObjectPtr<USoundBase> CountdownTickSound;
    UPROPERTY(EditDefaultsOnly, Category="Audio|Pre-Match", meta=(ClampMin="0", ClampMax="1"))
    float CountdownTickGain = 1.f;
    FPreMatchCountdownAudio CountdownAudio;
	void ResetMatchTiming();
	TWeakObjectPtr<AMatchTimingState> MatchTimingState;
	TWeakObjectPtr<UWorld> MatchTimingWorld;
	TWeakObjectPtr<UUserWidget> MatchPreparationWidget;
	FMatchClock MatchClock;
	FGuid ClockMatchId;
	FGuid ServerClockMatchId;
	TMap<uint32, double> ClockRequests;
	uint32 NextClockRequest = 0;
	double NextClockRequestTime = 0.0;
	double LastServerClockRequest = -1.0;
	double NextTimingDiagnostic = 0.0;
	double NextTimingLookup = 0.0;
	double NextReadyReportTime = 0.0;
	double LastMatchTimingTick = 0.0;
	TWeakObjectPtr<APawn> MatchInputPawn;
	bool bMatchInputApplied = false;
	bool bMatchInputEnabled = false;
	UPROPERTY(Transient)
	TObjectPtr<ULobbyControlWidget> LobbyControlWidget;
	TWeakObjectPtr<UWorld> LobbyPresentationWorld;
	void RemoveLobbyPresentation();
	float SingleTripTime;
protected:
    UPROPERTY() TObjectPtr<URushlineSettingsLauncher> SettingsLauncher;
    bool bSettingsBlockedByRoomDialog = false;
    void ShowTelemetry();
    void RemoveTelemetry();
    TWeakObjectPtr<UWorld> TelemetryWorld;
    UPROPERTY(Transient) TObjectPtr<class URushlineTelemetry> Telemetry;
    void ShowSettingsEntry(bool bMatchMenu = false);
    void RemoveSettingsEntry();
};

#pragma once

#include "CoreMinimal.h"
#include "Interfaces/IHttpRequest.h"
#include "UI/HTTP/HTTPRequestManager.h"
#include "UI/HTTP/HTTPRequestTypes.h"
#include "Containers/Ticker.h"
#include "GameStatsManager.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnRetrieveMatchStatsResponseReceived, const FDSRetrieveMatchStatsResponse&, RetrieveMatchStatsResponse);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnRetrieveLeaderboard, TArray<FDSLeaderboardItem>&, Leaderboard);

struct FDSLeaderboardItem;
struct FDSRecordMatchStatsInput;

UCLASS()
class DEDICATEDSERVERS_API UGameStatsManager : public UHTTPRequestManager
{
	GENERATED_BODY()
	
public:
	void RecordMatchStats(const FDSRecordMatchStatsInput& RecordMatchStatsInput);
    void QueuePeerResult(const FDSRecordMatchStatsInput& Result);
    void ResumePeerResults();
    void CancelPeerResults();
    FString GetPeerResultStatus(const FString& MatchId = FString()) const;
	void RetrieveMatchStats();
	void UpdateLeaderboard(const TArray<FString>& WinnerUsernames);
	void RetrieveLeaderboard();
	// Stops dashboard reads only; match recording and leaderboard writes are independent.
	void CancelReadRequests();
	
	UPROPERTY()
	FAPIStatusMessage RetrieveMatchStatusMessage;
	
	UPROPERTY()
	FAPIStatusMessage RetrieveLeaderboardStatusMessage;
	
	UPROPERTY()
	FOnRetrieveMatchStatsResponseReceived OnRetrieveMatchStatsResponseReceived;
	
	UPROPERTY()
	FOnRetrieveLeaderboard OnRetrieveLeaderboard;
	
	UPROPERTY(BlueprintAssignable)
	FOnAPIRequestSucceeded OnUpdateLeaderboardSucceeded;
	
protected:
	virtual void BeginDestroy() override;
	virtual FHttpRequestRef CreateReadRequest();
    virtual FHttpRequestRef CreateResultRequest();

private:
    friend class FPeerResultQueueTest;
    TArray<FDSRecordMatchStatsInput> PendingPeerResults;
    FHttpRequestPtr PeerResultRequest;
    FTSTicker::FDelegateHandle PeerRetryTicker;
    FString PeerResultStatus;
    FString LastPeerMatchId;
    FString PeerAccountId;
    uint64 PeerAuthenticationGeneration = 0;
    int32 PeerSaveAttempts = 0;
    bool bUpdatingPeerLeaderboard = false;
#if !UE_BUILD_SHIPPING
    uint8 PeerVerificationStep = 0;
#endif
    void StartPeerResult();
    void PeerResultComplete(FHttpRequestPtr Request, FHttpResponsePtr Response, bool bSucceeded);
    void PersistPeerResults() const;
    FString PendingResultPath() const;
	friend class FDashboardRequestVerification;
	FHttpRequestPtr MatchStatsRequest;
	FHttpRequestPtr LeaderboardRequest;
	uint64 MatchStatsRevision = 0;
	uint64 LeaderboardRevision = 0;
	TWeakObjectPtr<UDSLocalPlayerSubsystem> MatchStatsPlayer;
	uint64 MatchStatsAuthenticationGeneration = 0;
	static void CancelReadRequest(FHttpRequestPtr& Request);
	friend class FHTTPFailureVerification;
	friend class FLeaderboardServiceVerification;
	friend class FCareerResponseVerification;
	void ReportRetrieveMatchStatsFailure();
	static bool ParseMatchStatsResponse(const TSharedRef<FJsonObject>& Object, FDSRetrieveMatchStatsResponse& Stats);
	static bool ParseLeaderboardResponse(const FString& Content, TArray<FDSLeaderboardItem>& Items);
	void RecordMatchStats_Response(FHttpRequestPtr Request,FHttpResponsePtr Response, bool bWasSuccessful);
	void RetrieveMatchStats_Response(FHttpRequestPtr Request,FHttpResponsePtr Response, bool bWasSuccessful);
	void UpdateLeaderboard_Response(FHttpRequestPtr Request,FHttpResponsePtr Response, bool bWasSuccessful);
	void RetrieveLeaderboard_Response(FHttpRequestPtr Request,FHttpResponsePtr Response, bool bWasSuccessful);
};

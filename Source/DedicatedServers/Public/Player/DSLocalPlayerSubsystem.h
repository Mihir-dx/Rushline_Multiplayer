// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/LocalPlayerSubsystem.h"
#include "UI/HTTP/HTTPRequestTypes.h"
#include "Containers/Ticker.h"
#include "Interfaces/IHttpRequest.h"
#include "DSLocalPlayerSubsystem.generated.h"

class IPortalManagement;
class UGameStatsManager;
class FJsonObject;
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FRushlinePeerRoomChanged);

UENUM(BlueprintType)
enum class ERushlineEOSStatus : uint8
{
    Offline,
    Connecting,
    Online
};

UCLASS()
class DEDICATEDSERVERS_API UDSLocalPlayerSubsystem : public ULocalPlayerSubsystem
{
	GENERATED_BODY()
	
public:
	
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
    UFUNCTION(BlueprintPure, Category="Rooms") ERushlineEOSStatus GetEOSStatus() const { return EOSStatus; }
    UFUNCTION(BlueprintCallable, Category="Rooms") FString HostPeerRoom();
    UFUNCTION(BlueprintCallable, Category="Rooms") FString JoinPeerRoom(const FString& Code);
    UPROPERTY(BlueprintReadOnly, Category="Rooms") FString PeerRoomCode;
    UPROPERTY(BlueprintReadOnly, Category="Rooms") FString PeerStatus;
    UPROPERTY(BlueprintAssignable, Category="Rooms") FRushlinePeerRoomChanged OnPeerRoomChanged;
    UPROPERTY(BlueprintReadOnly, Category="Rooms") bool bPeerCodeReady = false;
    UFUNCTION(BlueprintPure, Category="Rooms") bool IsPeerRoomBusy() const;
    UFUNCTION(BlueprintPure, Category="Rooms") bool IsPeerRoomClosing() const { return bPeerClosing; }
    bool bJoiningPeer = false;
    bool bPeerRoomActive = false;
    void PeerConnected();
    UFUNCTION(BlueprintCallable, Category="Rooms") void LeavePeerRoom();
    void ResetPeerRoom();
    virtual void Deinitialize() override;
	void InitializeToken(const FDSAuthenticationResult& AuthResult, TScriptInterface<IPortalManagement> PortalManagement);
	void SetRefreshTokenTimer();
	void UpdateTokens(const FString& AccessToken, const FString& IdToken);
	FDSAuthenticationResult GetAuthResult() const;
	/** Cognito subject for presentation identity; never used to authorize a server action. */
	FString GetAccountId() const;
    /** Account username for UI and peer player names; not a server credential. */
    FString GetAccountUsername() const;
    UGameStatsManager* GetResultManager(TSubclassOf<UGameStatsManager> ManagerClass);
    FString GetMatchSaveStatus(const FString& MatchId = FString()) const;
    FString GetEOSRoomIdentityToken() const;
	bool RequestTokenRefresh();
	void ClearSession();
	FString PeerHostTicket;
	bool PreparePeerTravel(FString& PlayerId);
	uint64 GetAuthenticationGeneration() const { return AuthenticationGeneration; }
	
	FString Username{};
	FString Email{};
	FString Password{};
	
private:
    friend class FRushlineEOSLogin;
    friend class FDashboardRequestVerification;
    void SetEOSStatus(ERushlineEOSStatus Status);
    ERushlineEOSStatus EOSStatus = ERushlineEOSStatus::Offline;
    friend class FPeerPlayerNameTest;
    friend class FPeerResultQueueTest;
    friend class FNumericPeerRoomLifecycleTest;
    UPROPERTY() TObjectPtr<UGameStatsManager> ResultManager;
    FString GetIdTokenClaim(const FString& Claim) const;
    FString CompletePeerRoomTravel(const FString& HostId, const FString& Ticket, bool bHost);
    void PeerServiceRequest(const FString& Operation, const TSharedRef<FJsonObject>& Body);
    void PeerServiceComplete(FHttpRequestPtr Request, FHttpResponsePtr Response, bool bSuccess,
        FString Operation, uint64 Attempt, uint64 Session);
    void RenewPeerRoom();
    void SendPeerClose(bool bWaitForReturn);
    void FinishPeerLeave();
    bool TickPeerRoom(float Delta);
    void PeerRoomChanged();
    FHttpRequestPtr PeerRequest;
    FHttpRequestPtr PeerRenewRequest;
    FTSTicker::FDelegateHandle PeerRoomTicker;
    FString PeerLeaseId;
    FString PeerCreateId;
    FString PeerHostId;
    uint64 PeerAttempt = 0;
    double NextPeerRenewAt = 0;
    double LastPeerRenewAt = 0;
    double PeerCloseDeadline = 0;
    bool bPeerCreating = false;
    bool bPeerClosing = false;
	TSharedPtr<class FRushlineEOSLogin> EOSLogin;
	uint64 AuthenticationGeneration = 0;
	
	UPROPERTY()
	FDSAuthenticationResult AuthenticationResult;
	
	UPROPERTY()
	TScriptInterface<IPortalManagement> PortalManagerInterface;
	
	// 75% of an hour (the expiration time for AccessToken and IdToken)
	float TokenRefreshInterval = 2700.f;
    FTSTicker::FDelegateHandle RefreshTicker;
};

#pragma once

#include "CoreMinimal.h"
#include "UI/HTTP/HTTPRequestTypes.h"
#include "GameFramework/HUD.h"
#include "UI/Interfaces/HUDManagement.h"
#include "UI/GameStats/GameStatsManager.h"
#include "UI/Portal/PortalManager.h"
#include "HTTPFailureTestReceiver.generated.h"

// Editor-only observer for the production dynamic delegates.
UCLASS()
class UHTTPFailureTestReceiver : public UObject
{
    GENERATED_BODY()
public:
    int32 StatusCount = 0;
    int32 SuccessCount = 0;
    int32 FleetCount = 0;
    int32 StatsCount = 0;
    int32 LeaderboardCount = 0;
    bool bReset = false;
    bool bFleetSucceeded = false;
    FString Message;
    FDSRetrieveMatchStatsResponse LastStats;
    TFunction<void()> AfterStats;
    TFunction<void()> AfterLeaderboard;

    UFUNCTION()
    void Status(const FString& Text, bool bShouldReset)
    {
        ++StatusCount;
        Message = Text;
        bReset = bShouldReset;
    }
    UFUNCTION()
    void Success() { ++SuccessCount; }
    UFUNCTION()
    void Fleets(const FDListFleetsResponse& Response, bool bSucceeded)
    {
        ++FleetCount;
        bFleetSucceeded = bSucceeded;
    }
    UFUNCTION()
    void Stats(const FDSRetrieveMatchStatsResponse& Response) { ++StatsCount; LastStats = Response; if (AfterStats) AfterStats(); }
    UFUNCTION()
    void Leaderboard(TArray<FDSLeaderboardItem>& Items) { ++LeaderboardCount; if (AfterLeaderboard) AfterLeaderboard(); }
};

// Exercise real request submission/navigation without sockets or live credentials.
UCLASS()
class UPeerStatsTestManager : public UGameStatsManager
{
    GENERATED_BODY()
public:
    TFunction<FHttpRequestRef()> RequestFactory;
    void SetAPIData(UAPIData* Value) { APIData = Value; }
protected:
    virtual FHttpRequestRef CreateResultRequest() override { return RequestFactory(); }
};

UCLASS()
class UGameStatsReadTestManager : public UGameStatsManager
{
    GENERATED_BODY()
public:
    TFunction<FHttpRequestRef()> RequestFactory;
    void SetAPIData(UAPIData* Value) { APIData = Value; }
protected:
    virtual FHttpRequestRef CreateReadRequest() override { return RequestFactory(); }
};

UCLASS()
class UPortalLifecycleTestManager : public UPortalManager
{
    GENERATED_BODY()
public:
    TFunction<FHttpRequestRef()> RequestFactory;
    void SetAPIData(UAPIData* Value) { APIData = Value; }
protected:
    virtual FHttpRequestRef CreateAccountRequest() override { return RequestFactory(); }
};

UCLASS()
class ASignOutVerificationHUD : public AHUD, public IHUDManagement
{
    GENERATED_BODY()
public:
    int32 SignOutCount = 0;
    int32 SignInCount = 0;
    virtual void OnSignIn() override { ++SignInCount; }
    virtual void OnSignOut() override { ++SignOutCount; }
};

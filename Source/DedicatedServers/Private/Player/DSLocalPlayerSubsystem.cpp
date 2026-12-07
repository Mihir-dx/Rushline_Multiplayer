// Fill out your copyright notice in the Description page of Project Settings.


#include "Player/DSLocalPlayerSubsystem.h"
#if PLATFORM_WINDOWS && !UE_SERVER
#include "Player/RushlineEOSLogin.h"
#endif
#include "UI/Portal/Interfaces/PortalManagement.h"
#include "Misc/Base64.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "UObject/UObjectGlobals.h"
#include "UI/GameStats/GameStatsManager.h"

void UDSLocalPlayerSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
    Super::Initialize(Collection);
    GEngine->OnNetworkFailure().AddWeakLambda(this, [this](UWorld* World, UNetDriver*, ENetworkFailure::Type, const FString& Reason)
    {
        if ((bJoiningPeer || bPeerRoomActive) && (World == GetWorld() || (!World && bJoiningPeer)))
        {
            PeerStatus = Reason.IsEmpty() ? TEXT("The room closed. You can host or join again.") : Reason;
            ResetPeerRoom();
        }
    });
    GEngine->OnTravelFailure().AddWeakLambda(this, [this](UWorld* World, ETravelFailure::Type, const FString& Reason)
    {
        if (World == GetWorld() && (bJoiningPeer || (bPeerRoomActive && World && World->GetNetMode() == NM_Standalone)))
        {
            PeerStatus = Reason.IsEmpty() ? TEXT("Could not open the room. Please try again.") : Reason;
            ResetPeerRoom();
        }
    });
    FCoreUObjectDelegates::PostLoadMapWithWorld.AddWeakLambda(this, [this](UWorld* World)
    {
        if (World && GetLocalPlayer() && World->GetGameInstance() == GetLocalPlayer()->GetGameInstance()
            && World->GetNetMode() == NM_Standalone && !bJoiningPeer)
            ResetPeerRoom();
    });
}

void UDSLocalPlayerSubsystem::PeerConnected()
{
    if (!bJoiningPeer) return;
    bJoiningPeer = false;
    bPeerRoomActive = true;
    PeerStatus.Reset();
    PeerRoomChanged();
}

void UDSLocalPlayerSubsystem::Deinitialize()
{
	ClearSession();
	if (GEngine) GEngine->OnNetworkFailure().RemoveAll(this);
    if (GEngine) GEngine->OnTravelFailure().RemoveAll(this);
    FCoreUObjectDelegates::PostLoadMapWithWorld.RemoveAll(this);
	Super::Deinitialize();
}

void UDSLocalPlayerSubsystem::InitializeToken(const FDSAuthenticationResult& AuthResult, TScriptInterface<IPortalManagement> PortalManagement)
{
	++AuthenticationGeneration;
	AuthenticationResult = AuthResult;
	PortalManagerInterface = PortalManagement;
#if PLATFORM_WINDOWS && !UE_SERVER
	if (EOSLogin) EOSLogin->Close();
	EOSLogin = MakeShared<FRushlineEOSLogin>();
    SetEOSStatus(ERushlineEOSStatus::Offline);
	EOSLogin->Start(this, AuthResult.IdToken);
#endif
	SetRefreshTokenTimer();
}

void UDSLocalPlayerSubsystem::SetEOSStatus(ERushlineEOSStatus Status)
{
    if (EOSStatus == Status) return;
    EOSStatus = Status;
    PeerRoomChanged();
}

void UDSLocalPlayerSubsystem::SetRefreshTokenTimer()
{
    FTSTicker::GetCoreTicker().RemoveTicker(RefreshTicker);
    // World timers disappear during lobby/match travel; this session survives it.
    if (IsValid(PortalManagerInterface.GetObject()))
        RefreshTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(this, [this](float)
        {
            RequestTokenRefresh();
            return false;
        }), TokenRefreshInterval);
}

bool UDSLocalPlayerSubsystem::RequestTokenRefresh()
{
	if (!IsValid(PortalManagerInterface.GetObject()) || AuthenticationResult.RefreshToken.IsEmpty()) return false;
	PortalManagerInterface->RefreshTokens(AuthenticationResult.RefreshToken);
	return true;
}

bool UDSLocalPlayerSubsystem::PreparePeerTravel(FString& PlayerId)
{
#if PLATFORM_WINDOWS && !UE_SERVER
    return EOSLogin && EOSLogin->EnableTransport(PlayerId);
#else
    return false;
#endif
}

FString UDSLocalPlayerSubsystem::GetEOSRoomIdentityToken() const
{
#if PLATFORM_WINDOWS && !UE_SERVER
    return EOSLogin ? EOSLogin->CopyRoomIdentityToken() : FString();
#else
    return {};
#endif
}

void UDSLocalPlayerSubsystem::ClearSession()
{
    if (ResultManager) ResultManager->CancelPeerResults();
    ResultManager = nullptr;
	++AuthenticationGeneration;
    FTSTicker::GetCoreTicker().RemoveTicker(RefreshTicker);
    RefreshTicker.Reset();
	#if PLATFORM_WINDOWS && !UE_SERVER
	if (EOSLogin) EOSLogin->Close();
	EOSLogin.Reset();
#endif
    SetEOSStatus(ERushlineEOSStatus::Offline);
    ResetPeerRoom();
    PeerStatus.Reset();
	AuthenticationResult = FDSAuthenticationResult();
	PortalManagerInterface = nullptr;
	Username.Reset();
	Email.Reset();
	Password.Reset();
}

void UDSLocalPlayerSubsystem::UpdateTokens(const FString& AccessToken, const FString& IdToken)
{
	AuthenticationResult.AccessToken = AccessToken;
	AuthenticationResult.IdToken = IdToken;
	#if PLATFORM_WINDOWS && !UE_SERVER
	if (EOSLogin) EOSLogin->Login(IdToken);
#endif
	SetRefreshTokenTimer();
}

FDSAuthenticationResult UDSLocalPlayerSubsystem::GetAuthResult() const
{
	return AuthenticationResult;
}

FString UDSLocalPlayerSubsystem::GetAccountId() const
{
    return GetIdTokenClaim(TEXT("sub"));
}

FString UDSLocalPlayerSubsystem::GetAccountUsername() const
{
    const FString AccountUsername = GetIdTokenClaim(TEXT("cognito:username"));
    return AccountUsername.IsEmpty() ? Username : AccountUsername;
}

UGameStatsManager* UDSLocalPlayerSubsystem::GetResultManager(TSubclassOf<UGameStatsManager> ManagerClass)
{
    if (!ResultManager && ManagerClass)
    {
        ResultManager = NewObject<UGameStatsManager>(this, ManagerClass);
        ResultManager->ResumePeerResults();
    }
    return ResultManager;
}

FString UDSLocalPlayerSubsystem::GetMatchSaveStatus(const FString& MatchId) const
{
    return ResultManager ? ResultManager->GetPeerResultStatus(MatchId) : FString();
}

FString UDSLocalPlayerSubsystem::GetIdTokenClaim(const FString& Claim) const
{
	TArray<FString> Parts;
	AuthenticationResult.IdToken.ParseIntoArray(Parts, TEXT("."), false);
	if (Parts.Num() != 3) return {};
	FString Payload = Parts[1].Replace(TEXT("-"), TEXT("+")).Replace(TEXT("_"), TEXT("/"));
	while (Payload.Len() % 4 != 0) Payload += TEXT("=");
	FString Json;
	if (!FBase64::Decode(Payload, Json)) return {};
	TSharedPtr<FJsonObject> Object;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Object) || !Object.IsValid()) return {};
    FString Value;
    Object->TryGetStringField(Claim, Value);
    return Value;
}

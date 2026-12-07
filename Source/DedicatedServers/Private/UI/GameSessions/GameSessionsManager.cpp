
#include "UI/GameSessions/GameSessionsManager.h"
#include "HttpModule.h"
#include "JsonObjectConverter.h"
#include "Data/API/APIData.h"
#include "GameFramework/PlayerState.h"
#include "GameplayTags/DedicatedServersTags.h"
#include "Interfaces/IHttpRequest.h"
#include "Interfaces/IHttpResponse.h"
#include "Kismet/GameplayStatics.h"
#include "Player/DSLocalPlayerSubsystem.h"
#include "UI/HTTP/HTTPRequestTypes.h"

void UGameSessionsManager::JoinGameSession()
{
	CancelJoinGameSession();
	BroadcastJoinGameSessionMessage.Broadcast(TEXT("Searching for Game Session..."), false);

	check(APIData)
	TSharedPtr<IHttpRequest> Request = FHttpModule::Get().CreateRequest();
	SessionRequest = Request;
	Request->OnProcessRequestComplete().BindUObject(this, &UGameSessionsManager::FindOrCreateGameSession_Response);
	const FString APIUrl = APIData->GetAPIEndpoint(DedicatedServersTags::GameSessionsAPI::FindOrCreateGameSession);
	Request->SetURL(APIUrl);
	Request->SetVerb(TEXT("POST"));
	Request->SetHeader(TEXT("Content-Type"), TEXT("application/json"));
	StartRequest(Request);
}

void UGameSessionsManager::CancelJoinGameSession()
{
	if (GetWorld()) GetWorld()->GetTimerManager().ClearTimer(CreateSessionTimer);
	if (SessionRequest.IsValid())
	{
		SessionRequest->OnProcessRequestComplete().Unbind();
		SessionRequest->CancelRequest();
		SessionRequest.Reset();
	}
}

void UGameSessionsManager::BeginDestroy()
{
	CancelJoinGameSession();
	Super::BeginDestroy();
}

void UGameSessionsManager::FindOrCreateGameSession_Response(FHttpRequestPtr Request, FHttpResponsePtr Response, bool bWasSuccessful)
{
    if (Request != SessionRequest) return;
    SessionRequest.Reset();
    TSharedPtr<FJsonObject> JsonObject;
    FDSGameSession Session;
    if (!ReadJsonResponse(Response, bWasSuccessful, JsonObject, true) ||
        !FJsonObjectConverter::JsonObjectToUStruct(JsonObject.ToSharedRef(), &Session) ||
        Session.GameSessionId.IsEmpty() || Session.Status.IsEmpty())
    {
        BroadcastJoinGameSessionMessage.Broadcast(HTTPStatusMessages::SomethingWentWrong, true);
        return;
    }
    HandleGameSessionStatus(Session.Status, Session.GameSessionId);
}

void UGameSessionsManager::CreatePlayerSession_Response(FHttpRequestPtr Request, FHttpResponsePtr Response, bool bWasSuccessful)
{
    if (Request != SessionRequest) return;
    SessionRequest.Reset();
    TSharedPtr<FJsonObject> JsonObject;
    FDSPlayerSession Session;
    if (!ReadJsonResponse(Response, bWasSuccessful, JsonObject, true) ||
        !FJsonObjectConverter::JsonObjectToUStruct(JsonObject.ToSharedRef(), &Session) ||
        Session.IpAddress.IsEmpty() || Session.PlayerSessionId.IsEmpty() || Session.PlayerId.IsEmpty() ||
        Session.Port < 1 || Session.Port > 65535)
    {
        BroadcastJoinGameSessionMessage.Broadcast(HTTPStatusMessages::SomethingWentWrong, true);
        return;
    }
    APlayerController* Controller = GEngine && GetWorld() ? GEngine->GetFirstLocalPlayerController(GetWorld()) : nullptr;
    if (!IsValid(Controller))
    {
        BroadcastJoinGameSessionMessage.Broadcast(HTTPStatusMessages::SomethingWentWrong, true);
        return;
    }
    // Change input mode only after the complete travel response has been validated.
    Controller->SetInputMode(FInputModeGameOnly());
    Controller->SetShowMouseCursor(false);
    const FString Options = TEXT("?PlayerSessionId=") + Session.PlayerSessionId + TEXT("?Username=") + Session.PlayerId;
    const FString Address = Session.IpAddress + TEXT(":") + FString::FromInt(Session.Port);
    UGameplayStatics::OpenLevel(this, FName(*Address), true, Options);
}

FString UGameSessionsManager::GetUniquePlayerId() const
{
	APlayerController* LocalPlayerController = GEngine->GetFirstLocalPlayerController(GetWorld());
	if (IsValid(LocalPlayerController))
	{
		APlayerState* LocalPlayerState = LocalPlayerController->GetPlayerState<APlayerState>();
		if (IsValid(LocalPlayerState) && LocalPlayerState->GetUniqueId().IsValid())
		{
			return TEXT("Player_") + FString::FromInt(LocalPlayerState->GetUniqueID());
		}
	}
	return FString();
}

void UGameSessionsManager::HandleGameSessionStatus(const FString& Status, const FString& SessionId)
{
	if (Status.Equals(TEXT("ACTIVE")))
	{
		BroadcastJoinGameSessionMessage.Broadcast(TEXT("Found an Active Game Session. Creating a Player Session..."), false);
		
		if (UDSLocalPlayerSubsystem* DSLocalPlayerSubsystem = GetDSLocalPlayerSubsystem(); IsValid(DSLocalPlayerSubsystem))
		{
			TryCreatePlayerSession(DSLocalPlayerSubsystem->Username, SessionId);
		}
        else
        {
            BroadcastJoinGameSessionMessage.Broadcast(HTTPStatusMessages::SomethingWentWrong, true);
        }
	}
	else if (Status.Equals(TEXT("ACTIVATING")))
	{
		FTimerDelegate CreateSessionDelegate;
		CreateSessionDelegate.BindUObject(this, &ThisClass::JoinGameSession);
        if (GetWorld())
        {
            GetWorld()->GetTimerManager().SetTimer(CreateSessionTimer, CreateSessionDelegate, 1.f, false);
        }
        else
        {
            BroadcastJoinGameSessionMessage.Broadcast(HTTPStatusMessages::SomethingWentWrong, true);
        }
	}
	else
	{
		BroadcastJoinGameSessionMessage.Broadcast(HTTPStatusMessages::SomethingWentWrong, true);
	}
}

void UGameSessionsManager::TryCreatePlayerSession(const FString& PlayerId, const FString GameSessionId)
{
	check(APIData)
	TSharedPtr<IHttpRequest> Request = FHttpModule::Get().CreateRequest();
	SessionRequest = Request;
	Request->OnProcessRequestComplete().BindUObject(this, &UGameSessionsManager::CreatePlayerSession_Response);
	const FString APIUrl = APIData->GetAPIEndpoint(DedicatedServersTags::GameSessionsAPI::CreatePlayerSession);
	Request->SetURL(APIUrl);
	Request->SetVerb(TEXT("POST"));
	Request->SetHeader(TEXT("Content-Type"), TEXT("application/json"));

	TMap<FString, FString> Params = {
		{TEXT("playerId"), PlayerId},
		{TEXT("gameSessionId"), GameSessionId}
	};
	const FString Content = SerializeJsonContent(Params);
    
	Request->SetContentAsString(Content);
	StartRequest(Request);
}

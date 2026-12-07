// Fill out your copyright notice in the Description page of Project Settings.

#include "UI/Portal/PortalManager.h"
#include "HttpModule.h"
#include "JsonObjectConverter.h"
#include "Data/API/APIData.h"
#include "UI/HTTP/HTTPRequestTypes.h"
#include "Interfaces/IHttpResponse.h"
#include "Kismet/GameplayStatics.h"
#include "Player/DSLocalPlayerSubsystem.h"
#include "UI/Interfaces/HUDManagement.h"
#include "GameFramework/HUD.h"

UWorld* UPortalManager::GetWorld() const
{
    // Refresh/logout remain owned by the session after their original menu
    // world is destroyed by hosting, joining or travelling to the next round.
    return AuthenticatedPlayer.IsValid() ? AuthenticatedPlayer->GetWorld() : Super::GetWorld();
}

FHttpRequestRef UPortalManager::CreateAccountRequest()
{
    return FHttpModule::Get().CreateRequest();
}

void UPortalManager::CancelAccountRequests()
{
    TArray<FHttpRequestPtr> Cancelled = MoveTemp(AccountRequests);
    AccountRequests.Reset();
    for (const FHttpRequestPtr& Request : Cancelled)
    {
        Request->OnProcessRequestComplete().Unbind();
        Request->CancelRequest();
    }
}

void UPortalManager::BeginDestroy()
{
    CancelAccountRequests();
    Super::BeginDestroy();
}

void UPortalManager::SignIn(const FString& Username, const FString& Password)
{
    check(APIData)
    FHttpRequestRef Request = CreateAccountRequest();
    AccountRequests.Add(Request);
    Request->OnProcessRequestComplete().BindUObject(this, &UPortalManager::SignIn_Response);
    const FString APIUrl = APIData->GetAPIEndpoint(DedicatedServersTags::PortalAPI::SignIn);
    Request->SetURL(APIUrl);
    Request->SetVerb(TEXT("POST"));
    Request->SetHeader(TEXT("Content-Type"), TEXT("application/json"));
    
    LastUsername = Username;
    TMap<FString, FString> Params = {
        {TEXT("username"), Username},
        {TEXT("password"), Password}
    };
    const FString Content = SerializeJsonContent(Params);
    Request->SetContentAsString(Content);
    SignInStatusMessageDelegate.Broadcast(TEXT("Signing In..."), false);
    if (AccountRequests.Contains(Request)) StartRequest(Request);
}

void UPortalManager::SignIn_Response(FHttpRequestPtr Request, FHttpResponsePtr Response, bool bWasSuccessful)
{
    if (!Request.IsValid() || AccountRequests.Remove(Request) == 0) return;
    TSharedPtr<FJsonObject> JsonObject;
    FDSInitiateAuthResponse AuthResponse;
    if (!ReadJsonResponse(Response, bWasSuccessful, JsonObject) ||
        !FJsonObjectConverter::JsonObjectToUStruct(JsonObject.ToSharedRef(), &AuthResponse) ||
        AuthResponse.AuthenticationResult.IdToken.IsEmpty() || AuthResponse.AuthenticationResult.AccessToken.IsEmpty())
    {
        SignInStatusMessageDelegate.Broadcast(HTTPStatusMessages::SomethingWentWrong, true);
        return;
    }
    UDSLocalPlayerSubsystem* Local = GetDSLocalPlayerSubsystem();
    APlayerController* Controller = GEngine && GetWorld() ? GEngine->GetFirstLocalPlayerController(GetWorld()) : nullptr;
    IHUDManagement* HUD = IsValid(Controller) ? Cast<IHUDManagement>(Controller->GetHUD()) : nullptr;
    if (!IsValid(Local) || !HUD)
    {
        SignInStatusMessageDelegate.Broadcast(HTTPStatusMessages::SomethingWentWrong, true);
        return;
    }
    AuthenticatedPlayer = Local;
    Local->InitializeToken(AuthResponse.AuthenticationResult, this);
    Local->Username = LastUsername;
    Local->Username = Local->GetAccountUsername();
    Local->Email = AuthResponse.email;
    HUD->OnSignIn();
}

void UPortalManager::SignUp(const FString& Username, const FString& Password, const FString& Email)
{
    check(APIData)
    FHttpRequestRef Request = CreateAccountRequest();
    AccountRequests.Add(Request);
    Request->OnProcessRequestComplete().BindUObject(this, &UPortalManager::SignUp_Response);
    const FString APIUrl = APIData->GetAPIEndpoint(DedicatedServersTags::PortalAPI::SignUp);
    Request->SetURL(APIUrl);
    Request->SetVerb(TEXT("POST"));
    Request->SetHeader(TEXT("Content-Type"), TEXT("application/json"));
    
    
    LastUsername = Username;
    TMap<FString, FString> Params = {
        {TEXT("username"), Username},
        {TEXT("password"), Password},
        {TEXT("email"), Email}
    };
    const FString Content = SerializeJsonContent(Params);
    Request->SetContentAsString(Content);
    SignUpStatusMessageDelegate.Broadcast(TEXT("Creating a new account..."), false);
    if (AccountRequests.Contains(Request)) StartRequest(Request);
}

void UPortalManager::SignUp_Response(FHttpRequestPtr Request, FHttpResponsePtr Response, bool bWasSuccessful)
{
    if (!Request.IsValid() || AccountRequests.Remove(Request) == 0) return;
    TSharedPtr<FJsonObject> JsonObject;
    FDSSignUpResponse SignUpResponse;
    if (!ReadJsonResponse(Response, bWasSuccessful, JsonObject) ||
        !FJsonObjectConverter::JsonObjectToUStruct(JsonObject.ToSharedRef(), &SignUpResponse) || SignUpResponse.UserSub.IsEmpty())
    {
        SignUpStatusMessageDelegate.Broadcast(HTTPStatusMessages::SomethingWentWrong, true);
        return;
    }
    LastSignUpResponse = MoveTemp(SignUpResponse);
    OnSignUpSucceeded.Broadcast();
}

void UPortalManager::Confirm(const FString& ConfirmationCode)
{
    check(APIData)
    FHttpRequestRef Request = CreateAccountRequest();
    AccountRequests.Add(Request);
    Request->OnProcessRequestComplete().BindUObject(this, &UPortalManager::Confirm_Response);
    const FString APIUrl = APIData->GetAPIEndpoint(DedicatedServersTags::PortalAPI::ConfirmSignUp);
    Request->SetURL(APIUrl);
    Request->SetVerb(TEXT("PUT"));
    Request->SetHeader(TEXT("Content-Type"), TEXT("application/json"));
    
    TMap<FString, FString> Params = {
        {TEXT("username"), LastUsername},
        {TEXT("confirmationCode"), ConfirmationCode},
    };
    const FString Content = SerializeJsonContent(Params);
    Request->SetContentAsString(Content);
    ConfirmStatusMessageDelegate.Broadcast(TEXT("Checking Verification Code..."), false);
    if (AccountRequests.Contains(Request)) StartRequest(Request);
}

void UPortalManager::Confirm_Response(FHttpRequestPtr Request, FHttpResponsePtr Response, bool bWasSuccessful)
{
    if (!Request.IsValid() || AccountRequests.Remove(Request) == 0) return;
    TSharedPtr<FJsonObject> JsonObject;
    if (!ReadJsonResponse(Response, bWasSuccessful, JsonObject))
    {
        FString Exception;
        if (JsonObject.IsValid() && JsonObject->TryGetStringField(TEXT("name"), Exception) &&
            Exception.Equals(TEXT("CodeMismatchException")))
        {
            ConfirmStatusMessageDelegate.Broadcast(TEXT("Incorrect Verification Code"), true);
            return;
        }
        ConfirmStatusMessageDelegate.Broadcast(HTTPStatusMessages::SomethingWentWrong, true);
        return;
    }
    OnConfirmSucceeded.Broadcast();
}

void UPortalManager::QuitGame()
{
    APlayerController* LocalPlayerController = GEngine->GetFirstLocalPlayerController(GetWorld());
    if (IsValid(LocalPlayerController))
    {
        UKismetSystemLibrary::QuitGame(this, LocalPlayerController, EQuitPreference::Quit, false);
    }
}

void UPortalManager::RefreshTokens(const FString& RefreshToken)
{
    if (bRefreshInFlight || RefreshToken.IsEmpty()) return;
    const UDSLocalPlayerSubsystem* Local = GetDSLocalPlayerSubsystem();
    if (!Local) return;
    RefreshAuthenticationGeneration = Local->GetAuthenticationGeneration();
    bRefreshInFlight = true;
    check(APIData)
    TSharedPtr<IHttpRequest> Request = FHttpModule::Get().CreateRequest();
    RefreshRequest = Request;
    Request->OnProcessRequestComplete().BindUObject(this, &UPortalManager::RefreshToken_Response);
    const FString APIUrl = APIData->GetAPIEndpoint(DedicatedServersTags::PortalAPI::SignIn);
    Request->SetURL(APIUrl);
    Request->SetVerb(TEXT("POST"));
    Request->SetHeader(TEXT("Content-Type"), TEXT("application/json"));
    
    TMap<FString, FString> Params = {
        {TEXT("refreshToken"), RefreshToken},
    };
    const FString Content = SerializeJsonContent(Params);
    Request->SetContentAsString(Content);
    StartRequest(Request);
}

void UPortalManager::RefreshToken_Response(FHttpRequestPtr Request, FHttpResponsePtr Response, bool bWasSuccessful)
{
    if (Request != RefreshRequest) return;
    RefreshRequest.Reset();
    bRefreshInFlight = false;
    UDSLocalPlayerSubsystem* Local = GetDSLocalPlayerSubsystem();
    if (!Local || Local->GetAuthenticationGeneration() != RefreshAuthenticationGeneration) return;
    TSharedPtr<FJsonObject> JsonObject;
    FDSInitiateAuthResponse AuthResponse;
    if (!ReadJsonResponse(Response, bWasSuccessful, JsonObject) ||
        !FJsonObjectConverter::JsonObjectToUStruct(JsonObject.ToSharedRef(), &AuthResponse) ||
        AuthResponse.AuthenticationResult.IdToken.IsEmpty() || AuthResponse.AuthenticationResult.AccessToken.IsEmpty()) return;
    Local->UpdateTokens(AuthResponse.AuthenticationResult.AccessToken, AuthResponse.AuthenticationResult.IdToken);
}

void UPortalManager::SignOut(const FString& AccessToken)
{
    if (bSignOutInFlight) return;
    if (!IsValid(APIData) || AccessToken.IsEmpty())
    {
        SignOutStatusMessageDelegate.Broadcast(TEXT("Unable to sign out. Please try again."), true);
        return;
    }
    bSignOutInFlight = true;
    SignOutStatusMessageDelegate.Broadcast(TEXT("Signing out..."), false);
    TSharedPtr<IHttpRequest> Request = FHttpModule::Get().CreateRequest();
    Request->OnProcessRequestComplete().BindUObject(this, &UPortalManager::SignOut_Response);
    const FString APIUrl = APIData->GetAPIEndpoint(DedicatedServersTags::PortalAPI::SignOut);
    Request->SetURL(APIUrl);
    Request->SetVerb(TEXT("POST"));
    Request->SetHeader(TEXT("Content-Type"), TEXT("application/json"));
    
    TMap<FString, FString> Params = {
        {TEXT("accessToken"), AccessToken}
    };
    const FString Content = SerializeJsonContent(Params);
    Request->SetContentAsString(Content);
    StartRequest(Request);
}

void UPortalManager::SignOut_Response(FHttpRequestPtr Request, FHttpResponsePtr Response, bool bWasSuccessful)
{    
    bSignOutInFlight = false;
    TSharedPtr<FJsonObject> JsonObject;
    if (!ReadJsonResponse(Response, bWasSuccessful, JsonObject))
    {
        SignOutStatusMessageDelegate.Broadcast(TEXT("Unable to sign out. Please try again."), true);
        return;
    }

    if (UDSLocalPlayerSubsystem* LocalPlayerSubsystem = GetDSLocalPlayerSubsystem(); IsValid(LocalPlayerSubsystem))
    {
        LocalPlayerSubsystem->ClearSession();
    }
    
    APlayerController* LocalPlayerController = GEngine->GetFirstLocalPlayerController(GetWorld());
    if (IsValid(LocalPlayerController))
    {
        if (IHUDManagement* HUDManagementInterface = Cast<IHUDManagement>(LocalPlayerController->GetHUD()))
        {
            HUDManagementInterface->OnSignOut();
        }
    }
}

#if PLATFORM_WINDOWS && !UE_SERVER
#include "Player/RushlineEOSLogin.h"
#include "Player/DSLocalPlayerSubsystem.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonSerializer.h"
#include "eos_sdk.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Engine/LocalPlayer.h"
#include "TimerManager.h"
#include "GameFramework/PlayerController.h"

DEFINE_LOG_CATEGORY_STATIC(LogRushlineEOS, Log, All);

void FRushlineEOSLogin::Start(UDSLocalPlayerSubsystem* Player, const FString& Token)
{
    Owner = Player;
    FString Path = FPaths::Combine(FPlatformProcess::BaseDir(), TEXT("RushlineEOS.json"));
    if (!FPaths::FileExists(Path))
        Path = FPaths::Combine(FPlatformMisc::GetEnvironmentVariable(TEXT("LOCALAPPDATA")), TEXT("Rushline/EOS/Phase1.json"));
    FString Json;
    TSharedPtr<FJsonObject> Object;
    FEOSSDKPlatformConfig Config;
    if (!FFileHelper::LoadFileToString(Json, *Path) ||
        !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Object) || !Object ||
        !Object->TryGetStringField(TEXT("ProductId"), Config.ProductId) ||
        !Object->TryGetStringField(TEXT("SandboxId"), Config.SandboxId) ||
        !Object->TryGetStringField(TEXT("DeploymentId"), Config.DeploymentId) ||
        !Object->TryGetStringField(TEXT("ClientId"), Config.ClientId) ||
        !Object->TryGetStringField(TEXT("ClientSecret"), Config.ClientSecret))
    {
        UE_LOG(LogRushlineEOS, Warning, TEXT("EOS client configuration unavailable."));
        return;
    }
    Config.Name = TEXT("RushlineConnect");
    Config.bDisableOverlay = Config.bDisableSocialOverlay = true;
    Config.bEnableRTC = false;
    IEOSSDKManager* Manager = IEOSSDKManager::Get();
    if (Manager)
    {
        Manager->AddPlatformConfig(Config, true);
        Platform = Manager->CreatePlatform(Config.Name, FName(*FGuid::NewGuid().ToString()));
    }
    if (!Platform)
    {
        UE_LOG(LogRushlineEOS, Error, TEXT("EOS platform initialization failed."));
        return;
    }
    Connect = EOS_Platform_GetConnectInterface(*Platform);
    EOS_Connect_AddNotifyLoginStatusChangedOptions StatusOptions{};
    StatusOptions.ApiVersion = EOS_CONNECT_ADDNOTIFYLOGINSTATUSCHANGED_API_LATEST;
    StatusNotification = EOS_Connect_AddNotifyLoginStatusChanged(Connect, &StatusOptions, this, StatusChanged);
    EOS_Connect_AddNotifyAuthExpirationOptions Options{};
    Options.ApiVersion = EOS_CONNECT_ADDNOTIFYAUTHEXPIRATION_API_LATEST;
    Expiration = EOS_Connect_AddNotifyAuthExpiration(Connect, &Options, this, Expiring);
    Login(Token);
}

void FRushlineEOSLogin::Login(const FString& Token)
{
    if (Closed || !Connect || Token.IsEmpty()) return;
    if (Busy)
    {
        PendingToken = Token;
        return;
    }
    Busy = true;
    UpdateStatus();
    FTCHARToUTF8 Utf8(*Token);
    EOS_Connect_Credentials Credentials{};
    Credentials.ApiVersion = EOS_CONNECT_CREDENTIALS_API_LATEST;
    Credentials.Type = EOS_EExternalCredentialType::EOS_ECT_OPENID_ACCESS_TOKEN;
    Credentials.Token = Utf8.Get();
    EOS_Connect_LoginOptions Options{};
    Options.ApiVersion = EOS_CONNECT_LOGIN_API_LATEST;
    Options.Credentials = &Credentials;
    EOS_Connect_Login(Connect, &Options, new TSharedRef<FRushlineEOSLogin>(AsShared()), LoggedIn);
}

void EOS_CALL FRushlineEOSLogin::LoggedIn(const EOS_Connect_LoginCallbackInfo* Info)
{
    if (EOS_EResult_IsOperationComplete(Info->ResultCode) == EOS_FALSE) return;
    TUniquePtr<TSharedRef<FRushlineEOSLogin>> Session(static_cast<TSharedRef<FRushlineEOSLogin>*>(Info->ClientData));
    if ((*Session)->Closed) return;
    if (Info->ResultCode == EOS_EResult::EOS_InvalidUser && Info->ContinuanceToken)
    {
        EOS_Connect_CreateUserOptions Options{};
        Options.ApiVersion = EOS_CONNECT_CREATEUSER_API_LATEST;
        Options.ContinuanceToken = Info->ContinuanceToken;
        const auto Handle = (*Session)->Connect;
        EOS_Connect_CreateUser(Handle, &Options, Session.Release(), Created);
        return;
    }
    (*Session)->Complete(Info->ResultCode, Info->LocalUserId);
}

void EOS_CALL FRushlineEOSLogin::Created(const EOS_Connect_CreateUserCallbackInfo* Info)
{
    if (EOS_EResult_IsOperationComplete(Info->ResultCode) == EOS_FALSE) return;
    TUniquePtr<TSharedRef<FRushlineEOSLogin>> Session(static_cast<TSharedRef<FRushlineEOSLogin>*>(Info->ClientData));
    if (!(*Session)->Closed) (*Session)->Complete(Info->ResultCode, Info->LocalUserId);
}

void FRushlineEOSLogin::Complete(EOS_EResult Result, EOS_ProductUserId User)
{
    Busy = false;
    char Buffer[EOS_PRODUCTUSERID_MAX_LENGTH + 1]{};
    int32_t Size = sizeof(Buffer);
    if (Result == EOS_EResult::EOS_Success && EOS_ProductUserId_ToString(User, Buffer, &Size) == EOS_EResult::EOS_Success)
    {
#if !UE_BUILD_SHIPPING
        if (!LocalUser && Owner.IsValid() && FParse::Param(FCommandLine::Get(), TEXT("RushlineTestHost")))
        {
            TWeakObjectPtr<UDSLocalPlayerSubsystem> Player = Owner;
            if (UWorld* World = Player->GetWorld())
                World->GetTimerManager().SetTimerForNextTick([Player]()
                {
                    if (Player.IsValid())
                        if (auto* PC = Player->GetLocalPlayer()->GetPlayerController(Player->GetWorld()))
                            PC->ConsoleCommand(TEXT("Rushline.Host"));
                });
        }
#endif
        LocalUser = User;
        UE_LOG(LogRushlineEOS, Display, TEXT("EOS Connect signed in. PUID=%s"), UTF8_TO_TCHAR(Buffer));
    }
    else
    {
        UE_LOG(LogRushlineEOS, Warning, TEXT("EOS Connect sign-in failed: %s"), UTF8_TO_TCHAR(EOS_EResult_ToString(Result)));
    }
    FString Next = MoveTemp(PendingToken);
    if (!Next.IsEmpty()) Login(Next);
    UpdateStatus();
}

void FRushlineEOSLogin::UpdateStatus() const
{
    if (Closed || !Owner.IsValid()) return;
    const bool bSignedIn = LocalUser && EOS_Connect_GetLoginStatus(Connect, LocalUser) == EOS_ELoginStatus::EOS_LS_LoggedIn;
    if (bSignedIn) Owner->SetEOSStatus(ERushlineEOSStatus::Online);
    else Owner->SetEOSStatus(Busy ? ERushlineEOSStatus::Connecting : ERushlineEOSStatus::Offline);
}

void EOS_CALL FRushlineEOSLogin::StatusChanged(const EOS_Connect_LoginStatusChangedCallbackInfo* Info)
{
    auto* Session = static_cast<FRushlineEOSLogin*>(Info->ClientData);
    if (Session->LocalUser == Info->LocalUserId) Session->UpdateStatus();
}

void EOS_CALL FRushlineEOSLogin::Expiring(const EOS_Connect_AuthExpirationCallbackInfo* Info)
{
    auto* Session = static_cast<FRushlineEOSLogin*>(Info->ClientData);
    if (!Session->Closed && Session->Owner.IsValid()) Session->Owner->RequestTokenRefresh();
}

namespace
{
class FRushlineSocketIdentity final : public ISocketSubsystemEOSUtils
{
public:
    FRushlineSocketIdentity(EOS_ProductUserId InUser, FName InWorld) : User(InUser), World(InWorld) {}
    EOS_ProductUserId GetLocalUserId() override { return User; }
    FString GetSessionId() override { return FName(NAME_GameSession).ToString(); }
    FName GetSubsystemInstanceName() override { return World; }
private:
    EOS_ProductUserId User;
    FName World;
};
}

FString FRushlineEOSLogin::CopyRoomIdentityToken() const
{
    if (Closed || !Connect || !LocalUser) return {};
    EOS_Connect_CopyIdTokenOptions Options{};
    Options.ApiVersion = EOS_CONNECT_COPYIDTOKEN_API_LATEST;
    Options.LocalUserId = LocalUser;
    EOS_Connect_IdToken* Token = nullptr;
    if (EOS_Connect_CopyIdToken(Connect, &Options, &Token) != EOS_EResult::EOS_Success || !Token) return {};
    const FString Value = UTF8_TO_TCHAR(Token->JsonWebToken);
    EOS_Connect_IdToken_Release(Token);
    return Value;
}

bool FRushlineEOSLogin::EnableTransport(FString& PlayerId)
{
    if (!Owner.IsValid() || !LocalUser || Closed ||
        EOS_Connect_GetLoginStatus(Connect, LocalUser) != EOS_ELoginStatus::EOS_LS_LoggedIn) return false;
    char Buffer[EOS_PRODUCTUSERID_MAX_LENGTH + 1]{};
    int32_t Size = sizeof(Buffer);
    if (EOS_ProductUserId_ToString(LocalUser, Buffer, &Size) != EOS_EResult::EOS_Success) return false;
    PlayerId = UTF8_TO_TCHAR(Buffer);
    if (Sockets) return true;
    if (ISocketSubsystem::Get(EOS_SOCKETSUBSYSTEM)) return false;
    const auto* Context = GEngine->GetWorldContextFromWorld(Owner->GetWorld());
    if (!Context) return false;
    Sockets = MakeUnique<FSocketSubsystemEOS>(Platform,
        MakeShared<FRushlineSocketIdentity, ESPMode::ThreadSafe>(LocalUser, Context->ContextHandle));
    FString Error;
    if (!static_cast<ISocketSubsystem*>(Sockets.Get())->Init(Error))
    {
        Sockets.Reset();
        return false;
    }
    return true;
}

void FRushlineEOSLogin::Close()
{
    if (Sockets)
    {
        if (Owner.IsValid() && Owner->GetWorld() && Owner->GetWorld()->GetNetDriver())
            GEngine->DestroyNamedNetDriver(Owner->GetWorld(), NAME_GameNetDriver);
        static_cast<ISocketSubsystem*>(Sockets.Get())->Shutdown();
        Sockets.Reset();
    }
    Closed = true;
    PendingToken.Reset();
    if (StatusNotification != EOS_INVALID_NOTIFICATIONID)
        EOS_Connect_RemoveNotifyLoginStatusChanged(Connect, StatusNotification);
    if (Expiration != EOS_INVALID_NOTIFICATIONID)
        EOS_Connect_RemoveNotifyAuthExpiration(Connect, Expiration);
}
#endif

#pragma once

#if PLATFORM_WINDOWS && !UE_SERVER
#include "IEOSSDKManager.h"
#include "eos_connect.h"
#include "SocketSubsystemEOS.h"

class UDSLocalPlayerSubsystem;

class FRushlineEOSLogin : public TSharedFromThis<FRushlineEOSLogin>
{
public:
    void Start(UDSLocalPlayerSubsystem* Player, const FString& Token);
    void Login(const FString& Token);
    void Close();
    bool EnableTransport(FString& PlayerId);
    FString CopyRoomIdentityToken() const;

private:
    void UpdateStatus() const;
    static void EOS_CALL StatusChanged(const EOS_Connect_LoginStatusChangedCallbackInfo* Info);
    EOS_NotificationId StatusNotification = EOS_INVALID_NOTIFICATIONID;
    void Complete(EOS_EResult Result, EOS_ProductUserId User);
    static void EOS_CALL LoggedIn(const EOS_Connect_LoginCallbackInfo* Info);
    static void EOS_CALL Created(const EOS_Connect_CreateUserCallbackInfo* Info);
    static void EOS_CALL Expiring(const EOS_Connect_AuthExpirationCallbackInfo* Info);
    IEOSPlatformHandlePtr Platform;
    TWeakObjectPtr<UDSLocalPlayerSubsystem> Owner;
    EOS_HConnect Connect = nullptr;
    EOS_NotificationId Expiration = EOS_INVALID_NOTIFICATIONID;
    TUniquePtr<FSocketSubsystemEOS> Sockets;
    EOS_ProductUserId LocalUser = nullptr;
    FString PendingToken;
    bool Busy = false;
    bool Closed = false;
};
#endif

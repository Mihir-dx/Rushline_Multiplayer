#include "Player/DSLocalPlayerSubsystem.h"
#include "Player/RushlineRoomCode.h"
#include "Player/RushlineRoomSettings.h"
#include "Async/Async.h"
#include "Dom/JsonObject.h"
#include "Engine/Engine.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "HttpModule.h"
#include "Interfaces/IHttpResponse.h"
#include "Kismet/GameplayStatics.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace
{
void CancelRoomRequest(FHttpRequestPtr& Request)
{
    FHttpRequestPtr Old = Request;
    Request.Reset();
    if (Old) { Old->OnProcessRequestComplete().Unbind(); Old->CancelRequest(); }
}
TSharedRef<FJsonObject> RoomBody(const FString& Operation)
{
    auto Body = MakeShared<FJsonObject>();
    Body->SetStringField(TEXT("operation"), Operation);
    Body->SetStringField(TEXT("buildVersion"), RushlineRooms::BuildVersion);
    return Body;
}
FString BodyString(const TSharedRef<FJsonObject>& Body)
{
    FString Result;
    FJsonSerializer::Serialize(Body, TJsonWriterFactory<>::Create(&Result));
    return Result;
}
bool ReadRoomResponse(const FHttpResponsePtr& Response, bool bSuccess, TSharedPtr<FJsonObject>& Object)
{
    if (!bSuccess || !Response || Response->GetContentLength() > 16384) return false;
    const auto Reader = TJsonReaderFactory<>::Create(Response->GetContentAsString());
    return FJsonSerializer::Deserialize(Reader, Object) && Object.IsValid();
}
bool IsRoomId(const FString& Value)
{
    FGuid Id;
    return Value.Len() == 32 && FGuid::ParseExact(Value, EGuidFormats::Digits, Id) && Id.IsValid();
}
}

bool UDSLocalPlayerSubsystem::IsPeerRoomBusy() const
{
    return bPeerCreating || bPeerClosing || bJoiningPeer || PeerRequest.IsValid();
}
void UDSLocalPlayerSubsystem::PeerRoomChanged() { OnPeerRoomChanged.Broadcast(); }
FString UDSLocalPlayerSubsystem::HostPeerRoom()
{
    if (IsPeerRoomBusy() || bPeerRoomActive) return PeerStatus;
#if !WITH_SERVER_CODE
    PeerStatus = TEXT("This build can join rooms only. Use the Rushline game build to host.");
    PeerRoomChanged();
    return PeerStatus;
#else
    FString Id;
    if (!GetWorld() || GetWorld()->GetNetMode() != NM_Standalone) PeerStatus = TEXT("Return to the main menu before hosting.");
    else if (AuthenticationResult.AccessToken.IsEmpty()) PeerStatus = TEXT("Sign in to host a room.");
    else if (!PreparePeerTravel(Id)) PeerStatus = TEXT("EOS is connecting. Try again shortly.");
    else if (GetDefault<URushlineRoomSettings>()->Endpoint.IsEmpty()) PeerStatus = TEXT("The room service is not configured.");
    else
    {
        const FString EOSProof = GetEOSRoomIdentityToken();
        if (EOSProof.IsEmpty()) PeerStatus = TEXT("EOS is connecting. Try again shortly.");
        else
        {
            PeerCreateId = FGuid::NewGuid().ToString(EGuidFormats::Digits).ToLower();
            PeerHostId = Id;
            bPeerCreating = true;
            ++PeerAttempt;
            PeerStatus = TEXT("Creating your room...");
            auto Body = RoomBody(TEXT("create"));
            Body->SetStringField(TEXT("requestId"), PeerCreateId);
            Body->SetStringField(TEXT("hostId"), Id);
            Body->SetStringField(TEXT("eosIdToken"), EOSProof);
            PeerServiceRequest(TEXT("create"), Body);
        }
    }
    PeerRoomChanged();
    return PeerStatus;
#endif
}
FString UDSLocalPlayerSubsystem::JoinPeerRoom(const FString& Input)
{
    if (IsPeerRoomBusy() || bPeerRoomActive) return PeerStatus;
    const FString Code = Input.TrimStartAndEnd();
    FString Id;
    if (!RushlineRooms::IsNumericCode(Code)) PeerStatus = TEXT("Enter the four-digit code shared by your host.");
    else if (AuthenticationResult.AccessToken.IsEmpty()) PeerStatus = TEXT("Sign in to join a room.");
    else if (!GetWorld() || GetWorld()->GetNetMode() != NM_Standalone) PeerStatus = TEXT("Return to the main menu before joining.");
    else if (!PreparePeerTravel(Id)) PeerStatus = TEXT("EOS is connecting. Try again shortly.");
    else if (GetDefault<URushlineRoomSettings>()->Endpoint.IsEmpty()) PeerStatus = TEXT("The room service is not configured.");
    else
    {
        ++PeerAttempt;
        bJoiningPeer = true;
        PeerRoomCode = Code;
        PeerStatus = TEXT("Finding room...");
        auto Body = RoomBody(TEXT("resolve"));
        Body->SetStringField(TEXT("code"), Code);
        PeerServiceRequest(TEXT("resolve"), Body);
    }
    PeerRoomChanged();
    return PeerStatus;
}
void UDSLocalPlayerSubsystem::PeerServiceRequest(const FString& Operation, const TSharedRef<FJsonObject>& Body)
{
    CancelRoomRequest(PeerRequest);
    PeerRequest = FHttpModule::Get().CreateRequest();
    PeerRequest->SetURL(GetDefault<URushlineRoomSettings>()->Endpoint);
    PeerRequest->SetVerb(TEXT("POST"));
    PeerRequest->SetTimeout(Operation == TEXT("close") ? 4.f : 12.f);
    PeerRequest->SetHeader(TEXT("Content-Type"), TEXT("application/json"));
    PeerRequest->SetHeader(TEXT("Authorization"), TEXT("Bearer ") + AuthenticationResult.AccessToken);
    PeerRequest->SetContentAsString(BodyString(Body));
    const uint64 Attempt = PeerAttempt, Session = AuthenticationGeneration;
    PeerRequest->OnProcessRequestComplete().BindWeakLambda(this,
        [this, Operation, Attempt, Session](FHttpRequestPtr Request, FHttpResponsePtr Response, bool bSuccess)
        { PeerServiceComplete(Request, Response, bSuccess, Operation, Attempt, Session); });
    if (!PeerRequest->ProcessRequest())
    {
        FHttpRequestPtr Failed = PeerRequest;
        AsyncTask(ENamedThreads::GameThread, [Weak = TWeakObjectPtr<UDSLocalPlayerSubsystem>(this), Failed, Operation, Attempt, Session]
        { if (Weak.IsValid()) Weak->PeerServiceComplete(Failed, nullptr, false, Operation, Attempt, Session); });
    }
}
void UDSLocalPlayerSubsystem::PeerServiceComplete(FHttpRequestPtr Request, FHttpResponsePtr Response, bool bSuccess,
    FString Operation, uint64 Attempt, uint64 Session)
{
    if (Request != PeerRequest || Attempt != PeerAttempt || Session != AuthenticationGeneration) return;
    PeerRequest.Reset();
    if (Operation == TEXT("close")) { FinishPeerLeave(); return; }
    TSharedPtr<FJsonObject> Object;
    bool bOK = false;
    if (!ReadRoomResponse(Response, bSuccess, Object) || !Object->TryGetBoolField(TEXT("ok"), bOK) || !bOK)
    {
        FString Message, Code;
        if (Object) { Object->TryGetStringField(TEXT("errorMessage"), Message); Object->TryGetStringField(TEXT("code"), Code); }
        if (Code == TEXT("UNAUTHORIZED") || (Response && Response->GetResponseCode() == 401)) RequestTokenRefresh();
        ResetPeerRoom();
        PeerStatus = Message.IsEmpty() ? TEXT("The room service is unavailable. Please try again.") : Message;
        PeerRoomChanged();
        return;
    }
    FString Code, Id, HostId, Ticket, Version;
    if (!Object->TryGetStringField(TEXT("code"), Code) || !RushlineRooms::IsNumericCode(Code)
        || !Object->TryGetStringField(TEXT("roomId"), Id) || !IsRoomId(Id)
        || !Object->TryGetStringField(TEXT("hostId"), HostId) || !IsRoomId(HostId)
        || !Object->TryGetStringField(TEXT("ticket"), Ticket) || !IsRoomId(Ticket)
        || !Object->TryGetStringField(TEXT("buildVersion"), Version) || Version != RushlineRooms::BuildVersion)
    {
        ResetPeerRoom(); PeerStatus = TEXT("The room service returned an invalid room. Please try again."); PeerRoomChanged(); return;
    }
    FString LocalId;
    const bool bHost = Operation == TEXT("create");
    if (!PreparePeerTravel(LocalId) || (bHost ? LocalId != HostId : LocalId == HostId))
    {
        ResetPeerRoom(); PeerStatus = bHost ? TEXT("Your EOS connection changed. Please try hosting again.") : TEXT("This is your own room. Ask your friend to host."); PeerRoomChanged(); return;
    }
    PeerRoomCode = Code;
    PeerHostId = HostId;
    if (bHost) { PeerLeaseId = Id; PeerHostTicket = Ticket; }
    bPeerCreating = false;
    const FString TravelStatus = CompletePeerRoomTravel(HostId, Ticket, bHost);
    PeerStatus = TravelStatus;
    if (bHost && bPeerRoomActive)
    {
        LastPeerRenewAt = FPlatformTime::Seconds();
        NextPeerRenewAt = 0;
        PeerRoomTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &ThisClass::TickPeerRoom), .5f);
    }
    else if ((bHost && !bPeerRoomActive) || (!bHost && !bJoiningPeer)) ResetPeerRoom();
    PeerRoomChanged();
}
void UDSLocalPlayerSubsystem::RenewPeerRoom()
{
    if (PeerRenewRequest || PeerLeaseId.IsEmpty() || bPeerClosing || AuthenticationResult.AccessToken.IsEmpty()) return;
    auto Body = RoomBody(TEXT("renew"));
    Body->SetStringField(TEXT("code"), PeerRoomCode);
    Body->SetStringField(TEXT("roomId"), PeerLeaseId);
    PeerRenewRequest = FHttpModule::Get().CreateRequest();
    PeerRenewRequest->SetURL(GetDefault<URushlineRoomSettings>()->Endpoint);
    PeerRenewRequest->SetVerb(TEXT("POST"));
    PeerRenewRequest->SetTimeout(10.f);
    PeerRenewRequest->SetHeader(TEXT("Content-Type"), TEXT("application/json"));
    PeerRenewRequest->SetHeader(TEXT("Authorization"), TEXT("Bearer ") + AuthenticationResult.AccessToken);
    PeerRenewRequest->SetContentAsString(BodyString(Body));
    const uint64 Attempt = PeerAttempt, Session = AuthenticationGeneration;
    PeerRenewRequest->OnProcessRequestComplete().BindWeakLambda(this,
        [this, Attempt, Session](FHttpRequestPtr Request, FHttpResponsePtr Response, bool bSuccess)
        {
            if (Request != PeerRenewRequest || Attempt != PeerAttempt || Session != AuthenticationGeneration) return;
            PeerRenewRequest.Reset();
            TSharedPtr<FJsonObject> Object;
            bool bOK = false;
            if (ReadRoomResponse(Response, bSuccess, Object) && Object->TryGetBoolField(TEXT("ok"), bOK) && bOK)
            {
                LastPeerRenewAt = FPlatformTime::Seconds(); NextPeerRenewAt = LastPeerRenewAt + 30.;
                bPeerCodeReady = true;
                PeerStatus.Reset();
            }
            else
            {
                FString Code;
                if (Object) Object->TryGetStringField(TEXT("code"), Code);
                if (Code == TEXT("UNAUTHORIZED") || (Response && Response->GetResponseCode() == 401)) RequestTokenRefresh();
                if (Code == TEXT("ROOM_CLOSED"))
                {
                    bPeerCodeReady = false; NextPeerRenewAt = TNumericLimits<double>::Max();
                    PeerStatus = TEXT("The room code expired. Return to the menu to create a new room.");
                }
                else NextPeerRenewAt = FPlatformTime::Seconds() + 5.;
            }
            PeerRoomChanged();
        });
    if (!PeerRenewRequest->ProcessRequest()) { CancelRoomRequest(PeerRenewRequest); NextPeerRenewAt = FPlatformTime::Seconds() + 5.; }
}
bool UDSLocalPlayerSubsystem::TickPeerRoom(float)
{
    const double Now = FPlatformTime::Seconds();
    if (bPeerClosing && Now >= PeerCloseDeadline) { FinishPeerLeave(); return false; }
    if (PeerLeaseId.IsEmpty()) return false;
    if (!bPeerClosing && GetWorld() && GetWorld()->GetNetMode() == NM_ListenServer && GetWorld()->GetNetDriver() && Now >= NextPeerRenewAt) RenewPeerRoom();
    if (bPeerCodeReady && Now - LastPeerRenewAt >= 120.) { bPeerCodeReady = false; PeerRoomChanged(); }
    return true;
}
void UDSLocalPlayerSubsystem::SendPeerClose(bool bWaitForReturn)
{
    if (PeerCreateId.IsEmpty() || AuthenticationResult.AccessToken.IsEmpty() || GetDefault<URushlineRoomSettings>()->Endpoint.IsEmpty())
    { if (bWaitForReturn) FinishPeerLeave(); return; }
    auto Body = RoomBody(TEXT("close"));
    Body->SetStringField(TEXT("requestId"), PeerCreateId);
    if (!PeerLeaseId.IsEmpty()) Body->SetStringField(TEXT("roomId"), PeerLeaseId);
    if (bWaitForReturn) { PeerServiceRequest(TEXT("close"), Body); return; }
    auto Request = FHttpModule::Get().CreateRequest();
    Request->SetURL(GetDefault<URushlineRoomSettings>()->Endpoint);
    Request->SetVerb(TEXT("POST")); Request->SetTimeout(4.f);
    Request->SetHeader(TEXT("Content-Type"), TEXT("application/json"));
    Request->SetHeader(TEXT("Authorization"), TEXT("Bearer ") + AuthenticationResult.AccessToken);
    Request->SetContentAsString(BodyString(Body));
    Request->ProcessRequest();
}
void UDSLocalPlayerSubsystem::ResetPeerRoom()
{
    SendPeerClose(false);
    ++PeerAttempt;
    CancelRoomRequest(PeerRequest); CancelRoomRequest(PeerRenewRequest);
    FTSTicker::GetCoreTicker().RemoveTicker(PeerRoomTicker); PeerRoomTicker.Reset();
    PeerHostTicket.Reset(); PeerRoomCode.Reset(); PeerLeaseId.Reset(); PeerCreateId.Reset(); PeerHostId.Reset();
    bJoiningPeer = bPeerRoomActive = bPeerCreating = bPeerClosing = bPeerCodeReady = false;
    PeerRoomChanged();
}
void UDSLocalPlayerSubsystem::LeavePeerRoom()
{
    if (bPeerClosing) return;
    UWorld* World = GetWorld();
    if (!World || (!IsPeerRoomBusy() && !bPeerRoomActive)) return;
    if (World->GetNetMode() == NM_ListenServer && !PeerLeaseId.IsEmpty())
    {
        ++PeerAttempt; CancelRoomRequest(PeerRequest); CancelRoomRequest(PeerRenewRequest);
        bPeerClosing = true; bPeerCodeReady = false;
        PeerCloseDeadline = FPlatformTime::Seconds() + 5.;
        PeerStatus = TEXT("Closing room..."); PeerRoomChanged();
        SendPeerClose(true);
        return;
    }
    FinishPeerLeave();
}
void UDSLocalPlayerSubsystem::FinishPeerLeave()
{
    UWorld* World = GetWorld();
    const bool bCancel = bPeerCreating || bJoiningPeer;
    const bool bNeedsTravel = World && (World->GetNetMode() != NM_Standalone || bJoiningPeer);
    ResetPeerRoom();
    PeerStatus = bCancel ? TEXT("Connection cancelled.") : TEXT("You left the room.");
    PeerRoomChanged();
    if (World) GEngine->CancelPending(World);
    if (bNeedsTravel) UGameplayStatics::OpenLevel(World, TEXT("/Game/Maps/StartupMap"), true);
}

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Player/DSLocalPlayerSubsystem.h"
#include "Player/RushlineRoomCode.h"
#include "Player/RushlineRoomSettings.h"
#include "HttpModule.h"
#include "Engine/LocalPlayer.h"
#include "Engine/Engine.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNumericPeerRoomLifecycleTest, "DedicatedServers.PeerRooms.NumericLifecycle",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNumericPeerRoomLifecycleTest::RunTest(const FString&)
{
    const FString Endpoint = GetDefault<URushlineRoomSettings>()->Endpoint;
    TestTrue(TEXT("Room service uses a configured HTTPS endpoint"), Endpoint.StartsWith(TEXT("https://")) && Endpoint.Len() > 8);
    for (const TCHAR* Value : {TEXT("1000"),TEXT("9999"),TEXT(" 2345 ")}) TestTrue(TEXT("Valid four-digit code"),RushlineRooms::IsNumericCode(Value));
    for (const TCHAR* Value : {TEXT("0123"),TEXT("123"),TEXT("12345"),TEXT("12a4"),TEXT("RL3-1234"),TEXT("")}) TestFalse(TEXT("Invalid numeric code"),RushlineRooms::IsNumericCode(Value));
    auto* Player = NewObject<ULocalPlayer>(GEngine);
    auto* Local = NewObject<UDSLocalPlayerSubsystem>(Player);
    Local->bJoiningPeer = true; Local->PeerAttempt = 9; Local->AuthenticationGeneration = 4;
    Local->PeerRequest = FHttpModule::Get().CreateRequest();
    const FHttpRequestPtr Old = Local->PeerRequest;
    Local->PeerServiceComplete(Old,nullptr,false,TEXT("resolve"),8,4);
    TestTrue(TEXT("Older response cannot cancel the current attempt"),Local->bJoiningPeer && Local->PeerRequest == Old);
    Local->PeerServiceComplete(Old,nullptr,false,TEXT("resolve"),9,3);
    TestTrue(TEXT("Response for an older sign-in is ignored"),Local->bJoiningPeer && Local->PeerRequest == Old);
    Local->ResetPeerRoom();
    Local->PeerServiceComplete(Old,nullptr,false,TEXT("resolve"),9,4);
    TestFalse(TEXT("Cancelled lookup cannot restore a connection"),Local->bJoiningPeer || Local->bPeerRoomActive);
    Local->bPeerClosing = true; Local->PeerLeaseId = TEXT("a"); Local->PeerCloseDeadline = FPlatformTime::Seconds()-1;
    TestFalse(TEXT("Close returns after a bounded timeout"),Local->TickPeerRoom(0));
    TestFalse(TEXT("Timed-out close clears room state"),Local->bPeerClosing || Local->bPeerCodeReady || Local->bPeerRoomActive);
    return true;
}
#endif

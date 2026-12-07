#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Player/RushlineRoomCode.h"
#include "Player/DSLocalPlayerSubsystem.h"
#include "Engine/LocalPlayer.h"
#include "Engine/Engine.h"
#include "UI/Portal/Dashboard/GamePage.h"
#include "UI/Rooms/RushlineRoomWidgets.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Text/STextBlock.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPeerRoomCodeTest, "DedicatedServers.PeerRooms.CodeAndAdmission",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPeerRoomCodeTest::RunTest(const FString& Parameters)
{
    const FString Host = TEXT("0002ff68f69649f8b7c8ec8ad192a3de");
    const FString Ticket = FGuid::NewGuid().ToString(EGuidFormats::Digits).ToLower();
    const FString Code = RushlineRooms::Encode(Host, Ticket);
    FString DecodedHost, DecodedTicket;
    TestTrue(TEXT("A copied code with surrounding whitespace resolves"), RushlineRooms::Decode(TEXT(" \n") + Code + TEXT("\r\n"), DecodedHost, DecodedTicket));
    TestEqual(TEXT("Leading zeros in the EOS address survive"), DecodedHost, Host);
    TestEqual(TEXT("Full random admission ticket survives"), DecodedTicket, Ticket);
    for (const FString& Invalid : {FString(), Code.Left(47), Code + TEXT("A"), Code.Replace(TEXT("RL3-"), TEXT("rl3-")), FString(TEXT("RL3-")) + FString::ChrN(44, TEXT('!'))})
    {
        TestFalse(TEXT("Malformed or truncated code is rejected before travel"), RushlineRooms::Decode(Invalid, DecodedHost, DecodedTicket));
        TestTrue(TEXT("Failed parse does not leave an earlier host address"), DecodedHost.IsEmpty() && DecodedTicket.IsEmpty());
    }
    TestTrue(TEXT("Zero identity cannot create a room"), RushlineRooms::Encode(FString::ChrN(32, TEXT('0')), Ticket).IsEmpty());
    const FString Options = TEXT("?RushlineTicket=") + Ticket + TEXT("?RushlineVersion=") + RushlineRooms::BuildVersion;
    TestTrue(TEXT("Current invitation is admitted"), RushlineRooms::ValidateInvitation(Ticket, Options).IsEmpty());
    TestFalse(TEXT("No code cannot admit a player"), RushlineRooms::ValidateInvitation(Ticket, TEXT("")).IsEmpty());
    TestFalse(TEXT("Closed room rejects its old invitation"), RushlineRooms::ValidateInvitation(TEXT(""), Options).IsEmpty());
    const FString NewTicket = FGuid::NewGuid().ToString(EGuidFormats::Digits).ToLower();
    TestFalse(TEXT("Rehosting on same EOS account expires earlier code"), RushlineRooms::ValidateInvitation(NewTicket, Options).IsEmpty());
    TestTrue(TEXT("Old Phase 2 build reports an update requirement"), RushlineRooms::ValidateInvitation(Ticket, TEXT("?RushlineTicket=") + Ticket).StartsWith(TEXT("BUILD_MISMATCH")));
    for (ELobbyStatus Status : {ELobbyStatus::CountdownToSeamlessTravel, ELobbyStatus::PreparingMatch, ELobbyStatus::SeamlessTravelling})
        TestTrue(TEXT("Starting room blocks new admissions"), RushlineRooms::IsStarting(Status));
    TestFalse(TEXT("Waiting room accepts invitations"), RushlineRooms::IsStarting(ELobbyStatus::WaitingForPlayers));
    TestFalse(TEXT("Paused lobby remains joinable"), RushlineRooms::IsStarting(ELobbyStatus::Paused));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPeerRoomStateTest, "DedicatedServers.PeerRooms.ConnectionLifecycle",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPeerRoomStateTest::RunTest(const FString& Parameters)
{
    ULocalPlayer* Player = NewObject<ULocalPlayer>(GEngine);
    auto* Local = NewObject<UDSLocalPlayerSubsystem>(Player);
    Local->bJoiningPeer = true;
    Local->PeerStatus = TEXT("Joining room...");
    Local->PeerConnected();
    TestFalse(TEXT("Successful connection releases pending join"), Local->bJoiningPeer);
    TestTrue(TEXT("Successful connection enables leaving"), Local->bPeerRoomActive);
    TestTrue(TEXT("Success clears old error"), Local->PeerStatus.IsEmpty());
    Local->PeerRoomCode = TEXT("old room"); Local->PeerHostTicket = TEXT("old ticket");
    Local->PeerStatus = TEXT("Host closed the connection.");
    Local->ResetPeerRoom();
    TestTrue(TEXT("Disconnect expires the host ticket and code"), Local->PeerHostTicket.IsEmpty() && Local->PeerRoomCode.IsEmpty());
    TestFalse(TEXT("Disconnect permits another host/join"), Local->bJoiningPeer || Local->bPeerRoomActive);
    TestFalse(TEXT("Disconnect reason remains visible on dashboard"), Local->PeerStatus.IsEmpty());
    Local->PeerConnected();
    TestFalse(TEXT("Late connected callback cannot restore cancelled attempt"), Local->bPeerRoomActive);
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPeerRoomMenuTest, "DedicatedServers.PeerRooms.MenuActions",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPeerRoomMenuTest::RunTest(const FString& Parameters)
{
    UClass* PageClass = LoadClass<UGamePage>(nullptr, TEXT("/Game/DedicatedServers/Portal/Design/WBP_MenuGamePage.WBP_MenuGamePage_C"));
    if (!TestNotNull(TEXT("Saved Play page loads"), PageClass)) return false;
    UGamePage* Page = NewObject<UGamePage>(GetTransientPackage(), PageClass);
    Page->Initialize();
    const TSharedRef<SWidget> Slate = Page->TakeWidget();
    TArray<FString> Labels;
    int32 Inputs = 0;
    TFunction<void(const TSharedRef<SWidget>&)> Visit = [&](const TSharedRef<SWidget>& Widget)
    {
        if (Widget->GetType() == TEXT("STextBlock")) Labels.Add(StaticCastSharedRef<STextBlock>(Widget)->GetText().ToString());
        if (Widget->GetType() == TEXT("SEditableTextBox")) ++Inputs;
        FChildren* Children = Widget->GetChildren();
        for (int32 Index = 0; Children && Index < Children->Num(); ++Index) Visit(Children->GetChildAt(Index));
    };
    Visit(Slate);
    TestTrue(TEXT("Original large Play is presented"), Labels.Contains(TEXT("PLAY")));
    TestNotNull(TEXT("Separate editable room menu"), Page->RoomMenu.Get());
    TestTrue(TEXT("Host Match is presented"), Labels.Contains(TEXT("HOST MATCH")));
    TestTrue(TEXT("Join Match is presented"), Labels.Contains(TEXT("JOIN MATCH")));
    TestTrue(TEXT("Pending connection has a cancel action"), Labels.Contains(TEXT("CANCEL")));
    TestEqual(TEXT("One editable room-code field"), Inputs, 1);
    TestFalse(TEXT("GameLift Join Game is absent from visible hierarchy"), Labels.Contains(TEXT("Join Game")));
    Page->ReleaseSlateResources(true);
    return true;
}
#endif

#include "Player/DSLocalPlayerSubsystem.h"
#include "Misc/Base64.h"
#include "Player/RushlineRoomCode.h"
#if PLATFORM_WINDOWS && !UE_SERVER
#include "Algo/AllOf.h"
#include "Player/DSLocalPlayerSubsystem.h"
#include "Engine/Engine.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformApplicationMisc.h"
#include "Kismet/GameplayStatics.h"
#include "GenericPlatform/GenericPlatformHttp.h"

namespace
{
FString PeerTravel(const TArray<FString>& Args, UWorld* World, bool Host, bool bConsoleInvitation = false, bool bRegisteredRoom = false)
{
#if !WITH_SERVER_CODE
    if (Host) return TEXT("This build can join rooms only. Use the Rushline game build to host.");
#endif
    APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
    if (!PC || !PC->IsLocalController() || !PC->GetLocalPlayer()) return TEXT("Player unavailable.");
    if (World->GetNetMode() != NM_Standalone)
    {
        return TEXT("Return to the dashboard before starting another connection.");
    }
    FGuid Ticket;
    if (Host ? !Args.IsEmpty() : (Args.Num() != 2 || Args[0].Len() != 32 ||
        !Algo::AllOf(FStringView(Args[0]), [](TCHAR C){ return FChar::IsHexDigit(C); }) ||
        !FGuid::ParseExact(Args[1], EGuidFormats::Digits, Ticket)))
    {
        return TEXT("Invalid room code.");
    }
    FString LocalId;
    auto* Player = PC->GetLocalPlayer()->GetSubsystem<UDSLocalPlayerSubsystem>();
    if (!bRegisteredRoom && Player && (Player->bJoiningPeer || Player->bPeerRoomActive))
        return TEXT("A room connection is already active. Cancel or leave it first.");
    if (!Player || !Player->PreparePeerTravel(LocalId))
    {
        return TEXT("EOS is connecting. Try again after sign-in.");
    }
    auto* Definition = GEngine->NetDriverDefinitions.FindByPredicate([](const FNetDriverDefinition& D)
    {
        return D.DefName == NAME_GameNetDriver;
    });
    if (!Definition) return TEXT("Network driver unavailable.");
    const FString AccountName = Player->GetAccountUsername();
    if (AccountName.IsEmpty()) return TEXT("Your Rushline account name is unavailable. Sign in again.");
    const FString NameOption = TEXT("?RushlineUsername=") + FGenericPlatformHttp::UrlEncode(AccountName);
    Definition->DriverClassName = TEXT("/Script/SocketSubsystemEOS.NetDriverEOSBase");
    if (Host)
    {
        if (!bRegisteredRoom) Player->PeerHostTicket = FGuid::NewGuid().ToString(EGuidFormats::Digits).ToLower();
        if (!bRegisteredRoom) Player->PeerRoomCode = RushlineRooms::Encode(LocalId, Player->PeerHostTicket);
        if (Player->PeerRoomCode.IsEmpty()) return TEXT("EOS player identity is unavailable. Sign in again.");
        Player->bJoiningPeer = false;
        Player->bPeerRoomActive = true;
        if (bConsoleInvitation) FPlatformApplicationMisc::ClipboardCopy(*FString::Printf(TEXT("Rushline.Join %s %s"), *LocalId, *Player->PeerHostTicket));
        UGameplayStatics::OpenLevel(World, TEXT("/Game/ThirdPerson/Maps/Lobby"), true,
            TEXT("listen") + NameOption);
    }
    else
    {
        if (!bRegisteredRoom) Player->PeerRoomCode.Reset();
        Player->PeerHostTicket.Reset();
        Player->bJoiningPeer = true;
        PC->ClientTravel(FString::Printf(TEXT("EOS:%s:GameNetDriver:%d?RushlineTicket=%s?RushlineVersion=%s"),
            *Args[0], FURL().Port % 256, *Args[1], RushlineRooms::BuildVersion) + NameOption, TRAVEL_Absolute);
    }
    return Host ? TEXT("Opening lobby…") : TEXT("Joining room…");
}
#if !UE_BUILD_SHIPPING
FAutoConsoleCommandWithWorldAndArgs HostCommand(TEXT("Rushline.Host"), TEXT("Host an EOS lobby and copy the join command."),
    FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World){ PeerTravel(Args, World, true, true); }));
FAutoConsoleCommandWithWorldAndArgs JoinCommand(TEXT("Rushline.Join"), TEXT("Join a host using the copied invitation."),
    FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World){ PeerTravel(Args, World, false); }));
#endif
}
#endif

FString UDSLocalPlayerSubsystem::CompletePeerRoomTravel(const FString& HostId, const FString& Ticket, bool bHost)
{
#if PLATFORM_WINDOWS && !UE_SERVER
    return PeerTravel(bHost ? TArray<FString>() : TArray<FString>{HostId, Ticket}, GetWorld(), bHost, false, true);
#else
    return TEXT("Unavailable on this platform.");
#endif
}

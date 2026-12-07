#include "Misc/AutomationTest.h"
#include "Character/ShooterCharacter.h"
#include "Components/TextBlock.h"
#include "Editor.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/PlayerController.h"
#include "Misc/CommandLine.h"
#include "Player/MatchPlayerState.h"
#include "Settings/LevelEditorPlaySettings.h"
#include "UI/Nameplates/PlayerNameplateComponent.h"
#include "UI/Nameplates/PlayerNameplateWidget.h"

namespace PlayerNameplatePIE
{
    APlayerController* GetLocalViewer(UWorld* World)
    {
        UGameInstance* GameInstance = World->GetGameInstance();
        ULocalPlayer* LocalPlayer = GameInstance ? GameInstance->GetFirstGamePlayer() : nullptr;
        return LocalPlayer ? LocalPlayer->GetPlayerController(World) : nullptr;
    }

    class FNetworkFlow : public IAutomationLatentCommand
    {
    public:
        FNetworkFlow(FAutomationTestBase* InTest, bool bInListenServer)
            : Test(InTest), bListenServer(bInListenServer), Started(FPlatformTime::Seconds()) {}

        bool Update() override
        {
            if (FPlatformTime::Seconds() - Started > 60.0)
            {
                Test->AddError(FString::Printf(TEXT("Nameplate network PIE timed out at stage %d (%s)."), Stage, *LastWait));
                GEditor->RequestEndPlayMap();
                return true;
            }
            UWorld* Server = nullptr;
            TArray<UWorld*> ViewerWorlds;
            for (const FWorldContext& Context : GEngine->GetWorldContexts())
            {
                if (Context.WorldType != EWorldType::PIE || !Context.World()) continue;
                const ENetMode Mode = Context.World()->GetNetMode();
                if (Mode == (bListenServer ? NM_ListenServer : NM_DedicatedServer)) Server = Context.World();
                if (Mode == NM_Client || (bListenServer && Mode == NM_ListenServer)) ViewerWorlds.Add(Context.World());
            }
            LastWait = bListenServer ? TEXT("waiting for a listen host and one client world")
                : TEXT("waiting for a dedicated server and two client worlds");
            if (!Server || ViewerWorlds.Num() != 2) return false;
            TArray<AShooterCharacter*> ServerPawns;
            for (TActorIterator<AShooterCharacter> It(Server); It; ++It)
            {
                if (It->GetPlayerState<AMatchPlayerState>() && It->GetController()) ServerPawns.Add(*It);
            }
            LastWait = TEXT("waiting for both authoritative player pawns");
            if (ServerPawns.Num() != 2) return false;
            ServerPawns.Sort([](const AShooterCharacter& A, const AShooterCharacter& B)
            {
                return A.GetPlayerState()->GetPlayerId() < B.GetPlayerState()->GetPlayerId();
            });

            if (Stage == 0)
            {
                for (int32 Index = 0; Index < ServerPawns.Num(); ++Index)
                {
                    ServerPawns[Index]->GetPlayerState()->SetPlayerName(Index == 0 ? TEXT("Alpha_07") : TEXT("Bravo_12"));
                }
                PositionPlayers(ServerPawns, 1000.f);
                Stage = 1;
            }
            for (UWorld* ViewerWorld : ViewerWorlds)
            {
                APlayerController* PC = GetLocalViewer(ViewerWorld);
                LastWait = TEXT("waiting for both local viewers to possess their pawns");
                if (!PC || !PC->IsLocalController() || !PC->GetPawn() || !PC->PlayerState) return false;
                const bool bFirst = PC->PlayerState->GetPlayerId() == ServerPawns[0]->GetPlayerState()->GetPlayerId();
                PC->SetControlRotation(FRotator(0.f, bFirst ? 0.f : 180.f, 0.f));
            }

            bool bAllNamesAgree = true;
            bool bAllCorrectVisibility = true;
            bool bAllCorrectOwners = true;
            LastWait.Reset();
            for (UWorld* ViewerWorld : ViewerWorlds)
            {
                APlayerController* Viewer = GetLocalViewer(ViewerWorld);
                bool bNamesAgree = true;
                bool bCorrectVisibility = true;
                bool bCorrectOwners = true;
                int32 Seen = 0;
                for (TActorIterator<AShooterCharacter> It(ViewerWorld); It; ++It)
                {
                    const APlayerState* State = It->GetPlayerState();
                    UPlayerNameplateComponent* Component = It->FindComponentByClass<UPlayerNameplateComponent>();
                    UPlayerNameplateWidget* Widget = Component ? Cast<UPlayerNameplateWidget>(Component->GetUserWidgetObject()) : nullptr;
                    UTextBlock* Text = Widget ? Cast<UTextBlock>(Widget->GetWidgetFromName(TEXT("TextBlock_PlayerName"))) : nullptr;
                    if (!State || !Component || !Text) { bNamesAgree = false; continue; }
                    ++Seen;
                    const bool bFirst = State->GetPlayerId() == ServerPawns[0]->GetPlayerState()->GetPlayerId();
                    const FString Expected = bFirst ? TEXT("Alpha_07") : (Stage >= 2 ? TEXT("Bravo_Renamed") : TEXT("Bravo_12"));
                    bNamesAgree &= State->GetPlayerName() == Expected && Text->GetText().ToString() == Expected;
                    const bool bExpectVisible = *It != Viewer->GetPawn() && Stage != 3;
                    bCorrectVisibility &= Component->IsVisible() == bExpectVisible;
                    bCorrectOwners &= Component->GetOwnerPlayer() == Viewer->GetLocalPlayer();
                    if (bExpectVisible) bCorrectOwners &= Widget->GetOwningLocalPlayer() == Viewer->GetLocalPlayer();
                }
                bNamesAgree &= Seen == 2;
                bAllNamesAgree &= bNamesAgree;
                bAllCorrectVisibility &= bCorrectVisibility;
                bAllCorrectOwners &= bCorrectOwners;
                LastWait += FString::Printf(TEXT("%s: identity=%d, visibility=%d, viewport owner=%d; "),
                    ViewerWorld->GetNetMode() == NM_ListenServer ? TEXT("Listen host") : TEXT("Client"),
                    bNamesAgree, bCorrectVisibility, bCorrectOwners);
            }
            if (!bAllNamesAgree || !bAllCorrectVisibility || !bAllCorrectOwners) return false;

            if (Server->GetNetMode() == NM_DedicatedServer)
            {
                for (AShooterCharacter* Pawn : ServerPawns)
                {
                    UPlayerNameplateComponent* Component = Pawn->FindComponentByClass<UPlayerNameplateComponent>();
                    Test->TestNull(TEXT("Dedicated-server world never creates nameplate widgets"), Component->GetUserWidgetObject());
                    Test->TestFalse(TEXT("Dedicated-server world does no nameplate ticking"), Component->IsComponentTickEnabled());
                }
            }
            if (Stage == 1)
            {
                Test->AddInfo(bListenServer
                    ? TEXT("Listen host and client both show the other player's name, hide their own, and use their own viewport.")
                    : TEXT("Two real clients show the other player's replicated name, hide their own, and use their own viewport."));
                ServerPawns[1]->GetPlayerState()->SetPlayerName(TEXT("Bravo_Renamed"));
                Stage = 2;
            }
            else if (Stage == 2)
            {
                Test->AddInfo(TEXT("A server-side rename reached both viewers' nameplate widgets."));
                PositionPlayers(ServerPawns, 3500.f);
                Stage = 3;
            }
            else if (Stage == 3)
            {
                Test->AddInfo(TEXT("Both viewers hid the remote name after separation exceeded twenty metres."));
                PositionPlayers(ServerPawns, 1000.f);
                Stage = 4;
            }
            else if (Stage == 4)
            {
                AController* Controller = ServerPawns[1]->GetController();
                Controller->UnPossess();
                ServerPawns[1]->Destroy();
                Server->GetAuthGameMode()->RestartPlayer(Controller);
                if (AShooterCharacter* Replacement = Cast<AShooterCharacter>(Controller->GetPawn()))
                {
                    Replacement->GetCharacterMovement()->DisableMovement();
                    Replacement->SetActorLocation(FVector(3000.f, 1750.f, 10000.f));
                    Replacement->ForceNetUpdate();
                }
                Stage = 5;
            }
            else if (Stage == 5)
            {
                Test->AddInfo(TEXT("A server respawn restored the same username and viewport owner for both viewers; no old-pawn label remained."));
                GEditor->RequestEndPlayMap();
                return true;
            }
            return false;
        }

    private:
        static void PositionPlayers(const TArray<AShooterCharacter*>& Pawns, float Separation)
        {
            for (int32 Index = 0; Index < Pawns.Num(); ++Index)
            {
                Pawns[Index]->GetCharacterMovement()->DisableMovement();
                // An isolated area above the map gives a deterministic, unobstructed sightline without editing the map.
                Pawns[Index]->SetActorLocation(FVector(2000.f + Index * Separation, 1750.f, 10000.f));
                Pawns[Index]->ForceNetUpdate();
            }
        }

        FAutomationTestBase* Test;
        bool bListenServer;
        double Started;
        int32 Stage = 0;
        FString LastWait;
    };

    bool RunNetworkTest(FAutomationTestBase* Test, bool bListenServer)
    {
        if (!FParse::Param(FCommandLine::Get(), TEXT("NameplateNetworkPIE")))
        {
            Test->AddInfo(TEXT("Live network verification is opt-in with -NameplateNetworkPIE."));
            return true;
        }
        FRequestPlaySessionParams Params;
        Params.EditorPlaySettings = DuplicateObject<ULevelEditorPlaySettings>(GetMutableDefault<ULevelEditorPlaySettings>(), GetTransientPackage());
        Params.EditorPlaySettings->SetPlayNetMode(bListenServer ? EPlayNetMode::PIE_ListenServer : EPlayNetMode::PIE_Client);
        Params.EditorPlaySettings->SetPlayNumberOfClients(2);
        Params.EditorPlaySettings->SetRunUnderOneProcess(true);
        Params.EditorPlaySettings->bLaunchSeparateServer = false;
        Params.EditorPlaySettings->NewWindowWidth = 1280;
        Params.EditorPlaySettings->NewWindowHeight = 720;
        Params.GlobalMapOverride = TEXT("/Game/ThirdPerson/Maps/ThirdPersonMap");
        Params.bAllowOnlineSubsystem = false;
        GEditor->RequestPlaySession(Params);
        ADD_LATENT_AUTOMATION_COMMAND(FNetworkFlow(Test, bListenServer));
        return true;
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlayerNameplateNetworkTest, "FPSTemplate.Nameplates.NetworkPIE",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPlayerNameplateNetworkTest::RunTest(const FString& Parameters)
{
    return PlayerNameplatePIE::RunNetworkTest(this, false);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlayerNameplateListenServerTest, "FPSTemplate.Nameplates.ListenServerPIE",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPlayerNameplateListenServerTest::RunTest(const FString& Parameters)
{
    return PlayerNameplatePIE::RunNetworkTest(this, true);
}

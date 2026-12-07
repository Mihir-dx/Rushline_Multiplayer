#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"
#include "Character/PlayerColorComponent.h"
#include "Character/ShooterCharacter.h"
#include "Character/ShooterHealthComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Editor.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerStart.h"
#include "Game/DS_GameState.h"
#include "Game/ShooterGameModeBase.h"
#include "Lobby/LobbyState.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "ImageUtils.h"
#include "UnrealClient.h"
#include "Player/DSPlayerController.h"
#include "Player/MatchPlayerState.h"
#include "Settings/LevelEditorPlaySettings.h"
#include "UObject/UnrealType.h"

namespace PlayerColorPIE
{
    struct FTestSettings
    {
        TWeakObjectPtr<AShooterGameModeBase> Defaults;
        TMap<FName, float> Durations;
        FDelegateHandle WorldHandle;

        ~FTestSettings()
        {
            FWorldDelegates::OnPostWorldInitialization.Remove(WorldHandle);
            if (Defaults.IsValid())
                for (const auto& Setting : Durations)
                    if (auto* Property = FindFProperty<FStructProperty>(Defaults->GetClass(), Setting.Key))
                        Property->ContainerPtrToValuePtr<FCountdownTimerHandle>(Defaults.Get())->CountdownTime = Setting.Value;
        }
    };

    class FFlow : public IAutomationLatentCommand
    {
    public:
        FFlow(FAutomationTestBase* InTest, bool bInListen, int32 InCount, TSharedRef<FTestSettings> InSettings)
            : Test(InTest), bListen(bInListen), Count(InCount), Started(FPlatformTime::Seconds()), Settings(InSettings) {}

        bool Update() override
        {
            if (FPlatformTime::Seconds() - Started > 180.)
            {
                Test->AddError(FString::Printf(TEXT("Player color network timeout stage %d: %s"), Stage, *Waiting));
                GEditor->RequestEndPlayMap();
                return true;
            }
            UWorld* Server = nullptr;
            TArray<UWorld*> Viewers;
            for (const FWorldContext& C : GEngine->GetWorldContexts())
            {
                UWorld* World = C.World();
                if (!World || C.WorldType != EWorldType::PIE) continue;
                if (World->GetNetMode() == (bListen ? NM_ListenServer : NM_DedicatedServer)) Server = World;
                if (World->GetNetMode() == NM_Client || (bListen && World->GetNetMode() == NM_ListenServer)) Viewers.Add(World);
            }
            Waiting = TEXT("all viewer worlds");
            if (!Server || Viewers.Num() != Count) return false;

            if (Stage == 0 || Stage == 4)
            {
                Waiting = TEXT("ready lobby and existing leader start action");
                ADS_GameState* GS = Server->GetGameState<ADS_GameState>();
                if (!GS || !GS->LobbyState) return false;
                const FLobbyControlState& Control = GS->LobbyState->GetControlState();
                if (!Control.bIsLobby || Control.PlayerCount != Count || !Control.CanStart() || !Control.Leader) return false;
                auto* Leader = Cast<ADSPlayerController>(Control.Leader->GetPlayerController());
                if (!Leader) return false;
                Leader->Server_RequestLobbyStart(Control.Revision);
                ++Stage;
                return false;
            }
            Waiting = TEXT("match readiness and pawn replication");
            auto* Mode = Server->GetAuthGameMode<AShooterGameModeBase>();
            if (!Mode || Mode->MatchStatus != EMatchStatus::Match) return false;
            TArray<AShooterCharacter*> Pawns;
            for (TActorIterator<AShooterCharacter> It(Server); It; ++It)
                if (It->GetController() && It->GetPlayerState<AMatchPlayerState>()) Pawns.Add(*It);
            if (Pawns.Num() != Count) return false;
            Pawns.Sort([](const AShooterCharacter& A, const AShooterCharacter& B) { return A.GetPlayerState()->GetPlayerId() < B.GetPlayerState()->GetPlayerId(); });
            TMap<int32, uint8> Slots;
            TSet<uint8> Unique;
            for (AShooterCharacter* P : Pawns)
            {
                auto* PS = P->GetPlayerState<AMatchPlayerState>();
                Slots.Add(PS->GetPlayerId(), PS->GetPlayerColorSlot());
                Unique.Add(PS->GetPlayerColorSlot());
                if (!PlayerColors::IsValidSlot(PS->GetPlayerColorSlot())) return false;
                if (!bListen && P->FindComponentByClass<UPlayerColorComponent>()->GetManagedMaterialCount() != 0)
                { Test->AddError(TEXT("Dedicated server allocated color MIDs")); GEditor->RequestEndPlayMap(); return true; }
            }
            if (Unique.Num() != Count) { Waiting = TEXT("unique server color slots"); return false; }
            for (UWorld* World : Viewers)
            {
                const ULocalPlayer* LP = World->GetGameInstance()->GetFirstGamePlayer();
                APlayerController* PC = LP ? LP->GetPlayerController(World) : nullptr;
                if (!PC || !PC->GetPawn()) return false;
                int32 Seen = 0;
                for (TActorIterator<AShooterCharacter> It(World); It; ++It)
                {
                    auto* PS = It->GetPlayerState<AMatchPlayerState>();
                    if (!PS || !Slots.Contains(PS->GetPlayerId())) continue;
                    auto* Component = It->FindComponentByClass<UPlayerColorComponent>();
                    const uint8 Slot = Slots[PS->GetPlayerId()];
                    if (!Component || Component->GetAppliedSlot() != Slot || PS->GetPlayerColorSlot() != Slot) return false;
                    FLinearColor Expected;
                    Component->Palette.TryGet(Slot, Expected);
                    for (auto* Mesh : {It->GetMesh(), It->GetSpecifcPawnMesh_Implementation(true)})
                        for (int32 I = 0; I < 2; ++I)
                        {
                            FLinearColor Surface, Death;
                            if (!Mesh->GetMaterial(I)->GetVectorParameterValue(FMaterialParameterInfo(TEXT("PlayerSurfaceColor")), Surface)
                                || !Surface.Equals(Expected)) return false;
                            Mesh->GetMaterial(I)->GetVectorParameterValue(FMaterialParameterInfo(TEXT("TeamColor")), Death);
                            if (!Death.Equals(FPlayerColorPalette().Orange))
                            { Test->AddError(TEXT("Death edge inherited a player's color")); GEditor->RequestEndPlayMap(); return true; }
                        }
                    ++Seen;
                }
                if (Seen != Count) return false;
            }
            if (Stage == 1)
            {
                if (FParse::Param(FCommandLine::Get(), TEXT("PlayerColorCapture")))
                {
                    int32 View = 0;
                    for (UWorld* World : Viewers)
                    {
                        ULocalPlayer* LP = World->GetGameInstance()->GetFirstGamePlayer();
                        FViewport* Viewport = LP && LP->ViewportClient ? LP->ViewportClient->Viewport : nullptr;
                        TArray<FColor> Pixels;
                        if (Viewport && Viewport->ReadPixels(Pixels))
                        {
                            const FIntPoint Size = Viewport->GetSizeXY();
                            TArray64<uint8> PNG;
                            FImageUtils::PNGCompressImageArray(Size.X, Size.Y, Pixels, PNG);
                            FFileHelper::SaveArrayToFile(PNG, *(FPaths::ProjectSavedDir() / TEXT("PlayerColors-20261016")
                                / FString::Printf(TEXT("Arms-%s-%d.png"), bListen ? TEXT("Listen") : TEXT("Dedicated"), View)));
                        }
                        ++View;
                    }
                }
                Test->AddInfo(FString::Printf(TEXT("%d viewers agree on every replicated body/arm color after normal lobby-start travel; death color unchanged."), Count));
                FirstSlots = Slots;
                for (AShooterCharacter* P : Pawns) OldStates.Add(P->GetPlayerState<AMatchPlayerState>());
                Stage = 2;
            }
            if (Stage == 2)
            {
                for (const auto& Pair : FirstSlots)
                    if (Slots.FindRef(Pair.Key) != Pair.Value) { Test->AddError(TEXT("Respawn changed a color slot")); GEditor->RequestEndPlayMap(); return true; }
                if (DeadPawn.IsValid() && !DeadPawn->IsActorBeingDestroyed()) { Waiting = TEXT("real death montage and respawn timer"); return false; }
                if (FPlatformTime::Seconds() < SettleUntil) return false;
                if (Respawns < 3)
                {
                    AShooterCharacter* Victim = Pawns.Last();
                    DeadPawn = Victim;
                    if (FParse::Param(FCommandLine::Get(), TEXT("NullRHI")))
                        Mode->RequestRespawn(Victim, Victim->GetController());
                    else
                        Victim->FindComponentByClass<UShooterHealthComponent>()->ChangeHealthByAmount(-1000.f, Pawns[0]);
                    SettleUntil = FPlatformTime::Seconds() + 2.;
                    ++Respawns;
                    return false;
                }
                Test->AddInfo(FParse::Param(FCommandLine::Get(), TEXT("NullRHI"))
                    ? TEXT("Three RequestRespawn cycles preserve colors on all viewers; Niagara death playback requires the separate rendered test.")
                    : TEXT("Three real death/respawn cycles preserve colors and original death-edge parameters on all viewers."));
                // Wait for the real shortened test round to expire and use its normal result/return path.
                Stage = 4;
                return false;
            }
            if (Stage == 5)
            {
                for (const auto& Old : OldStates) Test->TestFalse(TEXT("Old match PlayerState is gone after the round trip"), Old.IsValid());
                Test->AddInfo(TEXT("Normal timed match-to-results-to-lobby flow and leader start create a fresh valid palette in the next match; no stale reservations."));
                GEditor->RequestEndPlayMap();
                return true;
            }
            return false;
        }
    private:
        FAutomationTestBase* Test;
        bool bListen;
        int32 Count;
        double Started;
        TSharedRef<FTestSettings> Settings;
        int32 Stage = 0;
        int32 Respawns = 0;
        double SettleUntil = 0.;
        FString Waiting;
        TWeakObjectPtr<AShooterCharacter> DeadPawn;
        TArray<TWeakObjectPtr<AMatchPlayerState>> OldStates;
        TMap<int32, uint8> FirstSlots;
    };

    bool Run(FAutomationTestBase* Test, bool bListen, int32 Count)
    {
        if (!FParse::Param(FCommandLine::Get(), TEXT("PlayerColorNetworkPIE")))
        { Test->AddInfo(TEXT("Live color network checks require -PlayerColorNetworkPIE.")); return true; }
        // Test-only duration override; never save the Blueprint/package.
        UClass* ModeClass = LoadClass<AShooterGameModeBase>(nullptr, TEXT("/Game/Blueprints/Game/BP_ShooterGameModeBase.BP_ShooterGameModeBase_C"));
        auto* Defaults = ModeClass ? ModeClass->GetDefaultObject<AShooterGameModeBase>() : nullptr;
        if (!Defaults) return false;
        const TSharedRef<FTestSettings> Settings = MakeShared<FTestSettings>();
        Settings->Defaults = Defaults;
        for (const auto& Setting : {TPair<FName, float>(TEXT("MatchTimer"), 32.f), TPair<FName, float>(TEXT("PostMatchTimer"), 4.f)})
        {
            auto* Property = FindFProperty<FStructProperty>(ModeClass, Setting.Key);
            if (!Property) return false;
            auto* Timer = Property->ContainerPtrToValuePtr<FCountdownTimerHandle>(Defaults);
            Settings->Durations.Add(Setting.Key, Timer->CountdownTime);
            Timer->CountdownTime = Setting.Value;
        }
        // The authored map has five starts. Extra transient test starts let six clients spawn simultaneously.
        // They are created only in this opt-in test process, never saved to the map.
        if (Count == 6)
            Settings->WorldHandle = FWorldDelegates::OnPostWorldInitialization.AddLambda([](UWorld* World, const UWorld::InitializationValues)
            {
                if (World && World->WorldType == EWorldType::PIE && World->GetNetMode() != NM_Client
                    && World->GetMapName().Contains(TEXT("ThirdPersonMap")))
                {
                    for (int32 I = 0; I < 6; ++I)
                    {
                        FActorSpawnParameters Spawn;
                        Spawn.ObjectFlags |= RF_Transient;
                        World->SpawnActor<APlayerStart>(FVector(1600.f + I * 140.f, 1750.f, 1075.f), FRotator::ZeroRotator, Spawn);
                    }
                }
            });
        FRequestPlaySessionParams Params;
        Params.EditorPlaySettings = DuplicateObject<ULevelEditorPlaySettings>(GetMutableDefault<ULevelEditorPlaySettings>(), GetTransientPackage());
        Params.EditorPlaySettings->SetPlayNetMode(bListen ? EPlayNetMode::PIE_ListenServer : EPlayNetMode::PIE_Client);
        Params.EditorPlaySettings->SetPlayNumberOfClients(Count);
        Params.EditorPlaySettings->SetRunUnderOneProcess(true);
        Params.EditorPlaySettings->bLaunchSeparateServer = false;
        Params.EditorPlaySettings->NewWindowWidth = 960;
        Params.EditorPlaySettings->NewWindowHeight = 540;
        Params.GlobalMapOverride = TEXT("/Game/ThirdPerson/Maps/Lobby");
        Params.bAllowOnlineSubsystem = false;
        GEditor->RequestPlaySession(Params);
        ADD_LATENT_AUTOMATION_COMMAND(FFlow(Test, bListen, Count, Settings));
        ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(1.f));
        return true;
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlayerColorSixClients, "FPSTemplate.PlayerColors.SixClientPIE",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPlayerColorSixClients::RunTest(const FString& Parameters) { return PlayerColorPIE::Run(this, false, 6); }

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlayerColorListen, "FPSTemplate.PlayerColors.ListenPIE",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPlayerColorListen::RunTest(const FString& Parameters) { return PlayerColorPIE::Run(this, true, 2); }

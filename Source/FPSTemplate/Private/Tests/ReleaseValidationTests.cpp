#if WITH_DEV_AUTOMATION_TESTS && RUSHLINE_WITH_UPSCALING
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformMemory.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerInput.h"
#include "GameFramework/PlayerState.h"
#include "Components/SkeletalMeshComponent.h"
#include "UnrealClient.h"
#include "RHI.h"
#include "DynamicRHI.h"
#include "RenderTimer.h"
#include "Game/DS_GameState.h"
#include "Game/DS_LobbyGameMode.h"
#include "Game/DS_MatchGameMode.h"
#include "Game/MatchGameState.h"
#include "Lobby/LobbyState.h"
#include "Player/ShooterPlayerController.h"
#include "Character/ShooterCharacter.h"
#include "Character/ShooterHealthComponent.h"
#include "Combat/CombatComponent.h"
#include "Weapon/Weapon.h"
#include "Settings/RushlineUserSettings.h"
#include "UI/Settings/RushlineSettingsLauncher.h"

namespace ReleaseValidation
{
    // Explicitly opted-in local Development diagnostic. No production networking
    // rules or persisted assets are changed. Five peers run without an RHI.
    class FFlow : public IAutomationLatentCommand
    {
    public:
        explicit FFlow(FAutomationTestBase* InTest) : Test(InTest), Started(FPlatformTime::Seconds())
        {
            FParse::Value(FCommandLine::Get(), TEXT("ReleaseSlot="), Slot);
            FParse::Value(FCommandLine::Get(), TEXT("ReleaseRoot="), Root);
            bQuick = FParse::Param(FCommandLine::Get(), TEXT("ReleaseQuick"));
            Warmup = bQuick ? 3. : 15.;
            Duration = bQuick ? 5. : 45.;
        }

        bool Update() override
        {
            const double Now = FPlatformTime::Seconds();
            if (Now - Started > 1000.) return Fail(TEXT("Six-player release validation timed out"));
            UWorld* World = nullptr;
            for (const FWorldContext& C : GEngine->GetWorldContexts())
                if (C.World() && C.WorldType == EWorldType::Game) { World = C.World(); break; }
            if (!World) return false;
            auto* PC = Cast<ADSPlayerController>(World->GetFirstPlayerController());
            auto* Settings = URushlineUserSettings::GetRushlineUserSettings();
            if (!PC || !Settings) return false;
            if (Stage == 0)
            {
                if (GIsEditor || Slot < 0 || Slot > 5 || !Root.Contains(TEXT("SettingsVerification/Phase6")) ||
                    !Settings->GetSettingsFilePath().Contains(TEXT("SettingsVerification")))
                    return Fail(TEXT("Requires local game, ReleaseSlot 0-5, Phase6 evidence root and isolated preferences"));
                if (Slot > 0 && World->URL.Host != TEXT("127.0.0.1"))
                    return Fail(TEXT("Validation clients must connect to loopback"));
                Original = Settings->GetAppliedPreferences();
                auto P = Original;
                P.Video.GameplayFPS = Slot == 1 ? 0.f : 30.f;
                P.Video.BackgroundFPS = Slot == 1 ? 0.f : 30.f;
                P.Video.MenuFPS = 60.f;
                P.Video.bVSync = false;
                P.Video.bMotionBlur = false;
                P.BaseFOV = 90.f;
                Settings->SetPendingPreferences(P);
                if (!Settings->ApplyPendingPreferences()) return Fail(TEXT("Could not save isolated benchmark preferences"));
                Mark(TEXT("Ready"));
                Stage = 1;
                At = Now;
                return false;
            }
            auto* Match = World->GetAuthGameMode<ADS_MatchGameMode>();
            if (Match)
            {
                // Synthetic local players must never submit account statistics.
                Match->GameStatsManager = nullptr;
                Match->MatchTimer.CountdownTime = 900.f;
                Match->PostMatchTimer.CountdownTime = 4.f;
            }
            if (Stage == 1)
            {
                auto* State = World->GetGameState<ADS_GameState>();
                if (!State || !State->LobbyState) return false;
                const auto Control = State->LobbyState->GetControlState();
                if (Control.PlayerCount != 6 || !AllMarked(TEXT("Ready"))) return false;
                Test->TestEqual(TEXT("Initial lobby has all six real connections"), State->PlayerArray.Num(), 6);
                if (Slot == 1 && PC->SettingsLauncher)
                {
                    PC->SettingsLauncher->OpenSettings();
                    Test->TestTrue(TEXT("Lobby Settings opens"), PC->SettingsLauncher->IsEditing());
                    bLobbySettings = true;
                }
                Mark(TEXT("Lobby"));
                Stage = 2;
                At = Now;
            }
            if (Stage == 2)
            {
                if (Slot == 0 && !bStartRequested && AllMarked(TEXT("Lobby")))
                    if (auto* State = World->GetGameState<ADS_GameState>(); State && State->LobbyState)
                    {
                        PC->Server_RequestLobbyStart(State->LobbyState->GetControlState().Revision);
                        bStartRequested = true;
                    }
                auto* Controller = Cast<AShooterPlayerController>(PC);
                auto* Pawn = Controller ? Cast<AShooterCharacter>(Controller->GetPawn()) : nullptr;
                auto* Timing = PC->GetMatchTimingState();
                if (!Pawn || !Timing || Timing->GetSnapshot().Phase != EMatchStatus::Match || !Pawn->AreGameActionsEnabled()) return false;
                Test->TestEqual(TEXT("Match roster retains six players"), World->GetGameState()->PlayerArray.Num(), 6);
                Test->TestEqual(TEXT("Readiness captured all six players"), Timing->GetSnapshot().ExpectedPlayers, 6);
                if (Slot == 1)
                {
                    Test->TestTrue(TEXT("Lobby Settings was exercised before travel"), bLobbySettings);
                    Test->TestNull(TEXT("Travel removes lobby Settings"), PC->SettingsLauncher.Get());
                    Test->TestEqual(TEXT("Measured viewport is 1920x1080"), GEngine->GameViewport->Viewport->GetSizeXY(), FIntPoint(1920,1080));
                    Test->AddInfo(FString::Printf(TEXT("Hardware: %s; RHI=%s"), *GRHIAdapterName, GDynamicRHI->GetName()));
                    CSV = TEXT("profile,elapsed_s,frame_ms,game_ms,render_ms,rhi_ms,gpu_ms,process_mb,pawn_count\n");
                    CSV.Reserve(8 * 1024 * 1024);
                }
                BaseRotation = Controller->GetControlRotation();
                MatchAt = Now;
                LastFrame = Now;
                Stage = 3;
                return false;
            }
            auto* Controller = Cast<AShooterPlayerController>(PC);
            auto* Pawn = Controller ? Cast<AShooterCharacter>(Controller->GetPawn()) : nullptr;
            auto* Combat = UCombatComponent::FindCombatComponent(Pawn);
            if (Stage == 3)
            {
                if (Slot == 0)
                    for (auto It = PendingRespawns.CreateIterator(); It; ++It)
                        if (It.Key().IsValid() && It.Key()->GetPawn() && It.Key()->GetPawn() != It.Value().Get())
                        { ++Respawns; It.RemoveCurrent(); }
                if (Slot == 0 && Match && Now >= NextElimination)
                {
                    NextElimination = Now + 15.;
                    TArray<APawn*> Targets;
                    for (TActorIterator<AShooterCharacter> It(World); It; ++It)
                    {
                        if (auto* PeerCombat = UCombatComponent::FindCombatComponent(*It))
                            for (AWeapon* Item : PeerCombat->Inventory)
                                if (Item) PeerCombat->AddAmmo(Item->WeaponType, 50);
                        // Rotate scripted deaths across remote clients, including
                        // the measured client. These are changing combat views.
                        if (It->GetController() && It->GetController() != Controller && It->GetPlayerState()) Targets.Add(*It);
                    }
                    if (!Targets.IsEmpty())
                    {
                        APawn* Target = Targets[Eliminations % Targets.Num()];
                        if (auto* Health = UShooterHealthComponent::FindHealthComponent(Target))
                        {
                            Health->EndSpawnProtection();
                            Health->ChangeHealthByAmount(-Health->GetMaxHealth() * 2.f, Pawn);
                            PendingRespawns.Add(Target->GetPlayerState(), Target);
                            ++Eliminations;
                        }
                    }
                }
                DriveCombat(Controller, Pawn, Combat, Now);
                if (Slot == 1 && Now - MatchAt > 10.)
                {
                    if (Profile == INDEX_NONE || Now - ProfileAt >= Warmup + Duration)
                    {
                        if (++Profile >= Profiles.Num())
                        {
                            if (!FFileHelper::SaveStringToFile(CSV, *(Root / TEXT("Frames.csv")))) return Fail(TEXT("Could not save frame samples"));
                            Test->TestTrue(TEXT("Multiple shots executed through local input"), Shots > 5);
                            Test->TestTrue(TEXT("Both weapon types exercised"), WeaponClasses.Num() >= 2);
                            if (Controller && !Controller->bQuitMenuOpen) Controller->Input_Quit();
                            if (Controller && Controller->SettingsLauncher)
                            {
                                Controller->SettingsLauncher->OpenSettings();
                                bResultsSettings = Controller->SettingsLauncher->IsEditing();
                            }
                            Mark(TEXT("BenchmarkDone"));
                            Stage = 4;
                            return false;
                        }
                        const auto& Config = Profiles[Profile];
                        auto P = Settings->GetAppliedPreferences();
                        P.Video.SetPreset(Config.Preset);
                        P.Video.Upscaling.Method = Config.Method;
                        P.Video.Upscaling.FSRQuality = Config.Quality;
                        P.Video.Upscaling.DLSSQuality = Config.Quality;
                        P.Video.Upscaling.TSRPercentage = 75.f;
                        Settings->SetPendingPreferences(P);
                        Test->TestTrue(TEXT("Benchmark profile saves"), Settings->ApplyPendingPreferences());
                        Test->TestEqual(TEXT("Profile provider applies"), Settings->GetEffectiveUpscaling().Method, Config.Method);
                        Test->AddInfo(FString::Printf(TEXT("Profile %s, actual render scale %.3f"), Config.Name, Settings->GetEffectiveUpscaling().Percentage));
                        ProfileAt = Now;
                        bCaptured = false;
                        LastFrame = Now;
                    }
                    // Capture during warm-up so screenshot readback/PNG writing
                    // does not contaminate the measured frame-time samples.
                    if (!bQuick && !bCaptured && Now - ProfileAt >= FMath::Min(5., Warmup * .5))
                    {
                        FScreenshotRequest::RequestScreenshot(Root / FString::Printf(TEXT("%s.png"), Profiles[Profile].Name), false, false);
                        bCaptured = true;
                    }
                    if (Now - ProfileAt >= Warmup)
                    {
                        if (Now >= NextMemory)
                        {
                            MemoryMB = double(FPlatformMemory::GetStats().UsedPhysical) / (1024. * 1024.);
                            NextMemory = Now + 1.;
                        }
                        int32 PawnCount = 0;
                        for (TActorIterator<AShooterCharacter> It(World); It; ++It) ++PawnCount;
                        CSV += FString::Printf(TEXT("%s,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.2f,%d\n"), Profiles[Profile].Name,
                            Now - ProfileAt - Warmup, (Now - LastFrame)*1000., FPlatformTime::ToMilliseconds(GGameThreadTime),
                            FPlatformTime::ToMilliseconds(GRenderThreadTime), FPlatformTime::ToMilliseconds(GRHIThreadTime),
                            FPlatformTime::ToMilliseconds(GGPUFrameTime), MemoryMB, PawnCount);
                    }
                    LastFrame = Now;
                }
                if (Slot != 1 && IsMarked(TEXT("BenchmarkDone"), 1)) Stage = 4;
                return false;
            }
            if (Stage == 4)
            {
                if (Slot == 0 && Match && Match->MatchStatus == EMatchStatus::Match)
                {
                    Test->TestTrue(TEXT("Authority exercised eliminations"), Eliminations > 0);
                    Test->TestTrue(TEXT("Eliminated players actually respawned"), Respawns > 0);
                    Match->OnCountdownTimerFinished(ECountdownTimerType::Match);
                }
                auto* State = World->GetGameState<AMatchGameState>();
                if (!State || !State->GetPostMatchResults().bFinalized) return false;
                Test->TestEqual(TEXT("Results contain all six players"), State->GetPostMatchResults().Players.Num(), 6);
                if (Slot == 1)
                {
                    Test->TestTrue(TEXT("Settings was open when match ended"), bResultsSettings);
                    Test->TestNull(TEXT("Results remove Settings"), PC->SettingsLauncher.Get());
                    Test->TestTrue(TEXT("Final scorecard owns input"), Controller && Controller->bFinalScorecard);
                    FScreenshotRequest::RequestScreenshot(Root / TEXT("Results.png"), true, false);
                }
                Stage = 5;
                return false;
            }
            if (Stage == 5)
            {
                auto* State = World->GetGameState<ADS_GameState>();
                // The lobby control snapshot can arrive before the individual
                // PlayerState actors. Wait for both replicated views to converge.
                if (!State || !State->LobbyState || State->LobbyState->GetControlState().PlayerCount != 6 ||
                    State->PlayerArray.Num() != 6) return false;
                Test->TestEqual(TEXT("Return to lobby restores six players"), State->PlayerArray.Num(), 6);
                Test->TestEqual(TEXT("FOV survives round trip"), Settings->GetAppliedPreferences().BaseFOV, 90.f);
                Mark(TEXT("Returned"));
                At = Now;
                Stage = 6;
            }
            if (Stage == 6 && AllMarked(TEXT("Returned")) && Now - At > 3.)
            {
                Test->TestTrue(TEXT("This player fired during the workload"), Shots > 5);
                Test->TestTrue(TEXT("This player used both weapon types"), WeaponClasses.Num() >= 2);
                Test->AddInfo(FString::Printf(TEXT("Slot %d completed local six-player flow; observed shots=%d weaponClasses=%d"), Slot, Shots, WeaponClasses.Num()));
                return true;
            }
            return false;
        }
    private:
        struct FProfile { const TCHAR* Name; int32 Preset, Method, Quality; };
        TArray<FProfile> Profiles = {
            {TEXT("Epic-FSR-Quality"),3,2,0}, {TEXT("High-FSR-Quality"),2,2,0},
            {TEXT("High-FSR-Balanced"),2,2,1}, {TEXT("High-DLSS-Quality"),2,3,0},
            {TEXT("High-Native"),2,0,0}, {TEXT("High-TSR75"),2,1,0}
        };
        void DriveCombat(AShooterPlayerController* C, AShooterCharacter* P, UCombatComponent* Combat, double Now)
        {
            if (!C || !P || !Combat || !Combat->CurrentWeapon || !P->AreGameActionsEnabled()) return;
            if (Slot != 1)
            {
                // With no renderer, visibility-based animation ticking otherwise
                // stops equip/reload notifies. These peers stand in for real clients.
                TArray<USkeletalMeshComponent*> Meshes;
                P->GetComponents(Meshes);
                for (auto* Mesh : Meshes)
                    Mesh->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
            }
            // Each peer represents a foreground client on a separate PC. Windows
            // focus is shared here, so activate only this opt-in synthetic driver.
            if (!C->bApplicationActive) C->OnApplicationActivationChanged(true);
            if (Slot != 1)
                P->AddMovementInput(C->GetControlRotation().Vector(), FMath::Sin(float(Now - MatchAt) * .6f + Slot) > 0.f ? .5f : -.5f);
            AWeapon* Weapon = Combat->CurrentWeapon;
            WeaponClasses.Add(Weapon->GetClass()->GetPathName());
            if (LastWeapon == Weapon && Weapon->Ammo < LastAmmo) Shots += LastAmmo - Weapon->Ammo;
            LastWeapon = Weapon; LastAmmo = Weapon->Ammo;
            if (Now >= NextShot)
            {
                bFiring = !bFiring;
                if (Slot == 1)
                    C->InputKey(FInputKeyParams(EKeys::LeftMouseButton, bFiring ? IE_Pressed : IE_Released, bFiring ? 1. : 0.));
                else if (bFiring && Weapon->GetWeaponState() == EWeaponState::Idle && Weapon->Ammo > 0)
                {
                    // NullRHI has no viewport to deproject. Supply a camera ray
                    // to the real shot RPC; the rendered player keeps normal input.
                    FVector Start; FRotator View;
                    C->GetPlayerViewPoint(Start, View);
                    const FVector End = Start + View.Vector() * Combat->TraceLength;
                    FHitResult Hit;
                    FCollisionQueryParams Params;
                    Params.AddIgnoredActor(P);
                    if (!P->GetWorld()->LineTraceSingleByObjectType(Hit, Start, End,
                        FCollisionObjectQueryParams(ECC_WorldStatic), Params))
                    { Hit.ImpactPoint = End; Hit.ImpactNormal = -View.Vector(); }
                    Weapon->Local_Fire(Hit.ImpactPoint, Hit.ImpactNormal, SurfaceType_Default, true);
                    Combat->Server_FireWeapon(Start, Hit, false, false);
                }
                NextShot = Now + .2;
            }
            if (Weapon->Ammo == 0 && Now >= NextReload)
            {
                Combat->Initiate_ReloadWeapon();
                NextReload = Now + 3.;
            }
            if (Now >= NextCycle)
            {
                Combat->Initiate_CycleWeapon();
                NextCycle = Now + 12.;
            }
            // Slow camera sweep, with no synthetic CPU/GPU performance multiplier.
            FRotator Rotation = BaseRotation;
            Rotation.Yaw += FMath::Sin(float(Now - (Slot == 1 && Profile >= 0 ? ProfileAt : MatchAt)) * .15f) * 55.f;
            C->SetControlRotation(Rotation);
        }
        FString Marker(const TCHAR* Kind, int32 Index) const { return Root / FString::Printf(TEXT("%s-%d.txt"), Kind, Index); }
        void Mark(const TCHAR* Kind) { FFileHelper::SaveStringToFile(TEXT("ready"), *Marker(Kind, Slot)); }
        bool IsMarked(const TCHAR* Kind, int32 Index) const { return IFileManager::Get().FileExists(*Marker(Kind, Index)); }
        bool AllMarked(const TCHAR* Kind) const { for (int32 I=0; I<6; ++I) if (!IsMarked(Kind,I)) return false; return true; }
        bool Fail(const TCHAR* Message) { Test->AddError(Message); return true; }
        FAutomationTestBase* Test;
        FRushlinePreferences Original;
        FString Root, CSV;
        TSet<FString> WeaponClasses;
        TMap<TWeakObjectPtr<APlayerState>, TWeakObjectPtr<APawn>> PendingRespawns;
        TWeakObjectPtr<AWeapon> LastWeapon;
        FRotator BaseRotation;
        int32 Slot = -1, Stage = 0, Profile = INDEX_NONE, LastAmmo = 0, Shots = 0, Eliminations = 0, Respawns = 0;
        double Started, At=0, MatchAt=0, ProfileAt=0, LastFrame=0, NextShot=0, NextReload=0, NextCycle=0;
        double NextElimination=0, NextMemory=0, MemoryMB=0, Warmup=15., Duration=45.;
        bool bQuick=false, bStartRequested=false, bLobbySettings=false, bResultsSettings=false, bFiring=false, bCaptured=false;
    };
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FReleaseSixPlayerTest, "Rushline.Release.SixPlayer",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FReleaseSixPlayerTest::RunTest(const FString& Parameters)
{
    if (!FParse::Param(FCommandLine::Get(), TEXT("ReleaseValidation")))
    { AddInfo(TEXT("Opt-in local packaged diagnostic; requires -ReleaseValidation and isolated Phase6 profiles.")); return true; }
    ADD_LATENT_AUTOMATION_COMMAND(ReleaseValidation::FFlow(this));
    return true;
}
#endif

#include "Misc/AutomationTest.h"
#include "AudioModulationStatics.h"
#include "Camera/CameraComponent.h"
#include "Character/ShooterCharacter.h"
#include "Character/ShooterHealthComponent.h"
#include "Combat/CombatComponent.h"
#include "Editor.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "Game/ShooterGameModeBase.h"
#include "GameFramework/PlayerInput.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "ImageUtils.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/Paths.h"
#include "Player/ShooterPlayerController.h"
#include "RHI.h"
#include "Settings/LevelEditorPlaySettings.h"
#include "SoundControlBus.h"
#include "SoundControlBusMix.h"
#include "Tests/AutomationCommon.h"
#include "UnrealClient.h"
#include "UObject/UnrealType.h"
#include "UObject/StrongObjectPtr.h"
#include "Weapon/Weapon.h"
#include "UI/Settings/RushlineSettingsLauncher.h"
#include "InputMappingContext.h"
#include "Input/RushlineMouseSettingsModifier.h"
#include "Settings/RushlineBindings.h"
#include "Settings/RushlineAudioSubsystem.h"
#include "EnhancedPlayerInput.h"
#include "UI/Settings/RushlineSettingsScreen.h"

namespace SettingsRuntime
{
    class FFlow : public IAutomationLatentCommand
    {
    public:
        explicit FFlow(FAutomationTestBase* InTest) : Test(InTest), Started(FPlatformTime::Seconds())
        {
            Directory = FPaths::ProjectSavedDir() / TEXT("SettingsVerification") / GDynamicRHI->GetName();
            IFileManager::Get().MakeDirectory(*Directory, true);
            Report = TEXT("Two-player listen-server PIE, 1920x1080 requested for each viewport.\n");
            Report += TEXT("Editor diagnostic, two rendered clients share one process. Timing measures this editor workload.\n");
            // Applied control modes and saves belong to this test, never to the user's config.
            OriginalSettings.Reset(GEngine->GameUserSettings);
            OriginalConfig = GGameUserSettingsIni;
            TestConfig = FPaths::ConvertRelativePathToFull(Directory / (FGuid::NewGuid().ToString() + TEXT(".ini")));
            FFileHelper::SaveStringToFile(TEXT("[/Script/DedicatedServers.RushlineUserSettings]\nVersion=5\n"), *TestConfig);
            GConfig->LoadFile(TestConfig);
            GGameUserSettingsIni = TestConfig;
            auto* Settings = NewObject<URushlineUserSettings>();
            GEngine->GameUserSettings = Settings;
            Settings->LoadSettings();
        }

        ~FFlow() override
        {
            GEngine->GameUserSettings = OriginalSettings.Get();
            GGameUserSettingsIni = OriginalConfig;
            GConfig->UnloadFile(TestConfig);
            IFileManager::Get().Delete(*TestConfig);
        }

        bool Update() override
        {
            const double Now = FPlatformTime::Seconds();
            if (Now - Started > 180.)
            {
                Test->AddError(FString::Printf(TEXT("Settings verification timed out at stage %d"), Stage));
                return Finish();
            }
            AShooterPlayerController* Controller = nullptr;
            for (const FWorldContext& Context : GEngine->GetWorldContexts())
            {
                UWorld* World = Context.World();
                if (!World || Context.WorldType != EWorldType::PIE || World->GetNetMode() != NM_ListenServer) continue;
                ULocalPlayer* LocalPlayer = World->GetGameInstance()->GetFirstGamePlayer();
                Controller = LocalPlayer ? Cast<AShooterPlayerController>(LocalPlayer->GetPlayerController(World)) : nullptr;
            }
            AShooterCharacter* Pawn = Controller ? Cast<AShooterCharacter>(Controller->GetPawn()) : nullptr;
            UCombatComponent* Combat = UCombatComponent::FindCombatComponent(Pawn);
            if (Controller && Now >= NextDiagnostic)
            {
                NextDiagnostic = Now + 10.;
                Test->AddInfo(FString::Printf(TEXT("Stage %d: local=%d input=%d alive=%d active=%d menu=%d final=%d travel=%d actions=%d weapon=%d"),
                    Stage, Controller->IsLocalController(), Controller->InputEnabled(), Controller->bPawnAlive,
                    Controller->bApplicationActive, Controller->bQuitMenuOpen, Controller->bFinalScorecard,
                    Controller->bScorecardTravelling, Pawn && Pawn->AreGameActionsEnabled(), Combat && Combat->CurrentWeapon));
            }
            if (!Pawn || !Combat || !Combat->CurrentWeapon || (Stage < 10 && !Controller->CanUseWeaponInput())) return false;
            UCameraComponent* Camera = Pawn->FindComponentByClass<UCameraComponent>();
            if (!Camera)
            {
                Test->AddError(TEXT("Possessed pawn has no camera"));
                return Finish();
            }
            CurrentWorldTime = Now;
            const double Elapsed = CurrentWorldTime - StageStarted;
            AShooterPlayerController* Remote = FindRemoteController();
            auto* RemotePawn = Remote ? Cast<AShooterCharacter>(Remote->GetPawn()) : nullptr;
            auto* RemoteCombat = UCombatComponent::FindCombatComponent(RemotePawn);
            auto* Mode = Controller->GetWorld()->GetAuthGameMode<AShooterGameModeBase>();
            switch (Stage)
            {
            case 0:
                Test->TestTrue(TEXT("Match audio preferences activate automatically"),
                    Controller->GetWorld()->GetSubsystem<URushlineAudioSubsystem>() && Controller->GetWorld()->GetSubsystem<URushlineAudioSubsystem>()->IsMixActive());
                // Leave enough match time for control-mode and cleanup checks after the baseline.
                Mode->StopCountdownTimer(Mode->MatchTimer);
                Mode->MatchTimer.CountdownTime = 180.f;
                Mode->StartCountdownTimer(Mode->MatchTimer);
                {
                    const FFloatProperty* Property = FindFProperty<FFloatProperty>(Pawn->GetClass(), TEXT("DefaultFieldOfView"));
                    if (!Test->TestNotNull(TEXT("Base FOV property"), Property)) return Finish();
                    BaseFOV = Property->GetPropertyValue_InContainer(Pawn);
                }
                Report += FString::Printf(TEXT("RHI=%s GPU=%s\nBaseFOV=%.3f CameraFOV=%.3f Weapon=%s AimFOV=%.3f\n"),
                    GDynamicRHI->GetName(), *GRHIAdapterName, BaseFOV, Camera->FieldOfView,
                    *Combat->CurrentWeapon->GetClass()->GetPathName(), Combat->CurrentWeapon->AimFieldOfView);
                Test->TestTrue(TEXT("Controller owns a private input context"), Controller->bOwnsInputContext);
                Test->TestEqual(TEXT("Every keyboard/mouse catalog binding is installed"), Controller->EditableBindingIds.Num(), RushlineBindings::Catalog().Num());
                {
                int32 MouseModifiers = 0;
                for (const auto& Mapping : Controller->ShooterIMC->GetMappings())
                {
                    for (const auto& Modifier : Mapping.Modifiers)
                    {
                        if (!Cast<URushlineMouseSettingsModifier>(Modifier.Get())) continue;
                        ++MouseModifiers;
                        Test->TestTrue(TEXT("Settings modifier only affects mouse look"), Mapping.Action == Controller->LookAction && !Mapping.Key.IsGamepadKey());
                    }
                }
                Test->TestEqual(TEXT("Exactly one mouse modifier installed"), MouseModifiers, 1);
                }
                InitialRotation = Controller->GetControlRotation();
                FirstWeaponClass = Combat->CurrentWeapon->GetClass()->GetPathName();
                Report += TEXT("Pawn location=") + Pawn->GetActorLocation().ToString() + TEXT(" rotation=") + InitialRotation.ToString() + TEXT("\n");
                for (const TCHAR* Name : {TEXT("r.DynamicGlobalIlluminationMethod"), TEXT("r.ReflectionMethod"),
                    TEXT("r.Shadow.Virtual.Enable"), TEXT("r.AntiAliasingMethod"), TEXT("r.ScreenPercentage"),
                    TEXT("r.SecondaryScreenPercentage.GameViewport"), TEXT("r.VSync"), TEXT("t.MaxFPS"),
                    TEXT("r.DefaultFeature.MotionBlur"), TEXT("r.MotionBlurQuality"), TEXT("r.DefaultFeature.AutoExposure"),
                    TEXT("sg.ViewDistanceQuality"), TEXT("sg.AntiAliasingQuality"), TEXT("sg.ShadowQuality"),
                    TEXT("sg.GlobalIlluminationQuality"), TEXT("sg.ReflectionQuality"), TEXT("sg.PostProcessQuality"),
                    TEXT("sg.TextureQuality"), TEXT("sg.EffectsQuality"), TEXT("sg.FoliageQuality"), TEXT("sg.ShadingQuality"),
                    TEXT("r.FidelityFX.FSR3.Enabled"), TEXT("r.FidelityFX.FSR3.QualityMode"), TEXT("r.FidelityFX.FSR3.UseRHI"),
                    TEXT("r.FidelityFX.FSR3.UseNativeDX12"), TEXT("r.FidelityFX.FI.Enabled"), TEXT("r.FidelityFX.FI.OverrideSwapChainDX12"),
                    TEXT("r.NGX.DLSS.Enable"), TEXT("r.NIS.Enable"), TEXT("r.NIS.Upscaling"), TEXT("r.NIS.Sharpness"),
                    TEXT("r.FidelityFX.FSR3.Sharpness"), TEXT("t.Streamline.Reflex.Enable")})
                {
                    IConsoleVariable* Variable = IConsoleManager::Get().FindConsoleVariable(Name);
                    Report += FString::Printf(TEXT("%s=%s flags=0x%08x\n"), Name,
                        Variable ? *Variable->GetString() : TEXT("unregistered"), Variable ? Variable->GetFlags() : 0);
                }
                for (const TCHAR* Name : {TEXT("CBM_BaseMix"), TEXT("CBM_UserMix"), TEXT("CBM_InGameMenuMix"), TEXT("CBM_LoadingScreenMix")})
                {
                    const FString Path = FString(TEXT("/Game/Audio/Modulation/ControlBusMixes/")) + Name;
                    auto* Mix = LoadObject<USoundControlBusMix>(nullptr, *Path);
                    Test->TestNotNull(*Path, Mix);
                    Report += FString::Printf(TEXT("%s active=%d\n"), Name,
                        Mix && UAudioModulationStatics::IsControlBusMixActive(Pawn, Mix));
                }
                for (const TCHAR* Name : {TEXT("r.FidelityFX.FI.Enabled"), TEXT("r.FidelityFX.FI.OverrideSwapChainDX12")})
                {
                    IConsoleVariable* Variable = IConsoleManager::Get().FindConsoleVariable(Name);
                    if (Test->TestNotNull(Name, Variable)) Test->TestEqual(Name, Variable->GetInt(), 0);
                }
                for (const TCHAR* Name : {TEXT("CB_Main"), TEXT("CB_Music"), TEXT("CB_SFX"), TEXT("CB_UI"), TEXT("CB_Weapons"), TEXT("CB_Foley")})
                {
                    const FString Path = FString(TEXT("/Game/Audio/Modulation/ControlBuses/")) + Name;
                    auto* Bus = LoadObject<USoundControlBus>(nullptr, *Path);
                    if (Test->TestNotNull(*Path, Bus))
                        Report += FString::Printf(TEXT("%s value=%.6f\n"), Name, UAudioModulationStatics::GetModulatorValue(Pawn, Bus));
                }
                Next();
                break;
            case 1:
                if (Elapsed < 10.) break;
                Capture(Controller, TEXT("Hip"));
                Controller->SetControlRotation(FRotator::ZeroRotator);
                Controller->InputKey(FInputKeyParams(EKeys::MouseX, 10., 1.f / 60.f, 1));
                Controller->InputKey(FInputKeyParams(EKeys::MouseY, 10., 1.f / 60.f, 1));
                Next();
                break;
            case 2:
                if (Elapsed < .2) break;
                Report += FString::Printf(TEXT("Mouse10 hip rotation=%s\n"), *Controller->GetControlRotation().GetNormalized().ToString());
                Test->TestTrue(TEXT("Baseline mouse yaw scale"), FMath::IsNearlyEqual(Controller->GetControlRotation().Yaw, 1.75, .01));
                Test->TestTrue(TEXT("Baseline mouse pitch scale"), FMath::IsNearlyEqual(Controller->GetControlRotation().Pitch, 1.75, .01));
                Controller->SetControlRotation(InitialRotation);
                Controller->InputKey(FInputKeyParams(EKeys::RightMouseButton, IE_Pressed, 1.));
                Next();
                break;
            case 3:
                if (Elapsed < 1.) break;
                Report += FString::Printf(TEXT("Aim pressed FOV=%.3f ADSAlpha=%.3f bAiming=%d\n"),
                    Camera->FieldOfView, Pawn->GetRecoilADSAlpha(), Combat->bAiming);
                Test->TestTrue(TEXT("Mapped right mouse reaches weapon ADS FOV"),
                    FMath::IsNearlyEqual(Camera->FieldOfView, Combat->CurrentWeapon->AimFieldOfView, .1f));
                Capture(Controller, TEXT("ADS"));
                Controller->SetControlRotation(FRotator::ZeroRotator);
                Controller->InputKey(FInputKeyParams(EKeys::MouseX, 10., 1.f / 60.f, 1));
                Controller->InputKey(FInputKeyParams(EKeys::MouseY, 10., 1.f / 60.f, 1));
                Next();
                break;
            case 4:
                if (Elapsed < .2) break;
                Report += FString::Printf(TEXT("Mouse10 ADS rotation=%s\n"), *Controller->GetControlRotation().GetNormalized().ToString());
                Test->TestTrue(TEXT("ADS mouse yaw retains current scale"), FMath::IsNearlyEqual(Controller->GetControlRotation().Yaw, 1.75, .01));
                Controller->SetControlRotation(InitialRotation);
                Controller->InputKey(FInputKeyParams(EKeys::RightMouseButton, IE_Released, 0.));
                Next();
                break;
            case 5:
                if (Elapsed < 1.) break;
                Test->TestTrue(TEXT("Aim release restores base FOV"), FMath::IsNearlyEqual(Camera->FieldOfView, BaseFOV, .1f));
                Report += FString::Printf(TEXT("Aim released FOV=%.3f ADSAlpha=%.3f\n"), Camera->FieldOfView, Pawn->GetRecoilADSAlpha());
                Controller->InputKey(FInputKeyParams(EKeys::MouseWheelAxis, 1., 1.f / 60.f, 1));
                Next();
                break;
            case 6:
                if (Elapsed < 2.) break;
                Report += FString::Printf(TEXT("After wheel Weapon=%s AimFOV=%.3f\n"),
                    *Combat->CurrentWeapon->GetClass()->GetPathName(), Combat->CurrentWeapon->AimFieldOfView);
                Test->TestTrue(TEXT("Wheel changes the equipped weapon"), Combat->CurrentWeapon->GetClass()->GetPathName() != FirstWeaponClass);
                Controller->InputKey(FInputKeyParams(EKeys::RightMouseButton, IE_Pressed, 1.));
                Next();
                break;
            case 7:
                if (Elapsed < 1.) break;
                Test->TestTrue(TEXT("Second weapon ADS reaches its FOV"), FMath::IsNearlyEqual(Camera->FieldOfView, Combat->CurrentWeapon->AimFieldOfView, .1f));
                Capture(Controller, TEXT("SecondWeaponADS"));
                Controller->InputKey(FInputKeyParams(EKeys::RightMouseButton, IE_Released, 0.));
                Next();
                break;
            case 8:
                if (Elapsed < 1.) break;
                Test->TestTrue(TEXT("Second weapon aim release restores base FOV"), FMath::IsNearlyEqual(Camera->FieldOfView, BaseFOV, .1f));
                SetFOV(80.f);
                Stage = 41; StageStarted = Now;
                break;
            case 9:
                FrameTimes.Add((Now - LastSample) * 1000.);
                LastSample = Now;
                if (Now - SampleStarted < 20.) break;
                {
                    double Total = 0.;
                    for (double FrameTime : FrameTimes) Total += FrameTime;
                    FrameTimes.Sort();
                    Report += FString::Printf(TEXT("Idle editor sample frames=%d duration=%.3fs average=%.3fms p99=%.3fms\n"),
                        FrameTimes.Num(), Total / 1000., Total / FrameTimes.Num(), FrameTimes[FMath::Min(FrameTimes.Num() - 1, FMath::FloorToInt(FrameTimes.Num() * .99))]);
                }
                Capture(Controller, TEXT("Baseline"));
                Controller->Input_Quit();
                Next();
                break;
            case 10:
                if (Elapsed < 1.) break;
                if (!Test->TestNotNull(TEXT("Escape menu Settings entry"), Controller->SettingsLauncher.Get())) return Finish();
                Test->TestFalse(TEXT("Menu blocks weapon input"), Controller->CanUseWeaponInput());
                Test->TestFalse(TEXT("Online match continues with menu open"), Controller->IsPaused());
                Controller->SettingsLauncher->OpenSettings();
                Next();
                break;
            case 11:
                if (Elapsed < 1.) break;
                {
                    auto* Launcher = Controller->SettingsLauncher.Get();
                    Test->TestTrue(TEXT("Settings opened"), Launcher->IsEditing());
                    Test->TestTrue(TEXT("Settings owns keyboard focus"), Launcher->Screen->HasUserFocus(Controller) || Launcher->Screen->HasUserFocusedDescendants(Controller));
                    Capture(Controller, TEXT("SettingsOpen"));
                    auto* Settings = URushlineUserSettings::GetRushlineUserSettings();
                    OriginalPending = Settings->GetPendingPreferences();
                    bRestorePending = true;
                    auto Edited = Settings->GetAppliedPreferences();
                    Edited.MasterVolume = Edited.MasterVolume == .25f ? .5f : .25f;
                    Settings->SetPendingPreferences(Edited);
                    Launcher->CloseSettings();
                    Test->TestTrue(TEXT("Dirty Back stays open"), Launcher->IsEditing());
                    Test->TestTrue(TEXT("Dirty Back prompts"), bool(Launcher->Screen->PendingLeave));
                    Launcher->Screen->FinishLeave(false);
                    Test->TestFalse(TEXT("Discard returns to Escape menu"), Launcher->IsEditing());
                    Controller->Input_Quit();
                }
                Next();
                break;
            case 12:
                if (Elapsed < 1.) break;
                Test->TestTrue(TEXT("Closing menu restores weapon input"), Controller->CanUseWeaponInput());
                Test->TestNull(TEXT("Closing menu removes Settings entry"), Controller->SettingsLauncher.Get());
                {
                    auto* Settings = URushlineUserSettings::GetRushlineUserSettings();
                    auto Preferences = Settings->GetAppliedPreferences();
                    for (const auto& Pair : TMap<FName, FKey>{{TEXT("Aim"), EKeys::V}, {TEXT("Crouch"), EKeys::C},
                        {TEXT("Scorecard"), EKeys::B}, {TEXT("Jump"), EKeys::F}, {TEXT("Menu"), EKeys::M}, {TEXT("MoveForward"), EKeys::Up}})
                        RushlineBindings::Assign(Preferences.KeyBindings, Pair.Key, Pair.Value, false);
                    Settings->SetPendingPreferences(Preferences);
                    Test->TestTrue(TEXT("Pending bindings do not alter live context"), Controller->AppliedBindingOverrides.IsEmpty());
                    if (!Test->TestTrue(TEXT("Apply saves new bindings"), Settings->ApplyPendingPreferences())) return Finish();
                }
                Next();
                break;
            case 13:
                if (Elapsed < .3) break;
                for (FKey OldKey : {EKeys::RightMouseButton, EKeys::LeftShift, EKeys::Tab, EKeys::SpaceBar}) Key(Controller, OldKey, true);
                Next();
                break;
            case 14:
                if (Elapsed < .3) break;
                Test->TestFalse(TEXT("Old aim key no longer aims"), Combat->bAiming);
                Test->TestFalse(TEXT("Old crouch key no longer crouches"), Pawn->bIsCrouched);
                Test->TestFalse(TEXT("Old Tab no longer holds scoreboard"), Controller->bScorecardHeld);
                Test->TestFalse(TEXT("Old jump key no longer jumps"), Pawn->GetCharacterMovement()->IsFalling());
                for (FKey OldKey : {EKeys::RightMouseButton, EKeys::LeftShift, EKeys::Tab, EKeys::SpaceBar}) Key(Controller, OldKey, false);
                for (FKey NewKey : {EKeys::V, EKeys::C, EKeys::B, EKeys::Up}) Key(Controller, NewKey, true);
                Next();
                break;
            case 15:
                if (Elapsed < .3) break;
                Test->TestTrue(TEXT("New aim key works"), Combat->bAiming);
                Test->TestTrue(TEXT("New crouch key works"), Pawn->bIsCrouched);
                Test->TestTrue(TEXT("Rebound scoreboard remains open without Tab"), Controller->bScorecardHeld);
                Test->TestTrue(TEXT("Rebound forward retains swizzle modifier"), CastChecked<UEnhancedPlayerInput>(Controller->PlayerInput)->GetActionValue(Controller->MoveAction).Get<FVector2D>().Y > .9f);
                for (FKey NewKey : {EKeys::V, EKeys::C, EKeys::B, EKeys::Up}) Key(Controller, NewKey, false);
                Next();
                break;
            case 16:
                if (Elapsed < .3) break;
                Test->TestFalse(TEXT("Rebound aim releases"), Combat->bAiming);
                Test->TestFalse(TEXT("Rebound scoreboard releases"), Controller->bScorecardHeld);
                Key(Controller, EKeys::C, true);
                Next();
                break;
            case 17:
                if (Elapsed < .3) break;
                Key(Controller, EKeys::C, false);
                Key(Controller, EKeys::F, true);
                Next();
                break;
            case 18:
                if (Elapsed < .2) break;
                Test->TestTrue(TEXT("Rebound jump leaves ground"), Pawn->GetCharacterMovement()->IsFalling());
                Key(Controller, EKeys::F, false);
                Key(Remote, EKeys::V, true);
                Next();
                break;
            case 19:
                if (Elapsed < .5) break;
                Test->TestTrue(TEXT("Other local player also receives applied bindings"), RemoteCombat->bAiming);
                Key(Remote, EKeys::V, false);
                Key(Controller, EKeys::M, true);
                Next();
                break;
            case 20:
                if (Elapsed < .3) break;
                Test->TestTrue(TEXT("Rebound menu key opens menu"), Controller->bQuitMenuOpen);
                Key(Controller, EKeys::M, false);
                Controller->SettingsLauncher->OpenSettings();
                Controller->SettingsLauncher->Screen->BeginBindingCapture(TEXT("Jump"));
                Controller->SettingsLauncher->Screen->NativeOnPreviewKeyDown(FGeometry(), FKeyEvent(EKeys::Escape, FModifierKeysState(), 0, false, 0, 0));
                Test->TestTrue(TEXT("Escape cancels capture without closing Settings"), Controller->SettingsLauncher->IsEditing());
                Test->TestFalse(TEXT("Escape ends key capture"), Controller->SettingsLauncher->Screen->bCapturingBinding);
                {
                    auto* Settings = URushlineUserSettings::GetRushlineUserSettings();
                    Controller->SettingsLauncher->Screen->ShowCategory(0);
                    Controller->SettingsLauncher->Screen->RestoreCategoryDefaults();
                    Settings->DiscardPendingPreferences();
                    Test->TestEqual(TEXT("Discard reset retains active rebound aim"), RushlineBindings::GetKey(Controller->AppliedBindingOverrides, TEXT("Aim")), EKeys::V);
                    Controller->SettingsLauncher->Screen->RestoreCategoryDefaults();
                    if (!Test->TestTrue(TEXT("Defaults restore saved bindings"), Settings->ApplyPendingPreferences())) return Finish();
                }
                Controller->SettingsLauncher->CloseSettings();
                Controller->Input_Quit();
                Next();
                break;
            case 21:
                if (Elapsed < .3) break;
                Test->TestTrue(TEXT("Defaults restore private context"), Controller->AppliedBindingOverrides.IsEmpty());
                Key(Controller, EKeys::B, true);
                Next();
                break;
            case 22:
                if (Elapsed < .3) break;
                Test->TestFalse(TEXT("Previous custom scoreboard key is removed"), Controller->bScorecardHeld);
                Key(Controller, EKeys::B, false);
                Key(Controller, EKeys::Tab, true);
                Next();
                break;
            case 23:
                if (Elapsed < .3) break;
                Test->TestTrue(TEXT("Default Tab works again"), Controller->bScorecardHeld);
                Key(Controller, EKeys::Tab, false);
                Next();
                break;
            case 24:
                if (Elapsed < .3) break;
                Report += TEXT("Rebinding verified: pending isolation, Apply, old/new gameplay keys, movement modifiers, scoreboard hold/release, remote input, menu capture cancellation, Discard and defaults.\n");
                if (!SetModes(true, false)) return Finish();
                Key(Controller, EKeys::RightMouseButton, true);
                Key(Controller, EKeys::LeftShift, true);
                Next();
                break;
            case 25:
                if (Elapsed < 1.) break;
                Test->TestTrue(TEXT("Host toggle aim starts"), Combat->bAiming);
                Test->TestTrue(TEXT("Host hold crouch lowers capsule"), Pawn->bIsCrouched);
                Key(Controller, EKeys::RightMouseButton, false);
                Key(Controller, EKeys::LeftShift, false);
                Next();
                break;
            case 26:
                if (Elapsed < 1.) break;
                Test->TestTrue(TEXT("Host toggle aim persists after key-up"), Combat->bAiming);
                Test->TestTrue(TEXT("Host toggle ADS retains weapon FOV"), FMath::IsNearlyEqual(Camera->FieldOfView, Combat->CurrentWeapon->AimFieldOfView, .1f));
                Test->TestFalse(TEXT("Host hold crouch stands on key-up"), Pawn->bIsCrouched);
                Key(Controller, EKeys::RightMouseButton, true);
                Next();
                break;
            case 27:
                if (Elapsed < 1.) break;
                Test->TestFalse(TEXT("Second host toggle exits aim"), Combat->bAiming);
                Test->TestTrue(TEXT("Second host toggle restores base FOV"), FMath::IsNearlyEqual(Camera->FieldOfView, BaseFOV, .1f));
                Key(Controller, EKeys::RightMouseButton, false);
                Next();
                break;
            case 28:
                if (Elapsed < .2) break;
                Key(Controller, EKeys::RightMouseButton, true);
                Key(Controller, EKeys::LeftShift, true);
                Next();
                break;
            case 29:
                if (Elapsed < 1.) break;
                Test->TestTrue(TEXT("Aim active before menu"), Combat->bAiming);
                Test->TestTrue(TEXT("Crouch held before menu"), Pawn->bIsCrouched);
                Controller->Input_Quit();
                Test->TestFalse(TEXT("Menu clears toggle aim"), Combat->bAiming);
                Test->TestFalse(TEXT("Menu clears held crouch request"), Pawn->GetCharacterMovement()->bWantsToCrouch);
                Key(Controller, EKeys::RightMouseButton, false);
                Key(Controller, EKeys::LeftShift, false);
                Next();
                break;
            case 30:
                if (Elapsed < 1.) break;
                Controller->Input_Quit();
                if (!Test->TestNotNull(TEXT("Remote local controller"), Remote) || !Test->TestNotNull(TEXT("Remote combat"), RemoteCombat)) return Finish();
                Key(Remote, EKeys::RightMouseButton, true);
                Key(Remote, EKeys::LeftShift, true);
                Next();
                break;
            case 31:
                if (Elapsed < 1.) break;
                if (!RemoteCombat) return Finish();
                Test->TestTrue(TEXT("Remote toggle aim starts"), RemoteCombat->bAiming);
                Test->TestTrue(TEXT("Remote hold crouch lowers capsule"), RemotePawn->bIsCrouched);
                CheckRemoteAuthority(Controller, true, true);
                Key(Remote, EKeys::RightMouseButton, false);
                Key(Remote, EKeys::LeftShift, false);
                Next();
                break;
            case 32:
                if (Elapsed < 1.) break;
                Test->TestTrue(TEXT("Remote toggle survives key-up"), RemoteCombat->bAiming);
                Test->TestFalse(TEXT("Remote hold crouch releases"), RemotePawn->bIsCrouched);
                Remote->OnApplicationActivationChanged(false);
                Test->TestFalse(TEXT("Focus loss clears remote toggle aim"), RemoteCombat->bAiming);
                Remote->OnApplicationActivationChanged(true);
                if (!SetModes(false, true)) return Finish();
                Key(Remote, EKeys::RightMouseButton, true);
                Key(Remote, EKeys::LeftShift, true);
                Next();
                break;
            case 33:
                if (Elapsed < 1.) break;
                Test->TestTrue(TEXT("Remote hold aim starts"), RemoteCombat->bAiming);
                Test->TestTrue(TEXT("Remote toggle crouch starts"), RemotePawn->bIsCrouched);
                Key(Remote, EKeys::RightMouseButton, false);
                Key(Remote, EKeys::LeftShift, false);
                Next();
                break;
            case 34:
                if (Elapsed < 1.) break;
                Test->TestFalse(TEXT("Remote hold aim releases"), RemoteCombat->bAiming);
                Test->TestTrue(TEXT("Remote toggle crouch persists on key-up"), RemotePawn->bIsCrouched);
                CheckRemoteAuthority(Controller, false, true);
                Key(Remote, EKeys::LeftShift, true);
                Key(Remote, EKeys::RightMouseButton, true);
                Next();
                break;
            case 35:
                if (Elapsed < 1.) break;
                Test->TestFalse(TEXT("Second remote toggle stands up"), RemotePawn->bIsCrouched);
                Test->TestTrue(TEXT("Remote aim active before weapon cycle"), RemoteCombat->bAiming);
                Remote->InputKey(FInputKeyParams(EKeys::MouseWheelAxis, 1., 1.f / 60.f, 1));
                Key(Remote, EKeys::LeftShift, false);
                Next();
                break;
            case 36:
                if (Elapsed < 2.) break;
                Test->TestFalse(TEXT("Weapon cycle clears remote aim"), RemoteCombat->bAiming);
                Key(Remote, EKeys::RightMouseButton, false);
                if (!SetModes(true, false)) return Finish();
                Key(Controller, EKeys::RightMouseButton, true);
                Key(Controller, EKeys::LeftShift, true);
                Next();
                break;
            case 37:
                if (Elapsed < 1.) break;
                Test->TestTrue(TEXT("Aim active before death"), Combat->bAiming);
                SetFOV(110.f);
                DyingPawn = Pawn;
                UShooterHealthComponent::FindHealthComponent(Pawn)->StartDeath(FindRemoteAuthority(Controller));
                Test->TestFalse(TEXT("Death clears aim"), Combat->bAiming);
                Test->TestFalse(TEXT("Death clears held crouch"), Controller->bHoldingCrouch);
                Key(Controller, EKeys::RightMouseButton, false);
                Key(Controller, EKeys::LeftShift, false);
                Next();
                break;
            case 38:
                if (Elapsed < 1. || Pawn == DyingPawn.Get() || !Controller->CanUseWeaponInput()) break;
                Test->TestFalse(TEXT("Respawn starts without held crouch"), Controller->bHoldingCrouch);
                Test->TestFalse(TEXT("Respawn starts without aim"), Combat->bAiming);
                Test->TestTrue(TEXT("Respawn reapplies saved base FOV"), FMath::IsNearlyEqual(Camera->FieldOfView, 110.f, .1f));
                Test->TestTrue(TEXT("Other local client receives FOV preference"), RemotePawn && FMath::IsNearlyEqual(RemotePawn->FindComponentByClass<UCameraComponent>()->FieldOfView, 110.f, .1f));
                Key(Controller, EKeys::RightMouseButton, true);
                Next();
                break;
            case 39:
                if (Elapsed < 1.) break;
                Test->TestTrue(TEXT("Respawn applies saved aim mode"), Combat->bAiming);
                Key(Controller, EKeys::RightMouseButton, false);
                Controller->Input_Quit();
                Controller->SettingsLauncher->OpenSettings();
                Mode->OnCountdownTimerFinished(ECountdownTimerType::Match);
                Next();
                break;
            case 40:
                if (Elapsed < 2.) break;
                Test->TestTrue(TEXT("Final scorecard owns input"), Controller->bFinalScorecard);
                Test->TestNull(TEXT("Match results remove open Settings"), Controller->SettingsLauncher.Get());
                Test->TestFalse(TEXT("Final results disable aim"), Combat->bAiming);
                Capture(Controller, TEXT("SettingsMatchResults"));
                Controller->PreClientTravel(TEXT("/Game/ThirdPerson/Maps/ThirdPersonMap"), TRAVEL_Absolute, false);
                Test->TestNull(TEXT("Travel callback removes Settings"), Controller->SettingsLauncher.Get());
                Report += TEXT("Verified host/remote hold and toggle, replicated aim/crouch, menu and focus cleanup, weapon cycle, death/respawn, and Settings interruption by results.\n");
                return Finish();
            case 41:
                if (Elapsed < .5) break;
                Test->TestTrue(TEXT("Rifle uses minimum base FOV"), FMath::IsNearlyEqual(Camera->FieldOfView, 80.f, .1f));
                Capture(Controller, TEXT("FOV-Rifle-80"));
                Key(Controller, EKeys::RightMouseButton, true); Next(); break;
            case 42:
                if (Elapsed < .5) break;
                Test->TestTrue(TEXT("Minimum FOV preserves rifle ADS"), FMath::IsNearlyEqual(Camera->FieldOfView, Combat->CurrentWeapon->AimFieldOfView, .1f));
                SetFOV(110.f);
                Test->TestTrue(TEXT("Applying FOV during ADS preserves zoom"), FMath::IsNearlyEqual(Camera->FieldOfView, Combat->CurrentWeapon->AimFieldOfView, .1f));
                Test->TestTrue(TEXT("Applying FOV preserves recoil ADS blend"), FMath::IsNearlyEqual(Pawn->GetRecoilADSAlpha(), 1.f, .01f));
                Capture(Controller, TEXT("FOV-Rifle-ADS"));
                Key(Controller, EKeys::RightMouseButton, false); Next(); break;
            case 43:
                if (Elapsed < .5) break;
                Test->TestTrue(TEXT("Rifle releases to maximum base FOV"), FMath::IsNearlyEqual(Camera->FieldOfView, 110.f, .1f));
                Capture(Controller, TEXT("FOV-Rifle-110"));
                Controller->InputKey(FInputKeyParams(EKeys::MouseWheelAxis, 1., 1.f / 60.f, 1)); Next(); break;
            case 44:
                if (Elapsed < 2.) break;
                Test->TestEqual(TEXT("FOV checks return to pistol"), Combat->CurrentWeapon->GetClass()->GetPathName(), FirstWeaponClass);
                Capture(Controller, TEXT("FOV-Pistol-110"));
                SetFOV(80.f); Key(Controller, EKeys::RightMouseButton, true); Next(); break;
            case 45:
                if (Elapsed < .5) break;
                Test->TestTrue(TEXT("Minimum FOV preserves pistol ADS"), FMath::IsNearlyEqual(Camera->FieldOfView, Combat->CurrentWeapon->AimFieldOfView, .1f));
                Capture(Controller, TEXT("FOV-Pistol-ADS"));
                Key(Controller, EKeys::RightMouseButton, false); Next(); break;
            case 46:
                if (Elapsed < .5) break;
                Test->TestTrue(TEXT("Pistol releases to minimum base FOV"), FMath::IsNearlyEqual(Camera->FieldOfView, 80.f, .1f));
                Capture(Controller, TEXT("FOV-Pistol-80"));
                Camera->SetFieldOfView(FMath::Lerp(80.f, Combat->CurrentWeapon->AimFieldOfView, .5f));
                SetFOV(110.f);
                Test->TestTrue(TEXT("Changing base FOV preserves partial camera blend"), FMath::IsNearlyEqual(Pawn->GetRecoilADSAlpha(), .5f, .01f));
                SetFOV(90.f); Camera->SetFieldOfView(90.f);
                Report += TEXT("Verified 80/110 base FOV with pistol/rifle, ADS apply/release, and partial-blend preservation.\n");
                LastSample = Now; SampleStarted = Now; Stage = 9; StageStarted = Now; break;
            }
            return false;
        }

    private:
        void SetFOV(float Value)
        {
            auto* Settings = URushlineUserSettings::GetRushlineUserSettings();
            auto P = Settings->GetAppliedPreferences(); P.BaseFOV = Value;
            Settings->SetPendingPreferences(P);
            Test->TestTrue(TEXT("FOV preference applies"), Settings->ApplyPendingPreferences());
        }
        static void Key(AShooterPlayerController* Controller, FKey Key, bool bPressed)
        {
            Controller->InputKey(FInputKeyParams(Key, bPressed ? IE_Pressed : IE_Released, bPressed ? 1. : 0.));
        }

        bool SetModes(bool bToggleAim, bool bToggleCrouch)
        {
            auto* Settings = URushlineUserSettings::GetRushlineUserSettings();
            auto Preferences = Settings->GetAppliedPreferences();
            Preferences.bToggleAim = bToggleAim;
            Preferences.bToggleCrouch = bToggleCrouch;
            Settings->SetPendingPreferences(Preferences);
            return Test->TestTrue(TEXT("Applied control modes to isolated test config"), Settings->ApplyPendingPreferences());
        }

        static AShooterPlayerController* FindRemoteController()
        {
            for (const FWorldContext& Context : GEngine->GetWorldContexts())
            {
                UWorld* World = Context.World();
                if (!World || Context.WorldType != EWorldType::PIE || World->GetNetMode() != NM_Client) continue;
                ULocalPlayer* Player = World->GetGameInstance()->GetFirstGamePlayer();
                if (Player) return Cast<AShooterPlayerController>(Player->GetPlayerController(World));
            }
            return nullptr;
        }

        static AShooterCharacter* FindRemoteAuthority(AShooterPlayerController* Host)
        {
            for (auto It = Host->GetWorld()->GetPlayerControllerIterator(); It; ++It)
                if (It->IsValid() && !It->Get()->IsLocalController()) return Cast<AShooterCharacter>(It->Get()->GetPawn());
            return nullptr;
        }

        void CheckRemoteAuthority(AShooterPlayerController* Host, bool bAiming, bool bCrouched)
        {
            auto* Pawn = FindRemoteAuthority(Host);
            if (!Test->TestNotNull(TEXT("Remote authoritative pawn"), Pawn)) return;
            Test->TestEqual(TEXT("Remote aim reaches server"), UCombatComponent::FindCombatComponent(Pawn)->bAiming, bAiming);
            Test->TestEqual(TEXT("Remote crouch reaches server"), bool(Pawn->bIsCrouched), bCrouched);
        }

        void Next()
        {
            ++Stage;
            StageStarted = CurrentWorldTime;
            FFileHelper::SaveStringToFile(Report, *(Directory / TEXT("Runtime.txt")));
        }

        void Capture(AShooterPlayerController* Controller, const TCHAR* Name)
        {
            UGameViewportClient* Client = Controller->GetLocalPlayer()->ViewportClient;
            FViewport* Viewport = Client ? Client->Viewport : nullptr;
            TArray<FColor> Pixels;
            if (!Test->TestTrue(TEXT("Readable rendered viewport"), Viewport && Viewport->ReadPixels(Pixels))) return;
            const FIntPoint Size = Viewport->GetSizeXY();
            TArray64<uint8> PNG;
            FImageUtils::PNGCompressImageArray(Size.X, Size.Y, Pixels, PNG);
            Test->TestTrue(TEXT("Saved baseline screenshot"), FFileHelper::SaveArrayToFile(PNG, *(Directory / (FString(Name) + TEXT(".png")))));
            Report += FString::Printf(TEXT("Screenshot %s %dx%d\n"), Name, Size.X, Size.Y);
        }

        bool Finish()
        {
            if (bRestorePending) URushlineUserSettings::GetRushlineUserSettings()->SetPendingPreferences(OriginalPending);
            Test->TestTrue(TEXT("Saved runtime report"), FFileHelper::SaveStringToFile(Report, *(Directory / TEXT("Runtime.txt"))));
            GEditor->RequestEndPlayMap();
            return true;
        }

        FAutomationTestBase* Test;
        FString Directory, Report, FirstWeaponClass;
        FRotator InitialRotation;
        double Started, StageStarted = 0., CurrentWorldTime = 0., LastSample = 0., SampleStarted = 0.;
        double NextDiagnostic = 0.;
        int32 Stage = 0;
        float BaseFOV = 0.f;
        TArray<double> FrameTimes;
        FRushlinePreferences OriginalPending;
        bool bRestorePending = false;
        TStrongObjectPtr<UGameUserSettings> OriginalSettings;
        FString OriginalConfig, TestConfig;
        TWeakObjectPtr<AShooterCharacter> DyingPawn;
    };
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSettingsRuntimeVerification, "Rushline.Settings.RuntimeBaseline",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSettingsRuntimeVerification::RunTest(const FString& Parameters)
{
    if (!FParse::Param(FCommandLine::Get(), TEXT("SettingsRuntime")))
    {
        AddInfo(TEXT("Run with -SettingsRuntime to opt into rendered two-player PIE."));
        return true;
    }
    if (FParse::Param(FCommandLine::Get(), TEXT("NullRHI")))
    {
        AddError(TEXT("SettingsRuntime requires a rendered viewport."));
        return false;
    }
    FRequestPlaySessionParams Params;
    Params.EditorPlaySettings = DuplicateObject<ULevelEditorPlaySettings>(GetMutableDefault<ULevelEditorPlaySettings>(), GetTransientPackage());
    Params.EditorPlaySettings->SetPlayNetMode(EPlayNetMode::PIE_ListenServer);
    Params.EditorPlaySettings->SetPlayNumberOfClients(2);
    Params.EditorPlaySettings->SetRunUnderOneProcess(true);
    Params.EditorPlaySettings->bLaunchSeparateServer = false;
    Params.EditorPlaySettings->NewWindowWidth = 1920;
    Params.EditorPlaySettings->NewWindowHeight = 1080;
    Params.GlobalMapOverride = TEXT("/Game/ThirdPerson/Maps/ThirdPersonMap");
    Params.bAllowOnlineSubsystem = false;
    GEditor->RequestPlaySession(Params);
    ADD_LATENT_AUTOMATION_COMMAND(SettingsRuntime::FFlow(this));
    ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(1.f));
    return true;
}

#include "Settings/RushlineUserSettings.h"
#include "Misc/AutomationTest.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformFileManager.h"
#include "Misc/CommandLine.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"
#include "Widgets/SWindow.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace RushlineWindowTest
{
    class FFlow : public IAutomationLatentCommand
    {
    public:
        explicit FFlow(FAutomationTestBase* InTest) : Test(InTest), Started(FPlatformTime::Seconds()) {}
        ~FFlow() { if (IsValid(PreviewOwner)) PreviewOwner->RemoveFromRoot(); }
        bool Update() override
        {
            const double Now = FPlatformTime::Seconds();
            if (Now - Started > 90.) { Test->AddError(TEXT("Window verification timed out")); return true; }
            auto* Settings = URushlineUserSettings::GetRushlineUserSettings();
            auto* Viewport = GEngine ? GEngine->GameViewport.Get() : nullptr;
            auto Window = Viewport ? Viewport->GetWindow() : nullptr;
            if (!Settings || !Window.IsValid() || !Viewport->Viewport) return false;
            if (Stage == 0)
            {
                Test->TestFalse(TEXT("Window checks run in a standalone game"), GIsEditor);
                ConfigPath = Settings->GetSettingsFilePath();
                Test->TestTrue(TEXT("Persistence is isolated from user settings"), ConfigPath.Contains(TEXT("SettingsVerification")));
                if (GIsEditor || !ConfigPath.Contains(TEXT("SettingsVerification"))) return true;
                Original = Settings->GetAppliedPreferences();
                Scale = IConsoleManager::Get().FindConsoleVariable(TEXT("r.ScreenPercentage"))->GetFloat();
                auto P = Original; P.Video.SetPreset(0); P.Video.bVSync = true; P.Video.bMotionBlur = true;
                P.Video.MenuFPS = 45.f;
                Settings->SetPendingPreferences(P);
                Test->TestTrue(TEXT("Quality applies without a display prompt"), Settings->ApplyPendingPreferences());
                Next(Now); return false;
            }
            if (Now - StageAt < .6) return false;
            if (Stage == 1)
            {
                for (const TCHAR* CVar : {TEXT("sg.ViewDistanceQuality"),TEXT("sg.AntiAliasingQuality"),TEXT("sg.ShadowQuality"),TEXT("sg.GlobalIlluminationQuality"),TEXT("sg.ReflectionQuality"),TEXT("sg.PostProcessQuality"),TEXT("sg.TextureQuality"),TEXT("sg.EffectsQuality"),TEXT("sg.FoliageQuality"),TEXT("sg.ShadingQuality")})
                    Test->TestEqual(CVar, IConsoleManager::Get().FindConsoleVariable(CVar)->GetInt(), 2);
                Test->TestEqual(TEXT("Preset preserves render scale"), IConsoleManager::Get().FindConsoleVariable(TEXT("r.ScreenPercentage"))->GetFloat(), Scale);
                Test->TestEqual(TEXT("V-Sync is applied"), IConsoleManager::Get().FindConsoleVariable(TEXT("r.VSync"))->GetInt(), 1);
                Test->TestEqual(TEXT("Motion blur can enable despite project default"), IConsoleManager::Get().FindConsoleVariable(TEXT("r.DefaultFeature.MotionBlur"))->GetInt(), 1);
                Test->TestEqual(TEXT("Effective frame cap follows context"), GEngine->GetMaxFPS(), Settings->GetEffectiveFrameRateLimit());
                Settings->SetPendingPreferences(Original); Settings->ApplyPendingPreferences();
                Next(Now); return false;
            }
            if (Stage == 2)
            {
                Previous = Settings->GetAppliedPreferences().Video;
                auto P = Settings->GetAppliedPreferences();
                P.Video.WindowMode = Case == 3 ? 1 : Case == 4 ? 0 : 2;
                P.Video.Resolution = (Case == 0 || Case >= 6) ? FIntPoint(1600,900) : FIntPoint(1280,720);
                Settings->SetPendingPreferences(P);
                FSlateApplication::Get().ProcessApplicationActivationEvent(true);
                if (Case == 8)
                {
                    PreviewOwner = NewObject<URushlineUserSettings>();
                    PreviewOwner->AddToRoot();
                }
                Test->TestTrue(TEXT("Display preview starts"), Settings->BeginVideoPreview(PreviewOwner ? PreviewOwner : Settings));
                Test->AddInfo(FString::Printf(TEXT("Window case %d: mode=%d size=%s"), Case, P.Video.WindowMode, *P.Video.Resolution.ToString()));
                Next(Now); return false;
            }
            if (Stage == 3)
            {
                Test->TestTrue(TEXT("Display remains provisional before confirmation"), Settings->IsVideoPreviewActive());
                CheckWindow(Window, Viewport, Settings->GetPendingPreferences().Video, TEXT("Preview"));
                FConfigFile Disk; Disk.Read(ConfigPath); int32 SavedWidth = 0;
                Disk.GetInt(TEXT("/Script/DedicatedServers.RushlineUserSettings"), TEXT("ResolutionSizeX"), SavedWidth);
                Test->TestEqual(TEXT("Preview preserves confirmed startup resolution"), SavedWidth, Previous.Resolution.X);
                if (Case == 2) { Next(Now); return false; }
                if (Case == 1) Settings->RevertVideoPreview();
                else if (Case == 7) FSlateApplication::Get().ProcessApplicationActivationEvent(false);
                else if (Case == 8)
                {
                    PreviewOwner->RemoveFromRoot();
                    PreviewOwner->MarkAsGarbage();
                    PreviewOwner = nullptr;
                }
                else if (Case == 6)
                {
                    TUniquePtr<IFileHandle> Lock(FPlatformFileManager::Get().GetPlatformFile().OpenRead(*ConfigPath, false));
                    Test->TestNotNull(TEXT("Locked persistence target"), Lock.Get());
                    Test->TestFalse(TEXT("Write failure rejects video confirmation"), Settings->ConfirmVideoPreview());
                }
                else Test->TestTrue(TEXT("Keep saves confirmed mode"), Settings->ConfirmVideoPreview());
                Stage = 5; StageAt = Now; return false;
            }
            if (Stage == 4)
            {
                if (Now - StageAt < 15.) return false;
                Test->TestFalse(TEXT("15-second timeout ends preview"), Settings->IsVideoPreviewActive());
                Test->TestTrue(TEXT("Timeout reverts"), Settings->GetVideoResult() == URushlineUserSettings::EVideoResult::Reverted);
                Next(Now); return false;
            }
            if (Stage == 5)
            {
                CheckWindow(Window, Viewport, Settings->GetAppliedPreferences().Video, TEXT("Confirmed/restored"));
                if (Case == 1 || Case == 2 || Case >= 6)
                    Test->TestTrue(TEXT("Revert/save failure preserves prior confirmed mode"), Settings->GetAppliedPreferences().Video.SameVideoMode(Previous));
                if (Case >= 7)
                {
                    Test->TestFalse(TEXT("Interrupted preview ends automatically"), Settings->IsVideoPreviewActive());
                    Test->TestTrue(TEXT("Interrupted preview reports Reverted"), Settings->GetVideoResult() == URushlineUserSettings::EVideoResult::Reverted);
                    FSlateApplication::Get().ProcessApplicationActivationEvent(true);
                }
                if (Case == 6)
                {
                    GConfig->Flush(false, GGameUserSettingsIni);
                    FConfigFile Disk; Disk.Read(ConfigPath); int32 SavedWidth = 0;
                    Disk.GetInt(TEXT("/Script/DedicatedServers.RushlineUserSettings"), TEXT("ResolutionSizeX"), SavedWidth);
                    Test->TestEqual(TEXT("Later engine flush cannot save rejected mode"), SavedWidth, Previous.Resolution.X);
                }
                if (++Case <= 8) { Settings->DiscardPendingPreferences(); Stage = 2; StageAt = Now; return false; }
                Settings->DiscardPendingPreferences();
                // Simulate incidental engine saves during an unconfirmed mode and
                // verify a newly loaded settings object still uses the confirmed mode.
                auto P = Settings->GetAppliedPreferences(); P.Video.Resolution = FIntPoint(1600,900);
                Settings->SetPendingPreferences(P); Settings->BeginVideoPreview(Settings); Settings->SaveSettings();
                auto* Reloaded = NewObject<URushlineUserSettings>(); Reloaded->LoadSettings();
                Test->TestEqual(TEXT("Relaunch data ignores unconfirmed resolution"), Reloaded->GetAppliedPreferences().Video.Resolution, FIntPoint(1280,720));
                Settings->RevertVideoPreview();
                Test->AddInfo(TEXT("Verified real windowed, borderless, fullscreen, explicit revert, timeout, failed save, focus loss, destroyed preview owner, quality, V-Sync, motion blur, render-scale preservation, and confirmed startup data."));
                return true;
            }
            return false;
        }
    private:
        void Next(double Now) { ++Stage; StageAt = Now; }
        void CheckWindow(TSharedPtr<SWindow> Window, UGameViewportClient* Viewport, const FRushlineVideoSettings& V, const TCHAR* Label)
        {
            Test->TestEqual(FString(Label) + TEXT(" window mode"), int32(Window->GetWindowMode()), V.WindowMode);
            const FIntPoint Expected = V.WindowMode == 1 ? URushlineUserSettings::GetRushlineUserSettings()->GetDesktopResolution() : V.Resolution;
            Test->TestEqual(FString(Label) + TEXT(" viewport resolution"), Viewport->Viewport->GetSizeXY(), Expected);
        }
        FAutomationTestBase* Test;
        double Started, StageAt = 0.;
        int32 Stage = 0, Case = 0;
        float Scale = 0.f;
        FRushlinePreferences Original;
        FRushlineVideoSettings Previous;
        FString ConfigPath;
        URushlineUserSettings* PreviewOwner = nullptr;
    };
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSettingsWindowTest, "Rushline.Settings.DisplayWindow",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FSettingsWindowTest::RunTest(const FString& Parameters)
{
    if (!FParse::Param(FCommandLine::Get(), TEXT("SettingsWindow"))) { AddInfo(TEXT("Use -game -SettingsWindow with an isolated -GameUserSettingsINI path.")); return true; }
    ADD_LATENT_AUTOMATION_COMMAND(RushlineWindowTest::FFlow(this));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSettingsStartupTest, "Rushline.Settings.DisplayStartup",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FSettingsStartupTest::RunTest(const FString& Parameters)
{
    if (!FParse::Param(FCommandLine::Get(), TEXT("SettingsStartupRecovery")))
    {
        AddInfo(TEXT("Use -game -SettingsStartupRecovery with the isolated recovery fixture."));
        return true;
    }
    auto* Settings = URushlineUserSettings::GetRushlineUserSettings();
    if (!TestNotNull(TEXT("Settings loaded at startup"), Settings)) return false;
    if (!TestFalse(TEXT("Recovery checked outside the editor"), GIsEditor) ||
        !TestTrue(TEXT("Recovery fixture is isolated"), Settings->GetSettingsFilePath().Contains(TEXT("SettingsVerification")))) return false;
    auto* Viewport = GEngine->GameViewport.Get();
    if (!TestNotNull(TEXT("Game viewport exists"), Viewport) || !Viewport->Viewport || !Viewport->GetWindow()) return false;
    const auto P = Settings->GetAppliedPreferences();
    TestEqual(TEXT("Unavailable fullscreen recovers to borderless"), P.Video.WindowMode, 1);
    TestEqual(TEXT("Recovery uses current desktop"), P.Video.Resolution, Settings->GetDesktopResolution());
    TestEqual(TEXT("Recovered window is actually borderless"), int32(Viewport->GetWindow()->GetWindowMode()), 1);
    TestEqual(TEXT("Recovered viewport fills desktop"), Viewport->Viewport->GetSizeXY(), Settings->GetDesktopResolution());
    TestEqual(TEXT("Recovery preserves saved gameplay cap"), P.Video.GameplayFPS, 123.f);
    TestEqual(TEXT("Recovery preserves saved menu cap"), P.Video.MenuFPS, 77.f);
    TestEqual(TEXT("Recovery preserves saved background cap"), P.Video.BackgroundFPS, 33.f);
    TestEqual(TEXT("Recovery preserves FOV"), P.BaseFOV, 103.f);
    TestEqual(TEXT("Recovery preserves sensitivity"), P.MouseSensitivity, 1.75f);
    TestFalse(TEXT("Recovered startup starts clean"), Settings->HasPendingChanges());
    TestTrue(TEXT("Recovered settings can be saved"), Settings->ApplyPendingPreferences());
    FConfigFile Disk; Disk.Read(Settings->GetSettingsFilePath());
    int32 Width = 0, Mode = -1;
    Disk.GetInt(TEXT("/Script/DedicatedServers.RushlineUserSettings"), TEXT("ResolutionSizeX"), Width);
    Disk.GetInt(TEXT("/Script/DedicatedServers.RushlineUserSettings"), TEXT("FullscreenMode"), Mode);
    TestEqual(TEXT("Recovery mirrors safe startup width"), Width, P.Video.Resolution.X);
    TestEqual(TEXT("Recovery mirrors safe startup mode"), Mode, 1);
    return true;
}
#endif

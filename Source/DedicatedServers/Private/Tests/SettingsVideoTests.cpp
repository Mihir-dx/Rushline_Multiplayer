#include "Settings/RushlineUserSettings.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "HAL/IConsoleManager.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformFileManager.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRushlineQualityStartupTest, "Rushline.Settings.QualityStartup",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FRushlineQualityStartupTest::RunTest(const FString& Parameters)
{
    int32 Expected;
    if (!FParse::Value(FCommandLine::Get(), TEXT("ExpectRushlinePreset="), Expected))
    {
        AddInfo(TEXT("Pass -ExpectRushlinePreset with an isolated settings fixture to verify startup."));
        return true;
    }
    const auto* Settings = URushlineUserSettings::GetRushlineUserSettings();
    if (!TestNotNull(TEXT("Settings exist"), Settings)) return false;
    TestEqual(TEXT("Startup preset"), Settings->GetAppliedPreferences().Video.GetPreset(), Expected);
    TestEqual(TEXT("Active GI group"), IConsoleManager::Get().FindConsoleVariable(TEXT("sg.GlobalIlluminationQuality"))->GetInt(), Expected);
    TestEqual(TEXT("Lumen indirect lighting is enabled"), IConsoleManager::Get().FindConsoleVariable(TEXT("r.Lumen.DiffuseIndirect.Allow"))->GetInt(), 1);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSettingsVideoTest, "Rushline.Settings.VideoTransaction",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSettingsVideoTest::RunTest(const FString& Parameters)
{
    FRushlineVideoSettings V;
    TestEqual(TEXT("Confirmed menu default"), V.MenuFPS, 60.f);
    TestEqual(TEXT("Confirmed background default"), V.BackgroundFPS, 30.f);
    V.GameplayFPS = 20.f;
    TestEqual(TEXT("Background never raises gameplay limit"), V.ResolveFrameRateLimit(true, false), 20.f);
    TestEqual(TEXT("Menu uses its own cap"), V.ResolveFrameRateLimit(false, true), 60.f);
    V.GameplayFPS = 0.f;
    TestEqual(TEXT("Unlimited gameplay can reduce in background"), V.ResolveFrameRateLimit(true, false), 30.f);
    V.BackgroundFPS = 0.f;
    TestEqual(TEXT("Unlimited background preserves active cap"), V.ResolveFrameRateLimit(false, false), 60.f);
    TestEqual(TEXT("Fresh defaults use High"), V.GetPreset(), 2);
    for (int32 Legacy : {0, 1})
    {
        V.Quality.Init(Legacy, 10);
        V.Validate();
        TestEqual(TEXT("Legacy preset migrates to High"), V.GetPreset(), 2);
    }
    V.SetPreset(3);
    V.Validate();
    TestEqual(TEXT("Epic survives validation"), V.GetPreset(), 3);
    V.Quality[6] = 0;
    V.Quality[3] = 1;
    V.Validate();
    TestEqual(TEXT("Custom GI retains Lumen"), V.Quality[3], 2);
    TestEqual(TEXT("Custom texture choice survives"), V.Quality[6], 0);
    V.SetPreset(1);
    TestEqual(TEXT("Minimum overall preset is High"), V.GetPreset(), 2);
    V.Quality[4] = 3;
    TestEqual(TEXT("Individual quality makes Custom"), V.GetPreset(), -1);
    V.Quality.Reset(); V.GameplayFPS = -9.f; V.WindowMode = 99; V.Validate();
    TestEqual(TEXT("Invalid quality recovers"), V.GetPreset(), 2);
    TestEqual(TEXT("Invalid FPS recovers to unlimited"), V.GameplayFPS, 0.f);
    TestEqual(TEXT("Invalid mode recovers to borderless"), V.WindowMode, 1);

    const FString File = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Automation") / (FGuid::NewGuid().ToString() + TEXT(".ini")));
    IFileManager::Get().MakeDirectory(*FPaths::GetPath(File), true);
    TGuardValue<FString> ConfigGuard(GGameUserSettingsIni, File);
    FFileHelper::SaveStringToFile(TEXT("[/Script/DedicatedServers.RushlineUserSettings]\nVersion=5\nPreferencesVersion=2\nResolutionSizeX=1280\nResolutionSizeY=720\nFullscreenMode=2\nFrameRateLimit=144.0\n"), *File);
    GConfig->LoadFile(File);
    auto* Settings = NewObject<URushlineUserSettings>(); Settings->LoadSettings();
    TestEqual(TEXT("Migration retains gameplay cap"), Settings->GetAppliedPreferences().Video.GameplayFPS, 144.f);
    TestEqual(TEXT("Migration retains resolution"), Settings->GetAppliedPreferences().Video.Resolution, FIntPoint(1280,720));
    Settings->ApplyPendingPreferences();
    FString Before; FFileHelper::LoadFileToString(Before, *File);
    auto P = Settings->GetAppliedPreferences(); P.Video.Resolution = FIntPoint(1600,900); P.Video.SetPreset(1);
    Settings->SetPendingPreferences(P);
    TestFalse(TEXT("Direct Apply cannot save an unconfirmed mode"), Settings->ApplyPendingPreferences());
    TestTrue(TEXT("Preview begins"), Settings->BeginVideoPreview(Settings));
    FString During; FFileHelper::LoadFileToString(During, *File);
    TestEqual(TEXT("Preview leaves disk untouched"), During, Before);
    Settings->SaveSettings();
    FConfigFile Disk; Disk.Read(File); int32 Width = 0;
    Disk.GetInt(TEXT("/Script/DedicatedServers.RushlineUserSettings"), TEXT("ResolutionSizeX"), Width);
    TestEqual(TEXT("Incidental save uses confirmed startup mode"), Width, 1280);
    TestTrue(TEXT("Keep commits the pending transaction"), Settings->ConfirmVideoPreview());
    auto* Reloaded = NewObject<URushlineUserSettings>(); Reloaded->LoadSettings();
    TestTrue(TEXT("Video and other preferences round-trip"), Reloaded->GetAppliedPreferences() == P);
    TestEqual(TEXT("Confirmed resolution mirrors engine fields"), Reloaded->GetScreenResolution(), FIntPoint(1600,900));
    P.Video.Resolution = FIntPoint(1280,720); P.MouseSensitivity = 2.f;
    Settings->SetPendingPreferences(P); Settings->BeginVideoPreview(Settings); Settings->RevertVideoPreview();
    TestEqual(TEXT("Revert restores pending display choice"), Settings->GetPendingPreferences().Video.Resolution, FIntPoint(1600,900));
    TestEqual(TEXT("Revert retains unrelated edits"), Settings->GetPendingPreferences().MouseSensitivity, 2.f);
    Settings->SetPendingPreferences(P); Settings->BeginVideoPreview(Settings);
    {
        TUniquePtr<IFileHandle> Lock(FPlatformFileManager::Get().GetPlatformFile().OpenRead(*File, false));
        TestNotNull(TEXT("Locked persistence target"), Lock.Get());
        TestFalse(TEXT("Failed persistence rejects Keep"), Settings->ConfirmVideoPreview());
    }
    TestFalse(TEXT("Save failure ends preview"), Settings->IsVideoPreviewActive());
    TestEqual(TEXT("Save failure preserves applied mode"), Settings->GetAppliedPreferences().Video.Resolution, FIntPoint(1600,900));
    TestEqual(TEXT("Save failure retains edits for retry"), Settings->GetPendingPreferences().Video.Resolution, FIntPoint(1280,720));
    Settings->DiscardPendingPreferences();
    GConfig->UnloadFile(File); IFileManager::Get().Delete(*File);
    return true;
}
#endif

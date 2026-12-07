#include "Misc/AutomationTest.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/CheckBox.h"
#include "UI/Settings/RushlineSettingsUIConfig.h"
#include "UI/Settings/RushlineTelemetry.h"
#include "Components/TextBlock.h"
#include "Components/WidgetSwitcher.h"
#include "UI/Portal/Dashboard/DashboardOverlay.h"
#include "UI/Portal/Dashboard/GamePage.h"
#include "UI/Settings/RushlineSettingsScreen.h"
#include "Settings/RushlineBindings.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSettingsScreenVerification, "Rushline.Settings.Screen",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSettingsScreenVerification::RunTest(const FString& Parameters)
{
    if (!TestNotNull(TEXT("Registered settings"), URushlineUserSettings::GetRushlineUserSettings())) return false;
    {
        auto* UnusedScreen = NewObject<URushlineSettingsScreen>();
        TGuardValue<TObjectPtr<UGameUserSettings>> NoSettings(GEngine->GameUserSettings, nullptr);
        UnusedScreen->ReleaseSlateResources(true);
        TestNull(TEXT("Unused widget cleanup never creates global settings"), GEngine->GameUserSettings.Get());
    }
    const FString ConfigFile = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Automation") / (FGuid::NewGuid().ToString() + TEXT(".ini")));
    IFileManager::Get().MakeDirectory(*FPaths::GetPath(ConfigFile), true);
    FFileHelper::SaveStringToFile(TEXT("[/Script/DedicatedServers.RushlineUserSettings]\nVersion=5\n"), *ConfigFile);
    TGuardValue<FString> ConfigGuard(GGameUserSettingsIni, ConfigFile);
    GConfig->LoadFile(ConfigFile);
    struct FConfigCleanup
    {
        FString File;
        ~FConfigCleanup() { GConfig->UnloadFile(File); IFileManager::Get().Delete(*File); }
    } ConfigCleanup{ConfigFile};
    auto* Settings = NewObject<URushlineUserSettings>();
    Settings->SetToDefaults();
    TGuardValue<TObjectPtr<UGameUserSettings>> SettingsGuard(GEngine->GameUserSettings, Settings);
    const auto OriginalPending = Settings->GetPendingPreferences();
    struct FFixture
    {
        URushlineUserSettings* Settings;
        FRushlinePreferences Pending;
        UGameInstance* Instance = NewObject<UGameInstance>(GEngine);
        UWorld* World = nullptr;
        FFixture(URushlineUserSettings* InSettings, FRushlinePreferences InPending) : Settings(InSettings), Pending(InPending)
        { Instance->InitializeStandalone(); World = Instance->GetWorld(); }
        ~FFixture()
        {
            Settings->SetPendingPreferences(Pending);
            Instance->Shutdown(); World->DestroyWorld(false); GEngine->DestroyWorldContext(World);
        }
    } Fixture(Settings, OriginalPending);
    Settings->DiscardPendingPreferences();
    UClass* MenuClass = LoadClass<UDashboardOverlay>(nullptr, TEXT("/Game/DedicatedServers/Portal/Design/WBP_MainMenu.WBP_MainMenu_C"));
    if (!TestNotNull(TEXT("Main menu Blueprint"), MenuClass)) return false;
    auto* Menu = CreateWidget<UDashboardOverlay>(Fixture.Instance, MenuClass);
    auto SlateMenu = Menu->TakeWidget();
    if (!TestNotNull(TEXT("Shared settings screen installed"), Menu->SettingsScreen.Get())) return false;
    auto* Screen = Menu->SettingsScreen.Get();
    if (!TestNotNull(TEXT("Credits entry"),Menu->CreditsButton.Get()) || !TestNotNull(TEXT("Credits page"),Menu->CreditsPage.Get())) return false;
    Menu->CreditsButton->OnClicked.Broadcast();
    TestTrue(TEXT("Credits opens"),Menu->CreditsPage->IsVisible());
    TestFalse(TEXT("Blank music credit hidden"),Menu->CreditsPage->GetWidgetFromName(TEXT("MusicRow"))->IsVisible());
    CastChecked<UButton>(Menu->CreditsPage->GetWidgetFromName(TEXT("BackButton")))->OnClicked.Broadcast();
    TestFalse(TEXT("Credits closes"),Menu->CreditsPage->IsVisible());
    TestTrue(TEXT("Credits restores originating page"),Menu->WidgetSwitcher->GetActiveWidget() == Menu->GamePage);
    UClass* StripClass = GetDefault<URushlineSettingsUIConfig>()->TelemetryClass.LoadSynchronous();
    if (!TestNotNull(TEXT("Configured telemetry Blueprint"), StripClass)) return false;
    auto* Strip = CreateWidget<URushlineTelemetry>(Fixture.Instance,StripClass);
    auto SlateStrip = Strip->TakeWidget();
    const auto Initial = Settings->GetAppliedPreferences();
    TestFalse(TEXT("Telemetry is opt-in"), Initial.bShowFPS || Initial.bShowPing || Initial.bShowAdvancedStats);
    for (int32 Mask = 0; Mask < 8; ++Mask)
    {
        auto P = Initial;
        P.bShowFPS = (Mask & 1) != 0; P.bShowPing = (Mask & 2) != 0; P.bShowAdvancedStats = (Mask & 4) != 0;
        Settings->SetPendingPreferences(P);
        Settings->ApplyPendingPreferences();
        TestEqual(TEXT("FPS group"), Strip->GetWidgetFromName(TEXT("FPSCell"))->IsVisible(), P.bShowFPS);
        TestEqual(TEXT("Ping group"), Strip->GetWidgetFromName(TEXT("PingCell"))->IsVisible(), P.bShowPing);
        TestEqual(TEXT("Loss group"), Strip->GetWidgetFromName(TEXT("LossCell"))->IsVisible(), P.bShowPing);
        for (const TCHAR* Name : {TEXT("FrameCell"), TEXT("GameCell"), TEXT("RenderCell"), TEXT("GPUTimeCell"), TEXT("TempCell"), TEXT("VRAMCell"), TEXT("CPUCell"), TEXT("GPUCell")})
            TestEqual(Name, Strip->GetWidgetFromName(Name)->IsVisible(), P.bShowAdvancedStats);
    }
    auto* Reloaded = NewObject<URushlineUserSettings>(); Reloaded->LoadSettings();
    auto Saved = Reloaded->GetAppliedPreferences();
    TestTrue(TEXT("All groups survive reload"), Saved.bShowFPS && Saved.bShowPing && Saved.bShowAdvancedStats);
    Screen->HandleAction(ERushlineSettingsAction::InterfacePage);
    TestEqual(TEXT("Interface category opens"), Screen->Pages->GetActiveWidgetIndex(), 8);
    Screen->RestoreCategoryDefaults();
    TestFalse(TEXT("Interface defaults staged"), Settings->GetPendingPreferences().bShowAdvancedStats);
    Settings->DiscardPendingPreferences();
    TestTrue(TEXT("Discard preserves applied advanced group"), Settings->GetPendingPreferences().bShowAdvancedStats);
    Settings->SetPendingPreferences(Initial); Settings->ApplyPendingPreferences();

    Menu->ControlsButton->OnClicked.Broadcast();
    TestTrue(TEXT("Settings opens through existing tab delegate"), Menu->WidgetSwitcher->GetActiveWidget() == Menu->SettingsHost);
    TestEqual(TEXT("Tab label updated"), CastChecked<UTextBlock>(Menu->GetWidgetFromName(TEXT("Text_ControlsButton")))->GetText().ToString(), FString(TEXT("SETTINGS")));
    TestTrue(TEXT("Original controls reference retained"), Screen->ControlsReference == Menu->ControlsPage);
    TestFalse(TEXT("Account actions blocked while editing"), Menu->GetWidgetFromName(TEXT("WBP_Dropdown"))->GetIsEnabled());
    auto Edited = Settings->GetAppliedPreferences();
    Edited.MouseSensitivity = 2.25f;
    Edited.MusicVolume = .35f;
    Settings->SetPendingPreferences(Edited);
    TestEqual(TEXT("Open Settings previews pending audio"), Settings->GetAudioPreferences().MusicVolume, .35f);
    TestEqual(TEXT("Audio preview preserves applied preference"), Settings->GetAppliedPreferences().MusicVolume, 1.f);
    Screen->SetEditingActive(false);
    TestEqual(TEXT("Forced interruption restores applied audio"), Settings->GetAudioPreferences().MusicVolume, 1.f);
    TestEqual(TEXT("Forced interruption retains pending edit"), Settings->GetPendingPreferences().MusicVolume, .35f);
    Screen->SetEditingActive(true);
    TestEqual(TEXT("Reopening resumes the pending preview"), Settings->GetAudioPreferences().MusicVolume, .35f);
    Screen->ShowCategory(0);
    Screen->BeginBindingCapture(TEXT("Jump"));
    TestTrue(TEXT("Binding capture starts"), Screen->bCapturingBinding);
    Screen->CaptureBindingKey(EKeys::Escape);
    TestFalse(TEXT("Escape cancels binding capture"), Screen->bCapturingBinding);
    TestTrue(TEXT("Capture cancellation leaves bindings unchanged"), Settings->GetPendingPreferences().KeyBindings.IsEmpty());
    Screen->BeginBindingCapture(TEXT("Jump"));
    Screen->CaptureBindingKey(EKeys::R);
    TestFalse(TEXT("Conflicting key stops capture"), Screen->bCapturingBinding);
    TestFalse(TEXT("Conflict remains unresolved until chosen"), Screen->BindingToChange.IsNone());
    TestTrue(TEXT("Conflict does not edit preferences yet"), Settings->GetPendingPreferences().KeyBindings.IsEmpty());
    Screen->CommitBinding(true);
    TestEqual(TEXT("Swap assigns new jump key"), RushlineBindings::GetKey(Settings->GetPendingPreferences().KeyBindings, TEXT("Jump")), EKeys::R);
    TestEqual(TEXT("Swap assigns old jump key to reload"), RushlineBindings::GetKey(Settings->GetPendingPreferences().KeyBindings, TEXT("Reload")), EKeys::SpaceBar);
    TestEqual(TEXT("Reference remains on applied binding before Apply"), RushlineBindings::GetKey(Settings->GetAppliedPreferences().KeyBindings, TEXT("Jump")), EKeys::SpaceBar);
    Screen->BeginBindingCapture(TEXT("Aim"));
    Screen->CaptureBindingKey(EKeys::LeftMouseButton);
    Screen->CommitBinding(false);
    TestEqual(TEXT("Replace unbinds conflicting fire"), RushlineBindings::GetKey(Settings->GetPendingPreferences().KeyBindings, TEXT("Fire")), EKeys::Invalid);
    Screen->RestoreCategoryDefaults();
    TestTrue(TEXT("Category defaults reset all bindings"), Settings->GetPendingPreferences().KeyBindings.IsEmpty());
    TestEqual(TEXT("Controls reset restores sensitivity"), Settings->GetPendingPreferences().MouseSensitivity, 1.f);
    TestEqual(TEXT("Category reset preserves audio edits"), Settings->GetPendingPreferences().MusicVolume, .35f);
    for (int32 Category = 0; Category < 5; ++Category) Screen->ShowCategory(Category);
    Menu->GameButton->OnClicked.Broadcast();
    TestTrue(TEXT("Dirty navigation stays in Settings"), Menu->WidgetSwitcher->GetActiveWidget() == Menu->SettingsHost);
    TestTrue(TEXT("Dirty navigation requests confirmation"), bool(Screen->PendingLeave));
    Screen->FinishLeave(false);
    TestFalse(TEXT("Discard clears pending changes"), Settings->HasPendingChanges());
    TestEqual(TEXT("Discard restores effective audio"), Settings->GetAudioPreferences().MusicVolume, 1.f);
    TestTrue(TEXT("Discard completes navigation"), Menu->WidgetSwitcher->GetActiveWidget() == Menu->GamePage);
    TestTrue(TEXT("Account restored after leaving"), Menu->GetWidgetFromName(TEXT("WBP_Dropdown"))->GetIsEnabled());
    Menu->ControlsButton->OnClicked.Broadcast();
    Screen->OnBack();
    TestTrue(TEXT("Clean Back returns to Play"), Menu->WidgetSwitcher->GetActiveWidget() == Menu->GamePage);

    Menu->ControlsButton->OnClicked.Broadcast();
    auto VideoEdit = Settings->GetAppliedPreferences();
    VideoEdit.Video.WindowMode = 2; VideoEdit.Video.Resolution = FIntPoint(1280,720);
    VideoEdit.BaseFOV = 110.f;
    Settings->SetPendingPreferences(VideoEdit);
    Screen->ShowCategory(1);
    Menu->GameButton->OnClicked.Broadcast();
    Screen->FinishLeave(true);
    TestTrue(TEXT("Apply and leave waits for display confirmation"), Settings->IsVideoPreviewActive());
    TestTrue(TEXT("Confirmation keeps Settings visible"), Menu->WidgetSwitcher->GetActiveWidget() == Menu->SettingsHost);
    TestTrue(TEXT("Keep commits through screen confirmation"), Settings->ConfirmVideoPreview());
    TestEqual(TEXT("Keep includes other pending edits"), Settings->GetAppliedPreferences().BaseFOV, 110.f);
    TestTrue(TEXT("Keep finishes requested navigation"), Menu->WidgetSwitcher->GetActiveWidget() == Menu->GamePage);

    Menu->ControlsButton->OnClicked.Broadcast();
    VideoEdit.Video.Resolution = FIntPoint(1600,900); VideoEdit.BaseFOV = 80.f;
    Settings->SetPendingPreferences(VideoEdit);
    Screen->Apply();
    Screen->OnBack();
    TestFalse(TEXT("Back reverts an active display preview"), Settings->IsVideoPreviewActive());
    TestTrue(TEXT("Back after preview remains in Settings"), Menu->WidgetSwitcher->GetActiveWidget() == Menu->SettingsHost);
    TestEqual(TEXT("Revert preserves unrelated pending FOV"), Settings->GetPendingPreferences().BaseFOV, 80.f);
    TestEqual(TEXT("Revert preserves applied FOV"), Settings->GetAppliedPreferences().BaseFOV, 110.f);

    Settings->SetPendingPreferences(VideoEdit);
    Screen->Apply();
    Screen->SetEditingActive(false);
    TestFalse(TEXT("Host interruption reverts display preview"), Settings->IsVideoPreviewActive());
    TestFalse(TEXT("Host interruption clears deferred navigation"), bool(Screen->PendingLeave));
    // A screen without the normal host activation must still release its preview.
    Settings->SetPendingPreferences(VideoEdit);
    Screen->Apply();
    TestTrue(TEXT("Unactivated screen can own a preview"), Settings->OwnsVideoPreview(Screen));
    Screen->SetEditingActive(false);
    TestFalse(TEXT("Unactivated screen also reverts on removal"), Settings->IsVideoPreviewActive());
    Settings->DiscardPendingPreferences();
    return true;
}


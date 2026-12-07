#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Settings/RushlineUserSettings.h"
#include "Settings/RushlineBindings.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSettingsStorageTest, "Rushline.Settings.Storage",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSettingsStorageTest::RunTest(const FString& Parameters)
{
    TestNotNull(TEXT("Engine creates registered settings subclass"), URushlineUserSettings::GetRushlineUserSettings());
    const FString TestFile = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Automation") / (FGuid::NewGuid().ToString() + TEXT(".ini")));
    IFileManager::Get().MakeDirectory(*FPaths::GetPath(TestFile), true);
    TGuardValue<FString> IsolatedConfig(GGameUserSettingsIni, TestFile);
    FFileHelper::SaveStringToFile(TEXT("[/Script/Engine.GameUserSettings]\nResolutionSizeX=1600\nResolutionSizeY=900\nFrameRateLimit=120.0\nVersion=5\n"), *TestFile);
    GConfig->LoadFile(TestFile);
    GConfig->SetInt(TEXT("/Script/Engine.GameUserSettings"), TEXT("ResolutionSizeX"), 1600, TestFile);
    GConfig->SetInt(TEXT("/Script/Engine.GameUserSettings"), TEXT("ResolutionSizeY"), 900, TestFile);
    GConfig->SetFloat(TEXT("/Script/Engine.GameUserSettings"), TEXT("FrameRateLimit"), 120.f, TestFile);
    auto* Settings = NewObject<URushlineUserSettings>();
    Settings->LoadSettings();
    TestEqual(TEXT("Legacy resolution migrates"), Settings->GetScreenResolution(), FIntPoint(1600, 900));
    TestEqual(TEXT("Legacy cap migrates"), Settings->GetFrameRateLimit(), 120.f);
    TestFalse(TEXT("Loaded state is clean"), Settings->HasPendingChanges());
    FRushlinePreferences Value = Settings->GetPendingPreferences();
    Value.MouseSensitivity = 2.f;
    Value.MasterVolume = .4f;
    TestTrue(TEXT("Mouse button assignment accepted"), RushlineBindings::Assign(Value.KeyBindings, TEXT("Jump"), EKeys::ThumbMouseButton, false));
    TestTrue(TEXT("Directional swap accepted"), RushlineBindings::Assign(Value.KeyBindings, TEXT("MoveForward"), EKeys::S, true));
    TestEqual(TEXT("Swap moves backward to W"), RushlineBindings::GetKey(Value.KeyBindings, TEXT("MoveBackward")), EKeys::W);
    TestFalse(TEXT("Escape remains reserved"), RushlineBindings::Assign(Value.KeyBindings, TEXT("Menu"), EKeys::Escape, false));
    TestFalse(TEXT("Gamepad is outside keyboard/mouse bindings"), RushlineBindings::Assign(Value.KeyBindings, TEXT("Jump"), EKeys::Gamepad_FaceButton_Bottom, false));
    Settings->SetPendingPreferences(Value);
    TestTrue(TEXT("Edits are pending"), Settings->HasPendingChanges());
    TestEqual(TEXT("Edits preserve applied state"), Settings->GetAppliedPreferences().MouseSensitivity, 1.f);
    Settings->DiscardPendingPreferences();
    TestFalse(TEXT("Discard restores applied values"), Settings->HasPendingChanges());
    Settings->SetPendingPreferences(Value);
    TestTrue(TEXT("Apply confirms disk persistence"), Settings->ApplyPendingPreferences());
    TestFalse(TEXT("Apply clears dirty state"), Settings->HasPendingChanges());
    GConfig->UnloadFile(TestFile);
    GConfig->LoadFile(TestFile);
    auto* Reloaded = NewObject<URushlineUserSettings>();
    Reloaded->LoadSettings();
    TestTrue(TEXT("Preferences round-trip through disk"), Reloaded->GetAppliedPreferences() == Value);
    TestEqual(TEXT("Mouse binding round-trips"), RushlineBindings::GetKey(Reloaded->GetAppliedPreferences().KeyBindings, TEXT("Jump")), EKeys::ThumbMouseButton);
    auto Replaced = Value.KeyBindings;
    RushlineBindings::Assign(Replaced, TEXT("Jump"), EKeys::R, false);
    TestEqual(TEXT("Replace transfers key"), RushlineBindings::GetKey(Replaced, TEXT("Jump")), EKeys::R);
    TestEqual(TEXT("Replace explicitly unbinds old action"), RushlineBindings::GetKey(Replaced, TEXT("Reload")), EKeys::Invalid);
    Replaced.Add(TEXT("NotAnAction"), EKeys::K);
    RushlineBindings::Validate(Replaced);
    TestFalse(TEXT("Unknown IDs are discarded"), Replaced.Contains(TEXT("NotAnAction")));
    Replaced.Add(TEXT("Jump"), EKeys::W);
    RushlineBindings::Validate(Replaced);
    TestTrue(TEXT("Conflicting saved bindings recover to defaults"), Replaced.IsEmpty());
    TestEqual(TEXT("Native resolution survives preference save"), Reloaded->GetScreenResolution(), FIntPoint(1600, 900));
    Reloaded->ResetPendingPreferences();
    TestTrue(TEXT("Reset remains pending"), Reloaded->HasPendingChanges());
    TestTrue(TEXT("Reset stages factory bindings"), Reloaded->GetPendingPreferences().KeyBindings.IsEmpty());
    TestEqual(TEXT("Reset retains saved volume until apply"), Reloaded->GetAppliedPreferences().MasterVolume, .4f);
    Value.MouseSensitivity = -10.f;
    Value.BaseFOV = 999.f;
    Value.MasterVolume = 9.f;
    Reloaded->SetPendingPreferences(Value);
    TestEqual(TEXT("Invalid sensitivity clamped"), Reloaded->GetPendingPreferences().MouseSensitivity, .01f);
    TestEqual(TEXT("Invalid FOV clamped"), Reloaded->GetPendingPreferences().BaseFOV, 110.f);
    TestEqual(TEXT("Invalid volume clamped"), Reloaded->GetPendingPreferences().MasterVolume, 1.f);
    FRushlinePreferences Legacy;
    Legacy.KeyBindings.Add(TEXT("Jump"), EKeys::Two);
    Legacy.KeyBindings.Add(TEXT("CycleWeapon"), EKeys::G);
    FString SavedPreferences;
    FRushlinePreferences::StaticStruct()->ExportText(SavedPreferences, &Legacy, nullptr, nullptr, PPF_None, nullptr);
    const FString Section = URushlineUserSettings::StaticClass()->GetPathName();
    GConfig->SetString(*Section, TEXT("Preferences"), *SavedPreferences, TestFile);
    GConfig->SetInt(*Section, TEXT("PreferencesVersion"), 4, TestFile);
    auto* Migrated = NewObject<URushlineUserSettings>();
    Migrated->LoadSettings();
    const auto& Keys = Migrated->GetAppliedPreferences().KeyBindings;
    TestEqual(TEXT("Prior use of a slot key survives migration"), RushlineBindings::GetKey(Keys, TEXT("Jump")), EKeys::Two);
    TestEqual(TEXT("New rifle binding can be assigned by that player"), RushlineBindings::GetKey(Keys, TEXT("SelectRifle")), EKeys::Invalid);
    TestEqual(TEXT("Unused slot keys receive their defaults"), RushlineBindings::GetKey(Keys, TEXT("SelectPistol")), EKeys::One);
    TestFalse(TEXT("Retired cycle override is removed"), Keys.Contains(TEXT("CycleWeapon")));
    GConfig->UnloadFile(TestFile);
    IFileManager::Get().Delete(*TestFile);
    return true;
}
#endif

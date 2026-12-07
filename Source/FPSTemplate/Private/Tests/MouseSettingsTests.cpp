#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "EnhancedPlayerInput.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Player/ShooterPlayerController.h"
#include "Character/ShooterCharacter.h"
#include "Combat/CombatComponent.h"
#include "Input/RushlineMouseSettingsModifier.h"
#include "Settings/RushlineUserSettings.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMouseSettingsTest, "Rushline.Settings.MouseModifiers",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMouseSettingsTest::RunTest(const FString& Parameters)
{
    // This fixture has no BeginPlay; allow interface ProcessEvent dispatch on its native pawn.
    TGuardValue<bool> ScriptExecutionGuard(GAllowActorScriptExecutionInEditor, true);
    const FString File = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Automation") / (FGuid::NewGuid().ToString() + TEXT(".ini")));
    IFileManager::Get().MakeDirectory(*FPaths::GetPath(File), true);
    FFileHelper::SaveStringToFile(TEXT("[/Script/DedicatedServers.RushlineUserSettings]\nVersion=5\n"), *File);
    GConfig->LoadFile(File);
    TGuardValue<FString> ConfigGuard(GGameUserSettingsIni, File);
    auto* Settings = NewObject<URushlineUserSettings>();
    Settings->LoadSettings();
    TGuardValue<TObjectPtr<UGameUserSettings>> SettingsGuard(GEngine->GameUserSettings, Settings);
    UGameInstance* Instance = NewObject<UGameInstance>(GEngine);
    Instance->InitializeStandalone();
    UWorld* World = Instance->GetWorld();
    auto* Controller = World->SpawnActor<AShooterPlayerController>();
    auto* Pawn = World->SpawnActor<AShooterCharacter>();
    Controller->Possess(Pawn);
    auto* Input = NewObject<UEnhancedPlayerInput>(Controller);
    auto* Modifier = NewObject<URushlineMouseSettingsModifier>();
    const FInputActionValue Value(FVector2D(2, -3));
    auto Sample = [&] { return Modifier->ModifyRaw_Implementation(Input, Value, .016f).Get<FVector2D>(); };
    TestEqual(TEXT("Defaults preserve baseline input"), Sample(), FVector2D(2, -3));
    auto Preferences = Settings->GetPendingPreferences();
    Preferences.MouseSensitivity = 2.f;
    Preferences.ADSSensitivity = .25f;
    Preferences.bInvertVertical = true;
    Settings->SetPendingPreferences(Preferences);
    TestEqual(TEXT("Pending edits do not change input"), Sample(), FVector2D(2, -3));
    TestTrue(TEXT("Apply saves preferences"), Settings->ApplyPendingPreferences());
    TestEqual(TEXT("Hip sensitivity and inversion compose"), Sample(), FVector2D(4, 6));
    auto* Combat = UCombatComponent::FindCombatComponent(Pawn);
    Combat->bAiming = true;
    TestEqual(TEXT("ADS multiplier is relative to hip sensitivity"), Sample(), FVector2D(1, 1.5));
    Combat->bAiming = false;
    TestEqual(TEXT("Leaving ADS restores hip sensitivity"), Sample(), FVector2D(4, 6));
    Settings->ResetPendingPreferences();
    Settings->DiscardPendingPreferences();
    TestEqual(TEXT("Discard preserves applied input"), Sample(), FVector2D(4, 6));
    TestEqual(TEXT("Unsupported action type is preserved"), Modifier->ModifyRaw_Implementation(Input, FInputActionValue(3.f), .016f).Get<float>(), 3.f);
    Preferences.bToggleAim = true;
    Settings->SetPendingPreferences(Preferences);
    TestTrue(TEXT("Toggle mode saved"), Settings->ApplyPendingPreferences());
    Pawn->Input_Aim_Pressed();
    TestTrue(TEXT("Toggle press starts aim"), Combat->bAiming);
    Pawn->Input_Aim_Released();
    TestTrue(TEXT("Toggle release retains aim"), Combat->bAiming);
    Pawn->Input_Aim_Pressed();
    TestFalse(TEXT("Second toggle press exits aim"), Combat->bAiming);
    Preferences.bToggleAim = false;
    Settings->SetPendingPreferences(Preferences);
    TestTrue(TEXT("Hold mode saved"), Settings->ApplyPendingPreferences());
    Pawn->Input_Aim_Pressed();
    TestTrue(TEXT("Hold press starts aim"), Combat->bAiming);
    Pawn->Input_Aim_Released();
    TestFalse(TEXT("Hold release exits aim"), Combat->bAiming);
    Pawn->Input_Aim_Pressed();
    Pawn->ReleaseAimForUI();
    TestFalse(TEXT("UI cancellation releases aim"), Combat->bAiming);

    auto* Movement = Pawn->GetCharacterMovement();
    Movement->GetNavAgentPropertiesRef().bCanCrouch = true;
    Preferences.bToggleCrouch = false;
    Settings->SetPendingPreferences(Preferences);
    TestTrue(TEXT("Hold crouch saved"), Settings->ApplyPendingPreferences());
    Controller->Input_Crouch();
    TestTrue(TEXT("Hold crouch press requests crouch"), Movement->bWantsToCrouch);
    Controller->ReleaseHeldCrouch();
    TestFalse(TEXT("Hold crouch release stands up"), Movement->bWantsToCrouch);
    Controller->Input_Crouch();
    Controller->StopLocalWeaponFeedback();
    TestFalse(TEXT("Menu cleanup releases held crouch"), Movement->bWantsToCrouch);
    Controller->Input_Crouch();
    Pawn->Input_Aim_Pressed();
    Pawn->EnableGameActions_Implementation(false);
    TestFalse(TEXT("Disabled actions release crouch"), Movement->bWantsToCrouch);
    TestFalse(TEXT("Disabled actions release aim"), Combat->bAiming);
    Pawn->Input_Aim_Pressed();
    Controller->Input_Crouch();
    TestFalse(TEXT("Disabled actions block aim"), Combat->bAiming);
    TestFalse(TEXT("Disabled actions block crouch"), Movement->bWantsToCrouch);
    Pawn->EnableGameActions_Implementation(true);

    Preferences.bToggleCrouch = true;
    Preferences.bToggleAim = true;
    Settings->SetPendingPreferences(Preferences);
    TestTrue(TEXT("Toggle controls saved"), Settings->ApplyPendingPreferences());
    Controller->Input_Crouch();
    Controller->ReleaseHeldCrouch();
    TestTrue(TEXT("Toggle crouch survives key release"), Movement->bWantsToCrouch);
    Controller->Input_Crouch();
    TestFalse(TEXT("Second crouch press stands up"), Movement->bWantsToCrouch);
    Pawn->Input_Aim_Pressed();
    Pawn->Input_Aim_Released();
    Controller->OnApplicationActivationChanged(false);
    TestFalse(TEXT("Focus loss releases toggled aim"), Combat->bAiming);
    Controller->OnApplicationActivationChanged(true);

    Preferences.bToggleCrouch = false;
    Settings->SetPendingPreferences(Preferences);
    TestTrue(TEXT("Hold crouch restored"), Settings->ApplyPendingPreferences());
    Controller->Input_Crouch();
    Preferences.bToggleCrouch = true;
    Settings->SetPendingPreferences(Preferences);
    TestTrue(TEXT("Changed mode while crouch held"), Settings->ApplyPendingPreferences());
    Controller->ReleaseHeldCrouch();
    TestFalse(TEXT("Release uses mode captured at press"), Movement->bWantsToCrouch);
    Preferences.bToggleCrouch = false;
    Settings->SetPendingPreferences(Preferences);
    TestTrue(TEXT("Hold mode saved for unpossess"), Settings->ApplyPendingPreferences());
    Controller->Input_Crouch();
    Controller->UnPossess();
    TestFalse(TEXT("Unpossess releases old pawn crouch"), Movement->bWantsToCrouch);
    TestFalse(TEXT("Unpossess clears held input state"), Controller->bHoldingCrouch);
    Instance->Shutdown(); World->DestroyWorld(false); GEngine->DestroyWorldContext(World);
    GConfig->UnloadFile(File);
    IFileManager::Get().Delete(*File);
    return true;
}
#endif

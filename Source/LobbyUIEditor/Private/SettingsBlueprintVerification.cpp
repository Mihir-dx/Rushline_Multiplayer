#include "Misc/AutomationTest.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Blueprint/WidgetTree.h"
#include "Blueprint/WidgetBlueprintGeneratedClass.h"
#include "WidgetBlueprint.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "UObject/UnrealType.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/CheckBox.h"
#include "Components/ComboBoxString.h"
#include "Components/SpinBox.h"
#include "Components/TextBlock.h"
#include "Components/WidgetSwitcher.h"
#include "UI/Settings/RushlineSettingsControls.h"
#include "UI/Settings/RushlineSettingsScreen.h"
#include "UI/Settings/RushlineSettingsUIConfig.h"
#include "UI/Settings/RushlineSettingsLauncher.h"
#include "Settings/RushlineBindings.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSettingsBlueprintVerification, "Rushline.Settings.DesignerBlueprints",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSettingsBlueprintVerification::RunTest(const FString& Parameters)
{
    const FString Folder = TEXT("/Game/DedicatedServers/Portal/Design/Settings/");
    UWidgetBlueprint* ScreenBP = nullptr;
    for (const TCHAR* Name : {TEXT("Screen"), TEXT("Launcher"), TEXT("Number"), TEXT("Toggle"), TEXT("Choice"),
        TEXT("Binding"), TEXT("Reference"), TEXT("Action"), TEXT("PrimaryAction"), TEXT("Tab")})
    {
        auto* BP = LoadObject<UWidgetBlueprint>(nullptr, *(Folder + TEXT("WBP_Settings") + Name));
        if (!TestNotNull(Name, BP) || !TestNotNull(TEXT("Authored widget tree"), BP->WidgetTree.Get())) return false;
        TestNotNull(TEXT("Designer root is saved in asset"), BP->WidgetTree->RootWidget.Get());
        TestEqual(TEXT("No per-frame property bindings"), BP->Bindings.Num(), 0);
        BP->WidgetTree->ForEachWidget([this](UWidget* Widget)
        {
            if (auto* Property = FindFProperty<FStructProperty>(Widget->GetClass(), TEXT("Font")))
                if (Property->Struct == FSlateFontInfo::StaticStruct())
                    TestNotNull(TEXT("Saved text uses a persistent font asset"), Property->ContainerPtrToValuePtr<FSlateFontInfo>(Widget)->FontObject.Get());
        });
        FKismetEditorUtilities::CompileBlueprint(BP);
        if (!TestTrue(TEXT("Saved Blueprint compiles"), BP->Status != BS_Error)) return false;
        auto* CDO = BP->GeneratedClass->GetDefaultObject();
        auto* Tick = FindFProperty<FEnumProperty>(CDO->GetClass(), TEXT("TickFrequency"));
        if (TestNotNull(TEXT("Tick frequency property"), Tick))
            TestEqual(TEXT("Settings widget tick disabled"), Tick->GetUnderlyingProperty()->GetUnsignedIntPropertyValue(Tick->ContainerPtrToValuePtr<void>(CDO)), uint64(EWidgetTickFrequency::Never));
        if (FString(Name) == TEXT("Screen")) ScreenBP = BP;
    }
    for (const bool bReference : {false, true})
    {
        const FString Prefix = bReference ? TEXT("Reference_") : TEXT("Binding_");
        for (const auto& Binding : RushlineBindings::Catalog())
        {
            const FString Name = Prefix + Binding.Id.ToString();
            const auto* Row = Cast<URushlineSettingsControl>(ScreenBP->WidgetTree->FindWidget(*Name));
            if (!TestNotNull(*Name, Row)) return false;
            TestTrue(*Name, Row->BindingId == Binding.Id && Row->Setting == ERushlineSetting::Binding &&
                Row->bReadOnlyBinding == bReference);
        }
        TestNull(TEXT("Legacy cycling row removed"), ScreenBP->WidgetTree->FindWidget(*(Prefix + TEXT("CycleWeapon"))));
    }
    auto* ConfiguredClass = GetDefault<URushlineSettingsUIConfig>()->LauncherClass.LoadSynchronous();
    if (!TestNotNull(TEXT("Configured launcher asset"), ConfiguredClass)) return false;
    TestTrue(TEXT("Launcher uses saved Blueprint"), ConfiguredClass->HasAnyClassFlags(CLASS_CompiledFromBlueprint));
    auto* Defaults = ScreenBP->GeneratedClass->GetDefaultObject<URushlineSettingsScreen>();
    TestNotNull(TEXT("Authored interface test sound"), Defaults->InterfaceTestSound.Get());
    TestNotNull(TEXT("Authored effects test sound"), Defaults->EffectsTestSound.Get());

    // Compile an unsaved copy with changed Designer data; never alter the user's saved assets.
    auto* Package = CreatePackage(*(TEXT("/Temp/SettingsDesigner_") + FGuid::NewGuid().ToString(EGuidFormats::Digits)));
    auto* Variant = CastChecked<UWidgetBlueprint>(FKismetEditorUtilities::CreateBlueprint(UUserWidget::StaticClass(), Package,
        TEXT("WBP_DesignerVariant"), BPTYPE_Normal, UWidgetBlueprint::StaticClass(), UWidgetBlueprintGeneratedClass::StaticClass()));
    Variant->WidgetTree->Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors);
    Variant->WidgetTree = DuplicateObject<UWidgetTree>(ScreenBP->WidgetTree, Variant, TEXT("WidgetTree"));
    Variant->ParentClass = URushlineSettingsScreen::StaticClass();
    auto* AuthoredRoot = CastChecked<UBorder>(Variant->WidgetTree->RootWidget);
    const FLinearColor CustomColor(.12f, .25f, .4f, 1.f);
    AuthoredRoot->SetBrushColor(CustomColor);
    AuthoredRoot->SetPadding(FMargin(17.f));
    CastChecked<UTextBlock>(Variant->WidgetTree->FindWidget(TEXT("Title")))->SetText(FText::FromString(TEXT("MY SETTINGS")));
    auto* AuthoredNumber = CastChecked<URushlineSettingsControl>(Variant->WidgetTree->FindWidget(TEXT("Setting_MouseSensitivity")));
    AuthoredNumber->Label = FText::FromString(TEXT("My sensitivity label"));
    AuthoredNumber->Minimum = .2f; AuthoredNumber->Maximum = 5.f; AuthoredNumber->Step = .05f;
    FKismetEditorUtilities::CompileBlueprint(Variant);
    if (!TestTrue(TEXT("Designer variant compiles"), Variant->Status != BS_Error)) return false;

    const FString ConfigFile = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Automation") / (FGuid::NewGuid().ToString() + TEXT(".ini")));
    IFileManager::Get().MakeDirectory(*FPaths::GetPath(ConfigFile), true);
    FFileHelper::SaveStringToFile(TEXT("[SectionsToSave]\nbCanSaveAllSections=True\n[/Script/DedicatedServers.RushlineUserSettings]\nVersion=5\n"), *ConfigFile);
    TGuardValue<FString> ConfigGuard(GGameUserSettingsIni, ConfigFile);
    GConfig->LoadFile(ConfigFile);
    struct FConfigCleanup { FString Path; ~FConfigCleanup() { GConfig->UnloadFile(Path); IFileManager::Get().Delete(*Path); } } ConfigCleanup{ConfigFile};
    auto* Settings = NewObject<URushlineUserSettings>();
    Settings->SetToDefaults();
    TGuardValue<TObjectPtr<UGameUserSettings>> SettingsGuard(GEngine->GameUserSettings, Settings);
    struct FFixture
    {
        UGameInstance* Instance = NewObject<UGameInstance>(GEngine);
        UWorld* World = nullptr;
        FFixture() { Instance->InitializeStandalone(); World = Instance->GetWorld(); }
        ~FFixture() { Instance->Shutdown(); World->DestroyWorld(false); GEngine->DestroyWorldContext(World); }
    } Fixture;
    for (int32 Pass = 0; Pass < 2; ++Pass)
    {
        auto* Screen = CreateWidget<URushlineSettingsScreen>(Fixture.Instance, Variant->GeneratedClass.Get());
        auto Slate = Screen->TakeWidget();
        Screen->SetEditingActive(true);
        auto* Root = CastChecked<UBorder>(Screen->WidgetTree->RootWidget);
        TestEqual(TEXT("Designer color survives construction"), Root->GetBrushColor(), CustomColor);
        TestEqual(TEXT("Designer padding survives construction"), Root->GetPadding().Left, 17.f);
        TestEqual(TEXT("Designer title survives construction"), CastChecked<UTextBlock>(Screen->GetWidgetFromName(TEXT("Title")))->GetText().ToString(), FString(TEXT("MY SETTINGS")));
        TestEqual(TEXT("Ten authored pages including Credits"), Screen->Pages->GetChildrenCount(), 10);
        auto* Row = CastChecked<URushlineSettingsControl>(Screen->GetWidgetFromName(TEXT("Setting_MouseSensitivity")));
        auto* Number = CastChecked<USpinBox>(Row->GetWidgetFromName(TEXT("NumberInput")));
        TestEqual(TEXT("Instance label survives construction"), CastChecked<UTextBlock>(Row->GetWidgetFromName(TEXT("LabelText")))->GetText().ToString(), FString(TEXT("My sensitivity label")));
        TestEqual(TEXT("Instance numeric minimum"), Number->GetMinValue(), .2f);
        TestEqual(TEXT("Instance numeric maximum"), Number->GetMaxValue(), 5.f);
        TestEqual(TEXT("Instance numeric step"), Number->GetDelta(), .05f);
        Number->OnValueChanged.Broadcast(2.25f);
        TestEqual(TEXT("Number event edits pending value"), Settings->GetPendingPreferences().MouseSensitivity, 2.25f);
        TestEqual(TEXT("Number event leaves applied value alone"), Settings->GetAppliedPreferences().MouseSensitivity, 1.f);
        auto Click = [Screen](const TCHAR* Name)
        {
            auto* Action = CastChecked<URushlineSettingsActionWidget>(Screen->GetWidgetFromName(Name));
            CastChecked<UButton>(Action->GetWidgetFromName(TEXT("ActionButton")))->OnClicked.Broadcast();
        };
        Click(TEXT("Tab_Credits"));
        auto* Credits = Screen->GetWidgetFromName(TEXT("EmbeddedCredits"));
        if (!TestNotNull(TEXT("Credits widget exists in Settings"), Credits)) return false;
        TestTrue(TEXT("Credits tab selects the embedded page"), Screen->Pages->GetActiveWidget() == Credits);
        TestFalse(TEXT("Credits has no category defaults"), Screen->GetWidgetFromName(TEXT("Defaults"))->GetIsEnabled());
        Click(TEXT("Tab_Interface"));
        TestEqual(TEXT("Return from Credits to Interface"), Screen->Pages->GetActiveWidgetIndex(), 8);
        Click(TEXT("Tab_0"));
        Click(TEXT("Discard"));
        TestEqual(TEXT("Discard updates visible control"), Number->GetValue(), 1.f);
        auto* ToggleRow = CastChecked<URushlineSettingsControl>(Screen->GetWidgetFromName(TEXT("Setting_InvertVertical")));
        CastChecked<UCheckBox>(ToggleRow->GetWidgetFromName(TEXT("ToggleInput")))->OnCheckStateChanged.Broadcast(true);
        TestTrue(TEXT("Toggle event edits model"), Settings->GetPendingPreferences().bInvertVertical);
        Click(TEXT("Tab_2"));
        TestEqual(TEXT("Authored tab selects Graphics"), Screen->Pages->GetActiveWidgetIndex(), 2);
        Click(TEXT("OpenUpscaling"));
        TestEqual(TEXT("Authored navigation selects Upscaling"), Screen->Pages->GetActiveWidgetIndex(), 5);
        auto* ChoiceRow = CastChecked<URushlineSettingsControl>(Screen->GetWidgetFromName(TEXT("Setting_UpscalingMethod")));
        CastChecked<UComboBoxString>(ChoiceRow->GetWidgetFromName(TEXT("ChoiceInput")))->SetSelectedIndex(1);
        TestEqual(TEXT("Choice event selects TSR"), Settings->GetPendingPreferences().Video.Upscaling.Method, 1);
        Click(TEXT("Apply"));
        TestTrue(TEXT("Apply commits toggle"), Settings->GetAppliedPreferences().bInvertVertical);
        TestFalse(TEXT("Apply clears dirty state"), Settings->HasPendingChanges());
        auto* Reloaded = NewObject<URushlineUserSettings>(); Reloaded->LoadSettings();
        TestTrue(TEXT("Applied control survives preferences reload"), Reloaded->GetAppliedPreferences().bInvertVertical);
        TestEqual(TEXT("Tab switches retain the same control instance"), Screen->GetWidgetFromName(TEXT("Setting_MouseSensitivity")), static_cast<UWidget*>(Row));
        // Restore the isolated fixture for the second construction pass.
        auto P = Settings->GetAppliedPreferences(); P.bInvertVertical = false; Settings->SetPendingPreferences(P); Settings->ApplyPendingPreferences();
        Screen->SetEditingActive(false);
        Screen->ReleaseSlateResources(true);
    }
    return true;
}

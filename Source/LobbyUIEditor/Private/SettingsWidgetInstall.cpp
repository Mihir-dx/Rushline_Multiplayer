#include "SettingsWidgetBuilder.h"
#include "UI/Settings/RushlineTelemetry.h"
#include "Components/WrapBox.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/PackageName.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Blueprint/WidgetTree.h"
#include "Blueprint/WidgetBlueprintGeneratedClass.h"
#include "WidgetBlueprint.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "UObject/SavePackage.h"
#include "UObject/UnrealType.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/ButtonSlot.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/CheckBox.h"
#include "Components/ComboBoxString.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/ScrollBox.h"
#include "Components/SizeBox.h"
#include "Components/SpinBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Components/WidgetSwitcher.h"
#include "Engine/Font.h"
#include "Sound/SoundBase.h"
#include "UI/Settings/RushlineSettingsControls.h"
#include "UI/Settings/RushlineSettingsScreen.h"
#include "UI/Settings/RushlineSettingsLauncher.h"
#include "Settings/RushlineBindings.h"
#include "SettingsWidgetDefaults.h"

namespace SettingsWidgetBuilder
{
    using E = ERushlineSetting;
    using A = ERushlineSettingsAction;
    const FString Folder = TEXT("/Game/DedicatedServers/Portal/Design/Settings/");
    UFont* SettingsFont = nullptr;
    TMap<FString, UWidgetBlueprint*> Templates;

    template<typename T> T* W(UWidgetBlueprint* BP, const FString& Name)
    {
        return BP->WidgetTree->ConstructWidget<T>(T::StaticClass(), *Name);
    }
    UWidgetBlueprint* Existing(const FString& Name)
    {
        return FPackageName::DoesPackageExist(Folder + Name) ? LoadObject<UWidgetBlueprint>(nullptr, *(Folder + Name)) : nullptr;
    }
    UWidgetBlueprint* Create(const FString& Name, UClass* Parent)
    {
        UPackage* Package = CreatePackage(*(Folder + Name));
        auto* BP = CastChecked<UWidgetBlueprint>(FKismetEditorUtilities::CreateBlueprint(Parent, Package, *Name,
            BPTYPE_Normal, UWidgetBlueprint::StaticClass(), UWidgetBlueprintGeneratedClass::StaticClass()));
        FAssetRegistryModule::AssetCreated(BP);
        return BP;
    }
    bool Save(UWidgetBlueprint* BP)
    {
        FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(BP);
        FKismetEditorUtilities::CompileBlueprint(BP);
        if (BP->Status == BS_Error || !BP->GeneratedClass) return false;
        if (BP->GetOutermost()->GetName().StartsWith(Folder))
        {
            auto* CDO = CastChecked<UUserWidget>(BP->GeneratedClass->GetDefaultObject());
            CDO->DesignSizeMode = EDesignPreviewSizeMode::Custom;
            CDO->DesignTimeSize = BP->GetName().Contains(TEXT("Screen")) || BP->GetName().Contains(TEXT("Launcher")) ? FVector2D(1600,900) : FVector2D(1000,55);
            CDO->SetIsFocusable(BP->GetName().Contains(TEXT("Screen")) || BP->GetName().Contains(TEXT("Launcher")));
            if (auto* Tick = FindFProperty<FEnumProperty>(CDO->GetClass(), TEXT("TickFrequency")))
                Tick->GetUnderlyingProperty()->SetIntPropertyValue(Tick->ContainerPtrToValuePtr<void>(CDO), uint64(EWidgetTickFrequency::Never));
        }
        BP->MarkPackageDirty();
        FSavePackageArgs Args; Args.TopLevelFlags = RF_Public | RF_Standalone; Args.SaveFlags = SAVE_NoError;
        return UPackage::SavePackage(BP->GetOutermost(), BP,
            *FPackageName::LongPackageNameToFilename(BP->GetOutermost()->GetName(), FPackageName::GetAssetPackageExtension()), Args);
    }
    UTextBlock* Text(UWidgetBlueprint* BP, const FString& Name, const FString& Value, int32 Size = 13)
    {
        auto* T = W<UTextBlock>(BP, Name); T->SetText(FText::FromString(Value)); T->SetAutoWrapText(true);
        T->SetFont(FSlateFontInfo(SettingsFont, Size, TEXT("Orbitron-Medium")));
        T->SetColorAndOpacity(RushlineSettingsStyle::Color(TEXT("F0F2F1FF"))); return T;
    }
    UBorder* Border(UWidgetBlueprint* BP, const FString& Name, const TCHAR* Color, FMargin Padding)
    {
        auto* B = W<UBorder>(BP, Name); B->SetBrush(FSlateColorBrush(FLinearColor::White));
        B->SetBrushColor(RushlineSettingsStyle::Color(Color)); B->SetPadding(Padding); return B;
    }
    UVerticalBoxSlot* Add(UVerticalBox* Box, UWidget* Child, FMargin Padding = FMargin(0, 6))
    {
        auto* Slot = Box->AddChildToVerticalBox(Child); Slot->SetPadding(Padding); return Slot;
    }
    UButton* Button(UWidgetBlueprint* BP, const FString& Name, bool bPrimary = false)
    {
        auto* B = W<UButton>(BP, Name); B->SetStyle(bPrimary ? RushlineSettingsStyle::PrimaryButton() : RushlineSettingsStyle::Button());
        return B;
    }
    void ButtonContent(UButton* Button, UWidget* Child)
    {
        auto* Slot = CastChecked<UButtonSlot>(Button->AddChild(Child));
        Slot->SetPadding(FMargin(16, 10)); Slot->SetHorizontalAlignment(HAlign_Center); Slot->SetVerticalAlignment(VAlign_Center);
    }
    void Presentation(UWidgetBlueprint* BP)
    {
        BP->WidgetTree->ForEachWidget([BP](UWidget* Widget)
        {
            if (auto* TextWidget = Cast<UTextBlock>(Widget))
                if (BP->ParentClass == URushlineSettingsActionWidget::StaticClass())
                {
                    TextWidget->SetAutoWrapText(false);
                    TextWidget->SetColorAndOpacity(FSlateColor::UseForeground());
                }
            if (auto* Input = Cast<USpinBox>(Widget))
            {
                Input->SetMinFractionalDigits(0); Input->SetMaxFractionalDigits(2);
                Input->SetForegroundColor(RushlineSettingsStyle::Color(TEXT("F0F2F1FF")));
            }
            if (auto* Input = Cast<UCheckBox>(Widget)) Input->SetWidgetStyle(RushlineSettingsStyle::CheckBox());
            if (auto* Input = Cast<UComboBoxString>(Widget))
            {
                if (auto* Property = FindFProperty<FStructProperty>(Input->GetClass(), TEXT("ForegroundColor")))
                    *Property->ContainerPtrToValuePtr<FSlateColor>(Input) = RushlineSettingsStyle::Color(TEXT("F0F2F1FF"));
                auto Style = Input->GetItemStyle();
                Style.SetTextColor(RushlineSettingsStyle::Color(TEXT("F0F2F1FF")));
                Input->SetItemStyle(Style);
            }
        });
    }
    UWidgetBlueprint* ActionTemplate(const FString& Name, bool bPrimary, bool bTab)
    {
        if (auto* BP = Existing(Name)) return BP;
        auto* BP = Create(Name, URushlineSettingsActionWidget::StaticClass());
        auto* Box = W<UVerticalBox>(BP,TEXT("ActionRoot")); BP->WidgetTree->RootWidget = Box;
        auto* B = Button(BP, TEXT("ActionButton"), bPrimary);
        ButtonContent(B, Text(BP,TEXT("LabelText"),TEXT("Action")));
        Add(Box,B,FMargin(0))->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
        if (bTab)
        {
            auto* Size = W<USizeBox>(BP,TEXT("SelectionHeight")); Size->SetHeightOverride(3);
            auto* Mark = Border(BP,TEXT("SelectionMarker"),TEXT("D6DF55FF"),FMargin(0));
            Size->AddChild(Mark); Add(Box,Size,FMargin(0));
        }
        Presentation(BP);
        return Save(BP) ? BP : nullptr;
    }
    UWidgetBlueprint* ControlTemplate(const FString& Kind)
    {
        const FString Name = TEXT("WBP_Settings") + Kind;
        if (auto* BP = Existing(Name)) return BP;
        auto* BP = Create(Name, URushlineSettingsControl::StaticClass());
        auto* Row = W<UHorizontalBox>(BP,TEXT("Row")); BP->WidgetTree->RootWidget = Row;
        auto* LabelSlot = Row->AddChildToHorizontalBox(Text(BP,TEXT("LabelText"),TEXT("Setting")));
        LabelSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill)); LabelSlot->SetVerticalAlignment(VAlign_Center); LabelSlot->SetPadding(FMargin(0,0,20,0));
        auto* Size = W<USizeBox>(BP,TEXT("ValueWidth")); Size->SetWidthOverride(240);
        Row->AddChildToHorizontalBox(Size)->SetVerticalAlignment(VAlign_Center);
        if (Kind == TEXT("Number"))
        {
            auto* Input = W<USpinBox>(BP,TEXT("NumberInput")); Input->SetWidgetStyle(RushlineSettingsStyle::SpinBox());
            Input->SetFont(FSlateFontInfo(SettingsFont,13,TEXT("Orbitron-Medium"))); Input->SetMinValue(0); Input->SetMaxValue(100);
            Input->SetDelta(1); Size->AddChild(Input);
        }
        else if (Kind == TEXT("Toggle"))
        {
            auto* Input = W<UCheckBox>(BP,TEXT("ToggleInput")); Input->SetWidgetStyle(RushlineSettingsStyle::CheckBox()); Size->AddChild(Input);
        }
        else if (Kind == TEXT("Choice"))
        {
            auto* Input = W<UComboBoxString>(BP,TEXT("ChoiceInput"));
            // UComboBoxString exposes its font as a construction-only property in UE 5.5.
            if (auto* FontProperty = FindFProperty<FStructProperty>(Input->GetClass(), TEXT("Font")))
                *FontProperty->ContainerPtrToValuePtr<FSlateFontInfo>(Input) = FSlateFontInfo(SettingsFont,13,TEXT("Orbitron-Medium"));
            FComboBoxStyle Style = FCoreStyle::Get().GetWidgetStyle<FComboBoxStyle>("ComboBox");
            Style.SetComboButtonStyle(FComboButtonStyle(Style.ComboButtonStyle).SetButtonStyle(RushlineSettingsStyle::Button()));
            Input->SetWidgetStyle(Style); Input->SetContentPadding(FMargin(12,8)); Size->AddChild(Input);
        }
        else
        {
            auto* Value = Text(BP,TEXT("BindingText"),TEXT("Key"));
            if (Kind == TEXT("Binding")) { auto* B = Button(BP,TEXT("BindingButton")); ButtonContent(B,Value); Size->AddChild(B); }
            else Size->AddChild(Value);
        }
        Presentation(BP);
        return Save(BP) ? BP : nullptr;
    }
    URushlineSettingsActionWidget* Action(UWidgetBlueprint* BP, const FString& Name, A Id, const FString& Label, bool bPrimary = false, bool bTab = false)
    {
        auto* Template = Templates[bTab ? TEXT("Tab") : bPrimary ? TEXT("Primary") : TEXT("Action")];
        auto* Item = BP->WidgetTree->ConstructWidget<URushlineSettingsActionWidget>(Template->GeneratedClass.Get(), *Name);
        Item->Action = Id; Item->Label = FText::FromString(Label); return Item;
    }
    URushlineSettingsControl* Control(UWidgetBlueprint* BP, UVerticalBox* Page, const FString& Kind, E Id, const FString& Label, const TArray<FText>& Choices = {})
    {
        auto* Item = BP->WidgetTree->ConstructWidget<URushlineSettingsControl>(Templates[Kind]->GeneratedClass.Get(),
            *FString::Printf(TEXT("Setting_%s"), *StaticEnum<E>()->GetNameStringByValue(int64(Id))));
        Item->Setting = Id; Item->Label = FText::FromString(Label); Item->ChoiceLabels = Choices; Add(Page,Item);
        return Item;
    }
    void Number(UWidgetBlueprint* BP, UVerticalBox* Page, E Id, const FString& Label, float Min, float Max, float Step=1)
    {
        auto* Item = Control(BP,Page,TEXT("Number"),Id,Label);
        Item->Minimum = Min; Item->Maximum = Max; Item->Step = Step;
    }
    TArray<FText> Labels(std::initializer_list<const TCHAR*> Values)
    {
        TArray<FText> Result; for (auto Value:Values) Result.Add(FText::FromString(Value)); return Result;
    }
    void Note(UWidgetBlueprint* BP,UVerticalBox* Page,const FString& Name,const FString& Value)
    { Add(Page,Text(BP,Name,Value,12),FMargin(0,0,0,16)); }
    UVerticalBox* Page(UWidgetBlueprint* BP,UWidgetSwitcher* Pages,const FString& Name)
    {
        auto* Scroll = W<UScrollBox>(BP,TEXT("Scroll_")+Name); auto* Box=W<UVerticalBox>(BP,TEXT("Page_")+Name);
        Scroll->AddChild(Box); Pages->AddChild(Scroll); return Box;
    }
    UWidgetBlueprint* Screen()
    {
        if(auto* BP=Existing(TEXT("WBP_SettingsScreen"))) return BP;
        auto* BP=Create(TEXT("WBP_SettingsScreen"),URushlineSettingsScreen::StaticClass());
        auto* Root=Border(BP,TEXT("SettingsSurface"),TEXT("1E2223FA"),FMargin(28)); BP->WidgetTree->RootWidget=Root;
        auto* Layout=W<UVerticalBox>(BP,TEXT("Layout")); Root->SetContent(Layout);
        Add(Layout,Text(BP,TEXT("Title"),TEXT("SETTINGS"),27),FMargin(0,0,0,20));
        auto* Tabs=W<UHorizontalBox>(BP,TEXT("Tabs")); Add(Layout,Tabs,FMargin(0));
        const TArray<FString> Names={TEXT("Controls"),TEXT("Display"),TEXT("Graphics"),TEXT("Audio"),TEXT("Gameplay & Interface")};
        for(int32 I=0;I<5;++I)
        {
            auto* Slot=Tabs->AddChildToHorizontalBox(Action(BP,FString::Printf(TEXT("Tab_%d"),I),A(I),Names[I],false,true));
            Slot->SetSize(FSlateChildSize(ESlateSizeRule::Fill)); Slot->SetPadding(FMargin(3,0));
        }
        auto* Pages=W<UWidgetSwitcher>(BP,TEXT("Pages")); Add(Layout,Pages,FMargin(0,20))->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
        auto* Controls=Page(BP,Pages,TEXT("Controls"));
        Note(BP,Controls,TEXT("ControlsHelp"),TEXT("Control preferences take effect on Apply. Release held inputs before testing a new aim or crouch mode."));
        Number(BP,Controls,E::MouseSensitivity,TEXT("Mouse sensitivity multiplier"),.01f,100.f,.01f);
        Number(BP,Controls,E::ADSSensitivity,TEXT("ADS sensitivity multiplier"),.01f,100.f,.01f);
        Control(BP,Controls,TEXT("Toggle"),E::InvertVertical,TEXT("Invert vertical look"));
        Control(BP,Controls,TEXT("Toggle"),E::ToggleAim,TEXT("Toggle aim"));
        Control(BP,Controls,TEXT("Toggle"),E::ToggleCrouch,TEXT("Toggle crouch"));
        Add(Controls,Action(BP,TEXT("OpenBindings"),A::Bindings,TEXT("Key bindings")));
        Add(Controls,Action(BP,TEXT("OpenReference"),A::ControlsReference,TEXT("View controls reference")));
        auto* Display=Page(BP,Pages,TEXT("Display"));
        Control(BP,Display,TEXT("Choice"),E::WindowMode,TEXT("Window mode"),Labels({TEXT("Fullscreen"),TEXT("Borderless"),TEXT("Windowed")}));
        Control(BP,Display,TEXT("Choice"),E::Resolution,TEXT("Resolution"));
        const auto OffOn=Labels({TEXT("Off"),TEXT("On")});
        Control(BP,Display,TEXT("Choice"),E::VSync,TEXT("V-Sync"),OffOn);
        Note(BP,Display,TEXT("FPSHelp"),TEXT("FPS limits: 0 is Unlimited. The background limit never raises a lower active limit."));
        Number(BP,Display,E::GameplayFPS,TEXT("Gameplay FPS limit"),0,1000);
        Number(BP,Display,E::MenuFPS,TEXT("Menu / lobby FPS limit"),0,1000);
        Number(BP,Display,E::BackgroundFPS,TEXT("Background FPS limit"),0,1000);
        auto* Graphics=Page(BP,Pages,TEXT("Graphics"));
        Add(Graphics,Action(BP,TEXT("OpenUpscaling"),A::Upscaling,TEXT("Upscaling and sharpening")));
        const auto Levels=Labels({TEXT("Low"),TEXT("Medium"),TEXT("High"),TEXT("Epic")}); auto Presets=Levels; Presets.Add(FText::FromString(TEXT("Custom")));
        Control(BP,Graphics,TEXT("Choice"),E::QualityPreset,TEXT("Quality preset"),Presets);
        const TArray<FString> QualityNames={TEXT("View distance"),TEXT("Anti-aliasing"),TEXT("Shadows"),TEXT("Global illumination"),TEXT("Reflections"),TEXT("Post processing"),TEXT("Textures"),TEXT("Effects")};
        for(int32 I=0;I<QualityNames.Num();++I) Control(BP,Graphics,TEXT("Choice"),E(int32(E::ViewDistance)+I),QualityNames[I],Levels);
        Control(BP,Graphics,TEXT("Choice"),E::Shading,TEXT("Shading"),Levels);
        Control(BP,Graphics,TEXT("Choice"),E::MotionBlur,TEXT("Motion blur"),OffOn);
        auto* Audio=Page(BP,Pages,TEXT("Audio"));
        Number(BP,Audio,E::MasterVolume,TEXT("Master volume (%)"),0,100);
        Number(BP,Audio,E::MusicVolume,TEXT("Music volume (%)"),0,100);
        Number(BP,Audio,E::SFXVolume,TEXT("Sound effects volume (%)"),0,100);
        Number(BP,Audio,E::UIVolume,TEXT("Interface volume (%)"),0,100);
        Add(Audio,Action(BP,TEXT("TestEffects"),A::TestEffects,TEXT("Test sound effects")));
        Add(Audio,Action(BP,TEXT("TestInterface"),A::TestInterface,TEXT("Test interface sound")));
        auto* Gameplay=Page(BP,Pages,TEXT("Gameplay"));
        Note(BP,Gameplay,TEXT("FOVHelp"),TEXT("Field of view takes effect on Apply. Weapon aim zoom is preserved."));
        Number(BP,Gameplay,E::BaseFOV,TEXT("Base field of view (degrees)"),80,110);
        auto* Upscaling=Page(BP,Pages,TEXT("Upscaling"));
        Add(Upscaling,Action(BP,TEXT("BackGraphics"),A::Graphics,TEXT("Back to graphics quality")));
        Control(BP,Upscaling,TEXT("Choice"),E::UpscalingMethod,TEXT("Rendering method"),Labels({TEXT("Native (TAA)"),TEXT("Unreal TSR"),TEXT("AMD FSR"),TEXT("NVIDIA DLSS")}));
        Control(BP,Upscaling,TEXT("Choice"),E::UpscalingQuality,TEXT("Upscaling quality"));
        Number(BP,Upscaling,E::RenderScale,TEXT("Render scale (%)"),25,100);
        Number(BP,Upscaling,E::Sharpness,TEXT("Sharpening (%)"),0,100);
        Note(BP,Upscaling,TEXT("UpscalingStatusText"),TEXT(""));
        BP->WidgetTree->FindWidget(TEXT("UpscalingStatusText"))->SetVisibility(ESlateVisibility::Collapsed);
        for(bool bReference:{false,true})
        {
            auto* Bindings=Page(BP,Pages,bReference?TEXT("Reference"):TEXT("Bindings"));
            Add(Bindings,Action(BP,bReference?TEXT("ReferenceBack"):TEXT("BindingsBack"),A::Controls,TEXT("Back to Controls")));
            Note(BP,Bindings,bReference?TEXT("ReferenceHelp"):TEXT("BindingsHelp"),bReference?TEXT("CURRENT CONTROLS - applied bindings"):TEXT("Select a binding, then press one key or mouse button. Escape cancels capture."));
            for(const auto& Def:RushlineBindings::Catalog())
            {
                auto* Item=BP->WidgetTree->ConstructWidget<URushlineSettingsControl>(Templates[bReference?TEXT("Reference"):TEXT("Binding")]->GeneratedClass.Get(),
                    *FString::Printf(TEXT("%s_%s"),bReference?TEXT("Reference"):TEXT("Binding"),*Def.Id.ToString()));
                Item->Setting=E::Binding; Item->BindingId=Def.Id; Item->Label=Def.Label; Item->bReadOnlyBinding=bReference; Add(Bindings,Item);
            }
            if(bReference) Note(BP,Bindings,TEXT("FixedControls"),TEXT("Look: move the mouse\nCycle weapon: mouse wheel (either direction)\nMenu: Escape\nScoreboard pages: Page Up / Page Down while holding the scoreboard binding"));
        }
        Add(Layout,Text(BP,TEXT("StatusText"),TEXT("Preferences saved on this PC"),12),FMargin(0,8));
        auto* Prompt=W<UWidgetSwitcher>(BP,TEXT("PromptSwitcher")); Add(Layout,Prompt,FMargin(0));
        Prompt->AddChild(W<USizeBox>(BP,TEXT("NoPrompt")));
        auto Dialog=[&](const FString& Name,const FString& Message,std::initializer_list<TPair<A,FString>> Buttons)
        {
            auto* Box=W<UVerticalBox>(BP,TEXT("Dialog_")+Name); Prompt->AddChild(Box);
            Add(Box,Text(BP,Name,Message),FMargin(0,0,0,8)); auto* Row=W<UHorizontalBox>(BP,TEXT("Actions_")+Name); Add(Box,Row,FMargin(0));
            int32 I=0;for(const auto& Pair:Buttons) Row->AddChildToHorizontalBox(Action(BP,FString::Printf(TEXT("%s_%d"),*Name,I++),Pair.Key,Pair.Value))->SetPadding(FMargin(0,0,12,0));
        };
        Dialog(TEXT("LeaveText"),TEXT("Save your changes before leaving Settings?"),{{A::ApplyAndLeave,TEXT("Apply and leave")},{A::DiscardAndLeave,TEXT("Discard and leave")},{A::ContinueEditing,TEXT("Continue editing")}});
        Dialog(TEXT("VideoText"),TEXT("Keep this display mode?"),{{A::KeepVideo,TEXT("Keep")},{A::RevertVideo,TEXT("Revert")}});
        Dialog(TEXT("CaptureText"),TEXT("Press a key or mouse button. Escape cancels."),{});
        Dialog(TEXT("ConflictText"),TEXT("Binding conflict"),{{A::SwapBinding,TEXT("Swap")},{A::ReplaceBinding,TEXT("Replace")},{A::CancelBinding,TEXT("Cancel")}});
        Prompt->SetVisibility(ESlateVisibility::Collapsed);
        auto* Footer=W<UHorizontalBox>(BP,TEXT("Footer")); Add(Layout,Footer,FMargin(0,12,0,0));
        Footer->AddChildToHorizontalBox(Action(BP,TEXT("Back"),A::Back,TEXT("Back")))->SetPadding(FMargin(0,0,12,0));
        Footer->AddChildToHorizontalBox(Action(BP,TEXT("Apply"),A::Apply,TEXT("Apply"),true))->SetPadding(FMargin(0,0,12,0));
        Footer->AddChildToHorizontalBox(Action(BP,TEXT("Discard"),A::Discard,TEXT("Discard")))->SetPadding(FMargin(0,0,12,0));
        Footer->AddChildToHorizontalBox(Action(BP,TEXT("Defaults"),A::Defaults,TEXT("Restore category defaults")));
        if(!Save(BP)) return nullptr;
        auto* Defaults=CastChecked<URushlineSettingsScreen>(BP->GeneratedClass->GetDefaultObject());
        Defaults->InterfaceTestSound=LoadObject<USoundBase>(nullptr,TEXT("/Game/DedicatedServers/SoundsSFX/Gentle_click__soothing_and_calm.Gentle_click__soothing_and_calm"));
        Defaults->EffectsTestSound=LoadObject<USoundBase>(nullptr,TEXT("/Game/Audio/Sounds/Weapons/Pistol/Weapons_Pistol_ClipIn_01.Weapons_Pistol_ClipIn_01"));
        return Save(BP)?BP:nullptr;
    }
    UWidgetBlueprint* Launcher(UWidgetBlueprint* ScreenBP)
    {
        if(auto* BP=Existing(TEXT("WBP_SettingsLauncher"))) return BP;
        auto* BP=Create(TEXT("WBP_SettingsLauncher"),URushlineSettingsLauncher::StaticClass());
        auto* Root=W<UCanvasPanel>(BP,TEXT("LauncherLayout")); BP->WidgetTree->RootWidget=Root;
        auto* Entry=Button(BP,TEXT("Button_Settings")); ButtonContent(Entry,Text(BP,TEXT("EntryLabel"),TEXT("Settings"),13));
        auto* Slot=Root->AddChildToCanvas(Entry); Slot->SetAnchors(FAnchors(1,0)); Slot->SetAlignment(FVector2D(1,0)); Slot->SetPosition(FVector2D(-32,32)); Slot->SetAutoSize(true);
        auto* Content=Border(BP,TEXT("Content"),TEXT("020303FF"),FMargin(100,50));
        Slot=Root->AddChildToCanvas(Content); Slot->SetAnchors(FAnchors(0,0,1,1)); Slot->SetOffsets(FMargin(0)); Slot->SetZOrder(1);
        auto* Layout=W<UVerticalBox>(BP,TEXT("OverlayLayout")); Content->SetContent(Layout);
        auto* Screen=BP->WidgetTree->ConstructWidget<URushlineSettingsScreen>(ScreenBP->GeneratedClass.Get(),TEXT("Screen"));
        Add(Layout,Screen,FMargin(0))->SetSize(FSlateChildSize(ESlateSizeRule::Fill)); Content->SetVisibility(ESlateVisibility::Collapsed);
        return Save(BP)?BP:nullptr;
    }
    bool AttachToMenu(UWidgetBlueprint* Menu)
    {
        if(!Menu || !Menu->WidgetTree) return false;
        if(Menu->WidgetTree->FindWidget(TEXT("SettingsHost"))) return Menu->WidgetTree->FindWidget(TEXT("SettingsScreen")) != nullptr;
        auto* ScreenBP=Existing(TEXT("WBP_SettingsScreen"));
        auto* Pages=Cast<UWidgetSwitcher>(Menu->WidgetTree->FindWidget(TEXT("WidgetSwitcher")));
        auto* Root=Cast<UCanvasPanel>(Menu->WidgetTree->RootWidget);
        if(!ScreenBP || !Pages || !Root) return false;
        if(auto* Controls=Menu->WidgetTree->FindWidget(TEXT("ControlsPage")))
        {
            Controls->RemoveFromParent(); auto* Slot=Root->AddChildToCanvas(Controls); Slot->SetAnchors(FAnchors(0,0,1,1)); Slot->SetOffsets(FMargin(0)); Controls->SetVisibility(ESlateVisibility::Collapsed);
        }
        auto* Host=Border(Menu,TEXT("SettingsHost"),TEXT("00000000"),FMargin(160,160,160,60));
        Host->SetContent(Menu->WidgetTree->ConstructWidget<URushlineSettingsScreen>(ScreenBP->GeneratedClass.Get(),TEXT("SettingsScreen")));
        Pages->AddChild(Host);
        if(auto* Label=Cast<UTextBlock>(Menu->WidgetTree->FindWidget(TEXT("Text_ControlsButton")))) Label->SetText(FText::FromString(TEXT("SETTINGS")));
        return true;
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FInstallSettingsDesigner, "Rushline.Settings.InstallDesigner", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FInstallSettingsDesigner::RunTest(const FString& Parameters)
{
    if(!FParse::Param(FCommandLine::Get(),TEXT("InstallSettingsDesigner"))) { AddInfo(TEXT("Explicit asset installation requires -InstallSettingsDesigner.")); return true; }
    using namespace SettingsWidgetBuilder;
    SettingsFont=LoadObject<UFont>(nullptr,TEXT("/Game/UI/Foundation/Fonts/Orbitron.Orbitron"));
    if (!TestNotNull(TEXT("Settings font"), SettingsFont)) return false;
    Templates.Add(TEXT("Action"),ActionTemplate(TEXT("WBP_SettingsAction"),false,false));
    Templates.Add(TEXT("Primary"),ActionTemplate(TEXT("WBP_SettingsPrimaryAction"),true,false));
    Templates.Add(TEXT("Tab"),ActionTemplate(TEXT("WBP_SettingsTab"),false,true));
    for(const FString Kind:{TEXT("Number"),TEXT("Toggle"),TEXT("Choice"),TEXT("Binding"),TEXT("Reference")}) Templates.Add(Kind,ControlTemplate(Kind));
    for(const auto& Pair:Templates) if(!TestNotNull(*Pair.Key,Pair.Value)) return false;
    auto* ScreenBP=Screen(); if(!TestNotNull(TEXT("Designer screen"),ScreenBP)) return false;
    if(!TestNotNull(TEXT("Designer launcher"),Launcher(ScreenBP))) return false;
    auto* Menu=LoadObject<UWidgetBlueprint>(nullptr,TEXT("/Game/DedicatedServers/Portal/Design/WBP_MainMenu.WBP_MainMenu"));
    const bool bAlreadyAttached = Menu && Menu->WidgetTree && Menu->WidgetTree->FindWidget(TEXT("SettingsHost"));
    if(!TestTrue(TEXT("Main menu Settings host wired"),AttachToMenu(Menu))) return false;
    return bAlreadyAttached || TestTrue(TEXT("Main menu saved"),Save(Menu));
}

// One-time authoring migration. Existing layout, including later Designer edits, is preserved on rerun.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FInstallInterfaceWidgets, "Rushline.Settings.InstallInterface", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FInstallInterfaceWidgets::RunTest(const FString& Parameters)
{
    using namespace SettingsWidgetBuilder;
    if (!FParse::Param(FCommandLine::Get(), TEXT("InstallInterface"))) return true;
    SettingsFont = LoadObject<UFont>(nullptr, TEXT("/Game/UI/Foundation/Fonts/Orbitron.Orbitron"));
    auto* ScreenBP = Existing(TEXT("WBP_SettingsScreen"));
    auto* LauncherBP = Existing(TEXT("WBP_SettingsLauncher"));
    auto* Menu = LoadObject<UWidgetBlueprint>(nullptr, TEXT("/Game/DedicatedServers/Portal/Design/WBP_MainMenu.WBP_MainMenu"));
    if (!SettingsFont || !ScreenBP || !LauncherBP || !Menu) return false;
    auto* Tabs = Cast<UHorizontalBox>(ScreenBP->WidgetTree->FindWidget(TEXT("Tabs")));
    auto* Pages = Cast<UWidgetSwitcher>(ScreenBP->WidgetTree->FindWidget(TEXT("Pages")));
    auto* LauncherRoot = Cast<UCanvasPanel>(LauncherBP->WidgetTree->RootWidget);
    auto* MenuRoot = Cast<UCanvasPanel>(Menu->WidgetTree->RootWidget);
    if (!Tabs || !Pages || !LauncherRoot || !MenuRoot) return false;

    if (!ScreenBP->WidgetTree->FindWidget(TEXT("Tab_Interface")))
    {
        if (Pages->GetChildrenCount() != 8) { AddError(TEXT("Unexpected Settings page order")); return false; }
        Templates.Add(TEXT("Tab"), Existing(TEXT("WBP_SettingsTab")));
        Templates.Add(TEXT("Toggle"), Existing(TEXT("WBP_SettingsToggle")));
        if (!Templates[TEXT("Tab")] || !Templates[TEXT("Toggle")]) return false;
        if (auto* Gameplay = Cast<URushlineSettingsActionWidget>(ScreenBP->WidgetTree->FindWidget(TEXT("Tab_4"))))
            Gameplay->Label = FText::FromString(TEXT("Gameplay"));
        auto* Tab = Tabs->AddChildToHorizontalBox(Action(ScreenBP, TEXT("Tab_Interface"), A::InterfacePage, TEXT("Interface"), false, true));
        Tab->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
        Tab->SetPadding(FMargin(3,0));
        auto* Interface = Page(ScreenBP, Pages, TEXT("Interface"));
        Note(ScreenBP, Interface, TEXT("PerformanceHeading"), TEXT("PERFORMANCE STATS"));
        Control(ScreenBP, Interface, TEXT("Toggle"), E::ShowFPS, TEXT("Show FPS"));
        Control(ScreenBP, Interface, TEXT("Toggle"), E::ShowPing, TEXT("Show ping and packet loss"));
        Control(ScreenBP, Interface, TEXT("Toggle"), E::ShowAdvancedStats, TEXT("Show advanced stats"));
        if (!Save(ScreenBP)) return false;
    }

    auto* Strip = Existing(TEXT("WBP_PerformanceStats"));
    if (!Strip)
    {
        Strip = Create(TEXT("WBP_PerformanceStats"), URushlineTelemetry::StaticClass());
        auto* Wrap = W<UWrapBox>(Strip, TEXT("Readings"));
        auto* Canvas = W<UCanvasPanel>(Strip, TEXT("OverlayLayout"));
        Strip->WidgetTree->RootWidget = Canvas;
        auto* Position = Canvas->AddChildToCanvas(Wrap);
        Position->SetAnchors(FAnchors(0,0,1,0));
        Position->SetOffsets(FMargin(24,5,24,52));
        Wrap->SetHorizontalAlignment(HAlign_Right);
        Wrap->SetInnerSlotPadding(FVector2D(2,2));
        struct FCell { const TCHAR* Name; const TCHAR* Label; };
        for (FCell Cell : {FCell{TEXT("FPS"),TEXT("FPS")}, {TEXT("Ping"),TEXT("PING")}, {TEXT("Loss"),TEXT("LOSS IN %")},
            {TEXT("Frame"),TEXT("FRAME ms")}, {TEXT("Game"),TEXT("GAME ms")}, {TEXT("Render"),TEXT("RENDER ms")},
            {TEXT("GPUTime"),TEXT("GPU ms")}, {TEXT("Temp"),TEXT("GPU °C")}, {TEXT("VRAM"),TEXT("VRAM %")},
            {TEXT("CPU"),TEXT("CPU %")}, {TEXT("GPU"),TEXT("GPU %")}})
        {
            FString Id = Cell.Name;
            auto* Tile = Border(Strip, Id + TEXT("Cell"), TEXT("15191CDA"), FMargin(5,2));
            Wrap->AddChild(Tile);
            auto* Pair = W<UHorizontalBox>(Strip, Id + TEXT("Pair"));
            Tile->SetContent(Pair);
            auto* Label = Text(Strip, Id + TEXT("Label"), Cell.Label, 11);
            Label->SetAutoWrapText(false);
            Pair->AddChildToHorizontalBox(Label)->SetPadding(FMargin(0,0,4,0));
            auto* Width = W<USizeBox>(Strip, Id + TEXT("Width"));
            Width->SetMinDesiredWidth(36);
            Pair->AddChild(Width);
            auto* Reading = Text(Strip, Id, TEXT("—"), 11);
            Reading->SetJustification(ETextJustify::Right);
            Reading->SetAutoWrapText(false);
            Width->SetContent(Reading);
        }
        if (!Save(Strip)) return false;
    }
    auto* Credits = Existing(TEXT("WBP_Credits"));
    if (!Credits)
    {
        Credits = Create(TEXT("WBP_Credits"), UUserWidget::StaticClass());
        auto* Surface = Border(Credits, TEXT("Surface"), TEXT("141819FF"), FMargin(70,54));
        Credits->WidgetTree->RootWidget = Surface;
        auto* Layout = W<UVerticalBox>(Credits, TEXT("Layout"));
        Surface->SetContent(Layout);
        Add(Layout,Text(Credits,TEXT("Title"),TEXT("CREDITS"),32));
        auto* Scroll = W<UScrollBox>(Credits,TEXT("Scroll"));
        Add(Layout,Scroll)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
        auto* Content = W<UVerticalBox>(Credits,TEXT("Entries"));
        Scroll->AddChild(Content);
        Add(Content,Text(Credits,TEXT("DeveloperRole"),TEXT("SOLO DEVELOPMENT"),18));
        Add(Content,Text(Credits,TEXT("DeveloperValue"),TEXT("Mihir"),16));
        Add(Content,Text(Credits,TEXT("DeveloperWork"),TEXT("Game and level design, development, and modifications to the course template.")));
        Add(Content,Text(Credits,TEXT("InstructorRole"),TEXT("ORIGINAL COURSE TEMPLATE"),18));
        Add(Content,Text(Credits,TEXT("InstructorValue"),TEXT("Course instructor"),16));
        auto* Music = W<UVerticalBox>(Credits,TEXT("MusicRow"));
        Add(Content,Music);
        Add(Music,Text(Credits,TEXT("MusicLabel"),TEXT("MUSIC"),18));
        Add(Music,Text(Credits,TEXT("MusicValue"),TEXT(""),16));
        auto* Back = Button(Credits,TEXT("BackButton"));
        ButtonContent(Back,Text(Credits,TEXT("BackLabel"),TEXT("Back")));
        Add(Layout,Back)->SetHorizontalAlignment(HAlign_Left);
        if (!Save(Credits)) return false;
    }
    if (!Menu->WidgetTree->FindWidget(TEXT("CreditsPage")))
    {
        auto* Entry = Button(Menu,TEXT("CreditsButton"));
        ButtonContent(Entry,Text(Menu,TEXT("CreditsLabel"),TEXT("Credits")));
        auto* Slot = MenuRoot->AddChildToCanvas(Entry);
        Slot->SetAnchors(FAnchors(0,1)); Slot->SetAlignment(FVector2D(0,1));
        Slot->SetPosition(FVector2D(40,-22)); Slot->SetAutoSize(true); Slot->SetZOrder(7);
        auto* PageWidget = Menu->WidgetTree->ConstructWidget<UUserWidget>(Credits->GeneratedClass.Get(),TEXT("CreditsPage"));
        Slot = MenuRoot->AddChildToCanvas(PageWidget);
        Slot->SetAnchors(FAnchors(0,0,1,1)); Slot->SetOffsets(FMargin(0)); Slot->SetZOrder(50);
        PageWidget->SetVisibility(ESlateVisibility::Collapsed);
        if (!Save(Menu)) return false;
    }
    return true;
}

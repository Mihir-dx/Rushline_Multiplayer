#include "Misc/AutomationTest.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Animation/AnimSequenceBase.h"
#include "Animation/AnimNotifies/AnimNotify.h"
#include "Blueprint/WidgetTree.h"
#include "Camera/CameraComponent.h"
#include "Components/Button.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphNode.h"
#include "EdGraph/EdGraphPin.h"
#include "Editor.h"
#include "Engine/Blueprint.h"
#include "Engine/Level.h"
#include "Engine/LevelScriptBlueprint.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/SCS_Node.h"
#include "Engine/SimpleConstructionScript.h"
#include "Engine/TimelineTemplate.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/WorldSettings.h"
#include "FileHelpers.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "InputModifiers.h"
#include "InputTriggers.h"
#include "Misc/FileHelper.h"
#include "Misc/CommandLine.h"
#include "Misc/Paths.h"
#include "Sound/SoundBase.h"
#include "UObject/UnrealType.h"
#include "WidgetBlueprint.h"

// Read-only saved-asset audit. Run in a separate editor process because map loading
// replaces the current editor world. No packages or user settings are saved.
namespace SettingsAudit
{
    void Property(FString& Report, UObject* Object, const TCHAR* Name)
    {
        if (!Object) return;
        if (FProperty* Field = FindFProperty<FProperty>(Object->GetClass(), Name))
        {
            FString Value;
            Field->ExportTextItem_Direct(Value, Field->ContainerPtrToValuePtr<void>(Object), nullptr, Object, PPF_None);
            Report += FString(Name) + TEXT(" = ") + Value + TEXT("\n");
        }
    }

    void EditableProperties(FString& Report, UObject* Object)
    {
        if (!Object) return;
        Report += TEXT("OBJECT ") + Object->GetPathName() + TEXT(" [") + Object->GetClass()->GetName() + TEXT("]\n");
        for (TFieldIterator<FProperty> It(Object->GetClass()); It; ++It)
        {
            if (It->HasAnyPropertyFlags(CPF_Edit)) Property(Report, Object, *It->GetName());
        }
    }

    void Graphs(FString& Report, UBlueprint* Blueprint, bool bFull)
    {
        TArray<UEdGraph*> GraphList;
        Blueprint->GetAllGraphs(GraphList);
        for (UEdGraph* Graph : GraphList)
        {
            for (UEdGraphNode* Node : Graph->Nodes)
            {
                const FString Title = Node->GetNodeTitle(ENodeTitleType::FullTitle).ToString();
                if (!bFull && !Title.Contains(TEXT("Sound")) && !Title.Contains(TEXT("Mix")) &&
                    !Title.Contains(TEXT("Audio")) && !Title.Contains(TEXT("Volume")) &&
                    !Title.Contains(TEXT("Console"))) continue;
                Report += FString::Printf(TEXT("GRAPH %s NODE %s [%s] %s\n"), *Graph->GetPathName(),
                    *Node->GetName(), *Node->GetClass()->GetName(), *Title);
                for (UEdGraphPin* Pin : Node->Pins)
                {
                    Report += FString::Printf(TEXT("  %s %s default=%s object=%s links="),
                        Pin->Direction == EGPD_Input ? TEXT("IN") : TEXT("OUT"), *Pin->PinName.ToString(),
                        *Pin->DefaultValue, *GetPathNameSafe(Pin->DefaultObject));
                    for (UEdGraphPin* Link : Pin->LinkedTo)
                        Report += GetNameSafe(Link->GetOwningNode()) + TEXT(".") + Link->PinName.ToString() + TEXT(" ");
                    Report += TEXT("\n");
                }
            }
        }
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSettingsDependencyAudit, "Rushline.Settings.DependencyAudit",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSettingsDependencyAudit::RunTest(const FString& Parameters)
{
    using namespace SettingsAudit;
    if (!FParse::Param(FCommandLine::Get(), TEXT("SettingsAudit")))
    {
        AddInfo(TEXT("Run with -SettingsAudit in a separate editor process to load and inspect the saved maps."));
        return true;
    }
    const FString Directory = FPaths::ProjectSavedDir() / TEXT("SettingsVerification");
    IFileManager::Get().MakeDirectory(*Directory, true);
    FString CameraReport, InputReport, AudioReport, MapReport;
    for (const TCHAR* Path : {TEXT("/Game/Blueprints/Character/BP_ShooterCharacter"),
        TEXT("/Game/Blueprints/Player/BP_ShooterPlayerController"), TEXT("/Game/Blueprints/Weapons/BP_Weapon"),
        TEXT("/Game/Blueprints/Weapons/BP_Pistol"), TEXT("/Game/Blueprints/Weapons/BP_Rifle")})
    {
        UBlueprint* Blueprint = LoadObject<UBlueprint>(nullptr, Path);
        if (!TestNotNull(Path, Blueprint) || !TestNotNull(TEXT("Generated class"), Blueprint->GeneratedClass.Get())) return false;
        UObject* Defaults = Blueprint->GeneratedClass->GetDefaultObject();
        CameraReport += FString(TEXT("\nASSET ")) + Path + TEXT("\n");
        for (const TCHAR* Name : {TEXT("DefaultFieldOfView"), TEXT("AimFieldOfView"), TEXT("InputYawScale"),
            TEXT("InputPitchScale"), TEXT("InputYawScale_DEPRECATED"), TEXT("InputPitchScale_DEPRECATED"),
            TEXT("ShooterIMC"), TEXT("LookAction"), TEXT("AimAction"), TEXT("CrouchAction"), TEXT("QuitAction")})
            Property(CameraReport, Defaults, Name);
        if (AActor* Actor = Cast<AActor>(Defaults))
        {
            TArray<UCameraComponent*> Cameras;
            Actor->GetComponents(Cameras);
            for (UCameraComponent* Camera : Cameras) EditableProperties(CameraReport, Camera);
        }
        if (Blueprint->SimpleConstructionScript)
            for (USCS_Node* Node : Blueprint->SimpleConstructionScript->GetAllNodes())
                if (Cast<UCameraComponent>(Node->ComponentTemplate)) EditableProperties(CameraReport, Node->ComponentTemplate);
        Graphs(CameraReport, Blueprint, true);
        for (UTimelineTemplate* Timeline : Blueprint->Timelines)
        {
            EditableProperties(CameraReport, Timeline);
            Property(CameraReport, Timeline, TEXT("FloatTracks"));
        }
    }
    UObject* AimCurve = LoadObject<UObject>(nullptr, TEXT("/Game/Blueprints/Character/CF_Aim_FOV"));
    if (TestNotNull(TEXT("Aim curve"), AimCurve)) Property(CameraReport, AimCurve, TEXT("FloatCurve"));

    UInputMappingContext* Mapping = LoadObject<UInputMappingContext>(nullptr, TEXT("/Game/Input/IMC_ShooterCharacter"));
    if (!TestNotNull(TEXT("Gameplay input mapping"), Mapping)) return false;
    TSet<const UInputAction*> Actions;
    for (const FEnhancedActionKeyMapping& Entry : Mapping->GetMappings())
    {
        InputReport += FString::Printf(TEXT("\nMAPPING %s key=%s\n"), *GetPathNameSafe(Entry.Action), *Entry.Key.ToString());
        for (UInputModifier* Modifier : Entry.Modifiers) EditableProperties(InputReport, Modifier);
        for (UInputTrigger* Trigger : Entry.Triggers) EditableProperties(InputReport, Trigger);
        InputReport += FString::Printf(TEXT("PlayerMappable=%d\n"), Entry.IsPlayerMappable());
        Actions.Add(Entry.Action);
    }
    for (const UInputAction* Action : Actions)
    {
        EditableProperties(InputReport, const_cast<UInputAction*>(Action));
        for (UInputModifier* Modifier : Action->Modifiers) EditableProperties(InputReport, Modifier);
        for (UInputTrigger* Trigger : Action->Triggers) EditableProperties(InputReport, Trigger);
    }

    auto& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
    Registry.SearchAllAssets(true);
    TArray<FAssetData> Assets;
    Registry.GetAssetsByPath(TEXT("/Game"), Assets, true);
    Assets.Sort([](const FAssetData& A, const FAssetData& B) { return A.PackageName.LexicalLess(B.PackageName); });
    for (const FAssetData& Asset : Assets)
    {
        const FString Package = Asset.PackageName.ToString();
        if (Package.StartsWith(TEXT("/Game/Audio/")) || Asset.AssetClassPath.GetAssetName() == TEXT("SoundWave") ||
            Asset.AssetClassPath.GetAssetName() == TEXT("SoundCue") || Asset.AssetClassPath.GetAssetName() == TEXT("MetaSoundSource"))
        {
            UObject* Object = Asset.GetAsset();
            if (!TestNotNull(*Package, Object)) continue;
            AudioReport += TEXT("\nASSET ") + Package + TEXT(" [") + Object->GetClass()->GetName() + TEXT("]\n");
            if (Cast<USoundBase>(Object))
            {
                for (const TCHAR* Name : {TEXT("SoundClassObject"), TEXT("SoundSubmixObject"), TEXT("SoundSubmixSends"),
                    TEXT("ModulationSettings"), TEXT("VolumeMultiplier"), TEXT("bIsUISound"), TEXT("AttenuationSettings")})
                    Property(AudioReport, Object, Name);
            }
            else if (Package.Contains(TEXT("/Modulation/")) || Package.Contains(TEXT("/Classes/")))
            {
                EditableProperties(AudioReport, Object);
                Property(AudioReport, Object, TEXT("ParentClass"));
            }
        }
        else if (Asset.AssetClassPath.GetAssetName().ToString().Contains(TEXT("Blueprint")))
        {
            if (UBlueprint* Blueprint = Cast<UBlueprint>(Asset.GetAsset()))
            {
                Graphs(AudioReport, Blueprint, false);
                if (Blueprint->GeneratedClass)
                {
                    UObject* Defaults = Blueprint->GeneratedClass->GetDefaultObject();
                    for (TFieldIterator<FProperty> It(Defaults->GetClass()); It; ++It)
                    {
                        if (It->GetName().Contains(TEXT("Sound")))
                        {
                            AudioReport += TEXT("DEFAULT ") + Defaults->GetPathName() + TEXT("\n");
                            Property(AudioReport, Defaults, *It->GetName());
                        }
                    }
                }
                if (UWidgetBlueprint* Widget = Cast<UWidgetBlueprint>(Blueprint))
                {
                    TArray<UWidget*> Widgets;
                    if (Widget->WidgetTree) Widget->WidgetTree->GetAllWidgets(Widgets);
                    for (UWidget* Item : Widgets)
                    {
                        if (UButton* Button = Cast<UButton>(Item))
                            AudioReport += FString::Printf(TEXT("BUTTON %s pressed=%s hovered=%s\n"), *Button->GetPathName(),
                                *GetPathNameSafe(Button->GetStyle().PressedSlateSound.GetResourceObject()),
                                *GetPathNameSafe(Button->GetStyle().HoveredSlateSound.GetResourceObject()));
                    }
                }
            }
        }
        else if (Package.StartsWith(TEXT("/Game/Characters/")) &&
            (Asset.AssetClassPath.GetAssetName() == TEXT("AnimSequence") || Asset.AssetClassPath.GetAssetName() == TEXT("AnimMontage")))
        {
            if (UAnimSequenceBase* Animation = Cast<UAnimSequenceBase>(Asset.GetAsset()))
            {
                for (const FAnimNotifyEvent& Event : Animation->Notifies)
                    if (Event.Notify && Event.Notify->GetClass()->GetName().Contains(TEXT("Sound")))
                    {
                        AudioReport += TEXT("ANIMATION ") + Animation->GetPathName() + TEXT("\n");
                        EditableProperties(AudioReport, Event.Notify);
                    }
            }
        }
    }
    // Resolve the gameplay animation paths explicitly as these may be redirectors.
    for (const TCHAR* Path : {
        TEXT("/Game/Characters/ThirdPerson/Animations/Locomotion/Pistol/MM_Pistol_Jog_Fwd"),
        TEXT("/Game/Characters/ThirdPerson/Animations/Locomotion/Pistol/MM_Pistol_Jog_Bwd"),
        TEXT("/Game/Characters/ThirdPerson/Animations/Locomotion/Rifle/MM_Rifle_Jog_Fwd"),
        TEXT("/Game/Characters/ThirdPerson/Animations/Locomotion/Rifle/MM_Rifle_Jog_Bwd")})
    {
        UAnimSequenceBase* Animation = LoadObject<UAnimSequenceBase>(nullptr, Path);
        if (!TestNotNull(Path, Animation)) continue;
        AudioReport += FString::Printf(TEXT("\nANIMATION PATH %s resolved=%s notifies=%d\n"), Path, *Animation->GetPathName(), Animation->Notifies.Num());
        for (const FAnimNotifyEvent& Event : Animation->Notifies) EditableProperties(AudioReport, Event.Notify);
    }
    for (const TCHAR* Path : {TEXT("/Game/Maps/StartupMap"), TEXT("/Game/ThirdPerson/Maps/Lobby"),
        TEXT("/Game/ThirdPerson/Maps/ThirdPersonMap")})
    {
        if (!TestTrue(Path, FEditorFileUtils::LoadMap(Path, false, false))) continue;
        UWorld* World = GEditor->GetEditorWorldContext().World();
        MapReport += FString(TEXT("\nMAP ")) + Path + TEXT("\n");
        Property(MapReport, World->GetWorldSettings(), TEXT("DefaultGameMode"));
        for (TActorIterator<APostProcessVolume> It(World); It; ++It) EditableProperties(MapReport, *It);
        for (TActorIterator<AActor> It(World); It; ++It)
        {
            TArray<UCameraComponent*> Cameras;
            It->GetComponents(Cameras);
            for (UCameraComponent* Camera : Cameras) EditableProperties(MapReport, Camera);
        }
        if (UBlueprint* LevelBlueprint = World->PersistentLevel->GetLevelScriptBlueprint(true))
            Graphs(AudioReport, LevelBlueprint, true);
    }
    TestTrue(TEXT("Saved camera audit"), FFileHelper::SaveStringToFile(CameraReport, *(Directory / TEXT("Camera.txt"))));
    TestTrue(TEXT("Saved input audit"), FFileHelper::SaveStringToFile(InputReport, *(Directory / TEXT("Input.txt"))));
    TestTrue(TEXT("Saved audio audit"), FFileHelper::SaveStringToFile(AudioReport, *(Directory / TEXT("Audio.txt"))));
    TestTrue(TEXT("Saved map audit"), FFileHelper::SaveStringToFile(MapReport, *(Directory / TEXT("Maps.txt"))));
    return true;
}

#include "Misc/AutomationTest.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimSequence.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphNode.h"
#include "EdGraph/EdGraphPin.h"
#include "Engine/Blueprint.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "UObject/UnrealType.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWeaponRecoilAudit, "Recoil.Tools.Audit",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FWeaponRecoilAudit::RunTest(const FString& Parameters)
{
    FString Report;
    auto Export = [&Report](UObject* Object, const TCHAR* PropertyName)
    {
        if (FProperty* Property = FindFProperty<FProperty>(Object->GetClass(), PropertyName))
        {
            FString Value;
            Property->ExportTextItem_Direct(Value, Property->ContainerPtrToValuePtr<void>(Object), nullptr, Object, PPF_None);
            Report += FString(PropertyName) + TEXT(" = ") + Value + TEXT("\n");
        }
    };
    for (const TCHAR* Path : {
        TEXT("/Game/Blueprints/Character/ABP_FirstPerson"),
        TEXT("/Game/Blueprints/Character/BP_ShooterCharacter"),
        TEXT("/Game/Blueprints/Weapons/BP_Weapon"),
        TEXT("/Game/Blueprints/Weapons/BP_Pistol"),
        TEXT("/Game/Blueprints/Weapons/BP_Rifle")})
    {
        UBlueprint* BP = LoadObject<UBlueprint>(nullptr, Path);
        if (!TestNotNull(Path, BP)) return false;
        Report += FString::Printf(TEXT("\nASSET %s\n"), Path);
        TArray<UEdGraph*> Graphs;
        BP->GetAllGraphs(Graphs);
        for (UEdGraph* Graph : Graphs)
        {
            Report += TEXT("GRAPH ") + Graph->GetName() + TEXT("\n");
            for (UEdGraphNode* Node : Graph->Nodes)
            {
                Report += FString::Printf(TEXT("NODE %s [%s] %s\n"), *Node->GetName(),
                    *Node->GetClass()->GetName(), *Node->GetNodeTitle(ENodeTitleType::FullTitle).ToString());
                Export(Node, TEXT("Node"));
                for (UEdGraphPin* Pin : Node->Pins)
                {
                    Report += FString::Printf(TEXT("  %s %s default=%s object=%s -> "),
                        Pin->Direction == EGPD_Input ? TEXT("IN") : TEXT("OUT"), *Pin->PinName.ToString(),
                        *Pin->DefaultValue, *GetPathNameSafe(Pin->DefaultObject));
                    for (UEdGraphPin* Link : Pin->LinkedTo)
                        Report += GetNameSafe(Link->GetOwningNode()) + TEXT(".") + Link->PinName.ToString() + TEXT(" ");
                    Report += TEXT("\n");
                }
            }
        }
    }
    for (const TCHAR* Path : {
        TEXT("/Game/Characters/FirstPerson/Animations/Pistol/FP_AM_PistolFire"),
        TEXT("/Game/Characters/FirstPerson/Animations/Rifle/FP_AM_Rifle_Fire"),
        TEXT("/Game/Characters/FirstPerson/Animations/Pistol/FP_MM_PistolFire_add"),
        TEXT("/Game/Characters/FirstPerson/Animations/Rifle/FP_MM_RifleFire_add"),
        TEXT("/Game/Characters/FirstPerson/Animations/Rifle/FP_MM_RifleAimFire_add"),
        TEXT("/Game/Blueprints/Character/CF_Aim_FOV")})
    {
        UObject* Asset = LoadObject<UObject>(nullptr, Path);
        if (!TestNotNull(Path, Asset)) return false;
        Report += FString::Printf(TEXT("\nANIMATION %s\n"), Path);
        for (const TCHAR* Property : {TEXT("SlotAnimTracks"), TEXT("BlendIn"), TEXT("BlendOut"),
            TEXT("AdditiveAnimType"), TEXT("RefPoseType"), TEXT("RefPoseSeq"), TEXT("FloatCurve")}) Export(Asset, Property);
    }
    const FString Directory = FPaths::ProjectSavedDir() / TEXT("RecoilImplementation-20261016");
    IFileManager::Get().MakeDirectory(*Directory, true);
    return TestTrue(TEXT("Saved recoil graph audit"), FFileHelper::SaveStringToFile(Report, *(Directory / TEXT("GraphAudit.txt"))));
}

#include "Misc/AutomationTest.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphNode.h"
#include "Engine/Blueprint.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpression.h"
#include "Materials/MaterialExpressionMaterialFunctionCall.h"
#include "Materials/MaterialFunction.h"
#include "Materials/MaterialInstanceConstant.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "UObject/UnrealType.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlayerColorAudit, "FPSTemplate.PlayerColors.Audit",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPlayerColorAudit::RunTest(const FString& Parameters)
{
    FString Report;
    UBlueprint* BP = LoadObject<UBlueprint>(nullptr, TEXT("/Game/Blueprints/Character/BP_ShooterCharacter"));
    if (!TestNotNull(TEXT("Character blueprint"), BP)) return false;
    TArray<UEdGraph*> Graphs;
    BP->GetAllGraphs(Graphs);
    for (UEdGraph* Graph : Graphs)
    {
        Report += TEXT("\nGRAPH ") + Graph->GetName() + TEXT("\n");
        for (UEdGraphNode* Node : Graph->Nodes)
        {
            Report += Node->GetName() + TEXT(" ") + Node->GetNodeTitle(ENodeTitleType::FullTitle).ToString() + TEXT("\n");
            for (UEdGraphPin* Pin : Node->Pins)
            {
                Report += TEXT("  ") + Pin->PinName.ToString() + TEXT(" = ") + Pin->DefaultValue + TEXT(" ") + GetPathNameSafe(Pin->DefaultObject);
                for (UEdGraphPin* Linked : Pin->LinkedTo)
                    Report += TEXT(" -> ") + Linked->GetOwningNode()->GetName() + TEXT(".") + Linked->PinName.ToString();
                Report += TEXT("\n");
            }
        }
    }
    for (const TCHAR* Color : {TEXT("Green"), TEXT("Blue"), TEXT("Other"), TEXT("Orange")})
        for (int32 Part = 1; Part <= 2; ++Part)
        {
            const FString Path = FString::Printf(TEXT("/Game/Characters/ThirdPerson/Materials/Instances/Manny/MI_Manny_0%d_%s"), Part, Color);
            UMaterialInstanceConstant* MI = LoadObject<UMaterialInstanceConstant>(nullptr, *Path);
            if (!TestNotNull(*Path, MI)) return false;
            FLinearColor Value;
            TestTrue(TEXT("TeamColor parameter"), MI->GetVectorParameterValue(FMaterialParameterInfo(TEXT("TeamColor")), Value));
            Report += FString::Printf(TEXT("\nPRESET %s TeamColor=%s sRGB=%s\n"), *Path, *Value.ToString(), *Value.ToFColorSRGB().ToHex());
        }
    UMaterial* Material = LoadObject<UMaterial>(nullptr, TEXT("/Game/Characters/ThirdPerson/Materials/M_Mannequin"));
    if (!TestNotNull(TEXT("Master material"), Material)) return false;
    Report += FString::Printf(TEXT("\nMATERIAL OUTPUTS BaseColor=%s Emissive=%s OpacityMask=%s Attributes=%s\n"),
        *GetNameSafe(Material->GetEditorOnlyData()->BaseColor.Expression),
        *GetNameSafe(Material->GetEditorOnlyData()->EmissiveColor.Expression),
        *GetNameSafe(Material->GetEditorOnlyData()->OpacityMask.Expression),
        *GetNameSafe(Material->GetEditorOnlyData()->MaterialAttributes.Expression));
    TSet<UMaterialFunctionInterface*> Visited;
    TFunction<void(TConstArrayView<TObjectPtr<UMaterialExpression>>)> Dump;
    Dump = [&](TConstArrayView<TObjectPtr<UMaterialExpression>> Expressions)
    {
        TArray<UMaterialFunction*> Functions;
        for (UMaterialExpression* E : Expressions)
        {
            if (!E) continue;
            TArray<FString> Captions;
            E->GetCaption(Captions);
            Report += E->GetName() + TEXT(" ") + FString::Join(Captions, TEXT(" / "));
            for (FExpressionInputIterator Input{E}; Input; ++Input)
            {
                if (Input->Expression)
                    Report += FString::Printf(TEXT(" [%s <- %s:%d]"), *E->GetInputName(Input.Index).ToString(), *Input->Expression->GetName(), Input->OutputIndex);
            }
            Report += TEXT("\n");
            if (auto* Call = Cast<UMaterialExpressionMaterialFunctionCall>(E))
            {
                if (auto* Function = Cast<UMaterialFunction>(Call->MaterialFunction))
                    if (!Visited.Contains(Function)) { Visited.Add(Function); Functions.Add(Function); }
            }
        }
        for (UMaterialFunction* F : Functions)
        {
            Report += TEXT("\nFUNCTION ") + F->GetPathName() + TEXT("\n");
            Dump(F->GetExpressions());
        }
    };
    Dump(Material->GetExpressionCollection().Expressions);
    const FString Folder = FPaths::ProjectSavedDir() / TEXT("PlayerColors-20261016");
    IFileManager::Get().MakeDirectory(*Folder, true);
    return TestTrue(TEXT("Saved read-only graph audit"), FFileHelper::SaveStringToFile(Report, *(Folder / TEXT("GraphAudit.txt"))));
}

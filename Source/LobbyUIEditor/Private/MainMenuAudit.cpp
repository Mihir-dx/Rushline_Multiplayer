#include "Misc/AutomationTest.h"
#include "Blueprint/WidgetTree.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/TextBlock.h"
#include "EdGraph/EdGraph.h"
#include "InputMappingContext.h"
#include "InputAction.h"
#include "InputModifiers.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "UObject/UnrealType.h"
#include "WidgetBlueprint.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMainMenuAudit, "MainMenu.Tools.Audit",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMainMenuAudit::RunTest(const FString& Parameters)
{
    FString Report;
    const TArray<FString> Paths = {
        TEXT("/Game/DedicatedServers/Portal/BP_PortalHUD"),
        TEXT("/Game/DedicatedServers/Portal/Dashboards/WBP_DashboardOverlay"),
        TEXT("/Game/DedicatedServers/Portal/Dashboards/WBP_GamePage"),
        TEXT("/Game/DedicatedServers/Portal/WBP_JoinGame"),
        TEXT("/Game/DedicatedServers/Portal/Dropdown/WBP_Dropdown"),
        TEXT("/Game/DedicatedServers/Portal/Dropdown/WBP_Expanded"),
        TEXT("/Game/DedicatedServers/Portal/Dropdown/WBP_Collapsed"),
        TEXT("/Game/DedicatedServers/Portal/Dashboards/WBP_CareerPage"),
        TEXT("/Game/DedicatedServers/Portal/Dashboards/WBP_LeaderboardPage"),
        TEXT("/Game/Blueprints/Player/BP_ShooterPlayerController")
    };
    for (const FString& Path : Paths)
    {
        UBlueprint* BP = LoadObject<UBlueprint>(nullptr, *Path);
        if (!TestNotNull(*Path, BP)) return false;
        Report += FString::Printf(TEXT("\nASSET %s\nParent: %s\n"), *Path, *GetPathNameSafe(BP->ParentClass));
        TArray<UEdGraph*> Graphs;
        BP->GetAllGraphs(Graphs);
        for (UEdGraph* Graph : Graphs)
            Report += FString::Printf(TEXT("Graph %s: %d nodes\n"), *Graph->GetName(), Graph->Nodes.Num());
        UObject* CDO = BP->GeneratedClass->GetDefaultObject();
        for (TFieldIterator<FProperty> It(BP->GeneratedClass); It; ++It)
        {
            FProperty* P = *It;
            if (P->GetName().Contains(TEXT("Class")) || P->GetName().Contains(TEXT("Triangle")) ||
                P->GetName().Contains(TEXT("IMC")) || P->GetName().Contains(TEXT("Action")))
            {
                FString Value;
                P->ExportTextItem_Direct(Value, P->ContainerPtrToValuePtr<void>(CDO), nullptr, CDO, PPF_None);
                Report += P->GetName() + TEXT(" = ") + Value + TEXT("\n");
            }
        }
        if (UWidgetBlueprint* WBP = Cast<UWidgetBlueprint>(BP))
        {
            Report += FString::Printf(TEXT("Bindings: %d; animations: %d\n"), WBP->Bindings.Num(), WBP->Animations.Num());
            for (const FDelegateEditorBinding& Binding : WBP->Bindings)
                Report += FString::Printf(TEXT("Binding: %s.%s -> %s\n"), *Binding.ObjectName, *Binding.PropertyName.ToString(), *Binding.FunctionName.ToString());
            TArray<UWidget*> Widgets;
            WBP->WidgetTree->GetAllWidgets(Widgets);
            for (UWidget* W : Widgets)
            {
                Report += FString::Printf(TEXT("  %s [%s], parent=%s"), *W->GetName(), *W->GetClass()->GetPathName(), *GetNameSafe(W->GetParent()));
                if (UTextBlock* T = Cast<UTextBlock>(W)) Report += TEXT(" text=") + T->GetText().ToString();
                if (UCanvasPanelSlot* Slot = Cast<UCanvasPanelSlot>(W->Slot))
                {
                    const FAnchors A = Slot->GetAnchors();
                    Report += FString::Printf(TEXT(" pos=%s size=%s anchors=%s/%s"), *Slot->GetPosition().ToString(), *Slot->GetSize().ToString(), *A.Minimum.ToString(), *A.Maximum.ToString());
                }
                Report += TEXT("\n");
            }
        }
    }
    UInputMappingContext* IMC = LoadObject<UInputMappingContext>(nullptr, TEXT("/Game/Input/IMC_ShooterCharacter"));
    if (!TestNotNull(TEXT("Gameplay mapping context"), IMC)) return false;
    Report += TEXT("\nINPUT /Game/Input/IMC_ShooterCharacter\n");
    for (const FEnhancedActionKeyMapping& M : IMC->GetMappings())
    {
        Report += FString::Printf(TEXT("%s: %s"), *GetNameSafe(M.Action), *M.Key.ToString());
        for (UInputModifier* Modifier : M.Modifiers)
            Report += TEXT(" modifier=") + GetNameSafe(Modifier->GetClass());
        Report += TEXT("\n");
    }
    const FString Folder = FPaths::ProjectSavedDir() / TEXT("MainMenuUI-20261009");
    IFileManager::Get().MakeDirectory(*Folder, true);
    return TestTrue(TEXT("Saved menu audit"), FFileHelper::SaveStringToFile(Report, *(Folder / TEXT("AssetAudit.txt"))));
}

#include "Misc/AutomationTest.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Blueprint/WidgetTree.h"
#include "Blueprint/WidgetBlueprintGeneratedClass.h"
#include "Brushes/SlateColorBrush.h"
#include "Components/Border.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/ListView.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Engine/Font.h"
#include "HAL/FileManager.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "UObject/SavePackage.h"
#include "UObject/UnrealType.h"
#include "UI/Scorecard/MatchResultBannerWidget.h"
#include "UI/Scorecard/ScorecardWidget.h"
#include "WidgetBlueprint.h"

namespace MatchResultInstall
{
    const TCHAR* ScorecardPath = TEXT("/Game/Blueprints/UI/Scorecard/WBP_Scorecard");
    const TCHAR* BannerPath = TEXT("/Game/Blueprints/UI/Scorecard/WBP_MatchResultBanner");

    bool Save(UWidgetBlueprint* BP)
    {
        BP->MarkPackageDirty();
        FSavePackageArgs Args;
        Args.TopLevelFlags = RF_Public | RF_Standalone;
        Args.SaveFlags = SAVE_NoError;
        return UPackage::SavePackage(BP->GetOutermost(), BP,
            *FPackageName::LongPackageNameToFilename(BP->GetOutermost()->GetName(), FPackageName::GetAssetPackageExtension()), Args);
    }

    FString Describe(UWidgetBlueprint* BP)
    {
        FString Report = FString::Printf(TEXT("%s parent=%s\n"), *BP->GetPathName(), *GetNameSafe(BP->ParentClass));
        TArray<UWidget*> Widgets;
        BP->WidgetTree->GetAllWidgets(Widgets);
        for (UWidget* Widget : Widgets)
        {
            Report += FString::Printf(TEXT("%s [%s] parent=%s\n"), *Widget->GetName(), *Widget->GetClass()->GetName(), *GetNameSafe(Widget->GetParent()));
            for (UObject* Object : {static_cast<UObject*>(Widget), static_cast<UObject*>(Widget->Slot)})
            {
                if (!Object) continue;
                for (const TCHAR* Name : {TEXT("LayoutData"), TEXT("bAutoSize"), TEXT("Clipping"), TEXT("Padding"), TEXT("WidthOverride"), TEXT("HeightOverride"), TEXT("Font"), TEXT("Text"), TEXT("Size")})
                {
                    if (FProperty* Property = Object->GetClass()->FindPropertyByName(Name))
                    {
                        FString Value;
                        Property->ExportTextItem_Direct(Value, Property->ContainerPtrToValuePtr<void>(Object), nullptr, Object, PPF_None);
                        Report += FString::Printf(TEXT("  %s=%s\n"), Name, *Value);
                    }
                }
            }
        }
        return Report;
    }

    UWidgetBlueprint* CreateBanner()
    {
        if (UWidgetBlueprint* Existing = LoadObject<UWidgetBlueprint>(nullptr, BannerPath)) return Existing;
        UFont* Font = LoadObject<UFont>(nullptr, TEXT("/Game/UI/Foundation/Fonts/Orbitron.Orbitron"));
        if (!Font) return nullptr;
        UPackage* Package = CreatePackage(BannerPath);
        auto* BP = CastChecked<UWidgetBlueprint>(FKismetEditorUtilities::CreateBlueprint(UMatchResultBannerWidget::StaticClass(), Package,
            TEXT("WBP_MatchResultBanner"), BPTYPE_Normal, UWidgetBlueprint::StaticClass(), UWidgetBlueprintGeneratedClass::StaticClass()));
        FAssetRegistryModule::AssetCreated(BP);
        auto* Root = BP->WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("SizeBox_Banner"));
        BP->WidgetTree->RootWidget = Root;
        Root->SetHeightOverride(160.f);
        Root->SetClipping(EWidgetClipping::ClipToBounds);
        auto* Canvas = BP->WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("Canvas_Banner"));
        Root->AddChild(Canvas);
        auto Text = [&](const TCHAR* Name, float Y, float Width, float Height, float FontPixels, bool Bold)
        {
            auto* Label = BP->WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), Name);
            Label->bIsVariable = true;
            Label->SetFont(FSlateFontInfo(Font, FontPixels * .75f, Bold ? TEXT("Orbitron-Bold") : TEXT("Orbitron-Medium")));
            Label->SetJustification(ETextJustify::Center);
            Label->SetAutoWrapText(false);
            Label->SetTextOverflowPolicy(ETextOverflowPolicy::Ellipsis);
            Label->SetClipping(EWidgetClipping::ClipToBounds);
            auto* Slot = Canvas->AddChildToCanvas(Label);
            Slot->SetAnchors(FAnchors(.5f, 0.f));
            Slot->SetAlignment(FVector2D(.5, 0));
            Slot->SetPosition({0, Y}); Slot->SetSize({Width, Height});
        };
        Text(TEXT("TextBlock_ResultTitle"), 24, 1100, 80, 64, true);
        Text(TEXT("TextBlock_ResultDetail"), 102, 1100, 28, 16, false);
        auto* Rule = BP->WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("Border_ResultRule"));
        Rule->bIsVariable = true;
        Rule->SetBrush(FSlateColorBrush(FLinearColor::White));
        Rule->SetPadding(FMargin(0));
        auto* RuleSlot = Canvas->AddChildToCanvas(Rule);
        RuleSlot->SetAnchors(FAnchors(.5f, 0.f)); RuleSlot->SetAlignment({.5f, 0});
        RuleSlot->SetPosition({0, 142}); RuleSlot->SetSize({114, 3});
        FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(BP);
        FKismetEditorUtilities::CompileBlueprint(BP);
        if (BP->Status == BS_Error) return nullptr;
        auto* Defaults = BP->GeneratedClass->GetDefaultObject<UMatchResultBannerWidget>();
        Defaults->DesignSizeMode = EDesignPreviewSizeMode::Custom;
        Defaults->DesignTimeSize = {1480,160};
        Defaults->SetIsFocusable(false);
        return Save(BP) ? BP : nullptr;
    }

    bool Attach(UWidgetBlueprint* Scorecard, UWidgetBlueprint* Banner)
    {
        if (!Scorecard || !Banner || !Scorecard->ParentClass->IsChildOf(UScorecardWidget::StaticClass())) return false;
        if (UWidget* Existing = Scorecard->WidgetTree->FindWidget(TEXT("MatchResultBanner")))
            return Existing->IsA<UMatchResultBannerWidget>(); // Preserve later Designer edits on reruns.
        UWidget* Table = Scorecard->WidgetTree->FindWidget(TEXT("ListView_Players"));
        while (Table && !Cast<UCanvasPanelSlot>(Table->Slot)) Table = Table->GetParent();
        if (!Table) return false;
        auto* Parent = Cast<UCanvasPanel>(Table->GetParent());
        auto* OldSlot = Cast<UCanvasPanelSlot>(Table->Slot);
        if (!Parent || !OldSlot) return false;
        const FAnchorData Layout = OldSlot->GetLayout();
        const bool bAutoSize = OldSlot->GetAutoSize();
        const int32 ZOrder = OldSlot->GetZOrder();
        const int32 Index = Parent->GetChildIndex(Table);
        auto* Wrapper = Scorecard->WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass(), TEXT("Overlay_ScorecardWithResult"));
        Wrapper->SetClipping(EWidgetClipping::Inherit);
        if (!Parent->ReplaceChildAt(Index, Wrapper)) return false;
        Table->Slot = nullptr;
        auto* WrapperSlot = CastChecked<UCanvasPanelSlot>(Wrapper->Slot);
        WrapperSlot->SetLayout(Layout); WrapperSlot->SetAutoSize(bAutoSize); WrapperSlot->SetZOrder(ZOrder);
        auto* TableSlot = Wrapper->AddChildToOverlay(Table);
        TableSlot->SetHorizontalAlignment(HAlign_Fill); TableSlot->SetVerticalAlignment(VAlign_Fill);
        auto* Child = Scorecard->WidgetTree->ConstructWidget<UMatchResultBannerWidget>(Banner->GeneratedClass.Get(), TEXT("MatchResultBanner"));
        Child->bIsVariable = true;
        Child->SetVisibility(ESlateVisibility::Collapsed);
        auto* BannerSlot = Wrapper->AddChildToOverlay(Child);
        BannerSlot->SetHorizontalAlignment(HAlign_Fill); BannerSlot->SetVerticalAlignment(VAlign_Top);
        // Negative top padding preserves the table's desired size and original canvas slot.
        BannerSlot->SetPadding(FMargin(0, -188, 0, 0));
        FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Scorecard);
        FKismetEditorUtilities::CompileBlueprint(Scorecard);
        return Scorecard->Status != BS_Error && Save(Scorecard);
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMatchResultAudit, "MatchResult.Tools.Audit",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMatchResultAudit::RunTest(const FString& Parameters)
{
    FString Report;
    for (const TCHAR* Path : {MatchResultInstall::ScorecardPath, TEXT("/Game/Blueprints/UI/Scorecard/WBP_ScorecardRow")})
    {
        auto* BP = LoadObject<UWidgetBlueprint>(nullptr, Path);
        if (!TestNotNull(Path, BP)) return false;
        Report += MatchResultInstall::Describe(BP);
    }
    const FString Folder = FPaths::ProjectSavedDir() / TEXT("MatchResultUI-20261015");
    IFileManager::Get().MakeDirectory(*Folder, true);
    return TestTrue(TEXT("Scorecard audit saved"), FFileHelper::SaveStringToFile(Report, *(Folder / TEXT("AssetAudit.txt"))));
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMatchResultInstall, "MatchResult.Tools.Install",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMatchResultInstall::RunTest(const FString& Parameters)
{
    if (!FParse::Param(FCommandLine::Get(), TEXT("InstallMatchResultUI")))
    {
        AddError(TEXT("Explicit -InstallMatchResultUI is required for this asset installer."));
        return false;
    }
    auto* Scorecard = LoadObject<UWidgetBlueprint>(nullptr, MatchResultInstall::ScorecardPath);
    auto* Banner = MatchResultInstall::CreateBanner();
    return TestTrue(TEXT("Banner saved and attached without rebuilding the table"), MatchResultInstall::Attach(Scorecard, Banner));
}

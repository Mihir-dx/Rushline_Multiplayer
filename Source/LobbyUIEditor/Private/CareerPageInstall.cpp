#include "MainMenuWidgetBuilder.h"
#include "Misc/AutomationTest.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Brushes/SlateColorBrush.h"
#include "Components/Border.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/Image.h"
#include "Components/ScrollBox.h"
#include "Components/SizeBox.h"
#include "Components/WidgetSwitcher.h"
#include "Components/WidgetSwitcherSlot.h"
#include "Data/SpecialElimData.h"
#include "Engine/Font.h"
#include "MaterialDomain.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionMax.h"
#include "Materials/MaterialExpressionTextureSampleParameter2D.h"
#include "Misc/CommandLine.h"
#include "Misc/PackageName.h"
#include "UI/Career/ShooterCareerPage.h"
#include "UI/Portal/Dashboard/CareerAchievement.h"
#include "UObject/SavePackage.h"

namespace CareerPageInstall
{
    using namespace MainMenuInstall;
    UCanvasPanelSlot* At(UCanvasPanel* C,UWidget* W,FVector2D P,FVector2D Size,
        FVector2D Anchor=FVector2D::ZeroVector,FVector2D Align=FVector2D::ZeroVector)
    { return Place(C,W,P,Size,Anchor,Align); }
    UTextBlock* Label(UWidgetBlueprint* BP,const TCHAR* Name,const TCHAR* Value,float Pixels,
        const TCHAR* Hex=TEXT("F0F2F1FF"),bool Bold=false,bool Body=false,ETextJustify::Type Justify=ETextJustify::Left)
    {
        auto* T=Text(BP,Name,Value,Pixels,Hex,Bold,Body,Justify);
        T->SetClipping(EWidgetClipping::ClipToBounds);
        return T;
    }
    UBorder* Surface(UWidgetBlueprint* BP,const TCHAR* Name,const TCHAR* Hex)
    { return Border(BP,Name,Hex,FMargin(0)); }

    UMaterial* IconMaterial(UTexture2D* DefaultTexture)
    {
        const FString Path=TEXT("/Game/DedicatedServers/Portal/Design/M_CareerIcon");
        // Layout rebuilds preserve the installed icon treatment and any Designer edits to it.
        if(auto* Existing=LoadObject<UMaterial>(nullptr,*Path))return Existing;
        auto* M=NewObject<UMaterial>(CreatePackage(*Path),TEXT("M_CareerIcon"),RF_Public|RF_Standalone);
        M->PreEditChange(nullptr);
        M->GetExpressionCollection().Empty();
        M->MaterialDomain=MD_UI;
        M->BlendMode=BLEND_Translucent;
        auto* Sample=NewObject<UMaterialExpressionTextureSampleParameter2D>(M);
        Sample->ParameterName=TEXT("IconTexture");Sample->Texture=DefaultTexture;
        Sample->SamplerType=SAMPLERTYPE_Color;
        // The reference uses the brightest source channel, preserving dark details in the artwork.
        auto* MaxRG=NewObject<UMaterialExpressionMax>(M);
        MaxRG->A.Connect(1,Sample);MaxRG->B.Connect(2,Sample);
        auto* MaxRGB=NewObject<UMaterialExpressionMax>(M);
        MaxRGB->A.Connect(0,MaxRG);MaxRGB->B.Connect(3,Sample);
        M->GetExpressionCollection().AddExpression(Sample);
        M->GetExpressionCollection().AddExpression(MaxRG);
        M->GetExpressionCollection().AddExpression(MaxRGB);
        M->GetEditorOnlyData()->EmissiveColor.Connect(0,MaxRGB);
        M->GetEditorOnlyData()->Opacity.Connect(4,Sample);
        M->PostEditChange();
        FAssetRegistryModule::AssetCreated(M);
        FSavePackageArgs Args;Args.TopLevelFlags=RF_Public|RF_Standalone;Args.SaveFlags=SAVE_NoError;
        if(!UPackage::SavePackage(M->GetOutermost(),M,*FPackageName::LongPackageNameToFilename(Path,FPackageName::GetAssetPackageExtension()),Args))return nullptr;
        return M;
    }

    bool Install()
    {
        HeadingFont=LoadObject<UFont>(nullptr,TEXT("/Game/UI/Foundation/Fonts/Orbitron.Orbitron"));
        BodyFont=LoadObject<UFont>(nullptr,TEXT("/Engine/EngineFonts/Roboto.Roboto"));
        auto* Data=LoadObject<USpecialElimData>(nullptr,TEXT("/Game/Blueprints/Data/DA_SpecialElimData"));
        if(!HeadingFont||!BodyFont||!Data)return false;
        const FSpecialElimInfo* First=Data->SpecialElimInfo.Find(ESpecialElimType::Streak);
        if(!First||!First->ElimIcon)return false;
        auto* Material=IconMaterial(First->ElimIcon);if(!Material)return false;

        auto* RowBP=Blueprint(TEXT("WBP_MenuCareerAchievement"),TEXT("Dashboards/WBP_CareerAchievement"));
        if(!RowBP)return false;
        auto* Size=Widget<USizeBox>(RowBP,TEXT("SizeBox_Row"));Size->SetHeightOverride(94);
        RowBP->WidgetTree->RootWidget=Size;
        auto* Row=Widget<UCanvasPanel>(RowBP,TEXT("Canvas_Row"));Size->SetContent(Row);
        // The fixed width reserves scrollbar space even when fewer than five achievements exist.
        At(Row,Surface(RowBP,TEXT("Border_Row"),TEXT("272C2DFF")),{0,0},{627,84});
        auto* Icon=Widget<UImage>(RowBP,TEXT("Image_AchievementIcon"));
        Icon->SetBrushFromMaterial(Material);Icon->SetColorAndOpacity(Color(TEXT("B3BCBFFF")));
        At(Row,Icon,{17,25},{34,34});
        At(Row,Label(RowBP,TEXT("TextBlock_AchievementName"),TEXT("Highest Streak"),21,TEXT("F0F2F1FF"),false,true),{65,29},{395,30});
        At(Row,Label(RowBP,TEXT("TextBlock_AchievementValue"),TEXT("0"),28,TEXT("F0F2F1FF"),false,false,ETextJustify::Right),{479,23},{129,40});
        Compile(RowBP,{627,94});
        CastChecked<UCareerAchievement>(RowBP->GeneratedClass->GetDefaultObject())->IconMaterial=Material;
        if(!Save(RowBP))return false;

        auto* BP=Blueprint(TEXT("WBP_MenuCareerPage"),TEXT("Dashboards/WBP_CareerPage"));
        if(!BP)return false;
        auto* Root=Widget<UCanvasPanel>(BP,TEXT("Canvas_Career"));BP->WidgetTree->RootWidget=Root;
        // Match WBP_MenuControls' heading and panel bounds without scaling the statistic text.
        auto* Title=Label(BP,TEXT("Text_CareerTitle"),TEXT("PLAYER CAREER"),36,TEXT("F0F2F1FF"),true,false,ETextJustify::Center);
        At(Root,Title,{0,185},{800,55},{.5,0},{.5,0});
        auto* Frame=Border(BP,TEXT("Border_CareerFrame"),TEXT("394143FF"),FMargin(1));
        At(Root,Frame,{0,267},{1400,700},{.5,0},{.5,0});
        auto* Back=Surface(BP,TEXT("Border_CareerBackground"),TEXT("1E2223FF"));Frame->SetContent(Back);
        auto* C=Widget<UCanvasPanel>(BP,TEXT("Canvas_CareerContent"));Back->SetContent(C);
        // Content coordinates are measured from the frame's inner edge at (261,268).
        At(C,Surface(BP,TEXT("Border_Profile"),TEXT("23292AFF")),{0,0},{1398,156});
        At(C,Surface(BP,TEXT("Border_PlayerAccent"),TEXT("D6DF55FF")),{31,41},{4,69});
        At(C,Label(BP,TEXT("Text_PlayerLabel"),TEXT("PLAYER"),12,TEXT("B3BCBFFF")),{53,40},{560,20});
        At(C,Label(BP,TEXT("TextBlock_Username"),TEXT(""),29,TEXT("F0F2F1FF"),true),{53,65},{560,48});
        At(C,Surface(BP,TEXT("Border_WinsDivider"),TEXT("394143FF")),{699,39},{1,77});
        At(C,Surface(BP,TEXT("Border_LossesDivider"),TEXT("394143FF")),{1049,39},{1,77});
        At(C,Label(BP,TEXT("Text_WinsLabel"),TEXT("WINS"),13,TEXT("B3BCBFFF")),{747,39},{240,25});
        At(C,Label(BP,TEXT("Text_LossesLabel"),TEXT("LOSSES"),13,TEXT("B3BCBFFF")),{1097,39},{260,25});
        At(C,Label(BP,TEXT("TextBlock_Wins"),TEXT("0"),46,TEXT("D6DF55FF"),true),{747,59},{240,68});
        At(C,Label(BP,TEXT("TextBlock_Losses"),TEXT("0"),46,TEXT("F0F2F1FF"),true),{1097,59},{260,68});
        At(C,Surface(BP,TEXT("Border_SummaryRule"),TEXT("394143FF")),{31,156},{1336,1});
        At(C,Label(BP,TEXT("Text_CombatHeading"),TEXT("COMBAT RECORD"),16,TEXT("B3BCBFFF")),{31,195},{640,28});
        At(C,Label(BP,TEXT("Text_AchievementsHeading"),TEXT("SPECIAL ACHIEVEMENTS"),16,TEXT("B3BCBFFF")),{727,195},{640,28});
        At(C,Surface(BP,TEXT("Border_ColumnRule"),TEXT("394143FF")),{699,198},{1,425});
        const TCHAR* Names[]={TEXT("Hits"),TEXT("Misses"),TEXT("Defeats"),TEXT("ScoredElims")};
        const TCHAR* Labels[]={TEXT("Hits"),TEXT("Misses"),TEXT("Defeats"),TEXT("Scored Elims")};
        for(int32 I=0;I<4;++I)
        {
            const float Y=247+I*94;
            At(C,Surface(BP,*(FString(TEXT("Border_Combat"))+Names[I]),I%2==0?TEXT("272C2DFF"):TEXT("222728FF")),{31,Y},{640,84});
            At(C,Label(BP,*(FString(TEXT("Text_Label"))+Names[I]),Labels[I],22,TEXT("F0F2F1FF"),false,true),{51,Y+28},{395,32});
            At(C,Label(BP,*(FString(TEXT("TextBlock_"))+Names[I]),TEXT("0"),28,TEXT("F0F2F1FF"),false,false,ETextJustify::Right),{511,Y+23},{138,40});
        }
        auto* Scroll=Widget<UScrollBox>(BP,TEXT("ScrollBox_Achievements"));
        Scroll->SetVisibility(ESlateVisibility::Visible);Scroll->SetClipping(EWidgetClipping::ClipToBounds);
        Scroll->SetScrollbarThickness({3,3});Scroll->SetScrollbarPadding(FMargin(10,0,0,0));
        Scroll->SetAllowOverscroll(false);Scroll->SetAnimateWheelScrolling(false);Scroll->SetWheelScrollMultiplier(1.f);
        FScrollBoxStyle ScrollStyle=Scroll->GetWidgetStyle();
        ScrollStyle.TopShadowBrush=FSlateNoResource();ScrollStyle.BottomShadowBrush=FSlateNoResource();
        ScrollStyle.LeftShadowBrush=FSlateNoResource();ScrollStyle.RightShadowBrush=FSlateNoResource();
        Scroll->SetWidgetStyle(ScrollStyle);
        FScrollBarStyle Bar;
        Bar.SetNormalThumbImage(FSlateColorBrush(Color(TEXT("7C878AFF"))));
        Bar.SetHoveredThumbImage(FSlateColorBrush(Color(TEXT("B3BCBFFF"))));
        Bar.SetDraggedThumbImage(FSlateColorBrush(Color(TEXT("D6DF55FF"))));
        Bar.SetVerticalTopSlotImage(FSlateColorBrush(Color(TEXT("30383AFF"))));
        Bar.SetVerticalBottomSlotImage(FSlateColorBrush(Color(TEXT("30383AFF"))));
        Scroll->SetWidgetBarStyle(Bar);
        At(C,Scroll,{727,247},{640,376});
        auto* Empty=Label(BP,TEXT("TextBlock_AchievementsEmpty"),TEXT("No special achievements yet."),20,TEXT("B3BCBFFF"),false,true);
        At(C,Empty,{747,269},{587,58});Empty->SetAutoWrapText(true);
        auto* Hint=Label(BP,TEXT("TextBlock_ScrollHint"),TEXT("Scroll for more  \u2193"),15,TEXT("889598FF"),false,true,ETextJustify::Right);
        At(C,Hint,{727,655},{627,27});Hint->SetVisibility(ESlateVisibility::Collapsed);
        auto* Status=Label(BP,TEXT("TextBlock_StatusMessage"),TEXT(""),18,TEXT("DEB15BFF"),false,true,ETextJustify::Center);
        Status->SetAutoWrapText(true);Status->SetWrapTextAt(1400);Status->SetTextOverflowPolicy(ETextOverflowPolicy::Clip);
        At(Root,Status,{0,983},{1400,66},{.5,0},{.5,0});
        Compile(BP,{1920,1080});
        auto* Defaults=CastChecked<UShooterCareerPage>(BP->GeneratedClass->GetDefaultObject());
        Defaults->CareerAchievementClass=RowBP->GeneratedClass;
        return Save(BP);
    }

    bool AttachToMenu(UWidgetBlueprint* Menu)
    {
        UClass* Career=LoadClass<UShooterCareerPage>(nullptr,TEXT("/Game/DedicatedServers/Portal/Design/WBP_MenuCareerPage.WBP_MenuCareerPage_C"));
        if(!Menu||!Career)return false;
        auto* Pages=Cast<UWidgetSwitcher>(Menu->WidgetTree->FindWidget(TEXT("WidgetSwitcher")));
        UWidget* Old=Menu->WidgetTree->FindWidget(TEXT("CareerPage"));
        if(!Pages||!Old)return false;
        const int32 Index=Pages->GetChildIndex(Old);if(Index==INDEX_NONE)return false;
        Old->Rename(nullptr,GetTransientPackage(),REN_DontCreateRedirectors|REN_NonTransactional);
        UUserWidget* New=Child(Menu,Career,TEXT("CareerPage"));
        if(!Pages->ReplaceChildAt(Index,New))return false;
        Old->Slot=nullptr;
        CastChecked<UWidgetSwitcherSlot>(New->Slot)->SetPadding(FMargin(0));
        Compile(Menu,{1920,1080});
        return true;
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCareerPageInstall,"Career.Tools.Install",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FCareerPageInstall::RunTest(const FString& Parameters)
{
    if(!FParse::Param(FCommandLine::Get(),TEXT("InstallCareerUI"))){AddInfo(TEXT("Skipped: -InstallCareerUI is required."));return true;}
    return TestTrue(TEXT("Editable Career candidate assets saved"),CareerPageInstall::Install());
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCareerPageAssign,"Career.Tools.Assign",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FCareerPageAssign::RunTest(const FString& Parameters)
{
    if(!FParse::Param(FCommandLine::Get(),TEXT("AssignCareerUI"))){AddInfo(TEXT("Skipped: -AssignCareerUI is required."));return true;}
    auto* Menu=LoadObject<UWidgetBlueprint>(nullptr,TEXT("/Game/DedicatedServers/Portal/Design/WBP_MainMenu"));
    return TestTrue(TEXT("Career assigned within existing menu"),CareerPageInstall::AttachToMenu(Menu)&&MainMenuInstall::Save(Menu));
}

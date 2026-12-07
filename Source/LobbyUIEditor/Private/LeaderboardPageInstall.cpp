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
#include "Engine/Font.h"
#include "Engine/Texture2D.h"
#include "Factories/TextureFactory.h"
#include "Misc/CommandLine.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "UI/Portal/Dashboard/LeaderboardCard.h"
#include "UI/Portal/Dashboard/LeaderboardPage.h"
#include "UObject/SavePackage.h"

namespace LeaderboardPageInstall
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

    UTexture2D* Decoration(const TCHAR* Name)
    {
        const FString Path=FString(TEXT("/Game/DedicatedServers/Portal/Design/"))+Name;
        if(auto* Existing=LoadObject<UTexture2D>(nullptr,*Path))return Existing;
        auto* Factory=NewObject<UTextureFactory>();
        bool bCancelled=false;
        auto* Texture=Cast<UTexture2D>(Factory->FactoryCreateFile(UTexture2D::StaticClass(),CreatePackage(*Path),Name,
            RF_Public|RF_Standalone,FPaths::ProjectDir()/TEXT("Source/LeaderboardUIAssets")/(FString(Name)+TEXT(".png")),nullptr,GWarn,bCancelled));
        if(!Texture||bCancelled)return nullptr;
        Texture->CompressionSettings=TC_EditorIcon;Texture->LODGroup=TEXTUREGROUP_UI;
        Texture->MipGenSettings=TMGS_NoMipmaps;Texture->NeverStream=true;Texture->SRGB=true;Texture->Filter=TF_Bilinear;
        Texture->PostEditChange();FAssetRegistryModule::AssetCreated(Texture);
        FSavePackageArgs Args;Args.TopLevelFlags=RF_Public|RF_Standalone;Args.SaveFlags=SAVE_NoError;
        return UPackage::SavePackage(Texture->GetOutermost(),Texture,*FPackageName::LongPackageNameToFilename(Path,FPackageName::GetAssetPackageExtension()),Args)?Texture:nullptr;
    }

    UImage* Picture(UWidgetBlueprint* BP,const TCHAR* Name,UTexture2D* Texture)
    {
        auto* I=Widget<UImage>(BP,Name);I->SetBrushFromTexture(Texture);I->SetColorAndOpacity(FLinearColor::White);return I;
    }
    UBorder* Badge(UWidgetBlueprint* BP,const TCHAR* Name,const TCHAR* TextName,const TCHAR* Value,
        const TCHAR* Line,const TCHAR* FillColor,const TCHAR* TextColor,float LabelOffsetY=3.f)
    {
        auto* Frame=Border(BP,Name,Line,FMargin(1));
        auto* Fill=Surface(BP,*(FString(Name)+TEXT("Fill")),FillColor);Frame->SetContent(Fill);
        auto* T=Label(BP,TextName,Value,12,TextColor,false,false,ETextJustify::Center);
        T->SetRenderTranslation(FVector2D(0,LabelOffsetY));
        Fill->SetContent(T);Fill->SetHorizontalAlignment(HAlign_Center);Fill->SetVerticalAlignment(VAlign_Center);
        return Frame;
    }

    bool Install()
    {
        HeadingFont=LoadObject<UFont>(nullptr,TEXT("/Game/UI/Foundation/Fonts/Orbitron.Orbitron"));
        BodyFont=LoadObject<UFont>(nullptr,TEXT("/Engine/EngineFonts/Roboto.Roboto"));
        auto* Overlay=Decoration(TEXT("T_LeaderboardLeaderOverlay"));
        auto* Glow=Decoration(TEXT("T_LeaderboardCornerGlow"));
        auto* Helmet=LoadObject<UTexture2D>(nullptr,TEXT("/Game/Blueprints/UI/Elims/ElimIcons/T_MannyHeadIconEdited"));
        if(!HeadingFont||!BodyFont||!Overlay||!Glow||!Helmet)return false;
        auto* RowBP=Blueprint(TEXT("WBP_MenuLeaderboardCard"),TEXT("Dashboards/WBP_LeaderboardCard"));
        if(!RowBP)return false;
        auto* Size=Widget<USizeBox>(RowBP,TEXT("SizeBox_Row"));Size->SetWidthOverride(1368);Size->SetHeightOverride(94);
        RowBP->WidgetTree->RootWidget=Size;
        auto* Row=Widget<UCanvasPanel>(RowBP,TEXT("Canvas_Row"));Size->SetContent(Row);
        // Sixteen units surround the 1336 x 84 row surface so the soft corners have room to paint.
        auto* G=Picture(RowBP,TEXT("Image_LeaderGlow"),Glow);At(Row,G,{0,0},{1368,116});G->SetVisibility(ESlateVisibility::Collapsed);
        At(Row,Surface(RowBP,TEXT("Border_Row"),TEXT("272C2DFF")),{16,16},{1336,84});
        auto* O=Picture(RowBP,TEXT("Image_LeaderOverlay"),Overlay);At(Row,O,{16,16},{1336,84});O->SetVisibility(ESlateVisibility::Collapsed);
        auto* Icon=Picture(RowBP,TEXT("Image_AchievementIcon"),Helmet);
        FSlateBrush Brush=Icon->GetBrush();
        // Use the original texture, cropping only its transparent padding to match the approved reference.
        Brush.SetUVRegion(FBox2f(FVector2f(659.f/4000.f,923.f/4000.f),FVector2f(3010.f/4000.f,3959.f/4000.f)));
        Icon->SetBrush(Brush);At(Row,Icon,{159.5f,38},{31,40});
        At(Row,Label(RowBP,TEXT("TextBlock_Place"),TEXT("0"),28,TEXT("F0F2F1FF"),true,false,ETextJustify::Center),{24,37},{100,42});
        At(Row,Label(RowBP,TEXT("TextBlock_Username"),TEXT(""),22,TEXT("F0F2F1FF"),false,true),{210,41},{842,34});
        At(Row,Label(RowBP,TEXT("TextBlock_Wins"),TEXT("0"),28,TEXT("F0F2F1FF"),false,false,ETextJustify::Right),{1176,37},{144,42});
        auto* Leader=Badge(RowBP,TEXT("Border_LeaderBadge"),TEXT("TextBlock_LeaderBadge"),TEXT("LEADER"),TEXT("687241FF"),TEXT("272C2DFF"),TEXT("D6DF55FF"));
        At(Row,Leader,{1076,45},{130,26});Leader->SetVisibility(ESlateVisibility::Collapsed);
        auto* You=Badge(RowBP,TEXT("Border_YouBadge"),TEXT("TextBlock_YouBadge"),TEXT("YOU"),TEXT("687476FF"),TEXT("303839FF"),TEXT("DDE3E2FF"),2.f);
        At(Row,You,{316,45},{52,24});You->SetVisibility(ESlateVisibility::Collapsed);
        Compile(RowBP,{1368,94});if(!Save(RowBP))return false;

        auto* BP=Blueprint(TEXT("WBP_MenuLeaderboardPage"),TEXT("Dashboards/WBP_LeaderboardPage"));
        if(!BP)return false;
        auto* Root=Widget<UCanvasPanel>(BP,TEXT("Canvas_Leaderboard"));BP->WidgetTree->RootWidget=Root;
        At(Root,Label(BP,TEXT("Text_LeaderboardTitle"),TEXT("LEADERBOARD"),36,TEXT("F0F2F1FF"),true,false,ETextJustify::Center),{0,185},{800,55},{.5,0},{.5,0});
        auto* Frame=Border(BP,TEXT("Border_LeaderboardFrame"),TEXT("394143FF"),FMargin(1));
        At(Root,Frame,{0,267},{1400,700},{.5,0},{.5,0});
        auto* Back=Surface(BP,TEXT("Border_LeaderboardBackground"),TEXT("1E2223FF"));Frame->SetContent(Back);
        auto* C=Widget<UCanvasPanel>(BP,TEXT("Canvas_LeaderboardContent"));Back->SetContent(C);
        At(C,Surface(BP,TEXT("Border_Header"),TEXT("23292AFF")),{0,0},{1398,156});
        At(C,Surface(BP,TEXT("Border_HeaderAccent"),TEXT("D6DF55FF")),{31,41},{4,69});
        At(C,Label(BP,TEXT("Text_PanelHeading"),TEXT("TOP 10 PLAYERS"),26,TEXT("F0F2F1FF"),true),{53,38},{1000,42});
        At(C,Label(BP,TEXT("Text_Subtitle"),TEXT("Ranked by match wins"),20,TEXT("B3BCBFFF"),false,true),{53,85},{1000,32});
        At(C,Surface(BP,TEXT("Border_HeaderRule"),TEXT("394143FF")),{31,156},{1336,1});
        At(C,Label(BP,TEXT("Text_RankHeader"),TEXT("RANK"),16,TEXT("B3BCBFFF"),false,false,ETextJustify::Center),{31,195},{116,28});
        At(C,Label(BP,TEXT("Text_PlayerHeader"),TEXT("PLAYER"),16,TEXT("B3BCBFFF")),{173,195},{800,28});
        At(C,Label(BP,TEXT("Text_WinsHeader"),TEXT("WINS"),16,TEXT("B3BCBFFF"),false,false,ETextJustify::Right),{1135,195},{200,28});
        auto* Scroll=Widget<UScrollBox>(BP,TEXT("ScrollBox_Leaderboard"));
        Scroll->SetVisibility(ESlateVisibility::Visible);Scroll->SetClipping(EWidgetClipping::ClipToBounds);
        Scroll->SetScrollbarThickness({3,3});Scroll->SetScrollbarPadding(FMargin(10,0,0,0));
        Scroll->SetAllowOverscroll(false);Scroll->SetAnimateWheelScrolling(false);
        FScrollBoxStyle ScrollStyle=Scroll->GetWidgetStyle();
        ScrollStyle.TopShadowBrush=FSlateNoResource();ScrollStyle.BottomShadowBrush=FSlateNoResource();
        ScrollStyle.LeftShadowBrush=FSlateNoResource();ScrollStyle.RightShadowBrush=FSlateNoResource();Scroll->SetWidgetStyle(ScrollStyle);
        FScrollBarStyle Bar;
        Bar.SetNormalThumbImage(FSlateColorBrush(Color(TEXT("7C878AFF"))));
        Bar.SetHoveredThumbImage(FSlateColorBrush(Color(TEXT("B3BCBFFF"))));Bar.SetDraggedThumbImage(FSlateColorBrush(Color(TEXT("D6DF55FF"))));
        Bar.SetVerticalTopSlotImage(FSlateColorBrush(Color(TEXT("30383AFF"))));Bar.SetVerticalBottomSlotImage(FSlateColorBrush(Color(TEXT("30383AFF"))));Scroll->SetWidgetBarStyle(Bar);
        At(C,Scroll,{15,231},{1381,392});
        auto* Empty=Label(BP,TEXT("TextBlock_LeaderboardEmpty"),TEXT("No players ranked yet."),20,TEXT("B3BCBFFF"),false,true);
        At(C,Empty,{31,272},{1200,50});Empty->SetVisibility(ESlateVisibility::Collapsed);
        At(C,Label(BP,TEXT("Text_TieNote"),TEXT("Equal wins share the same rank."),16,TEXT("889598FF"),false,true),{31,657},{950,28});
        auto* Hint=Label(BP,TEXT("TextBlock_ScrollHint"),TEXT("Scroll for more  \u2193"),15,TEXT("889598FF"),false,true,ETextJustify::Right);
        At(C,Hint,{1067,655},{300,28});Hint->SetVisibility(ESlateVisibility::Collapsed);
        auto* Status=Label(BP,TEXT("TextBlock_StatusMessage"),TEXT(""),18,TEXT("DEB15BFF"),false,true,ETextJustify::Center);
        Status->SetAutoWrapText(true);Status->SetWrapTextAt(1400);Status->SetTextOverflowPolicy(ETextOverflowPolicy::Clip);
        At(Root,Status,{0,983},{1400,66},{.5,0},{.5,0});
        Compile(BP,{1920,1080});
        CastChecked<ULeaderboardPage>(BP->GeneratedClass->GetDefaultObject())->LeaderboardCardClass=RowBP->GeneratedClass;
        return Save(BP);
    }

    bool AttachToMenu(UWidgetBlueprint* Menu)
    {
        UClass* Page=LoadClass<ULeaderboardPage>(nullptr,TEXT("/Game/DedicatedServers/Portal/Design/WBP_MenuLeaderboardPage.WBP_MenuLeaderboardPage_C"));
        if(!Menu||!Page)return false;
        auto* Pages=Cast<UWidgetSwitcher>(Menu->WidgetTree->FindWidget(TEXT("WidgetSwitcher")));
        UWidget* Old=Menu->WidgetTree->FindWidget(TEXT("LeaderboardPage"));
        if(!Pages||!Old)return false;
        const int32 Index=Pages->GetChildIndex(Old);if(Index==INDEX_NONE)return false;
        Old->Rename(nullptr,GetTransientPackage(),REN_DontCreateRedirectors|REN_NonTransactional);
        auto* New=Child(Menu,Page,TEXT("LeaderboardPage"));
        if(!Pages->ReplaceChildAt(Index,New))return false;
        Old->Slot=nullptr;CastChecked<UWidgetSwitcherSlot>(New->Slot)->SetPadding(FMargin(0));
        Compile(Menu,{1920,1080});return true;
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLeaderboardPageInstall,"Leaderboard.Tools.Install",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLeaderboardPageInstall::RunTest(const FString& Parameters)
{
    if(!FParse::Param(FCommandLine::Get(),TEXT("InstallLeaderboardUI"))){AddInfo(TEXT("Skipped: -InstallLeaderboardUI is required."));return true;}
    return TestTrue(TEXT("Editable Leaderboard candidates saved"),LeaderboardPageInstall::Install());
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLeaderboardPageAssign,"Leaderboard.Tools.Assign",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLeaderboardPageAssign::RunTest(const FString& Parameters)
{
    if(!FParse::Param(FCommandLine::Get(),TEXT("AssignLeaderboardUI"))){AddInfo(TEXT("Skipped: -AssignLeaderboardUI is required."));return true;}
    auto* Menu=LoadObject<UWidgetBlueprint>(nullptr,TEXT("/Game/DedicatedServers/Portal/Design/WBP_MainMenu"));
    return TestTrue(TEXT("Leaderboard assigned in existing menu"),LeaderboardPageInstall::AttachToMenu(Menu)&&MainMenuInstall::Save(Menu));
}

#include "Misc/AutomationTest.h"
#include "MainMenuWidgetBuilder.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Blueprint/WidgetTree.h"
#include "Blueprint/WidgetBlueprintGeneratedClass.h"
#include "Brushes/SlateColorBrush.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/ButtonSlot.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/Image.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/WidgetSwitcher.h"
#include "Components/WidgetSwitcherSlot.h"
#include "Engine/Font.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Misc/CommandLine.h"
#include "Misc/PackageName.h"
#include "UObject/SavePackage.h"
#include "SettingsWidgetBuilder.h"
#include "UObject/UnrealType.h"
#include "WidgetBlueprint.h"
#include "UI/API/GameSessions/JoinGame.h"
#include "UI/Portal/Dashboard/DashboardOverlay.h"
#include "UI/Portal/Dashboard/GamePage.h"
#include "UI/Portal/Dropdown/AccountDropdown.h"
#include "UI/Portal/SignIn/AccountDropdown_Expanded.h"
#include "UI/Portal/PortalHUD.h"

namespace MainMenuInstall
{
    const FString Folder = TEXT("/Game/DedicatedServers/Portal/Design/");
    const FString Original = TEXT("/Game/DedicatedServers/Portal/");
    UFont* HeadingFont = nullptr;
    UFont* BodyFont = nullptr;
    FLinearColor Color(const TCHAR* Hex) { return FLinearColor::FromSRGBColor(FColor::FromHex(Hex)); }

    // Duplicate native-backed assets to preserve their parent classes, event graphs
    // and configured service classes. The original assets remain available to revert.
    UWidgetBlueprint* Blueprint(const TCHAR* Name, const TCHAR* Source = nullptr)
    {
        const FString Path = Folder + Name;
        UWidgetBlueprint* BP = LoadObject<UWidgetBlueprint>(nullptr, *Path);
        if (!BP)
        {
            UPackage* Package = CreatePackage(*Path);
            if (Source)
            {
                UWidgetBlueprint* Base = LoadObject<UWidgetBlueprint>(nullptr, *(Original + Source));
                if (!Base) return nullptr;
                BP = DuplicateObject<UWidgetBlueprint>(Base, Package, Name);
            }
            else BP = CastChecked<UWidgetBlueprint>(FKismetEditorUtilities::CreateBlueprint(UUserWidget::StaticClass(), Package, Name,
                BPTYPE_Normal, UWidgetBlueprint::StaticClass(), UWidgetBlueprintGeneratedClass::StaticClass()));
            FAssetRegistryModule::AssetCreated(BP);
        }
        // Never run as an automatic migration: rebuilding discards later Designer edits.
        if (BP->WidgetTree) BP->WidgetTree->Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors | REN_NonTransactional);
        BP->WidgetTree = NewObject<UWidgetTree>(BP, TEXT("WidgetTree"), RF_Transactional);
        return BP;
    }

    void Compile(UWidgetBlueprint* BP, FVector2D Size)
    {
        FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(BP);
        FKismetEditorUtilities::CompileBlueprint(BP);
        check(BP->Status != BS_Error);
        UUserWidget* CDO = CastChecked<UUserWidget>(BP->GeneratedClass->GetDefaultObject());
        CDO->DesignSizeMode = EDesignPreviewSizeMode::Custom;
        CDO->DesignTimeSize = Size;
        CDO->SetIsFocusable(false);
    }

    bool Save(UBlueprint* BP)
    {
        BP->MarkPackageDirty();
        FSavePackageArgs Args;
        Args.TopLevelFlags = RF_Public | RF_Standalone;
        Args.SaveFlags = SAVE_NoError;
        return UPackage::SavePackage(BP->GetOutermost(), BP,
            *FPackageName::LongPackageNameToFilename(BP->GetOutermost()->GetName(), FPackageName::GetAssetPackageExtension()), Args);
    }

    UCanvasPanelSlot* Place(UCanvasPanel* Canvas, UWidget* Child, FVector2D Position, FVector2D Size,
        FVector2D Anchor = FVector2D::ZeroVector, FVector2D Alignment = FVector2D::ZeroVector)
    {
        auto* Slot = Canvas->AddChildToCanvas(Child);
        Slot->SetAnchors(FAnchors(Anchor.X, Anchor.Y));
        Slot->SetAlignment(Alignment);
        Slot->SetPosition(Position);
        Slot->SetSize(Size);
        return Slot;
    }

    void Fill(UCanvasPanel* Canvas, UWidget* Child)
    {
        auto* Slot = Place(Canvas, Child, {}, {});
        Slot->SetAnchors(FAnchors(0, 0, 1, 1));
        Slot->SetOffsets(FMargin(0));
    }

    UTextBlock* Text(UWidgetBlueprint* BP, const TCHAR* Name, const FString& Value, float Pixels,
        const TCHAR* Hex = TEXT("F0F2F1FF"), bool Bold = false, bool Body = false,
        ETextJustify::Type Justification = ETextJustify::Left)
    {
        auto* T = Widget<UTextBlock>(BP, Name);
        T->SetText(FText::FromString(Value));
        T->SetFont(FSlateFontInfo(Body ? BodyFont : HeadingFont, Pixels * .75f,
            Body ? FName(TEXT("Regular")) : FName(Bold ? TEXT("Orbitron-Bold") : TEXT("Orbitron-Medium"))));
        T->SetColorAndOpacity(Color(Hex));
        T->SetJustification(Justification);
        T->SetTextOverflowPolicy(ETextOverflowPolicy::Ellipsis);
        return T;
    }

    UBorder* Border(UWidgetBlueprint* BP, const TCHAR* Name, const TCHAR* Hex, FMargin Padding = FMargin(0))
    {
        auto* B = Widget<UBorder>(BP, Name);
        B->SetBrush(FSlateColorBrush(FLinearColor::White));
        B->SetBrushColor(Color(Hex));
        B->SetPadding(Padding);
        return B;
    }

    UButton* Button(UWidgetBlueprint* BP, const TCHAR* Name, const TCHAR* TextName, const TCHAR* Label, bool Primary, bool Navigation = false)
    {
        auto* B = Widget<UButton>(BP, Name);
        B->SetVisibility(ESlateVisibility::Visible);
        FButtonStyle Style;
        Style.SetNormal(FSlateColorBrush(Color(Primary ? TEXT("D6DF55FF") : Navigation ? TEXT("00000000") : TEXT("272C2DFF"))));
        Style.SetHovered(FSlateColorBrush(Color(Primary ? TEXT("E7EF78FF") : TEXT("394143FF"))));
        Style.SetPressed(FSlateColorBrush(Color(Primary ? TEXT("B6BE46FF") : TEXT("202627FF"))));
        Style.SetDisabled(FSlateColorBrush(Color(Navigation ? TEXT("00000000") : TEXT("303638FF"))));
        Style.SetNormalForeground(Color(Primary ? TEXT("171C1BFF") : TEXT("B3BCBFFF")));
        Style.SetHoveredForeground(Color(Primary ? TEXT("171C1BFF") : TEXT("F0F2F1FF")));
        Style.SetPressedForeground(Color(Primary ? TEXT("171C1BFF") : TEXT("F0F2F1FF")));
        Style.SetDisabledForeground(FLinearColor::White);
        Style.SetNormalPadding(FMargin(0));
        Style.SetPressedPadding(FMargin(0));
        B->SetStyle(Style);
        B->SetBackgroundColor(FLinearColor::White);
        auto* T = Text(BP, TextName, Label, Primary ? 23 : Navigation ? 21 : 18, TEXT("F0F2F1FF"), Primary, false, ETextJustify::Center);
        T->SetColorAndOpacity(FSlateColor::UseForeground());
        if (Primary)
        {
            auto* Contents=Widget<UCanvasPanel>(BP,TEXT("Canvas_JoinButtonContents"));
            B->SetContent(Contents);
            CastChecked<UButtonSlot>(Contents->Slot)->SetHorizontalAlignment(HAlign_Fill);
            CastChecked<UButtonSlot>(Contents->Slot)->SetVerticalAlignment(VAlign_Fill);
            Place(Contents,T,{0,0},{400,34},{.5,.5},{.5,.5});
            auto* Arrow=Text(BP,TEXT("Text_JoinArrow"),TEXT("\u2192"),23,TEXT("171C1BFF"),false,true);
            Arrow->SetColorAndOpacity(FSlateColor::UseForeground());
            Place(Contents,Arrow,{-20,0},{20,34},{1,.5},{1,.5});
        }
        else B->SetContent(T);
        return B;
    }

    UUserWidget* Child(UWidgetBlueprint* BP, UClass* Class, const TCHAR* Name)
    {
        auto* W = BP->WidgetTree->ConstructWidget<UUserWidget>(Class, Name);
        W->bIsVariable = true;
        W->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
        // Nested widget templates have their own serialized defaults. Set the
        // presentation choice on the template as well as on its class defaults.
        if (auto* Account=Cast<UAccountDropdown>(W))
        {
            Account->bUseDesignerButtonStyle=true;
            Account->HoveredTextColor=Color(TEXT("F0F2F1FF"));
            Account->UnHoveredTextColor=Color(TEXT("F0F2F1FF"));
        }
        if (auto* Expanded=Cast<UAccountDropdown_Expanded>(W))
        {
            Expanded->bUseDesignerButtonStyle=true;
            Expanded->HoveredTextColor=Color(TEXT("D6DF55FF"));
            Expanded->UnHoveredTextColor=Color(TEXT("F0F2F1FF"));
        }
        return W;
    }

    FString Keys(UInputMappingContext* IMC, const TCHAR* ActionName, bool Gamepad)
    {
        TArray<FString> Labels;
        for (const auto& M : IMC->GetMappings())
        {
            if (!M.Action || M.Action->GetFName() != ActionName || M.Key.IsGamepadKey() != Gamepad) continue;
            FString Label = M.Key.GetDisplayName(false).ToString();
            if (M.Key == EKeys::Mouse2D) Label = TEXT("Mouse");
            if (M.Key == EKeys::Gamepad_Left2D) Label = TEXT("Left stick");
            if (M.Key == EKeys::Gamepad_Right2D) Label = TEXT("Right stick");
            if (M.Key == EKeys::Gamepad_FaceButton_Top) Label = TEXT("Face button: top");
            if (M.Key == EKeys::Gamepad_FaceButton_Left) Label = TEXT("Face button: left");
            if (M.Key == EKeys::Gamepad_FaceButton_Right) Label = TEXT("Face button: right");
            if (M.Key == EKeys::Gamepad_FaceButton_Bottom) Label = TEXT("Face button: bottom");
            if (M.Key == EKeys::Gamepad_LeftTrigger) Label = TEXT("Left trigger");
            if (M.Key == EKeys::Gamepad_RightTrigger) Label = TEXT("Right trigger");
            Labels.AddUnique(Label);
        }
        if (!Gamepad && FName(ActionName)==TEXT("IA_Move") && Labels.Num()==4 &&
            Labels.Contains(TEXT("W")) && Labels.Contains(TEXT("A")) && Labels.Contains(TEXT("S")) && Labels.Contains(TEXT("D")))
            return TEXT("W / A / S / D");
        return Labels.IsEmpty() ? TEXT("Unassigned") : FString::Join(Labels, TEXT(" / "));
    }

    bool Install()
    {
        HeadingFont = LoadObject<UFont>(nullptr, TEXT("/Game/UI/Foundation/Fonts/Orbitron.Orbitron"));
        BodyFont = LoadObject<UFont>(nullptr, TEXT("/Engine/EngineFonts/Roboto.Roboto"));
        if (!HeadingFont || !BodyFont) return false;
        auto* JoinBP = Blueprint(TEXT("WBP_MenuJoinGame"), TEXT("WBP_JoinGame"));
        auto* JoinRoot = Widget<UCanvasPanel>(JoinBP, TEXT("Canvas_Join"));
        JoinBP->WidgetTree->RootWidget = JoinRoot;
        auto* Status = Text(JoinBP, TEXT("TextBlock_StatusMessage"), TEXT(""), 18, TEXT("DEB15BFF"), false, true, ETextJustify::Center);
        Status->SetAutoWrapText(true); Status->SetWrapTextAt(640); Status->SetTextOverflowPolicy(ETextOverflowPolicy::Clip);
        Place(JoinRoot, Status, {0, 0}, {640, 68});
        auto* Description = Text(JoinBP, TEXT("Text_Description"), TEXT("Every player for themselves."), 23, TEXT("D6DCDCFF"), false, true, ETextJustify::Center);
        auto* Instruction = Text(JoinBP, TEXT("Text_Instruction"), TEXT("Join a lobby and prepare for the next match."), 21, TEXT("B8C2C1FF"), false, true, ETextJustify::Center);
        for (UTextBlock* T : {Description, Instruction}) { T->SetShadowColorAndOpacity(FLinearColor(0,0,0,.85f)); T->SetShadowOffset({0,1}); }
        Place(JoinRoot, Description, {0, 75}, {640, 31});
        Place(JoinRoot, Instruction, {0, 112}, {640, 29});
        Place(JoinRoot, Button(JoinBP, TEXT("Button_JoinGame"), TEXT("TextBlock_229"), TEXT("JOIN GAME"), true), {60,171}, {520,65});
        Compile(JoinBP, {640,236}); if (!Save(JoinBP)) return false;

        auto* GameBP = Blueprint(TEXT("WBP_MenuGamePage"), TEXT("Dashboards/WBP_GamePage"));
        auto* GameRoot = Widget<UCanvasPanel>(GameBP, TEXT("Canvas_GamePage"));
        GameBP->WidgetTree->RootWidget = GameRoot;
        auto* ModeTitle = Text(GameBP, TEXT("TextBlock_0"), TEXT("FREE-FOR-ALL"), 44, TEXT("F0F2F1FF"), true, false, ETextJustify::Center);
        ModeTitle->SetShadowColorAndOpacity(FLinearColor(0,0,0,.8f)); ModeTitle->SetShadowOffset({0,2});
        Place(GameRoot, ModeTitle, {0,235}, {660,60}, {.5,0}, {.5,0});
        Place(GameRoot, Text(GameBP,TEXT("Text_ModeSubtitle"),TEXT("ONLINE MULTIPLAYER"),15,TEXT("B3BCBFFF"),false,false,ETextJustify::Center), {0,300},{540,28},{.5,0},{.5,0});
        Place(GameRoot, Border(GameBP,TEXT("Border_ModeRule"),TEXT("687068FF")), {0,348},{114,1},{.5,0},{.5,0});
        Place(GameRoot, Child(GameBP,JoinBP->GeneratedClass,TEXT("JoinGameWidget")), {0,-102},{640,236},{.5,1},{.5,1});
        Compile(GameBP,{1920,1080}); if(!Save(GameBP))return false;

        auto* ExpandedBP=Blueprint(TEXT("WBP_MenuAccountExpanded"),TEXT("Dropdown/WBP_Expanded"));
        auto* ExpandedFrame=Border(ExpandedBP,TEXT("Border_AccountFrame"),TEXT("394143FF"),FMargin(1));
        ExpandedBP->WidgetTree->RootWidget=ExpandedFrame;
        auto* ExpandedBG=Border(ExpandedBP,TEXT("Border_AccountBackground"),TEXT("1E2223FF")); ExpandedFrame->SetContent(ExpandedBG);
        auto* ExpandedRoot=Widget<UCanvasPanel>(ExpandedBP,TEXT("Canvas_AccountExpanded")); ExpandedBG->SetContent(ExpandedRoot);
        auto* Email=Text(ExpandedBP,TEXT("TextBlock_Email"),TEXT("player@example.com"),18,TEXT("B3BCBFFF"),false,true);
        Email->SetAutoWrapText(true); Email->SetWrapTextAt(310); Email->SetTextOverflowPolicy(ETextOverflowPolicy::Clip);
        Email->SetWrappingPolicy(ETextWrappingPolicy::AllowPerCharacterWrapping);
        Email->SetClipping(EWidgetClipping::ClipToBounds);
        Place(ExpandedRoot,Email,{23,18},{312,58});
        Place(ExpandedRoot,Button(ExpandedBP,TEXT("Button_SignOut"),TEXT("TextBlock_ButtonSignOut"),TEXT("SIGN OUT"),false),{23,86},{312,40});
        Compile(ExpandedBP,{360,148});
        auto* ExpandedCDO=CastChecked<UAccountDropdown_Expanded>(ExpandedBP->GeneratedClass->GetDefaultObject());
        ExpandedCDO->bUseDesignerButtonStyle=true;
        ExpandedCDO->HoveredTextColor=Color(TEXT("D6DF55FF")); ExpandedCDO->UnHoveredTextColor=Color(TEXT("F0F2F1FF"));
        if(!Save(ExpandedBP))return false;

        auto* CollapsedBP=Blueprint(TEXT("WBP_MenuAccountCollapsed"),TEXT("Dropdown/WBP_Collapsed"));
        CollapsedBP->WidgetTree->RootWidget=Widget<UCanvasPanel>(CollapsedBP,TEXT("Canvas_Empty"));
        Compile(CollapsedBP,{360,148}); if(!Save(CollapsedBP))return false;
        auto* AccountBP=Blueprint(TEXT("WBP_MenuAccount"),TEXT("Dropdown/WBP_Dropdown"));
        auto* AccountRoot=Widget<UCanvasPanel>(AccountBP,TEXT("Canvas_Account")); AccountBP->WidgetTree->RootWidget=AccountRoot;
        auto* Switcher=Widget<UWidgetSwitcher>(AccountBP,TEXT("WidgetSwitcher"));
        Switcher->AddChild(Child(AccountBP,ExpandedBP->GeneratedClass,TEXT("ExpandedWidget")));
        Switcher->AddChild(Child(AccountBP,CollapsedBP->GeneratedClass,TEXT("CollapsedWidget")));
        Switcher->SetActiveWidgetIndex(1);
        Place(AccountRoot,Switcher,{0,60},{360,148});
        auto* Header=Border(AccountBP,TEXT("Border_AccountHeader"),TEXT("394143FF"),FMargin(1));
        Place(AccountRoot,Header,{138,0},{222,52});
        auto* Expander=Button(AccountBP,TEXT("Button_Expander"),TEXT("TextBlock_ButtonText"),TEXT("ACCOUNT"),false);
        Header->SetContent(Expander);
        auto* Name=CastChecked<UTextBlock>(Expander->GetContent());
        Name->SetJustification(ETextJustify::Left); Name->SetClipping(EWidgetClipping::ClipToBounds);
        auto* NameSlot=CastChecked<UButtonSlot>(Name->Slot); NameSlot->SetPadding(FMargin(18,0,40,0)); NameSlot->SetHorizontalAlignment(HAlign_Fill);
        Place(AccountRoot,Border(AccountBP,TEXT("Border_AccountAccent"),TEXT("D6DF55FF")),{154,16},{4,20});
        NameSlot->SetPadding(FMargin(34,0,34,0));
        auto* Triangle=Widget<UImage>(AccountBP,TEXT("Image_Triangle")); Triangle->SetColorAndOpacity(Color(TEXT("B3BCBFFF")));
        Place(AccountRoot,Triangle,{325,20},{12,12});
        Compile(AccountBP,{360,208});
        auto* AccountCDO=CastChecked<UAccountDropdown>(AccountBP->GeneratedClass->GetDefaultObject());
        AccountCDO->bUseDesignerButtonStyle=true;
        AccountCDO->HoveredTextColor=Color(TEXT("F0F2F1FF")); AccountCDO->UnHoveredTextColor=Color(TEXT("F0F2F1FF"));
        if(!Save(AccountBP))return false;

        auto* ControlsBP=Blueprint(TEXT("WBP_MenuControls"));
        auto* ControlsRoot=Widget<UCanvasPanel>(ControlsBP,TEXT("Canvas_Controls")); ControlsBP->WidgetTree->RootWidget=ControlsRoot;
        Place(ControlsRoot,Text(ControlsBP,TEXT("Text_Title"),TEXT("CONTROLS"),36,TEXT("F0F2F1FF"),true,false,ETextJustify::Center),{0,185},{800,55},{.5,0},{.5,0});
        auto* Frame=Border(ControlsBP,TEXT("Border_ControlsFrame"),TEXT("394143FF"),FMargin(1));
        Place(ControlsRoot,Frame,{0,267},{1400,700},{.5,0},{.5,0});
        auto* Background=Border(ControlsBP,TEXT("Border_ControlsBackground"),TEXT("1E2223FA")); Frame->SetContent(Background);
        auto* Table=Widget<UCanvasPanel>(ControlsBP,TEXT("Canvas_Bindings")); Background->SetContent(Table);
        for (const auto& Column : TArray<TPair<float,FString>>{{32,TEXT("ACTION")},{450,TEXT("KEYBOARD / MOUSE")},{945,TEXT("GAMEPAD")}})
            Place(Table,Text(ControlsBP,*FString::Printf(TEXT("Text_Column%d"),int32(Column.Key)),Column.Value,16,TEXT("B3BCBFFF")),{Column.Key,27},{390,28});
        UInputMappingContext* IMC=LoadObject<UInputMappingContext>(nullptr,TEXT("/Game/Input/IMC_ShooterCharacter")); if(!IMC)return false;
        auto Group=[&](const TCHAR* Name,float Y)
        {
            Place(Table,Text(ControlsBP,*FString::Printf(TEXT("Text_%s"),Name),Name,16,TEXT("D6DF55FF"),true),{32,Y},{360,26});
            Place(Table,Border(ControlsBP,*FString::Printf(TEXT("Rule_%s"),Name),TEXT("394143FF")),{32,Y+30},{1334,1});
        };
        auto Row=[&](const TCHAR* Action,const TCHAR* Label,float Y)
        {
            Place(Table,Text(ControlsBP,*FString::Printf(TEXT("Label_%s"),Action),Label,20,TEXT("F0F2F1FF"),false,true),{32,Y},{390,30});
            const FString Keyboard = FName(Action) == TEXT("IA_CycleWeapon")
                ? FString(TEXT("1 / 2 / 3  |  ")) + Keys(IMC,Action,false) : Keys(IMC,Action,false);
            Place(Table,Text(ControlsBP,*FString::Printf(TEXT("Keys_%s"),Action),Keyboard,20,TEXT("F0F2F1FF"),false,true),{450,Y},{470,30});
            Place(Table,Text(ControlsBP,*FString::Printf(TEXT("Pad_%s"),Action),Keys(IMC,Action,true),20,TEXT("B3BCBFFF"),false,true),{945,Y},{410,30});
        };
        Group(TEXT("MOVEMENT"),78);
        Row(TEXT("IA_Move"),TEXT("Move"),118); Row(TEXT("IA_Look"),TEXT("Look"),158);
        Row(TEXT("IA_Jump"),TEXT("Jump"),198); Row(TEXT("IA_Crouch"),TEXT("Crouch"),238);
        Group(TEXT("COMBAT"),296);
        Row(TEXT("IA_FireWeapon"),TEXT("Fire"),336); Row(TEXT("IA_Aim"),TEXT("Aim"),376);
        Row(TEXT("IA_Reload"),TEXT("Reload"),416); Row(TEXT("IA_CycleWeapon"),TEXT("Pistol / Rifle / Shotgun"),456);
        Row(TEXT("IA_Melee"),TEXT("Melee"),496);
        Group(TEXT("INTERFACE"),550);
        Row(TEXT("IA_Scorecard"),TEXT("Scorecard (hold)"),585); Row(TEXT("IA_Quit"),TEXT("Quit menu"),620);
        Place(Table,Text(ControlsBP,TEXT("Text_ControlsNote"),TEXT("Controls reference. Gamepad face buttons are named by position."),16,TEXT("899596FF"),false,true),{32,655},{1334,26});
        Compile(ControlsBP,{1920,1080}); if(!Save(ControlsBP))return false;

        auto* MainBP=Blueprint(TEXT("WBP_MainMenu"),TEXT("Dashboards/WBP_DashboardOverlay"));
        auto* Root=Widget<UCanvasPanel>(MainBP,TEXT("Canvas_MainMenu")); MainBP->WidgetTree->RootWidget=Root;
        auto* Pages=Widget<UWidgetSwitcher>(MainBP,TEXT("WidgetSwitcher")); Fill(Root,Pages);
        Pages->AddChild(Child(MainBP,GameBP->GeneratedClass,TEXT("GamePage")));
        // A later explicit rebuild must retain the installed Career design.
        const bool bHasCareerDesign=FPackageName::DoesPackageExist(Folder+TEXT("WBP_MenuCareerPage"));
        UClass* Career=LoadClass<UUserWidget>(nullptr,*(bHasCareerDesign
            ? Folder+TEXT("WBP_MenuCareerPage.WBP_MenuCareerPage_C")
            : Original+TEXT("Dashboards/WBP_CareerPage.WBP_CareerPage_C")));
        const bool bHasLeaderboardDesign=FPackageName::DoesPackageExist(Folder+TEXT("WBP_MenuLeaderboardPage"));
        UClass* Leaderboard=LoadClass<UUserWidget>(nullptr,*(bHasLeaderboardDesign
            ? Folder+TEXT("WBP_MenuLeaderboardPage.WBP_MenuLeaderboardPage_C")
            : Original+TEXT("Dashboards/WBP_LeaderboardPage.WBP_LeaderboardPage_C")));
        if(!Career||!Leaderboard)return false;
        // Existing data pages previously lived below a navigation row. Keep that inset.
        for(const auto& Page:TArray<TPair<UClass*,FString>>{{Career,TEXT("CareerPage")},{Leaderboard,TEXT("LeaderboardPage")}})
        {
            // Bound pages remain direct switcher children; their slot keeps the header clear.
            auto* W=Child(MainBP,Page.Key,*Page.Value);
            CastChecked<UWidgetSwitcherSlot>(Pages->AddChild(W))->SetPadding(
                ((Page.Key==Career && bHasCareerDesign) || (Page.Key==Leaderboard && bHasLeaderboardDesign)) ? FMargin(0) : FMargin(0,127,0,0));
        }
        Pages->AddChild(Child(MainBP,ControlsBP->GeneratedClass,TEXT("ControlsPage")));
        Pages->SetActiveWidgetIndex(0);
        auto* Bar=Border(MainBP,TEXT("Border_Navigation"),TEXT("141819FF"));
        auto* BarSlot=Place(Root,Bar,{0,0},{1920,127}); BarSlot->SetAnchors(FAnchors(0,0,1,0)); BarSlot->SetOffsets(FMargin(0,0,0,127)); BarSlot->SetZOrder(5);
        auto* Nav=Widget<UCanvasPanel>(MainBP,TEXT("Canvas_Navigation")); Bar->SetContent(Nav);
        auto* StatusDot = Border(MainBP,TEXT("Border_BrandAccent"),TEXT("91989EFF"));
        StatusDot->SetBrush(FSlateRoundedBoxBrush(FLinearColor::White, 5.f));
        Place(Nav,StatusDot,{64,65},{10,10});
        Place(Nav,Text(MainBP,TEXT("Text_Brand"),TEXT("OFFLINE"),26,TEXT("F0F2F1FF"),true),{85,54},{310,42});
        struct FTab { const TCHAR* Button; const TCHAR* Label; const TCHAR* Marker; float X; float Width; };
        for(const FTab& Tab:TArray<FTab>{{TEXT("GameButton"),TEXT("PLAY"),TEXT("GameSelectionMarker"),457,121},{TEXT("CareerButton"),TEXT("CAREER"),TEXT("CareerSelectionMarker"),614,165},{TEXT("LeaderboardButton"),TEXT("LEADERBOARD"),TEXT("LeaderboardSelectionMarker"),814,252},{TEXT("ControlsButton"),TEXT("SETTINGS"),TEXT("ControlsSelectionMarker"),1108,188}})
        {
            auto* B=Button(MainBP,Tab.Button,*(FString(TEXT("Text_"))+Tab.Button),Tab.Label,false,true);
            Place(Nav,B,{Tab.X,44},{Tab.Width,54});
            auto* Marker=Border(MainBP,Tab.Marker,TEXT("D6DF55FF"));
            Marker->SetVisibility(Tab.X==457?ESlateVisibility::HitTestInvisible:ESlateVisibility::Collapsed);
            Place(Nav,Marker,{Tab.X,114},{Tab.Width,4});
        }
        auto* BottomRule=Place(Nav,Border(MainBP,TEXT("Border_NavRule"),TEXT("394143FF")),{0,126},{1920,1});
        BottomRule->SetAnchors(FAnchors(0,0,1,0)); BottomRule->SetOffsets(FMargin(0,126,0,1));
        auto* Account=Child(MainBP,AccountBP->GeneratedClass,TEXT("WBP_Dropdown"));
        Place(Root,Account,{-64,46},{360,208},{1,0},{1,0})->SetZOrder(10);
        // Preserve the Designer Settings integration when explicitly rebuilding the menu.
        if (FPackageName::DoesPackageExist(TEXT("/Game/DedicatedServers/Portal/Design/Settings/WBP_SettingsScreen")))
            if (!SettingsWidgetBuilder::AttachToMenu(MainBP)) return false;
        Compile(MainBP,{1920,1080}); if(!Save(MainBP))return false;
        // Assignment is a separate explicit final step, after the saved candidates pass verification.
        return true;
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMainMenuInstall,"MainMenu.Tools.Install",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FMainMenuInstall::RunTest(const FString& Parameters)
{
    if(!FParse::Param(FCommandLine::Get(),TEXT("InstallMainMenuUI"))) { AddInfo(TEXT("Skipped: -InstallMainMenuUI is required to build/rebuild the editable candidate assets.")); return true; }
    return TestTrue(TEXT("Menu candidate assets created"),MainMenuInstall::Install());
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMainMenuAssign,"MainMenu.Tools.Assign",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FMainMenuAssign::RunTest(const FString& Parameters)
{
    if(!FParse::Param(FCommandLine::Get(),TEXT("AssignMainMenuUI"))) { AddInfo(TEXT("Skipped: -AssignMainMenuUI is required.")); return true; }
    auto* HUD=LoadObject<UBlueprint>(nullptr,TEXT("/Game/DedicatedServers/Portal/BP_PortalHUD"));
    UClass* Menu=LoadClass<UDashboardOverlay>(nullptr,TEXT("/Game/DedicatedServers/Portal/Design/WBP_MainMenu.WBP_MainMenu_C"));
    if(!TestNotNull(TEXT("Portal HUD"),HUD)||!TestNotNull(TEXT("New menu"),Menu))return false;
    CastChecked<APortalHUD>(HUD->GeneratedClass->GetDefaultObject())->DashboardOverlayClass=Menu;
    return TestTrue(TEXT("Assigned approved main menu"),MainMenuInstall::Save(HUD));
}

#include "Misc/AutomationTest.h"
#include "MainMenuWidgetBuilder.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Blueprint/WidgetBlueprintGeneratedClass.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/ButtonSlot.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/EditableTextBox.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "EdGraph/EdGraph.h"
#include "EdGraphSchema_K2.h"
#include "Engine/Font.h"
#include "HAL/FileManager.h"
#include "K2Node_CallFunction.h"
#include "K2Node_ComponentBoundEvent.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "UObject/UnrealType.h"
#include "UI/API/GameSessions/JoinGame.h"
#include "UI/Rooms/RushlineRoomWidgets.h"
#include "WidgetBlueprint.h"

namespace PeerRoomUIInstall
{
using namespace MainMenuInstall;
const FString Evidence = FPaths::ProjectSavedDir() / TEXT("EOSUIRoomCodes-20261126");
const FString Portal = TEXT("/Game/DedicatedServers/Portal/Design/");
const FString Lobby = TEXT("/Game/DedicatedServers/Lobby/Design/");
FButtonStyle PrimaryStyle, SecondaryStyle;
FSlateFontInfo LabelFont;

UWidgetBlueprint* NewWidget(const FString& Path, UClass* Parent)
{
    if (UWidgetBlueprint* Existing = LoadObject<UWidgetBlueprint>(nullptr, *Path))
    {
        // Only these new task-owned assets are rebuilt by this explicitly invoked installer.
        if (Existing->WidgetTree) Existing->WidgetTree->Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors | REN_NonTransactional);
        Existing->WidgetTree = NewObject<UWidgetTree>(Existing, TEXT("WidgetTree"), RF_Transactional);
        return Existing;
    }
    const FString Name = FPackageName::GetLongPackageAssetName(Path);
    auto* BP = CastChecked<UWidgetBlueprint>(FKismetEditorUtilities::CreateBlueprint(Parent, CreatePackage(*Path), *Name,
        BPTYPE_Normal, UWidgetBlueprint::StaticClass(), UWidgetBlueprintGeneratedClass::StaticClass()));
    FAssetRegistryModule::AssetCreated(BP);
    return BP;
}
UButton* Action(UWidgetBlueprint* BP, const TCHAR* Name, const TCHAR* Caption, bool bPrimary = false)
{
    UButton* B = Widget<UButton>(BP, Name);
    B->SetVisibility(ESlateVisibility::Visible);
    B->SetStyle(bPrimary ? PrimaryStyle : SecondaryStyle);
    B->SetBackgroundColor(FLinearColor::White);
    UTextBlock* Label = Widget<UTextBlock>(BP, *(FString(Name) + TEXT("_Label")));
    Label->SetText(FText::FromString(Caption)); Label->SetFont(LabelFont);
    Label->SetColorAndOpacity(FSlateColor::UseForeground()); Label->SetJustification(ETextJustify::Center);
    B->AddChild(Label);
    CastChecked<UButtonSlot>(Label->Slot)->SetHorizontalAlignment(HAlign_Center);
    CastChecked<UButtonSlot>(Label->Slot)->SetVerticalAlignment(VAlign_Center);
    return B;
}
void Click(UWidgetBlueprint* BP, const FName ButtonName, const FName FunctionName, int32 Y)
{
    // The saved Blueprint graph owns the event wiring, allowing edits in the Blueprint editor.
    UEdGraph* Graph = BP->UbergraphPages.IsEmpty() ? nullptr : BP->UbergraphPages[0];
    if (!Graph)
    {
        Graph = FBlueprintEditorUtils::CreateNewGraph(BP, TEXT("EventGraph"), UEdGraph::StaticClass(), UEdGraphSchema_K2::StaticClass());
        FBlueprintEditorUtils::AddUbergraphPage(BP, Graph);
    }
    for (int32 I = Graph->Nodes.Num() - 1; I >= 0; --I)
        if (auto* Event = Cast<UK2Node_ComponentBoundEvent>(Graph->Nodes[I]); Event && Event->ComponentPropertyName == ButtonName && Event->DelegatePropertyName == TEXT("OnClicked"))
            FBlueprintEditorUtils::RemoveNode(BP, Event, true);
    FObjectProperty* Property = FindFProperty<FObjectProperty>(BP->GeneratedClass, ButtonName);
    auto* Delegate = FindFProperty<FMulticastDelegateProperty>(UButton::StaticClass(), TEXT("OnClicked"));
    UFunction* Function = BP->ParentClass->FindFunctionByName(FunctionName);
    check(Property && Delegate && Function);
    auto* Event = NewObject<UK2Node_ComponentBoundEvent>(Graph);
    Graph->AddNode(Event, false, false); Event->CreateNewGuid();
    Event->InitializeComponentBoundEventParams(Property, Delegate); Event->AllocateDefaultPins();
    Event->NodePosX = 0; Event->NodePosY = Y;
    auto* Call = NewObject<UK2Node_CallFunction>(Graph);
    Graph->AddNode(Call, false, false); Call->CreateNewGuid(); Call->SetFromFunction(Function); Call->AllocateDefaultPins();
    Call->NodePosX = 360; Call->NodePosY = Y;
    check(Graph->GetSchema()->TryCreateConnection(Event->FindPinChecked(UEdGraphSchema_K2::PN_Then), Call->FindPinChecked(UEdGraphSchema_K2::PN_Execute)));
}
bool Audit()
{
    FString Report;
    for (const FString& Path : {Portal + TEXT("WBP_MenuGamePage"), Portal + TEXT("WBP_MenuJoinGame"), Lobby + TEXT("WBP_LobbyScreen"),
        Lobby + TEXT("WBP_LobbyQuitButton"), FString(TEXT("/Game/DedicatedServers/Lobby/WBP_LobbyOverlay"))})
    {
        auto* BP = LoadObject<UWidgetBlueprint>(nullptr, *Path);
        if (!BP) return false;
        Report += TEXT("\nASSET ") + Path + TEXT(" parent=") + GetPathNameSafe(BP->ParentClass) + TEXT("\n");
        TArray<UWidget*> Widgets; BP->WidgetTree->GetAllWidgets(Widgets);
        for (UWidget* W : Widgets)
        {
            Report += W->GetName() + TEXT(" ") + W->GetClass()->GetName() + TEXT(" parent=") + GetNameSafe(W->GetParent());
            if (UTextBlock* T = Cast<UTextBlock>(W)) Report += TEXT(" text=") + T->GetText().ToString();
            if (auto* Slot = Cast<UCanvasPanelSlot>(W->Slot)) Report += TEXT(" pos=") + Slot->GetPosition().ToString() + TEXT(" size=") + Slot->GetSize().ToString();
            Report += TEXT("\n");
        }
        TArray<UEdGraph*> Graphs; BP->GetAllGraphs(Graphs);
        for (UEdGraph* Graph : Graphs)
            for (UEdGraphNode* Node : Graph->Nodes)
                Report += Graph->GetName() + TEXT(" ") + Node->GetClass()->GetName() + TEXT(" ") + Node->GetNodeTitle(ENodeTitleType::FullTitle).ToString() + TEXT("\n");
    }
    IFileManager::Get().MakeDirectory(*Evidence, true);
    return FFileHelper::SaveStringToFile(Report, *(Evidence / TEXT("AssetAudit.txt")));
}
bool Install()
{
    if (!Audit()) return false;
    HeadingFont = LoadObject<UFont>(nullptr, TEXT("/Game/UI/Foundation/Fonts/Orbitron.Orbitron"));
    BodyFont = LoadObject<UFont>(nullptr, TEXT("/Engine/EngineFonts/Roboto.Roboto"));
    auto* Play = LoadObject<UWidgetBlueprint>(nullptr, *(Portal + TEXT("WBP_MenuJoinGame")));
    auto* Page = LoadObject<UWidgetBlueprint>(nullptr, *(Portal + TEXT("WBP_MenuGamePage")));
    auto* Screen = LoadObject<UWidgetBlueprint>(nullptr, *(Lobby + TEXT("WBP_LobbyScreen")));
    auto* Overlay = LoadObject<UWidgetBlueprint>(nullptr, TEXT("/Game/DedicatedServers/Lobby/WBP_LobbyOverlay"));
    auto* OldQuit = LoadObject<UWidgetBlueprint>(nullptr, *(Lobby + TEXT("WBP_LobbyQuitButton")));
    if (!Play || !Page || !Screen || !Overlay || !OldQuit || !HeadingFont || !BodyFont) return false;
    auto* PlayButton = Cast<UButton>(Play->WidgetTree->FindWidget(TEXT("Button_JoinGame")));
    auto* PlayLabel = Cast<UTextBlock>(Play->WidgetTree->FindWidget(TEXT("TextBlock_229")));
    auto* QuitButton = Cast<UButton>(OldQuit->WidgetTree->FindWidget(TEXT("Button_Quit")));
    if (!PlayButton || !PlayLabel || !QuitButton) return false;
    PrimaryStyle = PlayButton->GetStyle(); SecondaryStyle = QuitButton->GetStyle();
    LabelFont = PlayLabel->GetFont();
    PlayLabel->SetText(FText::FromString(TEXT("PLAY")));
    if (auto* Instruction = Cast<UTextBlock>(Play->WidgetTree->FindWidget(TEXT("Text_Instruction"))))
        Instruction->SetText(FText::FromString(TEXT("Host a room or join your friends.")));
    Compile(Play, {640, 236}); Click(Play, TEXT("Button_JoinGame"), GET_FUNCTION_NAME_CHECKED(UJoinGame, PlayPressed), 0);
    Compile(Play, {640, 236}); if (!Save(Play)) return false;

    auto* Menu = NewWidget(Portal + TEXT("WBP_PeerRoomMenu"), URushlinePeerRoomMenu::StaticClass());
    auto* MenuRoot = Widget<UCanvasPanel>(Menu, TEXT("Canvas_RoomMenu")); Menu->WidgetTree->RootWidget = MenuRoot;
    auto* MenuShade = Border(Menu, TEXT("Border_Shade"), TEXT("071012B0"), FMargin(0)); MenuShade->SetVisibility(ESlateVisibility::Visible);
    Fill(MenuRoot, MenuShade);
    auto* Frame = Border(Menu, TEXT("Border_RoomFrame"), TEXT("394143FF"), FMargin(1));
    Place(MenuRoot, Frame, {}, {540, 490}, {.5,.5}, {.5,.5});
    auto* Surface = Border(Menu, TEXT("Border_RoomSurface"), TEXT("1E2223FF"), FMargin(24)); Frame->SetContent(Surface);
    auto* Body = Widget<UCanvasPanel>(Menu, TEXT("Canvas_RoomPanel")); Surface->SetContent(Body);
    Place(Body, Text(Menu, TEXT("Text_Title"), TEXT("PLAY WITH FRIENDS"), 25, TEXT("D6DF55FF"), true, false, ETextJustify::Left), {}, {490, 42}, {}, {});
    Place(Body, Text(Menu, TEXT("Text_Description"), TEXT("Create a room, then share its four-digit code."), 18, TEXT("B3BCBFFF"), false, true, ETextJustify::Left), {0,50}, {490,44}, {}, {});
    Place(Body, Action(Menu, TEXT("Button_Host"), TEXT("HOST MATCH"), true), {0,108}, {490,52}, {}, {});
    Place(Body, Text(Menu, TEXT("Text_CodeLabel"), TEXT("HAVE A ROOM CODE?"), 16, TEXT("B3BCBFFF"), false, true, ETextJustify::Left), {0,190}, {490,28}, {}, {});
    auto* Input = Widget<UEditableTextBox>(Menu, TEXT("Input_RoomCode")); Input->SetVisibility(ESlateVisibility::Visible);
    Input->SetHintText(FText::FromString(TEXT("1234"))); Input->SetJustification(ETextJustify::Center);
    FSlateFontInfo InputFont = LabelFont; InputFont.Size = 22; Input->WidgetStyle.SetFont(InputFont);
    Input->WidgetStyle.SetForegroundColor(Color(TEXT("F0F2F1FF")));
    Input->WidgetStyle.SetBackgroundColor(Color(TEXT("141819FF")));
    Place(Body, Input, {0,230}, {150,50}, {}, {});
    Place(Body, Action(Menu, TEXT("Button_Join"), TEXT("JOIN MATCH"), true), {164,230}, {326,50}, {}, {});
    auto* Status = Text(Menu, TEXT("Text_RoomStatus"), TEXT(""), 16, TEXT("DEB15BFF"), false, true, ETextJustify::Left);
    Status->SetAutoWrapText(true); Status->SetWrapTextAt(490);
    Place(Body, Status, {0,298}, {490,68}, {}, {});
    Place(Body, Action(Menu, TEXT("Button_Back"), TEXT("BACK")), {0,386}, {232,44}, {}, {});
    Place(Body, Action(Menu, TEXT("Button_CancelJoin"), TEXT("CANCEL")), {258,386}, {232,44}, {}, {});
    Compile(Menu, {1920,1080});
    Click(Menu, TEXT("Button_Host"), GET_FUNCTION_NAME_CHECKED(URushlinePeerRoomMenu, HostRoom), 0);
    Click(Menu, TEXT("Button_Join"), GET_FUNCTION_NAME_CHECKED(URushlinePeerRoomMenu, JoinRoom), 220);
    Click(Menu, TEXT("Button_Back"), GET_FUNCTION_NAME_CHECKED(URushlinePeerRoomMenu, Back), 440);
    Click(Menu, TEXT("Button_CancelJoin"), GET_FUNCTION_NAME_CHECKED(URushlinePeerRoomMenu, CancelJoin), 660);
    Compile(Menu, {1920,1080}); CastChecked<UUserWidget>(Menu->GeneratedClass->GetDefaultObject())->SetIsFocusable(true);
    if (!Save(Menu)) return false;
    auto* PageCanvas = Cast<UCanvasPanel>(Page->WidgetTree->RootWidget); if (!PageCanvas) return false;
    if (UWidget* Previous = Page->WidgetTree->FindWidget(TEXT("RoomMenu"))) { Previous->RemoveFromParent(); Previous->Rename(nullptr,GetTransientPackage(),REN_DontCreateRedirectors|REN_NonTransactional); }
    auto* MenuChild = Child(Page, Menu->GeneratedClass, TEXT("RoomMenu")); MenuChild->SetIsFocusable(true); MenuChild->SetVisibility(ESlateVisibility::Collapsed);
    Fill(PageCanvas, MenuChild); CastChecked<UCanvasPanelSlot>(MenuChild->Slot)->SetZOrder(10);
    Compile(Page, {1920,1080}); if (!Save(Page)) return false;

    auto* Confirm = NewWidget(Lobby + TEXT("WBP_CloseRoomConfirm"), URushlineCloseRoomConfirm::StaticClass());
    auto* ConfirmRoot = Widget<UCanvasPanel>(Confirm, TEXT("Canvas_CloseConfirmation")); Confirm->WidgetTree->RootWidget = ConfirmRoot;
    auto* ConfirmShade = Border(Confirm, TEXT("Border_Shade"), TEXT("071012CC"), FMargin(0)); ConfirmShade->SetVisibility(ESlateVisibility::Visible);
    Fill(ConfirmRoot, ConfirmShade);
    auto* ConfirmFrame = Border(Confirm, TEXT("Border_ConfirmFrame"), TEXT("394143FF"), FMargin(1));
    Place(ConfirmRoot, ConfirmFrame, {}, {540,260}, {.5,.5}, {.5,.5});
    auto* ConfirmSurface = Border(Confirm, TEXT("Border_ConfirmSurface"), TEXT("1E2223FF"), FMargin(24)); ConfirmFrame->SetContent(ConfirmSurface);
    auto* ConfirmBody = Widget<UCanvasPanel>(Confirm, TEXT("Canvas_ConfirmPanel")); ConfirmSurface->SetContent(ConfirmBody);
    Place(ConfirmBody, Text(Confirm,TEXT("Text_Title"),TEXT("CLOSE THIS ROOM?"),25,TEXT("D6DF55FF"),true,false,ETextJustify::Left), {},{490,42},{},{});
    auto* ConfirmText = Text(Confirm,TEXT("Text_Explanation"),TEXT("Your friends will return to the main menu."),19,TEXT("B3BCBFFF"),false,true,ETextJustify::Left);
    ConfirmText->SetAutoWrapText(true); Place(ConfirmBody, ConfirmText,{0,64},{490,66},{},{});
    Place(ConfirmBody, Action(Confirm,TEXT("Button_Confirm"),TEXT("CLOSE ROOM"),true),{0,158},{232,48},{},{});
    Place(ConfirmBody, Action(Confirm,TEXT("Button_Cancel"),TEXT("CANCEL")),{258,158},{232,48},{},{});
    Compile(Confirm,{1920,1080});
    Click(Confirm,TEXT("Button_Confirm"),GET_FUNCTION_NAME_CHECKED(URushlineCloseRoomConfirm,ConfirmClose),0);
    Click(Confirm,TEXT("Button_Cancel"),GET_FUNCTION_NAME_CHECKED(URushlineCloseRoomConfirm,CancelClose),220);
    Compile(Confirm,{1920,1080}); CastChecked<UUserWidget>(Confirm->GeneratedClass->GetDefaultObject())->SetIsFocusable(true);
    if (!Save(Confirm)) return false;

    auto* Actions = NewWidget(Lobby + TEXT("WBP_LobbyRoomActions"), URushlineLobbyRoomActions::StaticClass());
    auto* ActionsRoot = Widget<UCanvasPanel>(Actions,TEXT("Canvas_RoomActions")); Actions->WidgetTree->RootWidget = ActionsRoot;
    if (auto* FooterLabel = Cast<UTextBlock>(OldQuit->WidgetTree->FindWidget(TEXT("TextBlock_31")))) LabelFont = FooterLabel->GetFont();
    auto* Row = Widget<UHorizontalBox>(Actions,TEXT("Row_LobbyActions"));
    auto* RowSlot = Place(ActionsRoot,Row,{-64,-24},{},{1,1},{1,1}); RowSlot->SetAutoSize(true);
    auto AddSized = [&](UWidget* W, float Width)
    {
        auto* Size = Widget<USizeBox>(Actions,*(W->GetName()+TEXT("_Size"))); Size->SetWidthOverride(Width); Size->SetHeightOverride(36); Size->AddChild(W);
        auto* Slot = Row->AddChildToHorizontalBox(Size); Slot->SetPadding(FMargin(8,0,0,0));
    };
    AddSized(Text(Actions,TEXT("Text_RoomCode"),TEXT("1234"),20,TEXT("D6DF55FF"),true,false,ETextJustify::Center),80);
    AddSized(Action(Actions,TEXT("Button_CopyCode"),TEXT("COPY ROOM CODE")),220);
    AddSized(Action(Actions,TEXT("Button_Quit"),TEXT("QUIT TO MAIN MENU")),240);
    Place(ActionsRoot,Text(Actions,TEXT("Text_CopyStatus"),TEXT(""),16,TEXT("D6DF55FF"),false,true,ETextJustify::Right),{-64,-68},{550,28},{1,1},{1,1});
    auto* Confirmation = Child(Actions,Confirm->GeneratedClass,TEXT("CloseConfirmation")); Confirmation->SetIsFocusable(true); Confirmation->SetVisibility(ESlateVisibility::Collapsed); Fill(ActionsRoot,Confirmation);
    CastChecked<UCanvasPanelSlot>(Confirmation->Slot)->SetZOrder(10);
    Compile(Actions,{1920,1080});
    Click(Actions,TEXT("Button_CopyCode"),GET_FUNCTION_NAME_CHECKED(URushlineLobbyRoomActions,CopyRoomCode),0);
    Click(Actions,TEXT("Button_Quit"),GET_FUNCTION_NAME_CHECKED(URushlineLobbyRoomActions,RequestQuit),220);
    Compile(Actions,{1920,1080}); if (!Save(Actions)) return false;
    auto* ScreenCanvas = Cast<UCanvasPanel>(Screen->WidgetTree->RootWidget); if (!ScreenCanvas) return false;
    if (UWidget* Previous = Screen->WidgetTree->FindWidget(TEXT("RoomActions"))) { Previous->RemoveFromParent(); Previous->Rename(nullptr,GetTransientPackage(),REN_DontCreateRedirectors|REN_NonTransactional); }
    auto* ActionsChild = Child(Screen,Actions->GeneratedClass,TEXT("RoomActions")); Fill(ScreenCanvas,ActionsChild);
    CastChecked<UCanvasPanelSlot>(ActionsChild->Slot)->SetZOrder(10);
    Compile(Screen,{1920,1080}); if (!Save(Screen)) return false;
    if (UWidget* Old = Overlay->WidgetTree->FindWidget(TEXT("WBP_QuitButton")))
    {
        Old->RemoveFromParent(); Old->Rename(nullptr,GetTransientPackage(),REN_DontCreateRedirectors|REN_NonTransactional);
    }
    FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Overlay); FKismetEditorUtilities::CompileBlueprint(Overlay);
    return Overlay->Status != BS_Error && Save(Overlay);
}
bool RepairFocus()
{
    // Change only the saved instances' focus flags; preserve Designer and graph edits.
    for (const auto& Entry : {TPair<FString,FName>(Portal + TEXT("WBP_MenuGamePage"), TEXT("RoomMenu")),
         TPair<FString,FName>(Lobby + TEXT("WBP_LobbyRoomActions"), TEXT("CloseConfirmation"))})
    {
        auto* BP = LoadObject<UWidgetBlueprint>(nullptr, *Entry.Key);
        auto* ChildWidget = BP && BP->WidgetTree ? Cast<UUserWidget>(BP->WidgetTree->FindWidget(Entry.Value)) : nullptr;
        if (!ChildWidget) return false;
        ChildWidget->SetIsFocusable(true);
        FKismetEditorUtilities::CompileBlueprint(BP);
        if (BP->Status == BS_Error || !Save(BP)) return false;
    }
    return true;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPeerRoomFocusTest, "PeerUI.Verification.SavedModalFocus",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPeerRoomFocusTest::RunTest(const FString&)
{
    for (const auto& Entry : {TPair<FString,FName>(PeerRoomUIInstall::Portal + TEXT("WBP_MenuGamePage"), TEXT("RoomMenu")),
         TPair<FString,FName>(PeerRoomUIInstall::Lobby + TEXT("WBP_LobbyRoomActions"), TEXT("CloseConfirmation"))})
    {
        auto* BP = LoadObject<UWidgetBlueprint>(nullptr, *Entry.Key);
        auto* ChildWidget = BP && BP->WidgetTree ? Cast<UUserWidget>(BP->WidgetTree->FindWidget(Entry.Value)) : nullptr;
        if (!TestNotNull(TEXT("Saved modal child exists"), ChildWidget)) return false;
        TestTrue(TEXT("Saved modal accepts keyboard focus"), ChildWidget->IsFocusable());
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPeerRoomUIInstall, "PeerUI.Tools.Install",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPeerRoomUIInstall::RunTest(const FString&)
{
    if (FParse::Param(FCommandLine::Get(),TEXT("RepairPeerRoomFocus"))) return TestTrue(TEXT("Saved modal focus repaired"),PeerRoomUIInstall::RepairFocus());
    if (!FParse::Param(FCommandLine::Get(),TEXT("InstallPeerRoomUI"))) return TestTrue(TEXT("Saved widget audit"),PeerRoomUIInstall::Audit());
    return TestTrue(TEXT("Editable peer-room UI installed"),PeerRoomUIInstall::Install());
}

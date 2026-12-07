#include "Misc/AutomationTest.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Blueprint/WidgetTree.h"
#include "Blueprint/WidgetBlueprintGeneratedClass.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/ButtonSlot.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/ScrollBox.h"
#include "Components/SizeBox.h"
#include "Components/SizeBoxSlot.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Engine/Font.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Misc/CommandLine.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Brushes/SlateColorBrush.h"
#include "UObject/SavePackage.h"
#include "UObject/UnrealType.h"
#include "WidgetBlueprint.h"
#include "Player/DSPlayerController.h"
#include "UI/Lobby/LobbyControlWidget.h"
#include "UI/Lobby/LobbyPlayerBox.h"
#include "UI/Lobby/PlayerLabel.h"

namespace LobbyUIInstall
{
    const FString Folder = TEXT("/Game/DedicatedServers/Lobby/Design/");
    FLinearColor Color(const TCHAR* Hex) { return FLinearColor::FromSRGBColor(FColor::FromHex(Hex)); }
    UFont* Font = nullptr;

    template<class T> T* Widget(UWidgetBlueprint* BP, const TCHAR* Name)
    {
        T* W = BP->WidgetTree->ConstructWidget<T>(T::StaticClass(), Name);
        W->bIsVariable = true;
        W->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
        return W;
    }

    void Bool(UObject* Object, const TCHAR* Name, bool Value)
    {
        FBoolProperty* P = FindFProperty<FBoolProperty>(Object->GetClass(), Name);
        check(P);
        P->SetPropertyValue_InContainer(Object, Value);
    }

    UWidgetBlueprint* Blueprint(const TCHAR* Name, UClass* Parent)
    {
        const FString Path = Folder + Name;
        UWidgetBlueprint* BP = LoadObject<UWidgetBlueprint>(nullptr, *Path);
        if (!BP)
        {
            UPackage* Package = CreatePackage(*Path);
            BP = CastChecked<UWidgetBlueprint>(FKismetEditorUtilities::CreateBlueprint(Parent, Package, Name,
                BPTYPE_Normal, UWidgetBlueprint::StaticClass(), UWidgetBlueprintGeneratedClass::StaticClass()));
            FAssetRegistryModule::AssetCreated(BP);
        }
        check(BP->ParentClass == Parent);
        if (BP->WidgetTree) BP->WidgetTree->Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors | REN_NonTransactional);
        BP->WidgetTree = NewObject<UWidgetTree>(BP, TEXT("WidgetTree"), RF_Transactional);
        BP->Bindings.Reset();
        return BP;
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

    void Compile(UWidgetBlueprint* BP, FVector2D Size, bool bDisableTick = true)
    {
        FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(BP);
        FKismetEditorUtilities::CompileBlueprint(BP);
        check(BP->Status != BS_Error);
        UUserWidget* Defaults = CastChecked<UUserWidget>(BP->GeneratedClass->GetDefaultObject());
        Defaults->DesignSizeMode = EDesignPreviewSizeMode::Custom;
        Defaults->DesignTimeSize = Size;
        Defaults->SetIsFocusable(false);
        FEnumProperty* Tick = FindFProperty<FEnumProperty>(Defaults->GetClass(), TEXT("TickFrequency"));
        check(Tick);
        Tick->GetUnderlyingProperty()->SetIntPropertyValue(Tick->ContainerPtrToValuePtr<void>(Defaults),
            static_cast<int64>(bDisableTick ? EWidgetTickFrequency::Never : EWidgetTickFrequency::Auto));
    }

    UTextBlock* Text(UWidgetBlueprint* BP, const TCHAR* Name, const TCHAR* Value, int32 Size,
        const TCHAR* Hex = TEXT("F2F2F2FF"), bool Bold = false, ETextJustify::Type Justify = ETextJustify::Left)
    {
        UTextBlock* W = Widget<UTextBlock>(BP, Name);
        W->SetText(FText::FromString(Value));
        // Slate renders fonts at 96 DPI; the reference sizes are pixels, not 72-DPI points.
        W->SetFont(FSlateFontInfo(Font, Size * .75f, Bold ? FName(TEXT("Orbitron-Bold")) : FName(TEXT("Orbitron-Medium"))));
        W->SetColorAndOpacity(Color(Hex));
        W->SetJustification(Justify);
        W->SetRenderTranslation(FVector2D(0, -1));
        W->SetTextOverflowPolicy(ETextOverflowPolicy::Ellipsis);
        return W;
    }

    UCanvasPanelSlot* Place(UCanvasPanel* Canvas, UWidget* Child, FVector2D Position, FVector2D Size,
        FVector2D Anchor = FVector2D::ZeroVector, FVector2D Alignment = FVector2D::ZeroVector)
    {
        UCanvasPanelSlot* Slot = Canvas->AddChildToCanvas(Child);
        Slot->SetAnchors(FAnchors(Anchor.X, Anchor.Y));
        Slot->SetAlignment(Alignment);
        Slot->SetPosition(Position);
        Slot->SetSize(Size);
        return Slot;
    }

    UBorder* Border(UWidgetBlueprint* BP, const TCHAR* Name, const TCHAR* Hex, FMargin Padding)
    {
        UBorder* W = Widget<UBorder>(BP, Name);
        W->SetBrush(FSlateColorBrush(FLinearColor::White));
        W->SetBrushColor(Color(Hex));
        W->SetPadding(Padding);
        W->SetHorizontalAlignment(HAlign_Fill);
        W->SetVerticalAlignment(VAlign_Fill);
        return W;
    }

    UCanvasPanel* Panel(UWidgetBlueprint* BP, const TCHAR* Prefix, UBorder*& Frame)
    {
        Frame = Border(BP, *(FString(TEXT("Border_")) + Prefix + TEXT("Frame")), TEXT("42494DA6"), FMargin(1));
        UBorder* Background = Border(BP, *(FString(TEXT("Border_")) + Prefix + TEXT("Background")), TEXT("1B1F21E0"), FMargin(16));
        Frame->SetContent(Background);
        UCanvasPanel* Contents = Widget<UCanvasPanel>(BP, *(FString(TEXT("Canvas_")) + Prefix));
        Background->SetContent(Contents);
        return Contents;
    }

    USizeBox* SizedText(UWidgetBlueprint* BP, UTextBlock* Label)
    {
        USizeBox* Size = Widget<USizeBox>(BP, *(FString(TEXT("Size_")) + Label->GetName()));
        Size->SetContent(Label);
        Size->SetClipping(EWidgetClipping::ClipToBounds);
        Label->SetClipping(EWidgetClipping::ClipToBounds);
        // Text metrics differ from visible glyph bounds; center the line in its specified area.
        CastChecked<USizeBoxSlot>(Label->Slot)->SetVerticalAlignment(VAlign_Center);
        CastChecked<USizeBoxSlot>(Label->Slot)->SetHorizontalAlignment(HAlign_Fill);
        return Size;
    }

    UButton* Button(UWidgetBlueprint* BP, const TCHAR* Name, const TCHAR* Label, bool Primary)
    {
        UButton* B = Widget<UButton>(BP, Name);
        B->SetVisibility(ESlateVisibility::Visible);
        Bool(B, TEXT("IsFocusable"), true);
        FButtonStyle S;
        S.SetNormal(FSlateColorBrush(Color(Primary ? TEXT("D6DD59FF") : TEXT("343A3DFF"))));
        S.SetHovered(FSlateColorBrush(Color(Primary ? TEXT("E8EF78FF") : TEXT("4A5257FF"))));
        S.SetPressed(FSlateColorBrush(Color(Primary ? TEXT("B5BE46FF") : TEXT("252B2EFF"))));
        S.SetDisabled(FSlateColorBrush(Color(Primary ? TEXT("303638FF") : TEXT("252A2DFF"))));
        S.SetNormalForeground(Color(Primary ? TEXT("171A1CFF") : TEXT("F2F2F2FF")));
        S.SetHoveredForeground(Color(Primary ? TEXT("171A1CFF") : TEXT("FFFFFFFF")));
        S.SetPressedForeground(Color(Primary ? TEXT("171A1CFF") : TEXT("F2F2F2FF")));
        // Slate additionally dims text below a disabled button. Compensate in the
        // editable foreground, keeping actual disabled input behavior intact.
        S.SetDisabledForeground(Color(Primary ? TEXT("FFFFFFFF") : TEXT("E0E6ECFF")));
        S.SetNormalPadding(FMargin(0));
        S.SetPressedPadding(FMargin(0));
        B->SetStyle(S);
        B->SetBackgroundColor(FLinearColor::White);
        UTextBlock* T = Text(BP, *(FString(TEXT("Text_")) + Name), Label, Primary ? 22 : 16, TEXT("F2F2F2FF"), Primary, ETextJustify::Center);
        T->SetColorAndOpacity(FSlateColor::UseForeground());
        B->SetContent(T);
        return B;
    }

    bool Install()
    {
        Font = LoadObject<UFont>(nullptr, TEXT("/Game/UI/Foundation/Fonts/Orbitron.Orbitron"));
        if (!Font) return false;
        for (const FTypefaceEntry& Face : Font->CompositeFont.DefaultTypeface.Fonts)
            UE_LOG(LogTemp, Display, TEXT("Lobby font face: %s"), *Face.Name.ToString());

        UWidgetBlueprint* RowBP = Blueprint(TEXT("WBP_LobbyRosterRow"), UPlayerLabel::StaticClass());
        USizeBox* RowSize = Widget<USizeBox>(RowBP, TEXT("SizeBox_Row"));
        RowSize->SetHeightOverride(64);
        RowBP->WidgetTree->RootWidget = RowSize;
        UBorder* Spacing = Border(RowBP, TEXT("Border_RowSpacing"), TEXT("00000000"), FMargin(0, 0, 0, 6));
        RowSize->SetContent(Spacing);
        UBorder* RowBG = Border(RowBP, TEXT("Border_RowBackground"), TEXT("414546DB"), FMargin(0));
        Spacing->SetContent(RowBG);
        UCanvasPanel* RowCanvas = Widget<UCanvasPanel>(RowBP, TEXT("Canvas_Row"));
        RowBG->SetContent(RowCanvas);
        UBorder* Stripe = Border(RowBP, TEXT("Border_LeaderMarker"), TEXT("D6DD59FF"), FMargin(0));
        auto* StripeSlot = Place(RowCanvas, Stripe, {0, 0}, {3, 58});
        StripeSlot->SetAnchors(FAnchors(0, 0, 0, 1));
        StripeSlot->SetOffsets(FMargin(0, 0, 3, 0));
        UTextBlock* Username = Text(RowBP, TEXT("TextBlock_Username"), TEXT("TESTUSER"), 18);
        auto* NameSlot = Place(RowCanvas, SizedText(RowBP, Username), {15, 7}, {290, 23});
        NameSlot->SetAnchors(FAnchors(0, 0, 1, 0));
        NameSlot->SetOffsets(FMargin(15, 6, 92, 23));
        Place(RowCanvas, SizedText(RowBP, Text(RowBP, TEXT("TextBlock_LocalPlayer"), TEXT("[YOU]"), 14, TEXT("F2F2F2FF"), false, ETextJustify::Right)), {-12, 7}, {72, 23}, {1, 0}, {1, 0});
        Place(RowCanvas, SizedText(RowBP, Text(RowBP, TEXT("TextBlock_Leader"), TEXT("LOBBY LEADER"), 12, TEXT("D6DD59FF"))), {15, 32}, {290, 16});
        Compile(RowBP, {386, 64});
        Bool(RowBP->GeneratedClass->GetDefaultObject(), TEXT("bApplyStateColors"), true);
        auto* PreviewName = FindFProperty<FStrProperty>(RowBP->GeneratedClass, TEXT("PreviewUsername"));
        PreviewName->SetPropertyValue_InContainer(RowBP->GeneratedClass->GetDefaultObject(), TEXT("TESTUSER"));
        if (!Save(RowBP)) return false;

        UWidgetBlueprint* RosterBP = Blueprint(TEXT("WBP_LobbyRoster"), ULobbyPlayerBox::StaticClass());
        UBorder* RosterFrame;
        UCanvasPanel* RosterCanvas = Panel(RosterBP, TEXT("Roster"), RosterFrame);
        USizeBox* RosterSize = Widget<USizeBox>(RosterBP, TEXT("SizeBox_Roster"));
        RosterSize->SetWidthOverride(420);
        RosterSize->SetHeightOverride(470);
        RosterSize->SetContent(RosterFrame);
        RosterBP->WidgetTree->RootWidget = RosterSize;
        Place(RosterCanvas, SizedText(RosterBP, Text(RosterBP, TEXT("Text_SquadLobby"), TEXT("SQUAD LOBBY"), 24, TEXT("F2F2F2FF"), true)), {0, 0}, {300, 40});
        Place(RosterCanvas, SizedText(RosterBP, Text(RosterBP, TEXT("TextBlock_RosterCount"), TEXT("3 / 6"), 18, TEXT("B7BEC2FF"), false, ETextJustify::Right)), {306, 0}, {80, 40});
        UScrollBox* List = Widget<UScrollBox>(RosterBP, TEXT("ScrollBox_PlayerInfo"));
        List->SetScrollBarVisibility(ESlateVisibility::Collapsed);
        List->SetAllowOverscroll(false);
        List->SetConsumeMouseWheel(EConsumeMouseWheel::Never);
        List->SetScrollbarPadding(FMargin(0));
        List->SetClipping(EWidgetClipping::ClipToBounds);
        Place(RosterCanvas, List, {0, 52}, {386, 384});
        Compile(RosterBP, {420, 470});
        ULobbyPlayerBox* RosterCDO = CastChecked<ULobbyPlayerBox>(RosterBP->GeneratedClass->GetDefaultObject());
        RosterCDO->PlayerLabelClass = RowBP->GeneratedClass;
        RosterCDO->bShowOpenSlots = true;
        if (!Save(RosterBP)) return false;

        UWidgetBlueprint* ScreenBP = Blueprint(TEXT("WBP_LobbyScreen"), ULobbyControlWidget::StaticClass());
        UCanvasPanel* Root = Widget<UCanvasPanel>(ScreenBP, TEXT("CanvasPanel_Root"));
        ScreenBP->WidgetTree->RootWidget = Root;
        auto* Roster = ScreenBP->WidgetTree->ConstructWidget<ULobbyPlayerBox>(RosterBP->GeneratedClass.Get(), TEXT("WBP_LobbyRoster"));
        Roster->bIsVariable = true;
        Roster->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
        Place(Root, Roster, {64, 96}, {420, 470});
        UBorder* ControlsFrame;
        UCanvasPanel* Controls = Panel(ScreenBP, TEXT("Controls"), ControlsFrame);
        Place(Root, ControlsFrame, {-64, -96}, {480, 380}, {1, 1}, {1, 1});
        auto AddLine = [&](const TCHAR* Name, const TCHAR* Value, int32 Size, float Y, float Height, const TCHAR* Hex, bool Wrap, bool Bold = false, ETextJustify::Type Align = ETextJustify::Left)
        {
            UTextBlock* T = Text(ScreenBP, Name, Value, Size, Hex, Bold, Align);
            T->SetAutoWrapText(Wrap);
            if (Wrap)
            {
                T->SetWrapTextAt(446);
                T->SetWrappingPolicy(ETextWrappingPolicy::AllowPerCharacterWrapping);
            }
            Place(Controls, SizedText(ScreenBP, T), {0, Y}, {446, Height});
        };
        AddLine(TEXT("TextBlock_LobbyStatus"), TEXT("READY - START WHEN EVERYONE IS HERE"), 15, 0, 44, TEXT("F2F2F2FF"), true);
        AddLine(TEXT("TextBlock_LobbyLeader"), TEXT("LOBBY LEADER: TESTUSER [YOU]"), 14, 44, 40, TEXT("B7BEC2FF"), true);
        AddLine(TEXT("TextBlock_LobbyPlayerCount"), TEXT("3 / 6 PLAYERS - MINIMUM 2"), 14, 84, 22, TEXT("B7BEC2FF"), false);
        AddLine(TEXT("TextBlock_LobbyCountdown"), TEXT("--"), 60, 103, 80, TEXT("F2F2F2FF"), false, true, ETextJustify::Center);
        Place(Controls, Button(ScreenBP, TEXT("Button_StartMatch"), TEXT("START MATCH"), true), {0, 206}, {446, 48});
        UButton* Pause = Button(ScreenBP, TEXT("Button_PauseCountdown"), TEXT("PAUSE"), false);
        UButton* Resume = Button(ScreenBP, TEXT("Button_ResumeCountdown"), TEXT("RESUME"), false);
        Pause->SetIsEnabled(false);
        Resume->SetIsEnabled(false);
        Place(Controls, Pause, {0, 262}, {219, 36});
        Place(Controls, Resume, {227, 262}, {219, 36});
        AddLine(TEXT("TextBlock_LobbyActionError"), TEXT(""), 13, 306, 40, TEXT("EF9090FF"), true);
        Compile(ScreenBP, {1920, 1080});
        Bool(ScreenBP->GeneratedClass->GetDefaultObject(), TEXT("bApplyStateColors"), true);
        if (!Save(ScreenBP)) return false;

        UBlueprint* ControllerBP = LoadObject<UBlueprint>(nullptr, TEXT("/Game/Blueprints/Player/BP_ShooterPlayerController.BP_ShooterPlayerController"));
        if (!ControllerBP) return false;
        auto* Controller = CastChecked<ADSPlayerController>(ControllerBP->GeneratedClass->GetDefaultObject());
        Controller->LobbyControlWidgetClass = ScreenBP->GeneratedClass;
        Controller->bAutoShowLobbyControls = true;
        if (!Save(ControllerBP)) return false;

        // Scope the quit styling to this lobby. Duplicate the existing Blueprint,
        // including its original OnClicked graph, instead of rebuilding quit logic.
        UWidgetBlueprint* OriginalQuit = LoadObject<UWidgetBlueprint>(nullptr, TEXT("/Game/DedicatedServers/UI/Quit/WBP_QuitButton"));
        if (!OriginalQuit) return false;
        const FString QuitPath = Folder + TEXT("WBP_LobbyQuitButton");
        UWidgetBlueprint* QuitBP = LoadObject<UWidgetBlueprint>(nullptr, *QuitPath);
        if (!QuitBP)
        {
            QuitBP = DuplicateObject<UWidgetBlueprint>(OriginalQuit, CreatePackage(*QuitPath), TEXT("WBP_LobbyQuitButton"));
            FAssetRegistryModule::AssetCreated(QuitBP);
        }
        UButton* QuitButton = Cast<UButton>(QuitBP->WidgetTree->FindWidget(TEXT("Button_Quit")));
        UTextBlock* QuitText = Cast<UTextBlock>(QuitBP->WidgetTree->FindWidget(TEXT("TextBlock_31")));
        if (!QuitButton || !QuitText) return false;
        FButtonStyle QuitStyle = QuitButton->GetStyle();
        QuitStyle.SetNormal(FSlateColorBrush(FLinearColor::Transparent));
        QuitStyle.SetHovered(FSlateColorBrush(Color(TEXT("343A3D80"))));
        QuitStyle.SetPressed(FSlateColorBrush(Color(TEXT("252B2E80"))));
        QuitStyle.SetNormalPadding(FMargin(0));
        QuitStyle.SetPressedPadding(FMargin(0));
        QuitButton->SetStyle(QuitStyle);
        QuitButton->SetBackgroundColor(FLinearColor::White);
        QuitText->SetText(FText::FromString(TEXT("QUIT TO DESKTOP")));
        QuitText->SetFont(FSlateFontInfo(Font, 9.75f, TEXT("Orbitron-Medium")));
        QuitText->SetColorAndOpacity(Color(TEXT("B7BEC2FF")));
        QuitText->SetJustification(ETextJustify::Right);
        CastChecked<UButtonSlot>(QuitText->Slot)->SetHorizontalAlignment(HAlign_Right);
        CastChecked<UButtonSlot>(QuitText->Slot)->SetVerticalAlignment(VAlign_Center);
        Compile(QuitBP, {240, 36}, false);
        if (!Save(QuitBP)) return false;

        UWidgetBlueprint* Overlay = LoadObject<UWidgetBlueprint>(nullptr, TEXT("/Game/DedicatedServers/Lobby/WBP_LobbyOverlay.WBP_LobbyOverlay"));
        if (!Overlay) return false;
        for (const TCHAR* Name : {TEXT("WBP_LobbyPlayerBox"), TEXT("WBP_LobbyCountdownTimer")})
        {
            UWidget* W = Overlay->WidgetTree->FindWidget(Name);
            if (!W) return false;
            W->SetVisibility(ESlateVisibility::Collapsed);
        }
        if (UWidget* Quit = Overlay->WidgetTree->FindWidget(TEXT("WBP_QuitButton")))
        {
            if (auto* Slot = Cast<UCanvasPanelSlot>(Quit->Slot))
            {
                UCanvasPanel* Canvas = CastChecked<UCanvasPanel>(Quit->GetParent());
                const FName Name = Quit->GetFName();
                Canvas->RemoveChild(Quit);
                Quit->Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors | REN_NonTransactional);
                UUserWidget* StyledQuit = Overlay->WidgetTree->ConstructWidget<UUserWidget>(QuitBP->GeneratedClass.Get(), Name);
                StyledQuit->bIsVariable = true;
                Place(Canvas, StyledQuit, {-64, -24}, {240, 36}, {1, 1}, {1, 1});
            }
        }
        FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Overlay);
        FKismetEditorUtilities::CompileBlueprint(Overlay);
        if (Overlay->Status == BS_Error || !Save(Overlay)) return false;
        UE_LOG(LogTemp, Display, TEXT("Lobby reference assets rebuilt and assigned. Background retained. Back up before running this installer again."));
        return true;
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLobbyUIInstallTest, "LobbyUI.Tools.InstallReference",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLobbyUIInstallTest::RunTest(const FString& Parameters)
{
    if (!FParse::Param(FCommandLine::Get(), TEXT("InstallLobbyReference")))
    {
        AddInfo(TEXT("Installer skipped. Explicit -InstallLobbyReference is required to replace the reference layouts."));
        return true;
    }
    return TestTrue(TEXT("Reference assets installed"), LobbyUIInstall::Install());
}

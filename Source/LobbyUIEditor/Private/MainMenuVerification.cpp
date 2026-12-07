#include "Misc/AutomationTest.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/EditableTextBox.h"
#include "Components/TextBlock.h"
#include "Components/WidgetSwitcher.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/UserInterfaceSettings.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "ImageUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "RenderingThread.h"
#include "Slate/WidgetRenderer.h"
#include "UI/API/GameSessions/JoinGame.h"
#include "UI/GameSessions/GameSessionsManager.h"
#include "UI/GameStats/GameStatsManager.h"
#include "UI/Portal/PortalManager.h"
#include "UI/Portal/Dashboard/CareerPage.h"
#include "UI/Portal/Dashboard/DashboardOverlay.h"
#include "UI/Settings/RushlineSettingsScreen.h"
#include "UI/Portal/Dashboard/GamePage.h"
#include "UI/Rooms/RushlineRoomWidgets.h"
#include "UI/Portal/Dashboard/LeaderboardPage.h"
#include "UI/Portal/Dropdown/AccountDropdown.h"
#include "UI/Portal/SignIn/AccountDropdown_Expanded.h"
#include "WidgetBlueprint.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/SOverlay.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMainMenuCandidateTest,"MainMenu.Verification.Candidate",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)

bool FMainMenuCandidateTest::RunTest(const FString& Parameters)
{
    const FString Base=TEXT("/Game/DedicatedServers/Portal/Design/");
    for(const TCHAR* Name:{TEXT("WBP_MenuJoinGame"),TEXT("WBP_MenuGamePage"),TEXT("WBP_MenuAccountExpanded"),TEXT("WBP_MenuAccountCollapsed"),TEXT("WBP_MenuAccount"),TEXT("WBP_MenuControls"),TEXT("WBP_MainMenu")})
    {
        auto* BP=LoadObject<UWidgetBlueprint>(nullptr,*(Base+Name));
        if(!TestNotNull(Name,BP))return false;
        FKismetEditorUtilities::CompileBlueprint(BP);
        if(!TestTrue(TEXT("Saved Blueprint compiles with native bindings"),BP->Status!=BS_Error))return false;
    }
    UClass* MenuClass=LoadClass<UDashboardOverlay>(nullptr,*(Base+TEXT("WBP_MainMenu.WBP_MainMenu_C")));
    UClass* OldMenuClass=LoadClass<UDashboardOverlay>(nullptr,TEXT("/Game/DedicatedServers/Portal/Dashboards/WBP_DashboardOverlay.WBP_DashboardOverlay_C"));
    TestTrue(TEXT("Statistics manager class retained"),MenuClass->GetDefaultObject<UDashboardOverlay>()->GameStatsManagerClass==OldMenuClass->GetDefaultObject<UDashboardOverlay>()->GameStatsManagerClass);
    UClass* GameClass=LoadClass<UGamePage>(nullptr,*(Base+TEXT("WBP_MenuGamePage.WBP_MenuGamePage_C")));
    UClass* OldGameClass=LoadClass<UGamePage>(nullptr,TEXT("/Game/DedicatedServers/Portal/Dashboards/WBP_GamePage.WBP_GamePage_C"));
    TestTrue(TEXT("Join manager class retained"),GameClass->GetDefaultObject<UGamePage>()->GameSessionsManagerClass==OldGameClass->GetDefaultObject<UGamePage>()->GameSessionsManagerClass);
    UClass* ExpandedClass=LoadClass<UAccountDropdown_Expanded>(nullptr,*(Base+TEXT("WBP_MenuAccountExpanded.WBP_MenuAccountExpanded_C")));
    UClass* OldExpandedClass=LoadClass<UAccountDropdown_Expanded>(nullptr,TEXT("/Game/DedicatedServers/Portal/Dropdown/WBP_Expanded.WBP_Expanded_C"));
    TestTrue(TEXT("Sign Out manager class retained"),ExpandedClass->GetDefaultObject<UAccountDropdown_Expanded>()->PortalManagerClass==OldExpandedClass->GetDefaultObject<UAccountDropdown_Expanded>()->PortalManagerClass);

    struct FFixture
    {
        UGameInstance* Instance=NewObject<UGameInstance>(GEngine);
        UWorld* World=nullptr;
        FFixture(){Instance->InitializeStandalone();World=Instance->GetWorld();}
        ~FFixture(){Instance->Shutdown();World->DestroyWorld(false);GEngine->DestroyWorldContext(World);}
    } Fixture;
    // No authenticated player and no network button clicks: exercise the actual widget
    // classes and delegates without making backend requests or signing the user out.
    auto* Menu=CreateWidget<UDashboardOverlay>(Fixture.Instance,MenuClass);
    if(!TestNotNull(TEXT("Live menu instance"),Menu))return false;
    Menu->AddToRoot();
    auto SlateMenu=Menu->TakeWidget();
    auto* Account=Cast<UAccountDropdown>(Menu->GetWidgetFromName(TEXT("WBP_Dropdown")));
    if(!TestNotNull(TEXT("Account dropdown"),Account)){Menu->RemoveFromRoot();return false;}
    auto* Expanded=CastChecked<UAccountDropdown_Expanded>(Account->ExpandedWidget);
    TestTrue(TEXT("Account keeps Designer button style"),Account->bUseDesignerButtonStyle);
    TestTrue(TEXT("Expanded account keeps Designer button style"),Expanded->bUseDesignerButtonStyle);
    UE_LOG(LogTemp,Display,TEXT("Account style: instance=%d CDO=%d; Expanded instance=%d CDO=%d; brushes=%s / %s"),
        Account->bUseDesignerButtonStyle,Account->GetClass()->GetDefaultObject<UAccountDropdown>()->bUseDesignerButtonStyle,
        Expanded->bUseDesignerButtonStyle,ExpandedClass->GetDefaultObject<UAccountDropdown_Expanded>()->bUseDesignerButtonStyle,
        *Account->Button_Expander->GetStyle().Normal.TintColor.GetSpecifiedColor().ToString(),
        *Expanded->Button_SignOut->GetStyle().Normal.TintColor.GetSpecifiedColor().ToString());
    Account->TextBlock_ButtonText->SetText(FText::FromString(TEXT("TESTUSER")));
    Expanded->TextBlock_Email->SetText(FText::FromString(TEXT("player@example.com")));
    TestTrue(TEXT("Play is initial page"),Menu->WidgetSwitcher->GetActiveWidget()==Menu->GamePage);
    TestTrue(TEXT("Selected Play label stays enabled and readable"),Menu->GameButton->GetIsEnabled());
    TestTrue(TEXT("Play selection marker is visible"),Menu->GameSelectionMarker->GetVisibility()==ESlateVisibility::HitTestInvisible);
    TestTrue(TEXT("Career event remains bound"),Menu->CareerButton->OnClicked.IsBound());
    TestTrue(TEXT("Leaderboard event remains bound"),Menu->LeaderboardButton->OnClicked.IsBound());
    TestTrue(TEXT("Sign Out event remains bound"),Expanded->Button_SignOut->OnClicked.IsBound());
    TestTrue(TEXT("Dropdown begins collapsed"),Account->WidgetSwitcher->GetActiveWidget()==Account->CollapsedWidget);
    auto* Join=Menu->GamePage->JoinGameWidget.Get();
    TestTrue(TEXT("Play button has a saved Blueprint action"),Join->Button_JoinGame->OnClicked.IsBound());
    if (!TestNotNull(TEXT("Editable Host/Join panel assigned"),Menu->GamePage->RoomMenu.Get())) { Menu->RemoveFromRoot(); return false; }
    TestEqual(TEXT("Host/Join begins closed"),Menu->GamePage->RoomMenu->GetVisibility(),ESlateVisibility::Collapsed);
    Join->Button_JoinGame->OnClicked.Broadcast();
    TestEqual(TEXT("Play opens Host/Join"),Menu->GamePage->RoomMenu->GetVisibility(),ESlateVisibility::Visible);
    Menu->GamePage->RoomMenu->Back();
    TestEqual(TEXT("Back restores Play"),Menu->GamePage->RoomMenu->GetVisibility(),ESlateVisibility::Collapsed);

    const bool bRender=FParse::Param(FCommandLine::Get(),TEXT("RenderMainMenuUI"));
    FString Out=FPaths::ProjectSavedDir()/TEXT("MainMenuUI-20261009/Renders");
    FParse::Value(FCommandLine::Get(), TEXT("MainMenuRenderDir="), Out);
    IFileManager::Get().MakeDirectory(*Out, true);
    IFileManager::Get().MakeDirectory(*Out,true);
    auto Render=[&](const TCHAR* Name,FIntPoint Resolution)
    {
        if(!bRender)return;
        auto Screen=SNew(SOverlay)
            +SOverlay::Slot()[SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush")).BorderBackgroundColor(FLinearColor(.016f,.021f,.023f))]
            +SOverlay::Slot()[SlateMenu];
        const float Scale=GetDefault<UUserInterfaceSettings>()->GetDPIScaleBasedOnSize(Resolution);
        auto* Renderer=new FWidgetRenderer(true);
        auto* Target=FWidgetRenderer::CreateTargetFor(FVector2D(Resolution),TF_Bilinear,true);
        Target->InitCustomFormat(Resolution.X,Resolution.Y,PF_B8G8R8A8,true);
        Target->UpdateResourceImmediate(true);Target->AddToRoot();
        for(int32 Pass=0;Pass<3;++Pass)
        {
            Menu->ForceLayoutPrepass();
            Renderer->DrawWidget(Target,Screen,Scale,FVector2D(Resolution),0.f);
            FlushRenderingCommands();
        }
        TArray<FColor> Pixels; FReadSurfaceDataFlags Flags; Flags.SetLinearToGamma(false);
        TestTrue(TEXT("Read Slate rendering"),Target->GameThread_GetRenderTargetResource()->ReadPixels(Pixels,Flags));
        TArray64<uint8> PNG;FImageUtils::PNGCompressImageArray(Resolution.X,Resolution.Y,Pixels,PNG);
        TestTrue(TEXT("Saved actual widget render"),FFileHelper::SaveArrayToFile(PNG,*(Out/(FString(Name)+TEXT(".png")))));
        UE_LOG(LogTemp,Display,TEXT("Menu render %s: %dx%d, DPI %.3f"),Name,Resolution.X,Resolution.Y,Scale);
        Target->RemoveFromRoot();BeginCleanup(Renderer);FlushRenderingCommands();
    };
    if (bRender)
    {
        Menu->CreditsButton->OnClicked.Broadcast();
        Render(TEXT("Credits-1920x1080"),{1920,1080});
        Render(TEXT("Credits-1280x720"),{1280,720});
        Menu->CloseCredits();
        Menu->ControlsButton->OnClicked.Broadcast();
        Menu->SettingsScreen->ShowCategory(8);
        Render(TEXT("Interface-1920x1080"),{1920,1080});
        Render(TEXT("Interface-1280x720"),{1280,720});
        Menu->SettingsScreen->ShowCategory(0);
        Menu->GameButton->OnClicked.Broadcast();
    }
    Render(TEXT("Play-1920x1080"),{1920,1080});
    Render(TEXT("Play-1280x720"),{1280,720});
    Render(TEXT("Play-3440x1440"),{3440,1440});
    Join->Button_JoinGame->OnClicked.Broadcast();
    auto* RoomPanel = Menu->GamePage->RoomMenu.Get();
    auto* RoomTitle = CastChecked<UTextBlock>(RoomPanel->GetWidgetFromName(TEXT("Text_Title")));
    const FText SavedTitle = RoomTitle->GetText();
    RoomTitle->SetText(FText::FromString(TEXT("MY ROOM MENU")));
    RoomPanel->RefreshRoomState();
    TestEqual(TEXT("Designer title is preserved by runtime state updates"),RoomTitle->GetText().ToString(),FString(TEXT("MY ROOM MENU")));
    RoomTitle->SetText(SavedTitle);
    if (bRender)
    {
        // Preview the enabled design state without signing in or issuing a room request.
        CastChecked<UButton>(RoomPanel->GetWidgetFromName(TEXT("Button_Host")))->SetIsEnabled(true);
        CastChecked<UButton>(RoomPanel->GetWidgetFromName(TEXT("Button_Join")))->SetIsEnabled(true);
        CastChecked<UEditableTextBox>(RoomPanel->GetWidgetFromName(TEXT("Input_RoomCode")))->SetIsEnabled(true);
    }
    Render(TEXT("HostJoin-1920x1080"),{1920,1080});
    Render(TEXT("HostJoin-1280x720"),{1280,720});
    RoomPanel->Back();
    Account->Button_Expander->OnClicked.Broadcast();
    TestTrue(TEXT("Username click opens existing expanded widget"),Account->WidgetSwitcher->GetActiveWidget()==Expanded);
    Render(TEXT("Account-1920x1080"),{1920,1080});
    Account->Button_Expander->OnClicked.Broadcast();
    TestTrue(TEXT("Second click closes dropdown"),Account->WidgetSwitcher->GetActiveWidget()==Account->CollapsedWidget);
    Menu->ControlsButton->OnClicked.Broadcast();
    TestTrue(TEXT("Settings tab replaces Controls"),Menu->WidgetSwitcher->GetActiveWidget()!=Menu->ControlsPage && Menu->WidgetSwitcher->GetActiveWidget()!=Menu->GamePage);
    TestTrue(TEXT("Controls selected marker"),Menu->ControlsSelectionMarker->GetVisibility()==ESlateVisibility::HitTestInvisible);
    TestTrue(TEXT("Previous marker clears"),Menu->GameSelectionMarker->GetVisibility()==ESlateVisibility::Collapsed);
    TestTrue(TEXT("Play is available again"),Menu->GameButton->GetIsEnabled());
    Render(TEXT("Settings-1920x1080"),{1920,1080});
    Render(TEXT("Settings-1280x720"),{1280,720});
    Render(TEXT("Settings-2560x1440"),{2560,1440});
    Render(TEXT("Settings-3440x1440"),{3440,1440});
    Menu->SettingsScreen->ShowBindings(false);
    Render(TEXT("Settings-Bindings-1920x1080"),{1920,1080});
    Render(TEXT("Settings-Bindings-1280x720"),{1280,720});
    Menu->SettingsScreen->BeginBindingCapture(TEXT("Jump"));
    Menu->SettingsScreen->CaptureBindingKey(EKeys::R);
    Render(TEXT("Settings-BindingConflict-1280x720"),{1280,720});
    Menu->SettingsScreen->CancelBindingCapture();
    Menu->SettingsScreen->ShowBindings(true);
    Render(TEXT("Settings-Reference-1920x1080"),{1920,1080});
    Menu->SettingsScreen->ShowCategory(3);
    Render(TEXT("Settings-Audio-1920x1080"),{1920,1080});
    Render(TEXT("Settings-Audio-1280x720"),{1280,720});
    Menu->SettingsScreen->ShowCategory(1);
    Render(TEXT("Settings-Display-1920x1080"),{1920,1080});
    Render(TEXT("Settings-Display-1280x720"),{1280,720});
    auto* DisplaySettings = URushlineUserSettings::GetRushlineUserSettings();
    auto DisplayEdit = DisplaySettings->GetPendingPreferences();
    DisplayEdit.Video.WindowMode = 2;
    DisplayEdit.Video.Resolution = DisplayEdit.Video.Resolution == FIntPoint(1280,720) ? FIntPoint(1600,900) : FIntPoint(1280,720);
    DisplaySettings->SetPendingPreferences(DisplayEdit);
    Menu->SettingsScreen->Apply();
    Render(TEXT("Settings-DisplayConfirmation-1280x720"),{1280,720});
    DisplaySettings->DiscardPendingPreferences();
    Menu->SettingsScreen->ShowCategory(2);
    Render(TEXT("Settings-Graphics-1920x1080"),{1920,1080});
    Render(TEXT("Settings-Graphics-1280x720"),{1280,720});
    Menu->SettingsScreen->ShowUpscaling();
    Render(TEXT("Settings-Upscaling-1920x1080"),{1920,1080});
    Render(TEXT("Settings-Upscaling-1280x720"),{1280,720});
    Menu->SettingsScreen->ShowCategory(4);
    Render(TEXT("Settings-FOV-1920x1080"),{1920,1080});
    Menu->SettingsScreen->ShowCategory(0);
    Menu->GameButton->OnClicked.Broadcast();
    TestTrue(TEXT("Play returns to existing joining page"),Menu->WidgetSwitcher->GetActiveWidget()==Menu->GamePage);
    Join->Button_JoinGame->SetIsEnabled(false);
    Join->SetStatusMessage(TEXT("Searching for Game Session..."),false);
    TestFalse(TEXT("Busy status keeps join disabled"),Join->Button_JoinGame->GetIsEnabled());
    Render(TEXT("Joining-1920x1080"),{1920,1080});
    const FString Error=TEXT("Unable to join this session. Please try again. If the problem continues, return to the menu and check your connection.");
    Join->SetStatusMessage(Error,true);
    TestTrue(TEXT("Existing retry event restores join"),Join->Button_JoinGame->GetIsEnabled());
    TestEqual(TEXT("Service status is preserved"),Join->TextBlock_StatusMessage->GetText().ToString(),Error);
    Render(TEXT("Retry-1920x1080"),{1920,1080});
    Join->SetStatusMessage(TEXT(""),true);
    Account->TextBlock_ButtonText->SetText(FText::FromString(TEXT("A_VERY_LONG_PLAYER_USERNAME")));
    Expanded->TextBlock_Email->SetText(FText::FromString(TEXT("a.long.player.email.address@example.com")));
    Account->Button_Expander->OnClicked.Broadcast();
    Render(TEXT("AccountLongName-1280x720"),{1280,720});
    Menu->RemoveFromRoot();
    return true;
}

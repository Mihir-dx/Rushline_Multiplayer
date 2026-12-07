#include "Misc/AutomationTest.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/Image.h"
#include "Components/ScrollBox.h"
#include "Components/TextBlock.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/UserInterfaceSettings.h"
#include "Engine/World.h"
#include "Game/DS_GameState.h"
#include "GameFramework/PlayerState.h"
#include "HAL/FileManager.h"
#include "ImageUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Lobby/LobbyState.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Player/DSPlayerController.h"
#include "RenderingThread.h"
#include "Slate/WidgetRenderer.h"
#include "UI/Lobby/LobbyControlWidget.h"
#include "UI/Rooms/RushlineRoomWidgets.h"
#include "UI/Lobby/LobbyPlayerBox.h"
#include "UI/Lobby/PlayerLabel.h"
#include "WidgetBlueprint.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SOverlay.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLobbyUIAssetsTest, "DedicatedServers.Lobby.InstalledBlueprintLayout",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLobbyUIAssetsTest::RunTest(const FString& Parameters)
{
    const FString Base = TEXT("/Game/DedicatedServers/Lobby/Design/");
    UWidgetBlueprint* ScreenBP = LoadObject<UWidgetBlueprint>(nullptr, *(Base + TEXT("WBP_LobbyScreen")));
    UWidgetBlueprint* RosterBP = LoadObject<UWidgetBlueprint>(nullptr, *(Base + TEXT("WBP_LobbyRoster")));
    UWidgetBlueprint* RowBP = LoadObject<UWidgetBlueprint>(nullptr, *(Base + TEXT("WBP_LobbyRosterRow")));
    if (!TestNotNull(TEXT("Installed screen"), ScreenBP) || !TestNotNull(TEXT("Installed roster"), RosterBP) || !TestNotNull(TEXT("Installed row"), RowBP)) return false;
    // Recompilation must preserve editable defaults and resolve every native binding.
    for (UWidgetBlueprint* BP : {RowBP, RosterBP, ScreenBP})
    {
        FKismetEditorUtilities::CompileBlueprint(BP);
        if (!TestTrue(*BP->GetName(), BP->Status != BS_Error)) return false;
        TestTrue(TEXT("No Blueprint frame tick"), CastChecked<UUserWidget>(BP->GeneratedClass->GetDefaultObject())->GetDesiredTickFrequency() == EWidgetTickFrequency::Never);
    }
    auto* ControllerClass = LoadClass<ADSPlayerController>(nullptr, TEXT("/Game/Blueprints/Player/BP_ShooterPlayerController.BP_ShooterPlayerController_C"));
    if (!TestNotNull(TEXT("Project controller"), ControllerClass)) return false;
    auto* ControllerCDO = ControllerClass->GetDefaultObject<ADSPlayerController>();
    TestTrue(TEXT("Screen is actually assigned"), ControllerCDO->LobbyControlWidgetClass == ScreenBP->GeneratedClass);
    TestTrue(TEXT("Automatic lifecycle is enabled"), ControllerCDO->bAutoShowLobbyControls);
    auto* Overlay = LoadObject<UWidgetBlueprint>(nullptr, TEXT("/Game/DedicatedServers/Lobby/WBP_LobbyOverlay"));
    if (!TestNotNull(TEXT("Existing overlay"), Overlay)) return false;
    for (const TCHAR* Name : {TEXT("WBP_LobbyPlayerBox"), TEXT("WBP_LobbyCountdownTimer")})
    {
        UWidget* W = Overlay->WidgetTree->FindWidget(Name);
        if (!TestNotNull(Name, W)) return false;
        TestTrue(TEXT("Legacy display is collapsed"), W->GetVisibility() == ESlateVisibility::Collapsed);
    }
    TestNotNull(TEXT("Background preserved"), Overlay->WidgetTree->FindWidget(TEXT("Image_263")));
    TestNull(TEXT("Duplicate old quit control removed"), Overlay->WidgetTree->FindWidget(TEXT("WBP_QuitButton")));
    TestNotNull(TEXT("Unified editable room action row installed"), ScreenBP->WidgetTree->FindWidget(TEXT("RoomActions")));
    if (UWidget* Quit = Overlay->WidgetTree->FindWidget(TEXT("WBP_QuitButton")))
    {
        if (UWidgetBlueprint* QuitBP = Cast<UWidgetBlueprint>(Quit->GetClass()->ClassGeneratedBy))
        {
            TArray<UWidget*> QuitWidgets;
            QuitBP->WidgetTree->GetAllWidgets(QuitWidgets);
            for (UWidget* W : QuitWidgets)
                UE_LOG(LogTemp, Display, TEXT("Quit widget: %s %s"), *W->GetName(), *W->GetClass()->GetName());
        }
    }

    struct FWorldFixture
    {
        UGameInstance* Instance = NewObject<UGameInstance>(GEngine);
        UWorld* World = nullptr;
        FWorldFixture() { Instance->InitializeStandalone(); World = Instance->GetWorld(); }
        ~FWorldFixture() { Instance->Shutdown(); World->DestroyWorld(false); GEngine->DestroyWorldContext(World); }
    } Fixture;
    ADS_GameState* GameState = Fixture.World->SpawnActor<ADS_GameState>();
    Fixture.World->SetGameState(GameState);
    GameState->EnsureLobbyState();
    ALobbyState* State = GameState->LobbyState;
    ADSPlayerController* PC = Fixture.World->SpawnActor<ADSPlayerController>();
    PC->bAutoShowLobbyControls = false;
    PC->SetPlayerState(Fixture.World->SpawnActor<APlayerState>());
    PC->PlayerState->SetPlayerName(TEXT("TESTUSER"));
    ULocalPlayer* Player = NewObject<ULocalPlayer>(GEngine);
    PC->Player = Player;
    Player->PlayerController = PC;
    Fixture.World->AddController(PC);
    FLobbyControlState Control;
    Control.bIsLobby = Control.bRosterReady = Control.bAdmissionReady = true;
    Control.PlayerCount = 3;
    Control.Leader = PC->PlayerState;
    Control.LeaderUsername = TEXT("TESTUSER");
    State->SetControlState(Control);
    State->AddPlayerInfo(FLobbyPlayerInfo(TEXT("TESTUSER")));
    State->AddPlayerInfo(FLobbyPlayerInfo(TEXT("JOEUSER")));
    State->AddPlayerInfo(FLobbyPlayerInfo(TEXT("INGAME")));
    ULobbyControlWidget* Screen = CreateWidget<ULobbyControlWidget>(PC, ScreenBP->GeneratedClass.Get());
    if (!TestNotNull(TEXT("Created actual Blueprint"), Screen)) return false;
    Screen->AddToRoot();
    TSharedRef<SWidget> ScreenContent = Screen->TakeWidget();
    TSharedRef<SWidget> SlateScreen = ScreenContent;
    auto* Roster = Cast<ULobbyPlayerBox>(Screen->GetWidgetFromName(TEXT("WBP_LobbyRoster")));
    if (!TestNotNull(TEXT("Nested roster"), Roster)) { Screen->RemoveFromRoot(); return false; }
    auto FindText = [Screen](const TCHAR* Name) { return CastChecked<UTextBlock>(Screen->GetWidgetFromName(Name)); };
    auto FindButton = [Screen](const TCHAR* Name) { return CastChecked<UButton>(Screen->GetWidgetFromName(Name)); };
    TestEqual(TEXT("Runtime roster has six compact rows"), Roster->ScrollBox_PlayerInfo->GetChildrenCount(), 6);
    TestEqual(TEXT("Actual players are separate from placeholders"), State->GetPlayers().Num(), 3);
    TestEqual(TEXT("Count is populated by native state"), Roster->TextBlock_RosterCount->GetText().ToString(), FString(TEXT("3 / 6")));
    TestTrue(TEXT("Start enabled for eligible leader"), FindButton(TEXT("Button_StartMatch"))->GetIsEnabled());
    TestFalse(TEXT("Pause disabled while waiting"), FindButton(TEXT("Button_PauseCountdown"))->GetIsEnabled());
    TestEqual(TEXT("Ready status"), FindText(TEXT("TextBlock_LobbyStatus"))->GetText().ToString(), FString(TEXT("READY - START WHEN EVERYONE IS HERE")));

    const bool bRender = FParse::Param(FCommandLine::Get(), TEXT("RenderLobbyReference"));
    const FString Out = FPaths::ProjectSavedDir() / TEXT("LobbyUIRebuild-20261008/Renders");
    IFileManager::Get().MakeDirectory(*Out, true);
    auto Render = [&](const TCHAR* Name, FIntPoint Resolution)
    {
        if (!bRender) return;
        const float Scale = GetDefault<UUserInterfaceSettings>()->GetDPIScaleBasedOnSize(Resolution);
        FWidgetRenderer* Renderer = new FWidgetRenderer(true);
        UTextureRenderTarget2D* Target = FWidgetRenderer::CreateTargetFor(FVector2D(Resolution), TF_Bilinear, true);
        // The Slate shader already encodes sRGB. Do not encode a second time in the target.
        Target->InitCustomFormat(Resolution.X, Resolution.Y, PF_B8G8R8A8, true);
        Target->UpdateResourceImmediate(true);
        Target->AddToRoot();
        for (int32 Pass = 0; Pass < 3; ++Pass)
        {
            Screen->ForceLayoutPrepass();
            Renderer->DrawWidget(Target, SlateScreen, Scale, FVector2D(Resolution), 0.f);
            FlushRenderingCommands();
        }
        TArray<FColor> Pixels;
        FReadSurfaceDataFlags Flags;
        Flags.SetLinearToGamma(false);
        TestTrue(TEXT("Read actual Slate render"), Target->GameThread_GetRenderTargetResource()->ReadPixels(Pixels, Flags));
        TArray64<uint8> PNG;
        FImageUtils::PNGCompressImageArray(Resolution.X, Resolution.Y, Pixels, PNG);
        TestTrue(TEXT("Saved render"), FFileHelper::SaveArrayToFile(PNG, *(Out / (FString(Name) + TEXT(".png")))));
        TestTrue(TEXT("Roster remains 420 logical units"), FMath::IsNearlyEqual(Roster->GetCachedGeometry().GetLocalSize().X, 420.0, 0.1));
        const FVector2D RowSize = Roster->ScrollBox_PlayerInfo->GetChildAt(0)->GetCachedGeometry().GetLocalSize();
        TestTrue(TEXT("Rows use full 386 width and only 64 height"), RowSize.Equals({386, 64}, .1));
        UE_LOG(LogTemp, Display, TEXT("Lobby render %s: %dx%d DPI %.3f, first row %.1fx%.1f"), Name, Resolution.X, Resolution.Y, Scale, RowSize.X, RowSize.Y);
        Target->RemoveFromRoot();
        BeginCleanup(Renderer);
        FlushRenderingCommands();
    };
    Render(TEXT("Ready-1920x1080"), {1920, 1080});
    auto* RoomActions = CastChecked<URushlineLobbyRoomActions>(Screen->GetWidgetFromName(TEXT("RoomActions")));
    auto* CopyButton = CastChecked<UButton>(RoomActions->GetWidgetFromName(TEXT("Button_CopyCode")));
    auto* QuitButton = CastChecked<UButton>(RoomActions->GetWidgetFromName(TEXT("Button_Quit")));
    TestTrue(TEXT("Copy and Quit share one footer row"),CopyButton->GetParent()->GetParent() == QuitButton->GetParent()->GetParent());
    TestTrue(TEXT("Copy has a saved Blueprint event"),CopyButton->OnClicked.IsBound());
    TestTrue(TEXT("Quit has a saved Blueprint event"),QuitButton->OnClicked.IsBound());
    auto* Confirmation = CastChecked<URushlineCloseRoomConfirm>(RoomActions->GetWidgetFromName(TEXT("CloseConfirmation")));
    TestEqual(TEXT("Confirmation starts collapsed"),Confirmation->GetVisibility(),ESlateVisibility::Collapsed);
    if (bRender)
    {
        // This standalone fixture previews a host footer using an example code.
        CopyButton->SetVisibility(ESlateVisibility::Visible); CopyButton->SetIsEnabled(true);
        auto* Code = CastChecked<UTextBlock>(RoomActions->GetWidgetFromName(TEXT("Text_RoomCode")));
        Code->SetVisibility(ESlateVisibility::Visible); Code->SetText(FText::FromString(TEXT("1234")));
        Render(TEXT("RoomFooter-1920x1080"),{1920,1080});
        Render(TEXT("RoomFooter-1280x720"),{1280,720});
        RoomActions->bConfirming = true; Confirmation->SetVisibility(ESlateVisibility::Visible);
        Render(TEXT("CloseRoom-1920x1080"),{1920,1080});
    }
    CastChecked<UButton>(Confirmation->GetWidgetFromName(TEXT("Button_Cancel")))->OnClicked.Broadcast();
    TestFalse(TEXT("Cancel closes the confirmation state"),RoomActions->bConfirming);
    TestEqual(TEXT("Cancel hides the confirmation"),Confirmation->GetVisibility(),ESlateVisibility::Collapsed);
    Render(TEXT("Ready-1280x720"), {1280, 720});
    Render(TEXT("Ready-2560x1440"), {2560, 1440});
    Render(TEXT("Ready-3440x1440"), {3440, 1440});
    Control.Status = ELobbyStatus::Paused;
    Control.PausedRemainingSeconds = 7.3f;
    ++Control.Revision;
    State->SetControlState(Control);
    TestEqual(TEXT("Paused countdown uses server remainder"), FindText(TEXT("TextBlock_LobbyCountdown"))->GetText().ToString(), FString(TEXT("8")));
    TestTrue(TEXT("Resume enabled for paused leader"), FindButton(TEXT("Button_ResumeCountdown"))->GetIsEnabled());
    TestTrue(TEXT("Paused text is amber"), FindText(TEXT("TextBlock_LobbyCountdown"))->GetColorAndOpacity().GetSpecifiedColor().Equals(FLinearColor::FromSRGBColor(FColor(222, 177, 91))));
    Render(TEXT("Paused-1920x1080"), {1920, 1080});
    PC->PlayerState->SetPlayerName(TEXT("JOEUSER"));
    Control.Leader = Fixture.World->SpawnActor<APlayerState>();
    Control.Status = ELobbyStatus::WaitingForPlayers;
    ++Control.Revision;
    State->SetControlState(Control);
    TestFalse(TEXT("Member cannot start"), FindButton(TEXT("Button_StartMatch"))->GetIsEnabled());
    Render(TEXT("Member-1920x1080"), {1920, 1080});
    Control.PlayerCount = 1;
    ++Control.Revision;
    State->RemovePlayerInfo(TEXT("TESTUSER"));
    State->RemovePlayerInfo(TEXT("INGAME"));
    State->SetControlState(Control);
    TestEqual(TEXT("Departure updates rows without duplicates"), Roster->ScrollBox_PlayerInfo->GetChildrenCount(), 6);
    TestEqual(TEXT("One player count"), Roster->TextBlock_RosterCount->GetText().ToString(), FString(TEXT("1 / 6")));
    Render(TEXT("Waiting-1920x1080"), {1920, 1080});
    const FString LongName = TEXT("A_VERY_LONG_PLAYER_NAME_THAT_MUST_NOT_COVER_THE_LOCAL_BADGE");
    State->RemovePlayerInfo(TEXT("JOEUSER"));
    State->AddPlayerInfo(FLobbyPlayerInfo(LongName));
    PC->PlayerState->SetPlayerName(LongName);
    Control.Leader = PC->PlayerState;
    Control.LeaderUsername = LongName;
    ++Control.Revision;
    State->SetControlState(Control);
    auto* LongRow = CastChecked<UPlayerLabel>(Roster->ScrollBox_PlayerInfo->GetChildAt(0));
    auto* NameText = CastChecked<UTextBlock>(LongRow->GetWidgetFromName(TEXT("TextBlock_Username")));
    TestTrue(TEXT("Long names use ellipsis"), NameText->GetTextOverflowPolicy() == ETextOverflowPolicy::Ellipsis);
    TestTrue(TEXT("Name paint is clipped before the local badge"), NameText->GetClipping() == EWidgetClipping::ClipToBounds);
    TestEqual(TEXT("Leader text wraps within the panel"), FindText(TEXT("TextBlock_LobbyLeader"))->GetWrapTextAt(), 446.f);
    Render(TEXT("LongName-1920x1080"), {1920, 1080});
    // Designer sample rows must be visible without leaking into runtime data.
    UUserWidget* Preview = CreateWidget<UUserWidget>(Fixture.World, RosterBP->GeneratedClass.Get());
    Preview->SetDesignerFlags(EWidgetDesignFlags::Designing | EWidgetDesignFlags::ExecutePreConstruct);
    Preview->TakeWidget();
    auto* PreviewRoster = CastChecked<ULobbyPlayerBox>(Preview);
    TestEqual(TEXT("Designer displays all six example rows"), PreviewRoster->ScrollBox_PlayerInfo->GetChildrenCount(), 6);
    Screen->NativeDestruct();
    Screen->RemoveFromRoot();
    return true;
}

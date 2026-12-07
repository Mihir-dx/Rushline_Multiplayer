#include "Misc/AutomationTest.h"
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "Components/Button.h"
#include "Components/ScrollBox.h"
#include "Components/TextBlock.h"
#include "Editor.h"
#include "Engine/GameViewportClient.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Game/DS_GameState.h"
#include "GameFramework/PlayerState.h"
#include "ImageUtils.h"
#include "Lobby/LobbyState.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Player/DSPlayerController.h"
#include "Settings/LevelEditorPlaySettings.h"
#include "Slate/SGameLayerManager.h"
#include "Slate/WidgetRenderer.h"
#include "RenderingThread.h"
#include "UI/Lobby/LobbyControlWidget.h"
#include "UI/Lobby/LobbyPlayerBox.h"
#include "UnrealClient.h"
#include "UI/Settings/RushlineSettingsLauncher.h"
#include "Settings/RushlineAudioSubsystem.h"

namespace
{
    class FLobbyPIEFlow : public IAutomationLatentCommand
    {
    public:
        explicit FLobbyPIEFlow(FAutomationTestBase* InTest) : Test(InTest), Started(FPlatformTime::Seconds()) {}
        bool Update() override
        {
            const double Now = FPlatformTime::Seconds();
            if (Now - Started > 75)
            {
                Test->AddError(FString::Printf(TEXT("Two-player PIE timed out in stage %d"), Stage));
                GEditor->RequestEndPlayMap();
                return true;
            }
            TArray<ULobbyControlWidget*> Screens;
            TArray<ALobbyState*> States;
            int32 PIEWorlds = 0;
            for (const FWorldContext& C : GEngine->GetWorldContexts())
            {
                if (C.WorldType != EWorldType::PIE || !C.World()) continue;
                ++PIEWorlds;
                ADS_GameState* GS = C.World()->GetGameState<ADS_GameState>();
                if (GS && GS->LobbyState) States.Add(GS->LobbyState);
                TArray<UUserWidget*> Found;
                UWidgetBlueprintLibrary::GetAllWidgetsOfClass(C.World(), Found, ULobbyControlWidget::StaticClass(), true);
                for (UUserWidget* W : Found)
                    if (W->GetWorld() == C.World() && W->IsInViewport()) Screens.AddUnique(CastChecked<ULobbyControlWidget>(W));
            }
            if (Stage == 4)
            {
                bool bInMatch = PIEWorlds == 2 && Screens.IsEmpty();
                for (ALobbyState* State : States) bInMatch &= !State->GetControlState().bIsLobby;
                if (bInMatch)
                {
                    for (const auto& Context : GEngine->GetWorldContexts())
                    {
                        if (Context.WorldType != EWorldType::PIE || !Context.World()) continue;
                        if (!Context.World()->HasBegunPlay()) return false;
                        auto* Audio = Context.World()->GetSubsystem<URushlineAudioSubsystem>();
                        Test->TestTrue(TEXT("Travel activates audio preferences in each match world"), Audio && Audio->IsMixActive());
                    }
                    for (const auto& Entry : SettingsEntries)
                        Test->TestTrue(TEXT("Travel removes lobby Settings entry"), !Entry.IsValid() || !Entry->IsInViewport());
                    Test->AddInfo(TEXT("Two players joined, native button delegates drove Start/Pause/Resume over the network, and lobby widgets were removed for match travel."));
                    GEditor->RequestEndPlayMap();
                    return true;
                }
                return false;
            }
            if (Screens.Num() != 2 || States.Num() != 2) return false;
            ULobbyControlWidget* LeaderScreen = nullptr;
            for (ULobbyControlWidget* S : Screens)
            {
                ADS_GameState* GS = S->GetWorld()->GetGameState<ADS_GameState>();
                if (GS && GS->LobbyState && S->GetOwningPlayerState() == GS->LobbyState->GetControlState().Leader) LeaderScreen = S;
            }
            if (!LeaderScreen) return false;
            auto Button = [LeaderScreen](const TCHAR* Name) { return CastChecked<UButton>(LeaderScreen->GetWidgetFromName(Name)); };
            auto BothStatus = [&States](ELobbyStatus Status)
            {
                for (ALobbyState* S : States) if (S->GetControlState().Status != Status) return false;
                return true;
            };
            if (Stage == 0)
            {
                for (ALobbyState* S : States) if (S->GetControlState().PlayerCount != 2 || !S->GetControlState().CanStart()) return false;
                if (!Button(TEXT("Button_StartMatch"))->GetIsEnabled()) return false;
                for (ULobbyControlWidget* S : Screens)
                {
                    auto* Roster = CastChecked<ULobbyPlayerBox>(S->GetWidgetFromName(TEXT("WBP_LobbyRoster")));
                    Test->TestEqual(TEXT("Live viewport has exactly six rows"), Roster->ScrollBox_PlayerInfo->GetChildrenCount(), 6);
                    Test->TestEqual(TEXT("Live replicated count"), Roster->TextBlock_RosterCount->GetText().ToString(), FString(TEXT("2 / 6")));
                    Test->TestEqual(TEXT("Only live leader can start"), CastChecked<UButton>(S->GetWidgetFromName(TEXT("Button_StartMatch")))->GetIsEnabled(), S == LeaderScreen);
                }
                if (Now - StageAt < 2) return false;
                Capture(TEXT("Ready"));
                for (ULobbyControlWidget* Screen : Screens)
                {
                    auto* Audio = Screen->GetWorld()->GetSubsystem<URushlineAudioSubsystem>();
                    Test->TestTrue(TEXT("Lobby audio preferences activate automatically"), Audio && Audio->IsMixActive());
                    TArray<UUserWidget*> Entries;
                    UWidgetBlueprintLibrary::GetAllWidgetsOfClass(Screen->GetWorld(), Entries, URushlineSettingsLauncher::StaticClass(), true);
                    bool bFound = false;
                    for (UUserWidget* Widget : Entries)
                    {
                        if (Widget->GetOwningPlayer() != Screen->GetOwningPlayer()) continue;
                        auto* Entry = CastChecked<URushlineSettingsLauncher>(Widget);
                        bFound = true;
                        Entry->OpenSettings();
                        Test->TestTrue(TEXT("Lobby Settings opens"), Entry->IsEditing());
                        Entry->CloseSettings();
                        Test->TestFalse(TEXT("Lobby Settings returns cleanly"), Entry->IsEditing());
                        SettingsEntries.Add(Entry);
                    }
                    Test->TestTrue(TEXT("Each lobby player has Settings"), bFound);
                }
                Button(TEXT("Button_StartMatch"))->OnClicked.Broadcast();
                Stage = 1;
                StageAt = Now;
            }
            else if (Stage == 1 && BothStatus(ELobbyStatus::CountdownToSeamlessTravel) && Now - StageAt > 1)
            {
                if (!Button(TEXT("Button_PauseCountdown"))->GetIsEnabled()) return false;
                Button(TEXT("Button_PauseCountdown"))->OnClicked.Broadcast();
                Stage = 2;
                StageAt = Now;
            }
            else if (Stage == 2 && BothStatus(ELobbyStatus::Paused) && Now - StageAt > 1)
            {
                Test->TestTrue(TEXT("Network clients agree on paused remainder"), FMath::IsNearlyEqual(States[0]->GetCountdownRemaining(), States[1]->GetCountdownRemaining(), .1f));
                Capture(TEXT("Paused"));
                Button(TEXT("Button_ResumeCountdown"))->OnClicked.Broadcast();
                Stage = 3;
                StageAt = Now;
            }
            else if (Stage == 3 && BothStatus(ELobbyStatus::CountdownToSeamlessTravel))
            {
                for (const auto& Entry : SettingsEntries) if (Entry.IsValid()) Entry->OpenSettings();
                // Capture the complete composed layers, so Settings occluded by
                // another viewport widget is visible in the verification evidence.
                Capture(TEXT("SettingsOpen"));
                Stage = 4;
                StageAt = Now;
            }
            return false;
        }
    private:
        void Capture(const TCHAR* Label)
        {
            for (const FWorldContext& C : GEngine->GetWorldContexts())
            {
                if (C.WorldType != EWorldType::PIE || !C.GameViewport || !C.GameViewport->Viewport) continue;
                FViewport* Viewport = C.GameViewport->Viewport;
                const FIntPoint Size = Viewport->GetSizeXY();
                if (!C.GameViewport->GetGameLayerManager()) continue;
                SGameLayerManager* Layers = static_cast<SGameLayerManager*>(C.GameViewport->GetGameLayerManager().Get());
                FWidgetRenderer* Renderer = new FWidgetRenderer(true);
                UTextureRenderTarget2D* Target = FWidgetRenderer::CreateTargetFor(FVector2D(Size), TF_Bilinear, true);
                Target->AddToRoot();
                Target->InitCustomFormat(Size.X, Size.Y, PF_B8G8R8A8, true);
                Target->UpdateResourceImmediate(true);
                Renderer->DrawWidget(Target, Layers->AsShared(), FVector2D(Size), 0);
                FlushRenderingCommands();
                TArray<FColor> Pixels;
                FReadSurfaceDataFlags Flags;
                Flags.SetLinearToGamma(false);
                const bool bRead = Target->GameThread_GetRenderTargetResource()->ReadPixels(Pixels, Flags);
                Target->RemoveFromRoot();
                BeginCleanup(Renderer);
                FlushRenderingCommands();
                if (!bRead || Pixels.IsEmpty()) continue;
                for (FColor& Pixel : Pixels) Pixel.A = 255;
                TArray64<uint8> PNG;
                FImageUtils::PNGCompressImageArray(Size.X, Size.Y, Pixels, PNG);
                const FString Filename = FPaths::ProjectSavedDir() / TEXT("LobbyUIRebuild-20261008/Renders") /
                    FString::Printf(TEXT("PIE-%s-%s.png"), Label, C.World()->GetNetMode() == NM_Client ? TEXT("Client") : TEXT("Host"));
                FFileHelper::SaveArrayToFile(PNG, *Filename);
            }
        }
        FAutomationTestBase* Test;
        double Started;
        double StageAt = 0;
        int32 Stage = 0;
        TArray<TWeakObjectPtr<URushlineSettingsLauncher>> SettingsEntries;
    };
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLobbyUITwoPlayerPIETest, "LobbyUI.Validation.TwoPlayerPIE",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLobbyUITwoPlayerPIETest::RunTest(const FString& Parameters)
{
    if (!FParse::Param(FCommandLine::Get(), TEXT("LobbyUITwoPlayerPIE")))
    {
        AddInfo(TEXT("Live PIE check requires -LobbyUITwoPlayerPIE and a rendering RHI."));
        return true;
    }
    FRequestPlaySessionParams Params;
    Params.EditorPlaySettings = DuplicateObject<ULevelEditorPlaySettings>(GetMutableDefault<ULevelEditorPlaySettings>(), GetTransientPackage());
    Params.EditorPlaySettings->SetPlayNetMode(EPlayNetMode::PIE_ListenServer);
    Params.EditorPlaySettings->SetPlayNumberOfClients(2);
    Params.EditorPlaySettings->SetRunUnderOneProcess(true);
    Params.EditorPlaySettings->NewWindowWidth = 1280;
    Params.EditorPlaySettings->NewWindowHeight = 720;
    Params.GlobalMapOverride = TEXT("/Game/ThirdPerson/Maps/Lobby");
    Params.bAllowOnlineSubsystem = false;
    GEditor->RequestPlaySession(Params);
    ADD_LATENT_AUTOMATION_COMMAND(FLobbyPIEFlow(this));
    return true;
}

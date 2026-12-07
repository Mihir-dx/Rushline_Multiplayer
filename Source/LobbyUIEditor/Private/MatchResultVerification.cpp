#include "Misc/AutomationTest.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/ListView.h"
#include "Components/TextBlock.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/UserInterfaceSettings.h"
#include "Engine/World.h"
#include "Game/MatchGameState.h"
#include "HAL/FileManager.h"
#include "ImageUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Player/MatchPlayerState.h"
#include "Player/ShooterPlayerController.h"
#include "RenderingThread.h"
#include "Slate/WidgetRenderer.h"
#include "UI/Scorecard/MatchResultBannerWidget.h"
#include "UI/Scorecard/ScorecardWidget.h"
#include "UObject/StrongObjectPtr.h"
#include "WidgetBlueprint.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/SOverlay.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMatchResultWidgetVerification, "MatchResult.Verification.Widget",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMatchResultWidgetVerification::RunTest(const FString& Parameters)
{
    const bool bBaseline = FParse::Param(FCommandLine::Get(), TEXT("MatchResultBaseline"));
    const bool bRender = FParse::Param(FCommandLine::Get(), TEXT("RenderMatchResultUI"));
    auto* BP = LoadObject<UWidgetBlueprint>(nullptr, TEXT("/Game/Blueprints/UI/Scorecard/WBP_Scorecard"));
    if (!TestNotNull(TEXT("Existing scorecard asset"), BP)) return false;
    FKismetEditorUtilities::CompileBlueprint(BP);
    if (!TestTrue(TEXT("Scorecard bindings compile"), BP->Status != BS_Error)) return false;
    struct FFixture
    {
        UGameInstance* Instance = NewObject<UGameInstance>(GEngine);
        UWorld* World = nullptr;
        FFixture()
        {
            Instance->InitializeStandalone(); World = Instance->GetWorld();
            auto* Viewport = NewObject<UGameViewportClient>(GEngine);
            Instance->GetWorldContext()->GameViewport = Viewport;
            Viewport->Init(*Instance->GetWorldContext(), Instance, false);
        }
        ~FFixture() { Instance->Shutdown(); World->DestroyWorld(false); GEngine->DestroyWorldContext(World); }
    } Fixture;
    FString Error;
    auto* LocalPlayer = Fixture.Instance->CreateLocalPlayer(0, Error, false);
    auto* Controller = Fixture.World->SpawnActor<AShooterPlayerController>();
    auto* Identity = Fixture.World->SpawnActor<AMatchPlayerState>();
    if (!TestNotNull(TEXT("Local player"), LocalPlayer) || !TestNotNull(TEXT("Controller"), Controller)
        || !TestNotNull(TEXT("PlayerState"), Identity)) return false;
    Controller->Player = LocalPlayer; LocalPlayer->PlayerController = Controller;
    Fixture.World->AddController(Controller);
    Controller->SetPlayerState(Identity); Identity->SetPlayerId(1);
    TStrongObjectPtr<UScorecardWidget> Widget(CreateWidget<UScorecardWidget>(Controller, BP->GeneratedClass.Get()));
    if (!TestNotNull(TEXT("Scorecard instance"), Widget.Get())) return false;
    auto Slate = Widget->TakeWidget();
    auto* Banner = Cast<UMatchResultBannerWidget>(Widget->GetWidgetFromName(TEXT("MatchResultBanner")));
    auto* List = Cast<UListView>(Widget->GetWidgetFromName(TEXT("ListView_Players")));
    auto* Table = Widget->GetWidgetFromName(TEXT("SizeBox_Table"));
    auto* Footer = Widget->GetWidgetFromName(TEXT("TextBlock_ReturnCountdown"));
    if (!List || !Table || !Footer || (!bBaseline && !TestNotNull(TEXT("Installed result child"), Banner))) return false;
    FString Report;
    const FString Folder = FPaths::ProjectSavedDir() / TEXT("MatchResultUI-20261015") / (bBaseline ? TEXT("Before/Renders") : TEXT("Renders"));
    IFileManager::Get().MakeDirectory(*Folder, true);
    auto Render = [&](const FString& Name, FIntPoint Resolution)
    {
        if (!bRender) return;
        auto Screen = SNew(SOverlay)
            + SOverlay::Slot()[SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
                .BorderBackgroundColor(FLinearColor::FromSRGBColor(FColor(23,29,32)))]
            + SOverlay::Slot()[Slate];
        const float Scale = GetDefault<UUserInterfaceSettings>()->GetDPIScaleBasedOnSize(Resolution);
        auto* Renderer = new FWidgetRenderer(true);
        auto* Target = FWidgetRenderer::CreateTargetFor(FVector2D(Resolution), TF_Bilinear, true);
        Target->InitCustomFormat(Resolution.X, Resolution.Y, PF_B8G8R8A8, true);
        Target->UpdateResourceImmediate(true); Target->AddToRoot();
        for (int32 Pass = 0; Pass < 5; ++Pass)
        {
            Widget->ForceLayoutPrepass();
            // Settle the offscreen list's pooled entries before the paint-driven tick.
            // No viewport frame runs between pool construction and this test render.
            List->TakeWidget()->Tick(FGeometry::MakeRoot(FVector2D(1480,192), FSlateLayoutTransform()), FPlatformTime::Seconds(), .016f);
            for (UUserWidget* Row : List->GetDisplayedEntryWidgets()) Row->UpdateCanTick();
            Renderer->DrawWidget(Target, Screen, Scale, FVector2D(Resolution), .016f);
            FlushRenderingCommands();
        }
        TArray<FColor> Pixels; FReadSurfaceDataFlags Flags; Flags.SetLinearToGamma(false);
        TestTrue(TEXT("Read rendered result widget"), Target->GameThread_GetRenderTargetResource()->ReadPixels(Pixels, Flags));
        TArray64<uint8> PNG; FImageUtils::PNGCompressImageArray(Resolution.X, Resolution.Y, Pixels, PNG);
        TestTrue(TEXT("Save actual widget PNG"), FFileHelper::SaveArrayToFile(PNG, *(Folder / (Name + TEXT(".png")))));
        const FGeometry G = Table->GetCachedGeometry();
        Report += FString::Printf(TEXT("%s dpi=%.4f table=%s size=%s list=%s footer=%s entries=%d\n"), *Name, Scale,
            *G.GetAbsolutePosition().ToString(), *G.GetAbsoluteSize().ToString(),
            *List->GetCachedGeometry().GetAbsoluteSize().ToString(), *Footer->GetCachedGeometry().GetAbsolutePosition().ToString(),
            List->GetDisplayedEntryWidgets().Num());
        TestTrue(TEXT("Original table remains horizontally centered"), FMath::IsNearlyEqual(G.GetAbsolutePosition().X + G.GetAbsoluteSize().X*.5, Resolution.X*.5, 1.));
        TestTrue(TEXT("Original table width retained"), FMath::IsNearlyEqual(G.GetLocalSize().X, 1480., .2));
        if (Widget->IsShowingFinal())
        {
            TestEqual(TEXT("Six actual entries visible"), List->GetDisplayedEntryWidgets().Num(), 6);
            const FGeometry FG = Footer->GetCachedGeometry();
            TestTrue(TEXT("Footer stays in viewport"), FG.GetAbsolutePosition().Y + FG.GetAbsoluteSize().Y <= Resolution.Y);
        }
        if (Banner && Banner->GetVisibility() != ESlateVisibility::Collapsed)
        {
            const FGeometry BG = Banner->GetCachedGeometry();
            const double Gap = G.GetAbsolutePosition().Y - (BG.GetAbsolutePosition().Y + BG.GetAbsoluteSize().Y);
            TestTrue(TEXT("Banner keeps the 28-unit gap"), FMath::IsNearlyEqual(Gap, 28.*Scale, 1.));
            TestTrue(TEXT("Banner inside viewport"), BG.GetAbsolutePosition().Y >= 0 && BG.GetAbsolutePosition().X >= 0);
            Report += FString::Printf(TEXT("  banner=%s size=%s gap=%.2f\n"), *BG.GetAbsolutePosition().ToString(), *BG.GetAbsoluteSize().ToString(), Gap);
        }
        Target->RemoveFromRoot(); BeginCleanup(Renderer); FlushRenderingCommands();
    };
    auto MakeResults = [&](bool bTie = false, bool bNoContest = false)
    {
        FPostMatchResults Results;
        Results.bFinalized = true; Results.MatchId = FGuid::NewGuid(); Results.ReturnToLobbyServerTime = 12.;
        const TCHAR* Names[] = {TEXT("VANGUARD"),TEXT("NOVA"),TEXT("YOURNAME"),TEXT("ECHO"),TEXT("GHOSTLINE"),TEXT("STRIKER")};
        const int32 Kills[] = {18,16,13,10,8,4};
        for (int32 I=0; I<6; ++I)
        {
            auto& Row = Results.Players.AddDefaulted_GetRef();
            Row.PlayerId=I+1; Row.Username=Names[I];
            Row.Stats.Kills=bNoContest ? 0 : bTie && I==1 ? 18 : Kills[I];
            Row.Stats.Deaths=bNoContest ? 0 : 9+I; Row.Stats.BestStreak=bNoContest ? 0 : FMath::Max(2,6-I);
            Row.Stats.Dethrones=bNoContest ? 0 : I<2 ? 2 : I<4 ? 1 : 0;
            Row.Outcome=bNoContest ? EScorecardOutcome::NoContest : (I==0 || (bTie && I==1)) ? EScorecardOutcome::Win : EScorecardOutcome::Loss;
        }
        return Results;
    };
    auto Show = [&](const FPostMatchResults& Results)
    {
        auto* State = Fixture.World->SpawnActor<AMatchGameState>();
        State->PublishPostMatchResults(Results); Widget->ShowFinal(State);
        return State;
    };
    FPostMatchResults Results=MakeResults();
    AMatchGameState* State=Show(Results);
    for (FIntPoint Resolution : {FIntPoint(1920,1080),FIntPoint(1280,720),FIntPoint(2560,1440),FIntPoint(3440,1440)})
    {
        Identity->SetPlayerId(1); Widget->RefreshLocalIdentity();
        Render(FString::Printf(TEXT("Victory-%dx%d"),Resolution.X,Resolution.Y),Resolution);
        Identity->SetPlayerId(3); Widget->RefreshLocalIdentity();
        Render(FString::Printf(TEXT("GameOver-%dx%d"),Resolution.X,Resolution.Y),Resolution);
    }
    if (!bBaseline)
    {
        TestTrue(TEXT("Local losing identity selects red result"), Banner->GetPresentedOutcome()==EScorecardOutcome::Loss);
        TestTrue(TEXT("Red is editable loss default"), Banner->GetAccentColor().Equals(FLinearColor::FromSRGBColor(FColor(205,133,128))));
        TestTrue(TEXT("Banner does not take focus"), !Banner->IsFocusable());
        TestTrue(TEXT("Banner ignores hit tests"), Banner->GetVisibility()==ESlateVisibility::HitTestInvisible);
        Controller->SetPlayerState(nullptr); Widget->RefreshLocalIdentity();
        TestTrue(TEXT("Unknown identity does not produce a loss"), Banner->GetPresentedOutcome()==EScorecardOutcome::Unfinalized);
        Render(TEXT("PendingIdentity-1920x1080"),{1920,1080});
        Controller->SetPlayerState(Identity); Identity->SetPlayerId(1); Widget->RefreshLocalIdentity();
        TestTrue(TEXT("Late identity resolves victory"), Banner->GetPresentedOutcome()==EScorecardOutcome::Win);
        Widget->ShowFinal(State); Widget->ShowFinal(State);
        TestTrue(TEXT("Repeated ShowFinal retains result"), Banner->GetPresentedOutcome()==EScorecardOutcome::Win);
        Identity->SetPlayerId(2); Show(MakeResults(true));
        auto* Detail=CastChecked<UTextBlock>(Banner->GetWidgetFromName(TEXT("TextBlock_ResultDetail")));
        TestEqual(TEXT("Tied second row is a shared winner"),Detail->GetText().ToString(),FString(TEXT("SHARED VICTORY")));
        Render(TEXT("SharedVictory-1920x1080"),{1920,1080});
        Show(MakeResults(false,true));
        TestTrue(TEXT("NoContest preserved"),Banner->GetPresentedOutcome()==EScorecardOutcome::NoContest);
        Render(TEXT("NoContest-1920x1080"),{1920,1080});
        Identity->SetPlayerId(1); Show(Results);
        Banner->SetAccentColors(FLinearColor::FromSRGBColor(FColor(80,170,240)),FLinearColor::FromSRGBColor(FColor(230,125,50)));
        TestTrue(TEXT("Runtime color customization reaches rule"),CastChecked<UBorder>(Banner->GetWidgetFromName(TEXT("Border_ResultRule")))->GetBrushColor().Equals(Banner->VictoryAccentColor));
        Render(TEXT("CustomColor-1920x1080"),{1920,1080});
        Banner->bShowSideMarkings=false;
        Render(TEXT("CustomColorNoSides-1920x1080"),{1920,1080});
        Widget->HideScorecard();
        TestTrue(TEXT("Hiding scorecard clears result state"),Banner->GetPresentedOutcome()==EScorecardOutcome::Unfinalized);
        TestTrue(TEXT("Banner collapsed on cleanup"),Banner->GetVisibility()==ESlateVisibility::Collapsed);
        auto* LiveState=Fixture.World->SpawnActor<AMatchGameState>(); Widget->ShowLive(LiveState);
        TestTrue(TEXT("Live Tab screen has no result banner"),Banner->GetVisibility()==ESlateVisibility::Collapsed);
        Identity->SetPlayerId(3); Show(Results);
        TestTrue(TEXT("Next match replaces previous result"),Banner->GetPresentedOutcome()==EScorecardOutcome::Loss);
        TStrongObjectPtr<UScorecardWidget> Recreated(CreateWidget<UScorecardWidget>(Controller,BP->GeneratedClass.Get()));
        auto RecreatedSlate=Recreated->TakeWidget(); Recreated->ShowFinal(State);
        TestTrue(TEXT("Recreated widget uses current local identity"),CastChecked<UMatchResultBannerWidget>(Recreated->GetWidgetFromName(TEXT("MatchResultBanner")))->GetPresentedOutcome()==EScorecardOutcome::Loss);
        Recreated->HideScorecard();
    }
    Widget->HideScorecard();
    TestTrue(TEXT("Geometry report saved"),FFileHelper::SaveStringToFile(Report,*(Folder/TEXT("Geometry.txt"))));
    return true;
}

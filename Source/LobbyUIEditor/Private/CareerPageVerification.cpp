#include "Misc/AutomationTest.h"
#include "MainMenuWidgetBuilder.h"
#include "AssetCompilingManager.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/Image.h"
#include "Components/ScrollBox.h"
#include "Components/TextBlock.h"
#include "Components/WidgetSwitcher.h"
#include "Components/WidgetSwitcherSlot.h"
#include "Data/SpecialElimData.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/Texture2D.h"
#include "Engine/UserInterfaceSettings.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "ImageUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "RenderingThread.h"
#include "ShaderCompiler.h"
#include "Slate/WidgetRenderer.h"
#include "UI/Career/ShooterCareerPage.h"
#include "UI/HTTP/HTTPRequestTypes.h"
#include "UI/Portal/Dashboard/CareerAchievement.h"
#include "UI/Portal/Dashboard/DashboardOverlay.h"
#include "UI/Portal/Dashboard/GamePage.h"
#include "UI/Portal/Dashboard/LeaderboardPage.h"
#include "UI/Portal/Dropdown/AccountDropdown.h"
#include "UI/Portal/SignIn/AccountDropdown_Expanded.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/SOverlay.h"

namespace CareerPageInstall { bool AttachToMenu(UWidgetBlueprint* Menu); }

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCareerPageVerification,"Career.Verification.LayoutAndData",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FCareerPageVerification::RunTest(const FString& Parameters)
{
    const FString Base=TEXT("/Game/DedicatedServers/Portal/Design/");
    for(const TCHAR* Name:{TEXT("WBP_MenuCareerAchievement"),TEXT("WBP_MenuCareerPage")})
    {
        auto* BP=LoadObject<UWidgetBlueprint>(nullptr,*(Base+Name));
        if(!TestNotNull(Name,BP))return false;
        FKismetEditorUtilities::CompileBlueprint(BP);
        if(!TestTrue(TEXT("Career Blueprint compiles"),BP->Status!=BS_Error))return false;
    }
    auto* MenuBP=LoadObject<UWidgetBlueprint>(nullptr,*(Base+TEXT("WBP_MainMenu")));
    if(!TestNotNull(TEXT("Installed main menu"),MenuBP))return false;
    const bool bAssigned=FParse::Param(FCommandLine::Get(),TEXT("VerifyAssignedCareerUI"));
    if(!bAssigned)
    {
        // Verify the candidate inside a transient copy of the actual menu before saving the assignment.
        MenuBP=DuplicateObject<UWidgetBlueprint>(MenuBP,GetTransientPackage(),TEXT("CareerMenuCandidate"));
        if(!TestTrue(TEXT("Candidate inserted without rebuilding the menu"),CareerPageInstall::AttachToMenu(MenuBP)))return false;
    }
    struct FFixture
    {
        UGameInstance* Instance=NewObject<UGameInstance>(GEngine);
        UWorld* World=nullptr;
        FFixture(){Instance->InitializeStandalone();World=Instance->GetWorld();}
        ~FFixture(){Instance->Shutdown();World->DestroyWorld(false);GEngine->DestroyWorldContext(World);}
    } Fixture;
    auto* Menu=CreateWidget<UDashboardOverlay>(Fixture.Instance,MenuBP->GeneratedClass.Get());
    if(!TestNotNull(TEXT("Menu instance"),Menu))return false;
    Menu->AddToRoot();
    const auto Slate=Menu->TakeWidget();
    auto* Career=Cast<UShooterCareerPage>(Menu->CareerPage);
    if(!TestNotNull(TEXT("Career page"),Career)){Menu->RemoveFromRoot();return false;}
    TestEqual(TEXT("New saved career class"),Career->GetClass()->GetPathName(),Base+TEXT("WBP_MenuCareerPage.WBP_MenuCareerPage_C"));
    auto* Frame=Career->GetWidgetFromName(TEXT("Border_CareerFrame"));
    auto* Title=Career->GetWidgetFromName(TEXT("Text_CareerTitle"));
    if(!TestNotNull(TEXT("Career frame"),Frame)||!TestNotNull(TEXT("Combat totals"),Career->TextBlock_Hits.Get())){Menu->RemoveFromRoot();return false;}
    auto* ControlsFrame=Menu->ControlsPage->GetWidgetFromName(TEXT("Border_ControlsFrame"));
    auto* ControlsTitle=Cast<UTextBlock>(Menu->ControlsPage->GetWidgetFromName(TEXT("Text_Title")));
    if(!TestNotNull(TEXT("Controls frame"),ControlsFrame)||!TestNotNull(TEXT("Controls heading"),ControlsTitle)){Menu->RemoveFromRoot();return false;}
    TestTrue(TEXT("Career and Controls use the same heading font and size"),CastChecked<UTextBlock>(Title)->GetFont()==ControlsTitle->GetFont());
    TestNull(TEXT("Career has no extra heading divider"),Career->GetWidgetFromName(TEXT("Border_TitleRule")));
    auto* Original=LoadClass<UShooterCareerPage>(nullptr,TEXT("/Game/DedicatedServers/Portal/Dashboards/WBP_CareerPage.WBP_CareerPage_C"));
    TestTrue(TEXT("Existing elimination data retained"),Career->SpecialElimDataClass==Original->GetDefaultObject<UShooterCareerPage>()->SpecialElimDataClass);
    TestTrue(TEXT("No inherited 127-unit page inset"),CastChecked<UWidgetSwitcherSlot>(Career->Slot)->GetPadding()==FMargin(0));
    auto* Account=CastChecked<UAccountDropdown>(Menu->GetWidgetFromName(TEXT("WBP_Dropdown")));
    Account->TextBlock_ButtonText->SetText(FText::FromString(TEXT("TestUser")));
    CastChecked<UAccountDropdown_Expanded>(Account->ExpandedWidget)->TextBlock_Email->SetText(FText::FromString(TEXT("player@example.com")));
    // Fixture has no local player: Career retrieval broadcasts its status but makes no HTTP request.
    Menu->CareerButton->OnClicked.Broadcast();
    TestTrue(TEXT("Career tab selects the new page"),Menu->WidgetSwitcher->GetActiveWidget()==Career);
    TestTrue(TEXT("Career marker visible"),Menu->CareerSelectionMarker->GetVisibility()==ESlateVisibility::HitTestInvisible);
    TestTrue(TEXT("Play marker clears"),Menu->GameSelectionMarker->GetVisibility()==ESlateVisibility::Collapsed);

    FDSRetrieveMatchStatsResponse Data;
    Data.username=TEXT("testuser");Data.matchWins=4;Data.matchLosses=4;
    Data.hits=64;Data.misses=74;Data.defeats=21;Data.scoredElims=12;
    Data.highestStreak=11;Data.dethroneElims=1;Data.gotFirstBlood=5;Data.revengeElims=1;
    // Extra test-only rows exercise the overflow already supported by the backend.
    Data.showstopperElims=2;Data.headShotElims=3;
    Career->OnRetrieveMatchStats(Data);Career->SetStatusMessage(TEXT(""),false);
    TestEqual(TEXT("Username data"),Career->TextBlock_Username->GetText().ToString(),Data.username);
    TestEqual(TEXT("Wins data"),Career->TextBlock_Wins->GetText().ToString(),FString(TEXT("4")));
    TestEqual(TEXT("Losses data"),Career->TextBlock_Losses->GetText().ToString(),FString(TEXT("4")));
    TestEqual(TEXT("Hits data"),Career->TextBlock_Hits->GetText().ToString(),FString(TEXT("64")));
    TestEqual(TEXT("Misses data"),Career->TextBlock_Misses->GetText().ToString(),FString(TEXT("74")));
    TestEqual(TEXT("Defeats data"),Career->TextBlock_Defeats->GetText().ToString(),FString(TEXT("21")));
    TestEqual(TEXT("Scored eliminations data"),Career->TextBlock_ScoredElims->GetText().ToString(),FString(TEXT("12")));
    TestEqual(TEXT("Six special rows, no combat duplicates"),Career->ScrollBox_Achievements->GetChildrenCount(),6);
    const TCHAR* Names[]={TEXT("Highest Streak"),TEXT("Dethrone Elims"),TEXT("First Bloods"),TEXT("Revenge Elims")};
    const TCHAR* Values[]={TEXT("11"),TEXT("1"),TEXT("5"),TEXT("1")};
    for(int32 I=0;I<4;++I)
    {
        auto* Row=CastChecked<UCareerAchievement>(Career->ScrollBox_Achievements->GetChildAt(I));
        TestEqual(TEXT("Achievement order and label"),Row->TextBlock_AchievementName->GetText().ToString(),FString(Names[I]));
        TestEqual(TEXT("Achievement total"),Row->TextBlock_AchievementValue->GetText().ToString(),FString(Values[I]));
        TestNotNull(TEXT("Monochrome icon material"),Row->IconMaterial.Get());
    }

    const bool bRender=FParse::Param(FCommandLine::Get(),TEXT("RenderCareerUI"));
    const FString Out=FPaths::ProjectSavedDir()/TEXT("CareerUI-20261010/Renders");
    IFileManager::Get().MakeDirectory(*Out,true);
    if(bRender)
    {
        // This synchronous fixture has no game frames for texture streaming before its first capture.
        FAssetCompilingManager::Get().FinishAllCompilation();
        for(const auto& Entry:Career->SpecialElimDataClass->SpecialElimInfo)
        {
            if(UTexture2D* Icon=Entry.Value.ElimIcon)
            {
                Icon->SetForceMipLevelsToBeResident(30.f);
                Icon->WaitForStreaming();
            }
        }
    }
    FString Report;
    TArray<FColor> Normal720Pixels;
    TMap<FIntPoint,FGeometry> ControlsFrameGeometry;
    TMap<FIntPoint,FGeometry> ControlsTitleGeometry;
    auto Render=[&](const TCHAR* Name,FIntPoint Resolution)
    {
        if(!bRender)return;
        FAssetCompilingManager::Get().FinishAllCompilation();
        if(GShaderCompilingManager)GShaderCompilingManager->FinishAllCompilation();
        auto Screen=SNew(SOverlay)
            +SOverlay::Slot()[SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush")).BorderBackgroundColor(FLinearColor(.016f,.021f,.023f))]
            +SOverlay::Slot()[Slate];
        const float Scale=GetDefault<UUserInterfaceSettings>()->GetDPIScaleBasedOnSize(Resolution);
        auto* Renderer=new FWidgetRenderer(true);
        auto* Target=FWidgetRenderer::CreateTargetFor(FVector2D(Resolution),TF_Bilinear,true);
        Target->InitCustomFormat(Resolution.X,Resolution.Y,PF_B8G8R8A8,true);Target->UpdateResourceImmediate(true);Target->AddToRoot();
        for(int32 Pass=0;Pass<3;++Pass)
        {
            Menu->ForceLayoutPrepass();
            Renderer->DrawWidget(Target,Screen,Scale,FVector2D(Resolution),0.f);
            FlushRenderingCommands();
            // Slate can request material shaders on first use, after the pre-render compilation flush.
            if(GShaderCompilingManager)GShaderCompilingManager->FinishAllCompilation();
        }
        TArray<FColor> Pixels;FReadSurfaceDataFlags Flags;Flags.SetLinearToGamma(false);
        const bool bReadable=Target->GameThread_GetRenderTargetResource()->ReadPixels(Pixels,Flags);
        if(!TestTrue(TEXT("Widget render readable"),bReadable && Pixels.Num()==Resolution.X*Resolution.Y))
        {
            Target->RemoveFromRoot();BeginCleanup(Renderer);FlushRenderingCommands();
            return;
        }
        if(FString(Name)==TEXT("Career-1920x1080"))
        {
            for(int32 I=0;I<4;++I)
            {
                auto* Row=CastChecked<UCareerAchievement>(Career->ScrollBox_Achievements->GetChildAt(I));
                const auto IconGeometry=Row->Image_AchievementIcon->GetCachedGeometry();
                const FVector2D IconStart=IconGeometry.GetAbsolutePosition();
                const FVector2D IconEnd=IconStart+IconGeometry.GetAbsoluteSize();
                int32 IconPixels=0;
                for(int32 Y=FMath::Max(0,FMath::CeilToInt(IconStart.Y));Y<FMath::Min(Resolution.Y,FMath::FloorToInt(IconEnd.Y));++Y)
                    for(int32 X=FMath::Max(0,FMath::CeilToInt(IconStart.X));X<FMath::Min(Resolution.X,FMath::FloorToInt(IconEnd.X));++X)
                        if(Pixels[Y*Resolution.X+X].R>80)++IconPixels;
                TestTrue(TEXT("Achievement icon is actually visible in rendered pixels"),IconPixels>8);
            }
        }
        if(FString(Name)==TEXT("Career-1280x720"))Normal720Pixels=Pixels;
        if(FString(Name)==TEXT("Career-LongName-1280x720") && Normal720Pixels.Num()==Pixels.Num())
        {
            const auto UsernameGeometry=Career->TextBlock_Username->GetCachedGeometry();
            const FVector2D Start=UsernameGeometry.GetAbsolutePosition();
            const FVector2D End=Start+UsernameGeometry.GetAbsoluteSize();
            int32 OverflowPixels=0;
            for(int32 Y=FMath::FloorToInt(Start.Y);Y<FMath::CeilToInt(End.Y);++Y)
                for(int32 X=FMath::CeilToInt(End.X)+1;X<Resolution.X;++X)
                    if(Pixels[Y*Resolution.X+X]!=Normal720Pixels[Y*Resolution.X+X])++OverflowPixels;
            TestEqual(TEXT("Long username cannot paint over wins/losses or outside the panel"),OverflowPixels,0);
        }
        TArray64<uint8> PNG;FImageUtils::PNGCompressImageArray(Resolution.X,Resolution.Y,Pixels,PNG);
        TestTrue(TEXT("Widget PNG saved"),FFileHelper::SaveArrayToFile(PNG,*(Out/(FString(Name)+TEXT(".png")))));
        if(Menu->WidgetSwitcher->GetActiveWidget()==Menu->ControlsPage)
        {
            ControlsFrameGeometry.Add(Resolution,ControlsFrame->GetCachedGeometry());
            ControlsTitleGeometry.Add(Resolution,ControlsTitle->GetCachedGeometry());
        }
        if(Menu->WidgetSwitcher->GetActiveWidget()==Career)
        {
            const auto G=Frame->GetCachedGeometry();
            const auto& ControlsG=ControlsFrameGeometry.FindChecked(Resolution);
            const auto& ControlsTitleG=ControlsTitleGeometry.FindChecked(Resolution);
            TestTrue(TEXT("Career panel matches Controls size"),G.GetLocalSize().Equals(ControlsG.GetLocalSize(),.2f));
            TestTrue(TEXT("Career panel matches Controls position"),G.GetAbsolutePosition().Equals(ControlsG.GetAbsolutePosition(),.2f));
            TestTrue(TEXT("Career heading matches Controls position"),Title->GetCachedGeometry().GetAbsolutePosition().Equals(ControlsTitleG.GetAbsolutePosition(),.2f));
            TestTrue(TEXT("Career heading matches Controls bounds"),Title->GetCachedGeometry().GetLocalSize().Equals(ControlsTitleG.GetLocalSize(),.2f));
            TestTrue(TEXT("Career panel stays centered"),FMath::IsNearlyEqual((G.GetAbsolutePosition()+G.GetAbsoluteSize()*.5).X,Resolution.X*.5,1.0));
            TestTrue(TEXT("Frame fits viewport"),G.GetAbsolutePosition().Y+G.GetAbsoluteSize().Y<Resolution.Y);
            const auto ScrollG=Career->ScrollBox_Achievements->GetCachedGeometry();
            TestTrue(TEXT("Achievement viewport remains four rows tall"),FMath::IsNearlyEqual(ScrollG.GetLocalSize().Y,376.,.2));
            const auto StatusG=Career->TextBlock_StatusMessage->GetCachedGeometry();
            TestTrue(TEXT("Status cannot push or overlap panel"),StatusG.GetAbsolutePosition().Y>G.GetAbsolutePosition().Y+G.GetAbsoluteSize().Y);
            Report+=FString::Printf(TEXT("%s: scale %.4f; frame %s size %s; title %s; status %s\n"),Name,Scale,*G.GetAbsolutePosition().ToString(),*G.GetLocalSize().ToString(),*Title->GetCachedGeometry().GetAbsolutePosition().ToString(),*StatusG.GetAbsolutePosition().ToString());
        }
        Target->RemoveFromRoot();BeginCleanup(Renderer);FlushRenderingCommands();
    };
    for(const FIntPoint Resolution:{FIntPoint(1920,1080),FIntPoint(1280,720),FIntPoint(3440,1440)})
    {
        const FString Suffix=FString::Printf(TEXT("-%dx%d"),Resolution.X,Resolution.Y);
        // Render the retained reference asset as the geometry baseline.
        if (Menu->WidgetSwitcher->GetChildIndex(Menu->ControlsPage) == INDEX_NONE) Menu->WidgetSwitcher->AddChild(Menu->ControlsPage);
        Menu->WidgetSwitcher->SetActiveWidget(Menu->ControlsPage);Render(*(TEXT("Controls")+Suffix),Resolution);
        Menu->CareerButton->OnClicked.Broadcast();Career->OnRetrieveMatchStats(Data);Career->SetStatusMessage(TEXT(""),false);
        Render(*(TEXT("Career")+Suffix),Resolution);
    }
    Render(TEXT("Career-BeforeNavigation-1920x1080"),{1920,1080});
    const FVector2D NavPosition=Menu->CareerButton->GetCachedGeometry().GetAbsolutePosition();
    const FVector2D AccountPosition=Account->GetCachedGeometry().GetAbsolutePosition();
    if(bRender)
    {
        Career->ScrollBox_Achievements->SetScrollOffset(Career->ScrollBox_Achievements->GetScrollOffsetOfEnd());
        Career->ScrollBox_Achievements->OnUserScrolled.Broadcast(Career->ScrollBox_Achievements->GetScrollOffsetOfEnd());
        TestTrue(TEXT("Hint hides at list end"),Career->TextBlock_ScrollHint->GetVisibility()==ESlateVisibility::Collapsed);
    }
    Render(TEXT("Career-Scrolled-1920x1080"),{1920,1080});
    Career->OnRetrieveMatchStats(Data);
    Render(TEXT("Career-Refreshed-1920x1080"),{1920,1080});
    TestEqual(TEXT("Refresh does not duplicate rows"),Career->ScrollBox_Achievements->GetChildrenCount(),6);
    TestTrue(TEXT("Refresh resets scroll"),FMath::IsNearlyZero(Career->ScrollBox_Achievements->GetScrollOffset(),.1f));
    // Render the retained reference asset as the geometry baseline.
        if (Menu->WidgetSwitcher->GetChildIndex(Menu->ControlsPage) == INDEX_NONE) Menu->WidgetSwitcher->AddChild(Menu->ControlsPage);
        Menu->WidgetSwitcher->SetActiveWidget(Menu->ControlsPage);Render(TEXT("Controls-1920x1080"),{1920,1080});
    Menu->GameButton->OnClicked.Broadcast();Render(TEXT("Play-1920x1080"),{1920,1080});
    Menu->CareerButton->OnClicked.Broadcast();Career->OnRetrieveMatchStats(Data);Career->SetStatusMessage(TEXT(""),false);Render(TEXT("Career-Returned-1920x1080"),{1920,1080});
    if(bRender)
    {
        TestTrue(TEXT("Navigation does not shift between tabs"),Menu->CareerButton->GetCachedGeometry().GetAbsolutePosition().Equals(NavPosition,.1f));
        TestTrue(TEXT("Account does not shift between tabs"),Account->GetCachedGeometry().GetAbsolutePosition().Equals(AccountPosition,.1f));
    }
    TestEqual(TEXT("Returning preserves combat totals"),Career->TextBlock_Hits->GetText().ToString(),FString(TEXT("64")));
    Account->Button_Expander->OnClicked.Broadcast();Render(TEXT("Career-Account-1920x1080"),{1920,1080});Account->Button_Expander->OnClicked.Broadcast();
    Career->SetStatusMessage(TEXT("Retrieving match stats..."),false);Render(TEXT("Career-Loading-1920x1080"),{1920,1080});
    Career->SetStatusMessage(TEXT("Unable to load career statistics. Reopen Career to try again."),true);
    Render(TEXT("Career-Error-1280x720"),{1280,720});
    TestEqual(TEXT("Error clears stale achievement rows"),Career->ScrollBox_Achievements->GetChildrenCount(),0);
    TestEqual(TEXT("Error shows unavailable combat totals"),Career->TextBlock_Hits->GetText().ToString(),FString(TEXT("\u2014")));
    TestTrue(TEXT("Error is distinct from an empty achievement list"),Career->TextBlock_AchievementsEmpty->GetVisibility()==ESlateVisibility::Collapsed);
    TestTrue(TEXT("No false scroll hint"),Career->TextBlock_ScrollHint->GetVisibility()==ESlateVisibility::Collapsed);
    FDSRetrieveMatchStatsResponse Empty;Empty.username=TEXT("NewPlayer");Career->OnRetrieveMatchStats(Empty);Career->SetStatusMessage(TEXT(""),false);
    TestEqual(TEXT("Successful new-player statistics retain real zero values"),Career->TextBlock_Hits->GetText().ToString(),FString(TEXT("0")));
    TestTrue(TEXT("Successful empty result shows the existing empty state"),Career->TextBlock_AchievementsEmpty->GetVisibility()==ESlateVisibility::HitTestInvisible);
    Render(TEXT("Career-Empty-1920x1080"),{1920,1080});
    Data.username=TEXT("A_VERY_LONG_PLAYER_USERNAME_FOR_LAYOUT_CHECKING");Career->OnRetrieveMatchStats(Data);
    Render(TEXT("Career-LongName-1280x720"),{1280,720});
    Data.showstopperElims=0;Data.headShotElims=0;Career->OnRetrieveMatchStats(Data);
    TestEqual(TEXT("Only positive special achievements remain visible"),Career->ScrollBox_Achievements->GetChildrenCount(),4);
    TestTrue(TEXT("Four rows need no overflow hint"),Career->TextBlock_ScrollHint->GetVisibility()==ESlateVisibility::Collapsed);
    auto* Legacy=CreateWidget<UShooterCareerPage>(Fixture.Instance,Original);Legacy->TakeWidget();Legacy->OnRetrieveMatchStats(Data);
    TestEqual(TEXT("Original Career layout still supports its single list"),Legacy->ScrollBox_Achievements->GetChildrenCount(),8);
    FFileHelper::SaveStringToFile(Report,*(FPaths::ProjectSavedDir()/TEXT("CareerUI-20261010/LayoutChecks.txt")));
    Menu->RemoveFromRoot();
    return true;
}

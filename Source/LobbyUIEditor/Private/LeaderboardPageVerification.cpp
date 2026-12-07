#include "Misc/AutomationTest.h"
#include "HttpModule.h"
#include "MainMenuWidgetBuilder.h"
#include "AssetCompilingManager.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/Image.h"
#include "Components/ScrollBox.h"
#include "Components/TextBlock.h"
#include "Components/WidgetSwitcher.h"
#include "Components/WidgetSwitcherSlot.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/Texture2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/UserInterfaceSettings.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "ImageUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Misc/Base64.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Player/DSLocalPlayerSubsystem.h"
#include "RenderingThread.h"
#include "ShaderCompiler.h"
#include "Slate/WidgetRenderer.h"
#include "UI/GameStats/GameStatsManager.h"
#include "UI/HTTP/HTTPRequestTypes.h"
#include "UI/Portal/Dashboard/DashboardOverlay.h"
#include "UI/Portal/Dashboard/LeaderboardCard.h"
#include "UI/Portal/Dashboard/LeaderboardPage.h"
#include "UI/Portal/Dropdown/AccountDropdown.h"
#include "UI/Portal/SignIn/AccountDropdown_Expanded.h"
#include "UObject/UnrealType.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/SOverlay.h"

namespace LeaderboardPageInstall { bool AttachToMenu(UWidgetBlueprint* Menu); }

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLeaderboardPageVerification,"Leaderboard.Verification.LayoutAndData",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLeaderboardPageVerification::RunTest(const FString& Parameters)
{
    const FString Base=TEXT("/Game/DedicatedServers/Portal/Design/");
    for(const TCHAR* Name:{TEXT("WBP_MenuLeaderboardCard"),TEXT("WBP_MenuLeaderboardPage")})
    {
        auto* BP=LoadObject<UWidgetBlueprint>(nullptr,*(Base+Name));
        if(!TestNotNull(Name,BP))return false;
        FKismetEditorUtilities::CompileBlueprint(BP);
        if(!TestTrue(TEXT("Leaderboard Blueprint compiles"),BP->Status!=BS_Error))return false;
    }
    auto* MenuBP=LoadObject<UWidgetBlueprint>(nullptr,*(Base+TEXT("WBP_MainMenu")));
    if(!TestNotNull(TEXT("Saved main menu"),MenuBP))return false;
    if(!FParse::Param(FCommandLine::Get(),TEXT("VerifyAssignedLeaderboardUI")))
    {
        MenuBP=DuplicateObject<UWidgetBlueprint>(MenuBP,GetTransientPackage(),TEXT("LeaderboardMenuCandidate"));
        if(!TestTrue(TEXT("Candidate inserted into copy of menu"),LeaderboardPageInstall::AttachToMenu(MenuBP)))return false;
    }
    struct FFixture
    {
        UGameInstance* Instance=NewObject<UGameInstance>(GEngine);
        UWorld* World=nullptr;
        FFixture()
        {
            Instance->InitializeStandalone();World=Instance->GetWorld();
            auto* Viewport=NewObject<UGameViewportClient>(GEngine);
            Instance->GetWorldContext()->GameViewport=Viewport;
            Viewport->Init(*Instance->GetWorldContext(),Instance,false);
        }
        ~FFixture(){Instance->Shutdown();World->DestroyWorld(false);GEngine->DestroyWorldContext(World);}
    } Fixture;
    FString Error;
    ULocalPlayer* Player=Fixture.Instance->CreateLocalPlayer(0,Error,false);
    if(!TestNotNull(TEXT("Fixture local player"),Player))return false;
    auto* Local=Player->GetSubsystem<UDSLocalPlayerSubsystem>();
    if(!TestNotNull(TEXT("Local account subsystem"),Local))return false;
    const FString AccountId=TEXT("22222222-2222-4222-8222-222222222222");
    FDSAuthenticationResult Auth;
    auto Token=[&](const FString& Subject)
    {
        FString Payload=FBase64::Encode(FString::Printf(TEXT("{\"sub\":\"%s\"}"),*Subject));
        Payload.ReplaceInline(TEXT("+"),TEXT("-"));Payload.ReplaceInline(TEXT("/"),TEXT("_"));Payload.ReplaceInline(TEXT("="),TEXT(""));
        return TEXT("fixture.")+Payload+TEXT(".signature");
    };
    Auth.IdToken=Token(AccountId);Local->InitializeToken(Auth,{});Local->Username=TEXT("UnrelatedDisplayAlias");
    TestEqual(TEXT("Identity comes from token subject"),Local->GetAccountId(),AccountId);
    auto* Menu=CreateWidget<UDashboardOverlay>(Fixture.Instance,MenuBP->GeneratedClass.Get());
    if(!TestNotNull(TEXT("Menu instance"),Menu))return false;
    Menu->AddToRoot();const auto Slate=Menu->TakeWidget();
    auto* Page=Menu->LeaderboardPage.Get();
    if(!TestNotNull(TEXT("Leaderboard page"),Page)){Menu->RemoveFromRoot();return false;}
    TestEqual(TEXT("Candidate class"),Page->GetClass()->GetPathName(),Base+TEXT("WBP_MenuLeaderboardPage.WBP_MenuLeaderboardPage_C"));
    // Exercise navigation without issuing an HTTP request from the render fixture.
    auto* ManagerProperty=FindFProperty<FObjectPropertyBase>(Menu->GetClass(),TEXT("GameStatsManager"));
    auto* Manager=Cast<UGameStatsManager>(ManagerProperty->GetObjectPropertyValue_InContainer(Menu));
    FindFProperty<FObjectPropertyBase>(Manager->GetClass(),TEXT("APIData"))->SetObjectPropertyValue_InContainer(Manager,nullptr);
    auto* Account=CastChecked<UAccountDropdown>(Menu->GetWidgetFromName(TEXT("WBP_Dropdown")));
    Account->TextBlock_ButtonText->SetText(FText::FromString(TEXT("TestUser")));
    CastChecked<UAccountDropdown_Expanded>(Account->ExpandedWidget)->TextBlock_Email->SetText(FText::FromString(TEXT("player@example.com")));
    Menu->LeaderboardButton->OnClicked.Broadcast();
    TestTrue(TEXT("Existing button selects new page"),Menu->WidgetSwitcher->GetActiveWidget()==Page);
    TestTrue(TEXT("Leaderboard selection marker"),Menu->LeaderboardSelectionMarker->GetVisibility()==ESlateVisibility::HitTestInvisible);
    TestTrue(TEXT("Zero page inset"),CastChecked<UWidgetSwitcherSlot>(Page->Slot)->GetPadding()==FMargin(0));
    auto* Frame=Page->GetWidgetFromName(TEXT("Border_LeaderboardFrame"));
    auto* Title=Cast<UTextBlock>(Page->GetWidgetFromName(TEXT("Text_LeaderboardTitle")));
    auto* ControlsFrame=Menu->ControlsPage->GetWidgetFromName(TEXT("Border_ControlsFrame"));
    auto* ControlsTitle=Cast<UTextBlock>(Menu->ControlsPage->GetWidgetFromName(TEXT("Text_Title")));
    TestTrue(TEXT("Heading uses Controls font and size"),Title->GetFont()==ControlsTitle->GetFont());
    TestNull(TEXT("No player count"),Page->GetWidgetFromName(TEXT("Text_PlayerCount")));
    TArray<FDSLeaderboardItem> Data;
    auto Item=[](const TCHAR* Id,const TCHAR* Name,int32 Wins){FDSLeaderboardItem I;I.databaseid=Id;I.username=Name;I.matchWins=Wins;return I;};
    Data.Add(Item(TEXT("11111111-1111-4111-8111-111111111111"),TEXT("JoeUser"),4));
    Data.Add(Item(*AccountId,TEXT("TestUser"),4));
    Data.Add(Item(TEXT("33333333-3333-4333-8333-333333333333"),TEXT("InGame"),2));
    auto Apply=[&](){Page->PopulateLeaderboard(Data);Page->UpdatePulse(0.);};
    Apply();
    auto Card=[&](int32 Index){return CastChecked<ULeaderboardCard>(Page->ScrollBox_Leaderboard->GetChildAt(Index));};
    auto TextAt=[](ULeaderboardCard* C,const TCHAR* Name){return CastChecked<UTextBlock>(C->GetWidgetFromName(Name))->GetText().ToString();};
    auto Visible=[](UWidget* W){return W->GetVisibility()!=ESlateVisibility::Collapsed && W->GetVisibility()!=ESlateVisibility::Hidden;};
    TestEqual(TEXT("Three returned rows"),Page->ScrollBox_Leaderboard->GetChildrenCount(),3);
    TestEqual(TEXT("Dense rank first"),TextAt(Card(0),TEXT("TextBlock_Place")),FString(TEXT("1")));
    TestEqual(TEXT("Dense rank tied"),TextAt(Card(1),TEXT("TextBlock_Place")),FString(TEXT("1")));
    TestEqual(TEXT("Dense rank following tie"),TextAt(Card(2),TEXT("TextBlock_Place")),FString(TEXT("2")));
    TestTrue(TEXT("Both tied leaders glow"),Card(0)->IsLeader()&&Card(1)->IsLeader()&&!Card(2)->IsLeader());
    TestEqual(TEXT("Joint leader label"),TextAt(Card(1),TEXT("TextBlock_LeaderBadge")),FString(TEXT("JOINT LEAD")));
    TestFalse(TEXT("Other player not marked YOU"),Visible(Card(0)->GetWidgetFromName(TEXT("Border_YouBadge"))));
    TestTrue(TEXT("YOU uses stable ID despite different local display alias"),Visible(Card(1)->GetWidgetFromName(TEXT("Border_YouBadge"))));
    const bool bRender=FParse::Param(FCommandLine::Get(),TEXT("RenderLeaderboardUI"));
    const FString Out=FPaths::ProjectSavedDir()/TEXT("LeaderboardUI-20261011/Renders");IFileManager::Get().MakeDirectory(*Out,true);
    for(const TCHAR* TexturePath:{TEXT("/Game/Blueprints/UI/Elims/ElimIcons/T_MannyHeadIconEdited"),TEXT("/Game/DedicatedServers/Portal/Design/T_LeaderboardLeaderOverlay"),TEXT("/Game/DedicatedServers/Portal/Design/T_LeaderboardCornerGlow")})
        if(auto* Texture=LoadObject<UTexture2D>(nullptr,TexturePath)){Texture->SetForceMipLevelsToBeResident(60.f);Texture->WaitForStreaming();}
    TMap<FIntPoint,FGeometry> ControlFrames,ControlTitles;
    TArray<FColor> PeakPixels,TroughPixels;
    FString Report;
    auto Render=[&](const FString& Name,FIntPoint Resolution,double PulseTime=0.)
    {
        if(!bRender)return;
        FAssetCompilingManager::Get().FinishAllCompilation();if(GShaderCompilingManager)GShaderCompilingManager->FinishAllCompilation();
        auto Screen=SNew(SOverlay)
            +SOverlay::Slot()[SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush")).BorderBackgroundColor(FLinearColor(.016f,.021f,.023f))]
            +SOverlay::Slot()[Slate];
        const float Scale=GetDefault<UUserInterfaceSettings>()->GetDPIScaleBasedOnSize(Resolution);
        auto* Renderer=new FWidgetRenderer(true);
        auto* Target=FWidgetRenderer::CreateTargetFor(FVector2D(Resolution),TF_Bilinear,true);
        Target->InitCustomFormat(Resolution.X,Resolution.Y,PF_B8G8R8A8,true);Target->UpdateResourceImmediate(true);Target->AddToRoot();
        for(int32 Pass=0;Pass<3;++Pass)
        {
            Menu->ForceLayoutPrepass();Page->UpdatePulse(PulseTime);
            Renderer->DrawWidget(Target,Screen,Scale,FVector2D(Resolution),0.f);FlushRenderingCommands();
            if(GShaderCompilingManager)GShaderCompilingManager->FinishAllCompilation();
        }
        TArray<FColor> Pixels;FReadSurfaceDataFlags Flags;Flags.SetLinearToGamma(false);
        TestTrue(TEXT("Slate render readable"),Target->GameThread_GetRenderTargetResource()->ReadPixels(Pixels,Flags));
        TArray64<uint8> PNG;FImageUtils::PNGCompressImageArray(Resolution.X,Resolution.Y,Pixels,PNG);
        TestTrue(TEXT("Render saved"),FFileHelper::SaveArrayToFile(PNG,*(Out/(Name+TEXT(".png")))));
        if(Name==TEXT("Leaderboard-1920x1080"))PeakPixels=Pixels;
        if(Name==TEXT("Leaderboard-PulseLow-1920x1080"))TroughPixels=Pixels;
        if(Menu->WidgetSwitcher->GetActiveWidget()==Menu->ControlsPage){ControlFrames.Add(Resolution,ControlsFrame->GetCachedGeometry());ControlTitles.Add(Resolution,ControlsTitle->GetCachedGeometry());}
        if(Menu->WidgetSwitcher->GetActiveWidget()==Page && ControlFrames.Contains(Resolution))
        {
            const auto G=Frame->GetCachedGeometry();const auto CG=ControlFrames[Resolution];
            TestTrue(TEXT("Panel matches Controls size and position"),G.GetLocalSize().Equals(CG.GetLocalSize(),.2f)&&G.GetAbsolutePosition().Equals(CG.GetAbsolutePosition(),.2f));
            TestTrue(TEXT("Title matches Controls slot"),Title->GetCachedGeometry().GetLocalSize().Equals(ControlTitles[Resolution].GetLocalSize(),.2f)&&Title->GetCachedGeometry().GetAbsolutePosition().Equals(ControlTitles[Resolution].GetAbsolutePosition(),.2f));
            TestTrue(TEXT("Status below panel"),Page->TextBlock_StatusMessage->GetCachedGeometry().GetAbsolutePosition().Y>G.GetAbsolutePosition().Y+G.GetAbsoluteSize().Y);
            Report+=FString::Printf(TEXT("%s: scale %.4f panel %s size %s; title %s\n"),*Name,Scale,*G.GetAbsolutePosition().ToString(),*G.GetLocalSize().ToString(),*Title->GetCachedGeometry().GetAbsolutePosition().ToString());
        }
        Target->RemoveFromRoot();BeginCleanup(Renderer);FlushRenderingCommands();
    };
    for(const FIntPoint Resolution:{FIntPoint(1920,1080),FIntPoint(1280,720),FIntPoint(3440,1440)})
    {
        const FString Suffix=FString::Printf(TEXT("-%dx%d"),Resolution.X,Resolution.Y);
        // Render the retained reference asset as the geometry baseline.
        if (Menu->WidgetSwitcher->GetChildIndex(Menu->ControlsPage) == INDEX_NONE) Menu->WidgetSwitcher->AddChild(Menu->ControlsPage);
        Menu->WidgetSwitcher->SetActiveWidget(Menu->ControlsPage);Render(TEXT("Controls")+Suffix,Resolution);
        Menu->LeaderboardButton->OnClicked.Broadcast();Apply();Render(TEXT("Leaderboard")+Suffix,Resolution);
    }
    Render(TEXT("Leaderboard-PulseLow-1920x1080"),{1920,1080},2.);
    Page->UpdatePulse(2.);
    for(int32 I=0;I<2;++I)TestTrue(TEXT("Leader halos synchronized at 90 percent"),FMath::IsNearlyEqual(Card(I)->GetWidgetFromName(TEXT("Image_LeaderGlow"))->GetRenderOpacity(),.9f));
    if(bRender && PeakPixels.Num()==TroughPixels.Num())
    {
        int32 Changed=0;int32 InteriorChanged=0;
        for(int32 Y=0;Y<1080;++Y)for(int32 X=0;X<1920;++X)if(PeakPixels[Y*1920+X]!=TroughPixels[Y*1920+X])
        {
            ++Changed;
            if(X>425&&X<1600&&((Y>532&&Y<580)||(Y>626&&Y<674)))++InteriorChanged;
        }
        TestTrue(TEXT("Rendered halo actually pulses"),Changed>0);
        TestEqual(TEXT("Text and icons do not pulse"),InteriorChanged,0);
    }
    Apply();Render(TEXT("Leaderboard-Returned-1920x1080"),{1920,1080});
    Account->Button_Expander->OnClicked.Broadcast();Render(TEXT("Leaderboard-Account-1920x1080"),{1920,1080});Account->Button_Expander->OnClicked.Broadcast();
    Data[0].username=TEXT("TestUser");Apply();
    TestFalse(TEXT("Duplicate display name cannot impersonate YOU"),Visible(Card(0)->GetWidgetFromName(TEXT("Border_YouBadge"))));
    Data[0].username=TEXT("JoeUser");Data[1].username=TEXT("A_VERY_LONG_LOCAL_PLAYER_NAME_THAT_MUST_ELLIPSIZE_WITHOUT_OVERLAPPING_THE_LEADER_BADGE_OR_WINS_COLUMN");
    Apply();Render(TEXT("Leaderboard-LongName-1280x720"),{1280,720});
    const auto NameG=Card(1)->GetWidgetFromName(TEXT("TextBlock_Username"))->GetCachedGeometry();
    const auto YouG=Card(1)->GetWidgetFromName(TEXT("Border_YouBadge"))->GetCachedGeometry();
    const auto LeadG=Card(1)->GetWidgetFromName(TEXT("Border_LeaderBadge"))->GetCachedGeometry();
    if(bRender){TestTrue(TEXT("Long name ends before YOU"),NameG.GetAbsolutePosition().X+NameG.GetAbsoluteSize().X<YouG.GetAbsolutePosition().X);TestTrue(TEXT("YOU ends before leader badge"),YouG.GetAbsolutePosition().X+YouG.GetAbsoluteSize().X<LeadG.GetAbsolutePosition().X);}
    Data[1].username=TEXT("TestUser");Data[0].matchWins=5;Apply();
    TestEqual(TEXT("Single leader label"),TextAt(Card(0),TEXT("TextBlock_LeaderBadge")),FString(TEXT("LEADER")));
    TestFalse(TEXT("Losing first place clears glow"),Visible(Card(1)->GetWidgetFromName(TEXT("Image_LeaderGlow"))));
    TestTrue(TEXT("YOU retained for nonleader"),Visible(Card(1)->GetWidgetFromName(TEXT("Border_YouBadge"))));
    Render(TEXT("Leaderboard-SingleLeader-1920x1080"),{1920,1080});
    for(int32 I=3;I<10;++I)Data.Add(Item(*FString::Printf(TEXT("fixture-%d"),I),*FString::Printf(TEXT("Test player %d"),I+1),1));
    Apply();Render(TEXT("Leaderboard-TenRows-1920x1080"),{1920,1080});
    TestTrue(TEXT("Overflow hint visible"),Visible(Page->TextBlock_ScrollHint));
    Page->ScrollBox_Leaderboard->SetScrollOffset(Page->ScrollBox_Leaderboard->GetScrollOffsetOfEnd());
    Page->ScrollBox_Leaderboard->OnUserScrolled.Broadcast(Page->ScrollBox_Leaderboard->GetScrollOffsetOfEnd());
    Render(TEXT("Leaderboard-Scrolled-1920x1080"),{1920,1080});
    TestFalse(TEXT("Hint hidden at end"),Visible(Page->TextBlock_ScrollHint));
    Apply();TestEqual(TEXT("Refresh resets scrolling"),Page->ScrollBox_Leaderboard->GetScrollOffset(),0.f);
    Page->SetStatusMessage(TEXT("Retrieving leaderboard..."),true);Render(TEXT("Leaderboard-Loading-1920x1080"),{1920,1080});
    TestEqual(TEXT("Loading clears stale data"),Page->ScrollBox_Leaderboard->GetChildrenCount(),0);
    TestFalse(TEXT("Loading is not empty success"),Visible(Page->TextBlock_LeaderboardEmpty));
    Page->SetStatusMessage(TEXT("Unable to retrieve the leaderboard. Please try again."),false);Render(TEXT("Leaderboard-Error-1920x1080"),{1920,1080});
    TestFalse(TEXT("Error is not empty success"),Visible(Page->TextBlock_LeaderboardEmpty));
    TArray<FDSLeaderboardItem> Empty;Page->PopulateLeaderboard(Empty);Render(TEXT("Leaderboard-Empty-1920x1080"),{1920,1080});
    TestTrue(TEXT("Successful empty result shown"),Visible(Page->TextBlock_LeaderboardEmpty));
    Data.SetNum(1);Data[0].matchWins=0;Apply();TestTrue(TEXT("Zero wins keep approved rank-one rule"),Card(0)->IsLeader());
    Auth.IdToken=TEXT("malformed");Local->InitializeToken(Auth,{});Apply();
    TestTrue(TEXT("Malformed token returns no ID"),Local->GetAccountId().IsEmpty());
    TestFalse(TEXT("No guessed YOU on malformed identity"),Visible(Card(0)->GetWidgetFromName(TEXT("Border_YouBadge"))));
    Local->ClearSession();TestTrue(TEXT("Sign out clears identity"),Local->GetAccountId().IsEmpty());
    FFileHelper::SaveStringToFile(Report,*(FPaths::ProjectSavedDir()/TEXT("LeaderboardUI-20261011/LayoutChecks.txt")));
    Menu->RemoveFromRoot();return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLeaderboardServiceVerification,"Leaderboard.Verification.ServiceResponses",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLeaderboardServiceVerification::RunTest(const FString& Parameters)
{
    TArray<FDSLeaderboardItem> Items;
    TestTrue(TEXT("Empty array is a valid empty response"),UGameStatsManager::ParseLeaderboardResponse(TEXT("{\"Leaderboard\":[]}"),Items));
    TestTrue(TEXT("Existing fields parse"),UGameStatsManager::ParseLeaderboardResponse(TEXT("{\"Leaderboard\":[{\"databaseid\":\"id\",\"username\":\"Name\",\"matchWins\":4}]}"),Items));
    TestEqual(TEXT("Win total retained"),Items[0].matchWins,4);
    for(const TCHAR* Invalid:{TEXT("invalid"),TEXT("{}"),TEXT("{\"errorMessage\":\"failed\"}"),TEXT("{\"Leaderboard\":[null]}"),TEXT("{\"Leaderboard\":[{\"databaseid\":\"id\",\"username\":\"Name\",\"matchWins\":-1}]}"),TEXT("{\"Leaderboard\":[{\"databaseid\":\"id\",\"username\":\"Name\",\"matchWins\":2.5}]}"),TEXT("{\"Leaderboard\":[{\"username\":\"Name\"}]}" )})
    {TestFalse(TEXT("Malformed result is an error, not empty success"),UGameStatsManager::ParseLeaderboardResponse(Invalid,Items));TestEqual(TEXT("No partial data after error"),Items.Num(),0);}
    auto* Manager=NewObject<UGameStatsManager>();
    AddExpectedError(TEXT("Failed to Retrieve Leaderboard."),EAutomationExpectedErrorFlags::Contains,1);
    Manager->LeaderboardRequest = FHttpModule::Get().CreateRequest();
    Manager->RetrieveLeaderboard_Response(Manager->LeaderboardRequest,nullptr,false);
    return true;
}

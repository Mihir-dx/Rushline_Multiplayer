#include "Misc/AutomationTest.h"
#include "HTTPFailureTestReceiver.h"
#include "GenericPlatform/HttpRequestImpl.h"
#include "Interfaces/IHttpResponse.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Components/Button.h"
#include "Components/ScrollBox.h"
#include "Components/Border.h"
#include "UI/Rooms/RushlineRoomWidgets.h"
#include "Components/TextBlock.h"
#include "Components/WidgetSwitcher.h"
#include "UI/Portal/Dashboard/DashboardOverlay.h"
#include "UI/Portal/Dashboard/GamePage.h"
#include "UI/Portal/Dashboard/LeaderboardPage.h"
#include "Data/API/APIData.h"
#include "UI/Career/ShooterCareerPage.h"
#include "UI/APITest/APITestManager.h"
#include "UI/GameSessions/GameSessionsManager.h"
#include "UI/GameStats/GameStatsManager.h"
#include "UI/Portal/PortalManager.h"
#include "UI/Portal/SignIn/SignUpPage.h"
#include "UI/Portal/SignIn/SignInOverlay.h"
#include "UI/Portal/SignIn/SignInPage.h"
#include "Components/EditableTextBox.h"
#include "UI/Portal/SignIn/ConfirmSignUpPage.h"
#include "UI/Portal/SignIn/AccountDropdown_Expanded.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Player/DSLocalPlayerSubsystem.h"
#include "UObject/StrongObjectPtr.h"
#include <limits>
#include "Misc/FileHelper.h"
#include "Misc/Base64.h"
#include "HAL/FileManager.h"

namespace
{
    class FTestResponse : public IHttpResponse
    {
    public:
        FTestResponse(int32 InCode, const FString& InBody) : Code(InCode), Body(InBody) {}
        int32 Code;
        FString Body;
        FString URL;
        TArray<uint8> Content;
        virtual int32 GetResponseCode() const override { return Code; }
        virtual FString GetContentAsString() const override { return Body; }
        virtual FString GetURL() const override { return URL; }
        virtual const FString& GetEffectiveURL() const override { return URL; }
        virtual EHttpRequestStatus::Type GetStatus() const override { return EHttpRequestStatus::Succeeded; }
        virtual EHttpFailureReason GetFailureReason() const override { return EHttpFailureReason::None; }
        virtual FString GetURLParameter(const FString&) const override { return {}; }
        virtual FString GetHeader(const FString&) const override { return {}; }
        virtual TArray<FString> GetAllHeaders() const override { return {}; }
        virtual FString GetContentType() const override { return TEXT("application/json"); }
        virtual uint64 GetContentLength() const override { return Content.Num(); }
        virtual const TArray<uint8>& GetContent() const override { return Content; }
    };

    // No socket or HTTP manager: controls synchronous, deferred, and absent completion.
    class FTestRequest : public FHttpRequestImpl
    {
    public:
        bool bStartSucceeds = false;
        bool bCompleteDuringStart = false;
        bool bCancelled = false;
        int32 StartCount = 0;
        FString URL;
        TArray<uint8> Content;
        EHttpRequestDelegateThreadPolicy Policy = EHttpRequestDelegateThreadPolicy::CompleteOnGameThread;
        virtual bool ProcessRequest() override
        {
            ++StartCount;
            if (bCompleteDuringStart) OnProcessRequestComplete().ExecuteIfBound(SharedThis(this), nullptr, false);
            return bStartSucceeds;
        }
        virtual FString GetURL() const override { return URL; }
        virtual const FString& GetEffectiveURL() const override { return URL; }
        virtual EHttpRequestStatus::Type GetStatus() const override { return EHttpRequestStatus::NotStarted; }
        virtual EHttpFailureReason GetFailureReason() const override { return EHttpFailureReason::None; }
        virtual FString GetURLParameter(const FString&) const override { return {}; }
        virtual FString GetHeader(const FString&) const override { return {}; }
        virtual TArray<FString> GetAllHeaders() const override { return {}; }
        virtual FString GetContentType() const override { return {}; }
        virtual uint64 GetContentLength() const override { return Content.Num(); }
        virtual const TArray<uint8>& GetContent() const override { return Content; }
        virtual FString GetVerb() const override { return TEXT("POST"); }
        virtual void SetVerb(const FString&) override {}
        virtual void SetURL(const FString& Value) override { URL = Value; }
        virtual FString GetOption(FName) const override { return {}; }
        virtual void SetOption(FName, const FString&) override {}
        virtual void SetContent(const TArray<uint8>&) override {}
        virtual void SetContent(TArray<uint8>&&) override {}
        virtual void SetContentAsString(const FString&) override {}
        virtual bool SetContentAsStreamedFile(const FString&) override { return false; }
        virtual bool SetContentFromStream(TSharedRef<FArchive, ESPMode::ThreadSafe>) override { return false; }
        virtual bool SetResponseBodyReceiveStream(TSharedRef<FArchive>) override { return false; }
        virtual void SetHeader(const FString&, const FString&) override {}
        virtual void AppendToHeader(const FString&, const FString&) override {}
        virtual void SetTimeout(float) override {}
        virtual void SetActivityTimeout(float) override {}
        virtual void ClearTimeout() override {}
        virtual void ResetTimeoutStatus() override {}
        virtual TOptional<float> GetTimeout() const override { return {}; }
        virtual void CancelRequest() override { bCancelled = true; }
        virtual const FHttpResponsePtr GetResponse() const override { return nullptr; }
        virtual void Tick(float) override {}
        virtual float GetElapsedTime() const override { return 0.f; }
        virtual void SetDelegateThreadPolicy(EHttpRequestDelegateThreadPolicy Value) override { Policy = Value; }
        virtual EHttpRequestDelegateThreadPolicy GetDelegateThreadPolicy() const override { return Policy; }
        virtual void ProcessRequestUntilComplete() override { ProcessRequest(); }
    };
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPeerResultQueueTest, "DedicatedServers.HTTP.PeerResultRetryAndPersistence",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPeerResultQueueTest::RunTest(const FString& Parameters)
{
    struct FFixture
    {
        UGameInstance* Instance = NewObject<UGameInstance>(GEngine);
        UWorld* World = nullptr;
        FFixture()
        {
            Instance->InitializeStandalone();
            World = Instance->GetWorld();
            auto* Viewport = NewObject<UGameViewportClient>(GEngine);
            Instance->GetWorldContext()->GameViewport = Viewport;
            Viewport->Init(*Instance->GetWorldContext(), Instance, false);
        }
        ~FFixture()
        {
            Instance->Shutdown();
            World->DestroyWorld(false);
            GEngine->DestroyWorldContext(World);
        }
    } Fixture;
    UGameInstance* Instance = Fixture.Instance;
    UWorld* World = Fixture.World;
    FString Error;
    ULocalPlayer* Player = Instance->CreateLocalPlayer(0, Error, false);
    auto* Local = Player->GetSubsystem<UDSLocalPlayerSubsystem>();
    auto* Controller = World->SpawnActor<APlayerController>();
    Controller->Player = Player;
    Player->PlayerController = Controller;
    World->AddController(Controller);
    const FString Account = FGuid::NewGuid().ToString();
    Local->AuthenticationResult.AccessToken = TEXT("fixture-token-never-cache");
    Local->AuthenticationResult.IdToken = TEXT("header.") + FBase64::Encode(
        TEXT("{\"sub\":\"") + Account + TEXT("\",\"cognito:username\":\"QueueTester\"}")) + TEXT(".signature");
    Local->Username = TEXT("QueueTester");
    auto* Manager = NewObject<UPeerStatsTestManager>(Local);
    Manager->SetAPIData(LoadObject<UAPIData>(nullptr, TEXT("/Game/DedicatedServers/Data/DA_GameStatsAPIData.DA_GameStatsAPIData")));
    TArray<TSharedPtr<FTestRequest>> Requests;
    Manager->RequestFactory = [&Requests]() -> FHttpRequestRef
    {
        auto Request = MakeShared<FTestRequest>();
        Request->bStartSucceeds = true;
        Requests.Add(Request);
        return Request;
    };
    FDSRecordMatchStatsInput Result;
    Result.matchId = FGuid::NewGuid().ToString(EGuidFormats::Digits).ToLower();
    Result.matchStats.matchWins = 1;
    Manager->QueuePeerResult(Result);
    Manager->QueuePeerResult(Result);
    if (!TestEqual(TEXT("Duplicate RPCs produce one pending write"), Requests.Num(), 1)) return false;
    const FString CachePath = Manager->PendingResultPath();
    FString Cached;
    TestTrue(TEXT("Finalized result is cached before sending"), FFileHelper::LoadFileToString(Cached, *CachePath));
    TestFalse(TEXT("Credentials stay out of the retry file"), Cached.Contains(TEXT("fixture-token-never-cache")));
    Requests[0]->OnProcessRequestComplete().ExecuteIfBound(Requests[0], MakeShared<FTestResponse>(200, TEXT("{\"ok\":true}")), true);
    if (!TestEqual(TEXT("Confirmed stats start a leaderboard projection"), Requests.Num(), 2)) return false;
    Player->PlayerController = nullptr;
    Requests[1]->OnProcessRequestComplete().ExecuteIfBound(Requests[1], nullptr, false);
    TestFalse(TEXT("Failed projection leaves the result pending"), Manager->PendingPeerResults.IsEmpty());
    Manager->StartPeerResult();
    TestTrue(TEXT("Projection retry stays on the leaderboard endpoint"), Requests.Last()->URL.Contains(TEXT("update-leaderboard")));
    Requests.Last()->OnProcessRequestComplete().ExecuteIfBound(Requests.Last(), MakeShared<FTestResponse>(200, TEXT("{\"ok\":true}")), true);
    TestTrue(TEXT("Complete save removes the cached pending result"), Manager->PendingPeerResults.IsEmpty());
    TestTrue(TEXT("Successful result reports its save"), Manager->GetPeerResultStatus(Result.matchId).Contains(TEXT("saved")));
    Player->PlayerController = Controller;
    Result.matchId = FGuid::NewGuid().ToString(EGuidFormats::Digits).ToLower();
    Manager->QueuePeerResult(Result);
    Manager->CancelPeerResults();
    TestTrue(TEXT("Session shutdown cancels its request"), Requests.Last()->bCancelled);
    Manager->CancelPeerResults();
    Manager->ResumePeerResults();
    if (!TestEqual(TEXT("Next sign-in restores the unfinished save"), Manager->PendingPeerResults.Num(), 1)) return false;
    TestEqual(TEXT("Restored save retains its round ID"), Manager->PendingPeerResults[0].matchId, Result.matchId);
    Manager->CancelPeerResults();
    IFileManager::Get().Delete(*CachePath);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHTTPFailureVerification, "DedicatedServers.HTTP.FailureRecovery",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHTTPFailureVerification::RunTest(const FString& Parameters)
{
    auto* Portal = NewObject<UPortalManager>();
    auto* Stats = NewObject<UGameStatsManager>();
    auto* Sessions = NewObject<UGameSessionsManager>();
    auto* API = NewObject<UAPITestManager>();
    auto* Observer = NewObject<UHTTPFailureTestReceiver>();
    Portal->SignUpStatusMessageDelegate.AddDynamic(Observer, &UHTTPFailureTestReceiver::Status);
    Portal->ConfirmStatusMessageDelegate.AddDynamic(Observer, &UHTTPFailureTestReceiver::Status);
    Portal->SignInStatusMessageDelegate.AddDynamic(Observer, &UHTTPFailureTestReceiver::Status);
    Portal->OnSignUpSucceeded.AddDynamic(Observer, &UHTTPFailureTestReceiver::Success);
    Portal->OnConfirmSucceeded.AddDynamic(Observer, &UHTTPFailureTestReceiver::Success);
    Stats->OnUpdateLeaderboardSucceeded.AddDynamic(Observer, &UHTTPFailureTestReceiver::Success);
    Stats->RetrieveMatchStatusMessage.AddDynamic(Observer, &UHTTPFailureTestReceiver::Status);
    Stats->RetrieveLeaderboardStatusMessage.AddDynamic(Observer, &UHTTPFailureTestReceiver::Status);
    Stats->OnRetrieveMatchStatsResponseReceived.AddDynamic(Observer, &UHTTPFailureTestReceiver::Stats);
    Stats->OnRetrieveLeaderboard.AddDynamic(Observer, &UHTTPFailureTestReceiver::Leaderboard);
    Sessions->BroadcastJoinGameSessionMessage.AddDynamic(Observer, &UHTTPFailureTestReceiver::Status);
    API->OnListFleetsResponseReceived.AddDynamic(Observer, &UHTTPFailureTestReceiver::Fleets);

    auto* SignUp = NewObject<USignUpPage>();
    SignUp->Button_SignUp = NewObject<UButton>(SignUp);
    SignUp->TextBlock_StatusMessage = NewObject<UTextBlock>(SignUp);
    auto* Confirm = NewObject<UConfirmSignUpPage>();
    Confirm->Button_Confirm = NewObject<UButton>(Confirm);
    Confirm->TextBlock_StatusMessage = NewObject<UTextBlock>(Confirm);
    Portal->SignUpStatusMessageDelegate.AddDynamic(SignUp, &USignUpPage::UpdateStatusMessage);
    Portal->ConfirmStatusMessageDelegate.AddDynamic(Confirm, &UConfirmSignUpPage::UpdateStatusMessage);

    auto Response = [](int32 Code, const TCHAR* Body) -> FHttpResponsePtr
    {
        return MakeShared<FTestResponse>(Code, Body);
    };
    struct FFailure { const TCHAR* Name; FHttpResponsePtr Response; bool bTransport; };
    const TArray<FFailure> Failures = {
        {TEXT("Connection failure, missing response"), nullptr, false},
        {TEXT("Missing response despite transport flag"), nullptr, true},
        {TEXT("Failed transport with a response"), Response(200, TEXT("{}")), false},
        {TEXT("HTTP 401"), Response(401, TEXT("{}")), true},
        {TEXT("HTTP 429"), Response(429, TEXT("{}")), true},
        {TEXT("HTTP 500 with HTML"), Response(500, TEXT("<html>error</html>")), true},
        {TEXT("Malformed JSON"), Response(200, TEXT("{")), true},
        {TEXT("Empty body"), Response(200, TEXT("")), true},
        {TEXT("JSON null"), Response(200, TEXT("null")), true},
        {TEXT("JSON array"), Response(200, TEXT("[]")), true},
        {TEXT("Service error with invalid field types"), Response(200, TEXT("{\"errorType\":{},\"errorMessage\":[]}")), true},
        {TEXT("AWS fault"), Response(200, TEXT("{\"$fault\":\"client\",\"name\":12}")), true}
    };
    // The existing leaderboard callback logs its transport failures at Error level.
    AddExpectedError(TEXT("Failed to Retrieve Leaderboard."), EAutomationExpectedErrorFlags::Contains, 6);
    for (const FFailure& Failure : Failures)
    {
        AddInfo(Failure.Name);
        const int32 Before = Observer->StatusCount;
        SignUp->Button_SignUp->SetIsEnabled(false);
        Confirm->Button_Confirm->SetIsEnabled(false);
        Portal->AccountRequests.Add(MakeShared<FTestRequest>());
        Portal->SignUp_Response(Portal->AccountRequests.Last(), Failure.Response, Failure.bTransport);
        Portal->AccountRequests.Add(MakeShared<FTestRequest>());
        Portal->Confirm_Response(Portal->AccountRequests.Last(), Failure.Response, Failure.bTransport);
        Portal->AccountRequests.Add(MakeShared<FTestRequest>());
        Portal->SignIn_Response(Portal->AccountRequests.Last(), Failure.Response, Failure.bTransport);
        TestTrue(TEXT("Sign Up can retry"), SignUp->Button_SignUp->GetIsEnabled());
        TestTrue(TEXT("Confirmation can retry"), Confirm->Button_Confirm->GetIsEnabled());
        Stats->RecordMatchStats_Response(nullptr, Failure.Response, Failure.bTransport);
        Stats->MatchStatsRequest = MakeShared<FTestRequest>();
        Stats->RetrieveMatchStats_Response(Stats->MatchStatsRequest, Failure.Response, Failure.bTransport);
        Stats->UpdateLeaderboard_Response(nullptr, Failure.Response, Failure.bTransport);
        Stats->LeaderboardRequest = MakeShared<FTestRequest>();
        Stats->RetrieveLeaderboard_Response(Stats->LeaderboardRequest, Failure.Response, Failure.bTransport);
        Sessions->SessionRequest = MakeShared<FTestRequest>();
        Sessions->FindOrCreateGameSession_Response(Sessions->SessionRequest, Failure.Response, Failure.bTransport);
        TestFalse(TEXT("Failed search releases request"), Sessions->SessionRequest.IsValid());
        Sessions->SessionRequest = MakeShared<FTestRequest>();
        Sessions->CreatePlayerSession_Response(Sessions->SessionRequest, Failure.Response, Failure.bTransport);
        TestFalse(TEXT("Failed player session releases request"), Sessions->SessionRequest.IsValid());
        Portal->SignOut_Response(nullptr, Failure.Response, Failure.bTransport);
        Portal->RefreshRequest = MakeShared<FTestRequest>();
        Portal->bRefreshInFlight = true;
        Portal->RefreshToken_Response(Portal->RefreshRequest, Failure.Response, Failure.bTransport);
        TestFalse(TEXT("Failed refresh releases request"), Portal->RefreshRequest.IsValid());
        TestFalse(TEXT("Failed refresh releases in-flight flag"), Portal->bRefreshInFlight);
        API->ListFleets_Response(nullptr, Failure.Response, Failure.bTransport);
        TestFalse(TEXT("Fleet callback reports failure"), Observer->bFleetSucceeded);
        TestEqual(TEXT("Every displayed operation ends in one error"), Observer->StatusCount - Before, 7);
        TestTrue(TEXT("Join requests restore retry controls"), Observer->bReset);
        TestEqual(TEXT("Existing error text retained"), Observer->Message, HTTPStatusMessages::SomethingWentWrong);
        TestEqual(TEXT("No success events on failure"), Observer->SuccessCount, 0);
        TestEqual(TEXT("No leaderboard data on failure"), Observer->LeaderboardCount, 0);
    }
    TestEqual(TEXT("One fleet failure per request"), Observer->FleetCount, Failures.Num());
    TestEqual(TEXT("Failed Career loads never broadcast a valid statistics record"), Observer->StatsCount, 0);

    Portal->AccountRequests.Add(MakeShared<FTestRequest>());
    Portal->Confirm_Response(Portal->AccountRequests.Last(), Response(400, TEXT("{\"$fault\":\"client\",\"name\":\"CodeMismatchException\"}")), true);
    TestEqual(TEXT("Specific verification error retained"), Observer->Message, FString(TEXT("Incorrect Verification Code")));
    Portal->AccountRequests.Add(MakeShared<FTestRequest>());
    Portal->SignUp_Response(Portal->AccountRequests.Last(), Response(200, TEXT("{}")), true);
    TestEqual(TEXT("Missing required signup data is not success"), Observer->SuccessCount, 0);
    Portal->AccountRequests.Add(MakeShared<FTestRequest>());
    Portal->SignUp_Response(Portal->AccountRequests.Last(), Response(200, TEXT("{\"UserSub\":\"test-user-id\",\"UserConfirmed\":false,\"CodeDeliveryDetails\":{\"Destination\":\"p***@example.com\"}}")), true);
    TestEqual(TEXT("Valid signup succeeds after failures"), Observer->SuccessCount, 1);
    TestEqual(TEXT("Signup data retained"), Portal->LastSignUpResponse.UserSub, FString(TEXT("test-user-id")));
    Portal->AccountRequests.Add(MakeShared<FTestRequest>());
    Portal->Confirm_Response(Portal->AccountRequests.Last(), Response(200, TEXT("{}")), true);
    Stats->UpdateLeaderboard_Response(nullptr, Response(200, TEXT("{}")), true);
    TestEqual(TEXT("Confirmation and update success still work"), Observer->SuccessCount, 3);
    API->ListFleets_Response(nullptr, Response(200, TEXT("{\"FleetIds\":[]}")), true);
    TestTrue(TEXT("Empty fleet list is valid"), Observer->bFleetSucceeded);
    Stats->MatchStatsRequest = MakeShared<FTestRequest>();
    Stats->RetrieveMatchStats_Response(Stats->MatchStatsRequest, Response(200, TEXT("{\"databaseid\":\"test-user-id\",\"username\":\"test\",\"hits\":5}")), true);
    TestTrue(TEXT("Successful stats clear loading text"), Observer->Message.IsEmpty());
    Stats->LeaderboardRequest = MakeShared<FTestRequest>();
    Stats->RetrieveLeaderboard_Response(Stats->LeaderboardRequest, Response(200, TEXT("{\"Leaderboard\":[]}")), true);
    TestEqual(TEXT("Empty leaderboard succeeds"), Observer->LeaderboardCount, 1);

    TSharedPtr<FJsonObject> Object;
    TestTrue(TEXT("Direct session body accepted"), Sessions->ReadJsonResponse(Response(200, TEXT("{\"Status\":\"ACTIVE\"}")), true, Object, true));
    TestTrue(TEXT("Wrapped session body accepted"), Sessions->ReadJsonResponse(Response(200, TEXT("{\"statusCode\":200,\"body\":\"{\\\"Status\\\":\\\"ACTIVE\\\"}\"}")), true, Object, true));
    TestFalse(TEXT("Invalid wrapped body rejected"), Sessions->ReadJsonResponse(Response(200, TEXT("{\"body\":\"{\"}")), true, Object, true));
    TestFalse(TEXT("Wrapped HTTP failure rejected"), Sessions->ReadJsonResponse(Response(200, TEXT("{\"statusCode\":500,\"body\":\"{}\"}")), true, Object, true));
    TestFalse(TEXT("Wrapped service failure rejected"), Sessions->ReadJsonResponse(Response(200, TEXT("{\"body\":\"{\\\"errorMessage\\\":\\\"failed\\\"}\"}")), true, Object, true));
    Sessions->SessionRequest = MakeShared<FTestRequest>();
    Sessions->CreatePlayerSession_Response(Sessions->SessionRequest, Response(200, TEXT("{\"IpAddress\":\"127.0.0.1\",\"Port\":0}")), true);
    TestTrue(TEXT("Incomplete travel data restores retry"), Observer->bReset);
    auto Cancelled = MakeShared<FTestRequest>();
    Sessions->SessionRequest = Cancelled;
    Sessions->CancelJoinGameSession();
    const int32 BeforeCancelled = Observer->StatusCount;
    Sessions->FindOrCreateGameSession_Response(Cancelled, nullptr, false);
    TestEqual(TEXT("Cancelled search ignores late completion"), Observer->StatusCount, BeforeCancelled);

    for (bool bSynchronousCompletion : {false, true})
    {
        auto Request = MakeShared<FTestRequest>();
        Request->bCompleteDuringStart = bSynchronousCompletion;
        int32 Count = 0;
        Request->OnProcessRequestComplete().BindLambda([&](FHttpRequestPtr, FHttpResponsePtr, bool bSucceeded)
        {
            ++Count;
            TestFalse(TEXT("Start failure reports failure"), bSucceeded);
        });
        UHTTPRequestManager::StartRequest(Request);
        TestEqual(TEXT("Start failure completes exactly once"), Count, 1);
        Request->OnProcessRequestComplete().ExecuteIfBound(Request, nullptr, false);
        TestEqual(TEXT("Late duplicate completion suppressed"), Count, 1);
        Request->OnProcessRequestComplete().Unbind();
    }
    auto Deferred = MakeShared<FTestRequest>();
    Deferred->bStartSucceeds = true;
    int32 DeferredCount = 0;
    Deferred->OnProcessRequestComplete().BindLambda([&](FHttpRequestPtr, FHttpResponsePtr, bool bSucceeded)
    {
        ++DeferredCount;
        TestTrue(TEXT("Normal asynchronous success retained"), bSucceeded);
    });
    UHTTPRequestManager::StartRequest(Deferred);
    TestEqual(TEXT("Started request waits for response"), DeferredCount, 0);
    Deferred->OnProcessRequestComplete().ExecuteIfBound(Deferred, Response(200, TEXT("{}")), true);
    TestEqual(TEXT("Normal completion delivered once"), DeferredCount, 1);
    Deferred->OnProcessRequestComplete().Unbind();
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAccountRequestLifecycleVerification, "DedicatedServers.HTTP.AccountWidgetLifecycle",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAccountRequestLifecycleVerification::RunTest(const FString& Parameters)
{
    struct FFixture
    {
        UGameInstance* Instance = NewObject<UGameInstance>(GEngine);
        UWorld* World = nullptr;
        FFixture()
        {
            Instance->InitializeStandalone();
            World = Instance->GetWorld();
            auto* Viewport = NewObject<UGameViewportClient>(GEngine);
            Instance->GetWorldContext()->GameViewport = Viewport;
            Viewport->Init(*Instance->GetWorldContext(), Instance, false);
        }
        ~FFixture()
        {
            Instance->Shutdown();
            World->DestroyWorld(false);
            GEngine->DestroyWorldContext(World);
        }
    } Fixture;
    FString Error;
    auto* Player = Fixture.Instance->CreateLocalPlayer(0, Error, false);
    auto* Controller = Fixture.World->SpawnActor<APlayerController>();
    if (!Player || !Controller) { AddError(TEXT("Missing player fixture")); return false; }
    Controller->Player = Player;
    Player->PlayerController = Controller;
    Fixture.World->AddController(Controller);
    Controller->ClientSetHUD_Implementation(ASignOutVerificationHUD::StaticClass());
    auto* HUD = Cast<ASignOutVerificationHUD>(Controller->GetHUD());
    auto* Local = Player->GetSubsystem<UDSLocalPlayerSubsystem>();
    auto* Class = LoadClass<USignInOverlay>(nullptr,
        TEXT("/Game/DedicatedServers/Portal/SignInPage/WBP_SignInOverlay.WBP_SignInOverlay_C"));
    auto* Data = LoadObject<UAPIData>(nullptr, TEXT("/Game/DedicatedServers/Data/DA_PortalAPIData.DA_PortalAPIData"));
    if (!HUD || !Local || !Class || !Data) { AddError(TEXT("Missing installed account fixture")); return false; }
    TStrongObjectPtr<USignInOverlay> Overlay(CreateWidget<USignInOverlay>(Controller, Class));
    auto* Manager = NewObject<UPortalLifecycleTestManager>(Overlay.Get());
    Manager->SetAPIData(Data);
    Overlay->PortalManager = Manager;
    TArray<TSharedRef<FTestRequest>> Requests;
    bool bStartSucceeds = true;
    bool bCompleteDuringStart = false;
    Manager->RequestFactory = [&]() -> FHttpRequestRef
    {
        auto Request = MakeShared<FTestRequest>();
        Request->bStartSucceeds = bStartSucceeds;
        Request->bCompleteDuringStart = bCompleteDuringStart;
        Requests.Add(Request);
        return Request;
    };
    auto Slate = Overlay->TakeWidget();
    TStrongObjectPtr<UHTTPFailureTestReceiver> Observer(NewObject<UHTTPFailureTestReceiver>());
    Manager->SignInStatusMessageDelegate.AddDynamic(Observer.Get(), &UHTTPFailureTestReceiver::Status);
    Manager->SignUpStatusMessageDelegate.AddDynamic(Observer.Get(), &UHTTPFailureTestReceiver::Status);
    Manager->ConfirmStatusMessageDelegate.AddDynamic(Observer.Get(), &UHTTPFailureTestReceiver::Status);
    Manager->OnSignUpSucceeded.AddDynamic(Observer.Get(), &UHTTPFailureTestReceiver::Success);
    Manager->OnConfirmSucceeded.AddDynamic(Observer.Get(), &UHTTPFailureTestReceiver::Success);
    const FString Bodies[] = {
        TEXT("{\"AuthenticationResult\":{\"AccessToken\":\"fixture-access\",\"IdToken\":\"fixture-id\",\"RefreshToken\":\"fixture-refresh\"},\"email\":\"fixture@example.com\"}"),
        TEXT("{\"UserSub\":\"fixture-id\",\"UserConfirmed\":false,\"CodeDeliveryDetails\":{\"Destination\":\"fixture@example.com\"}}"),
        TEXT("{}")
    };
    auto Start = [&](int32 Operation)
    {
        if (Operation == 0) Manager->SignIn(TEXT("fixture-user"), TEXT("fixture-password"));
        else if (Operation == 1) Manager->SignUp(TEXT("fixture-user"), TEXT("fixture-password"), TEXT("fixture@example.com"));
        else Manager->Confirm(TEXT("123456"));
    };
    auto Complete = [&](int32 Operation)
    {
        auto Request = Requests.Last();
        const auto Callback = Request->OnProcessRequestComplete();
        Callback.ExecuteIfBound(Request, MakeShared<FTestResponse>(200, Bodies[Operation]), true);
    };
    for (int32 Operation = 0; Operation < 3; ++Operation)
    {
        Start(Operation);
        Overlay->SignUpPage->Button_SignUp->SetIsEnabled(false);
        Overlay->ConfirmSignUpPage->TextBox_ConfirmationCode->SetText(FText::FromString(TEXT("123456")));
        Overlay->ConfirmSignUpPage->Button_Confirm->SetIsEnabled(false);
        auto Old = Requests.Last();
        const auto Late = Old->OnProcessRequestComplete();
        Overlay->NativeDestruct();
        TestTrue(TEXT("Removed overlay cancels account request"), Old->bCancelled);
        TestEqual(TEXT("Removed overlay releases tracked forms"), Manager->AccountRequests.Num(), 0);
        Overlay->NativeConstruct();
        TestTrue(TEXT("Reopened overlay retains manager"), Overlay->PortalManager == Manager);
        TestTrue(TEXT("Reopened signup restores retry control"), Overlay->SignUpPage->Button_SignUp->GetIsEnabled());
        TestTrue(TEXT("Reopened confirmation restores valid retained input"), Overlay->ConfirmSignUpPage->Button_Confirm->GetIsEnabled());
        Start(Operation);
        const int32 BeforeStatus = Observer->StatusCount;
        const int32 BeforeSuccess = Observer->SuccessCount;
        const uint64 BeforeGeneration = Local->GetAuthenticationGeneration();
        Late.ExecuteIfBound(Old, MakeShared<FTestResponse>(200, Bodies[Operation]), true);
        TestEqual(TEXT("Queued old callback cannot affect new form status"), Observer->StatusCount, BeforeStatus);
        TestEqual(TEXT("Queued old callback cannot publish success"), Observer->SuccessCount, BeforeSuccess);
        TestEqual(TEXT("Queued old login cannot initialize session"), Local->GetAuthenticationGeneration(), BeforeGeneration);
        TestEqual(TEXT("Queued old callback retains newer request"), Manager->AccountRequests.Num(), 1);
        Complete(Operation);
        TestEqual(TEXT("Current success releases tracked request"), Manager->AccountRequests.Num(), 0);
        if (Operation == 0)
        {
            TestEqual(TEXT("Current login invokes HUD once"), HUD->SignInCount, 1);
            TestEqual(TEXT("Current login initializes account"), Local->Username, FString(TEXT("fixture-user")));
        }
        else TestEqual(TEXT("Current signup or confirmation publishes once"), Observer->SuccessCount, BeforeSuccess + 1);
        Complete(Operation);
        if (Operation == 0) TestEqual(TEXT("Duplicate login completion ignored"), HUD->SignInCount, 1);
        else TestEqual(TEXT("Duplicate form completion ignored"), Observer->SuccessCount, BeforeSuccess + 1);
    }
    // Teardown must preserve the manager used for the signed-in session's refresh.
    auto Refresh = MakeShared<FTestRequest>();
    Manager->RefreshRequest = Refresh;
    Manager->bRefreshInFlight = true;
    Manager->RefreshAuthenticationGeneration = Local->GetAuthenticationGeneration();
    Start(1);
    Overlay->NativeDestruct();
    TestFalse(TEXT("Removing account UI does not cancel token refresh"), Refresh->bCancelled);
    TestTrue(TEXT("Refresh stays tracked independently"), Manager->RefreshRequest == Refresh && Manager->bRefreshInFlight);
    Manager->RefreshToken_Response(Refresh, MakeShared<FTestResponse>(200,
        TEXT("{\"AuthenticationResult\":{\"AccessToken\":\"renewed-fixture\",\"IdToken\":\"renewed-id\"}}")), true);
    TestEqual(TEXT("Token refresh still completes after overlay removal"), Local->GetAuthResult().AccessToken, FString(TEXT("renewed-fixture")));
    Overlay->NativeConstruct();
    for (int32 Operation = 0; Operation < 3; ++Operation)
    {
        for (bool bImmediate : {false, true})
        {
            bStartSucceeds = false;
            bCompleteDuringStart = bImmediate;
            const int32 Before = Observer->StatusCount;
            Start(Operation);
            TestEqual(TEXT("Immediate failure releases form request"), Manager->AccountRequests.Num(), 0);
            TestEqual(TEXT("Immediate failure reports one loading and one error"), Observer->StatusCount, Before + 2);
        }
        bStartSucceeds = true;
        bCompleteDuringStart = false;
        Start(Operation);
        Complete(Operation);
    }
    // Exercise the real submit binding once after all reconstruction cycles.
    Overlay->SignInPage->TextBox_UserName->SetText(FText::FromString(TEXT("fixture-user")));
    Overlay->SignInPage->TextBox_Password->SetText(FText::FromString(TEXT("fixture-password")));
    const int32 BeforeClick = Requests.Num();
    Overlay->SignInPage->Button_SignIn->OnClicked.Broadcast();
    TestEqual(TEXT("Reconstructed submit sends one request"), Requests.Num(), BeforeClick + 1);
    Overlay->NativeDestruct();
    Manager->RequestFactory = nullptr;
    Local->ClearSession();
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDashboardRequestVerification, "DedicatedServers.HTTP.DashboardRequestLifecycle",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDashboardRequestVerification::RunTest(const FString& Parameters)
{
    struct FFixture
    {
        UGameInstance* Instance = NewObject<UGameInstance>(GEngine);
        UWorld* World = nullptr;
        FFixture()
        {
            Instance->InitializeStandalone();
            World = Instance->GetWorld();
            auto* Viewport = NewObject<UGameViewportClient>(GEngine);
            Instance->GetWorldContext()->GameViewport = Viewport;
            Viewport->Init(*Instance->GetWorldContext(), Instance, false);
        }
        ~FFixture()
        {
            Instance->Shutdown();
            World->DestroyWorld(false);
            GEngine->DestroyWorldContext(World);
        }
    } Fixture;
    FString Error;
    auto* Player = Fixture.Instance->CreateLocalPlayer(0, Error, false);
    if (!TestNotNull(TEXT("Local player"), Player)) return false;
    auto* Controller = Fixture.World->SpawnActor<APlayerController>();
    if (!TestNotNull(TEXT("Local controller"), Controller)) return false;
    Controller->Player = Player;
    Player->PlayerController = Controller;
    Fixture.World->AddController(Controller);
    auto* Local = Player->GetSubsystem<UDSLocalPlayerSubsystem>();
    if (!TestNotNull(TEXT("Local account"), Local)) return false;
    FDSAuthenticationResult Auth;
    Auth.AccessToken = TEXT("fixture-access");
    Local->InitializeToken(Auth, TScriptInterface<IPortalManagement>());

    auto* MenuClass = LoadClass<UDashboardOverlay>(nullptr,
        TEXT("/Game/DedicatedServers/Portal/Design/WBP_MainMenu.WBP_MainMenu_C"));
    auto* Data = LoadObject<UAPIData>(nullptr, TEXT("/Game/DedicatedServers/Data/DA_GameStatsAPIData.DA_GameStatsAPIData"));
    if (!TestNotNull(TEXT("Installed dashboard"), MenuClass) || !TestNotNull(TEXT("Configured endpoint data"), Data)) return false;
    TStrongObjectPtr<UDashboardOverlay> Menu(CreateWidget<UDashboardOverlay>(Controller, MenuClass));
    if (!TestNotNull(TEXT("Dashboard instance"), Menu.Get())) return false;
    auto* Manager = NewObject<UGameStatsReadTestManager>(Menu.Get());
    Menu->GameStatsManager = Manager;
    Manager->SetAPIData(Data);
    TArray<TSharedRef<FTestRequest>> Requests;
    bool bStartSucceeds = true;
    bool bCompleteDuringStart = false;
    Manager->RequestFactory = [&]() -> FHttpRequestRef
    {
        auto Request = MakeShared<FTestRequest>();
        Request->bStartSucceeds = bStartSucceeds;
        Request->bCompleteDuringStart = bCompleteDuringStart;
        Requests.Add(Request);
        return Request;
    };
    auto SlateMenu = Menu->TakeWidget();
    auto* Label = Cast<UTextBlock>(Menu->GetWidgetFromName(TEXT("Text_Brand")));
    auto* Dot = Cast<UBorder>(Menu->GetWidgetFromName(TEXT("Border_BrandAccent")));
    auto* RoomMenu = Menu->GamePage->RoomMenu.Get();
    if (!TestNotNull(TEXT("Editable EOS label"), Label) || !TestNotNull(TEXT("Editable EOS dot"), Dot)
        || !TestNotNull(TEXT("Room menu"), RoomMenu)) return false;
    auto* Host = Cast<UButton>(RoomMenu->GetWidgetFromName(TEXT("Button_Host")));
    if (!TestNotNull(TEXT("Host button"), Host)) return false;
    auto CheckStatus = [&](const TCHAR* Expected, FLinearColor Color, bool bCanHost)
    {
        TestEqual(TEXT("EOS header label"), Label->GetText().ToString(), FString(Expected));
        TestTrue(TEXT("EOS dot color"), Dot->GetBrushColor().Equals(Color));
        TestEqual(TEXT("Host button follows EOS readiness"), Host->GetIsEnabled(), bCanHost);
    };
    CheckStatus(TEXT("OFFLINE"), Menu->OfflineColor, false);
    Local->SetEOSStatus(ERushlineEOSStatus::Connecting);
    CheckStatus(TEXT("CONNECTING"), Menu->ConnectingColor, false);
    Local->SetEOSStatus(ERushlineEOSStatus::Online);
    CheckStatus(TEXT("ONLINE"), Menu->OnlineColor, true);
    Local->SetEOSStatus(ERushlineEOSStatus::Offline);
    CheckStatus(TEXT("OFFLINE"), Menu->OfflineColor, false);

    TStrongObjectPtr<UHTTPFailureTestReceiver> CareerObserver(NewObject<UHTTPFailureTestReceiver>());
    TStrongObjectPtr<UHTTPFailureTestReceiver> LeaderboardObserver(NewObject<UHTTPFailureTestReceiver>());
    Manager->OnRetrieveMatchStatsResponseReceived.AddDynamic(CareerObserver.Get(), &UHTTPFailureTestReceiver::Stats);
    Manager->RetrieveMatchStatusMessage.AddDynamic(CareerObserver.Get(), &UHTTPFailureTestReceiver::Status);
    Manager->OnRetrieveLeaderboard.AddDynamic(LeaderboardObserver.Get(), &UHTTPFailureTestReceiver::Leaderboard);
    Manager->RetrieveLeaderboardStatusMessage.AddDynamic(LeaderboardObserver.Get(), &UHTTPFailureTestReceiver::Status);
    auto Complete = [](FHttpRequestPtr Request, const FString& Body)
    {
        // Copy the delegate to model a callback already queued before cancellation.
        const auto Callback = Request->OnProcessRequestComplete();
        Callback.ExecuteIfBound(Request, MakeShared<FTestResponse>(200, Body), true);
    };
    const FString CareerBody = TEXT("{\"databaseid\":\"fixture-id\",\"username\":\"Current\",\"hits\":17}");
    const FString LeaderboardBody = TEXT("{\"Leaderboard\":[{\"databaseid\":\"fixture-id\",\"username\":\"Current\",\"matchWins\":4}]}");
    for (int32 Index = 0; Index < 25; ++Index)
    {
        Menu->CareerButton->OnClicked.Broadcast();
        Menu->LeaderboardButton->OnClicked.Broadcast();
        Menu->GameButton->OnClicked.Broadcast();
    }
    TestEqual(TEXT("Rapid navigation starts one request per endpoint"), Requests.Num(), 2);
    if (Requests.Num() != 2) return false;
    TestEqual(TEXT("Career loading starts once"), CareerObserver->StatusCount, 1);
    TestEqual(TEXT("Leaderboard loading starts once"), LeaderboardObserver->StatusCount, 1);
    TestEqual(TEXT("Career request actually submitted once"), Requests[0]->StartCount, 1);
    TestEqual(TEXT("Leaderboard request actually submitted once"), Requests[1]->StartCount, 1);
    Complete(Requests[1], LeaderboardBody);
    Complete(Requests[0], CareerBody);
    TestEqual(TEXT("Independent results can arrive in reverse order"), LeaderboardObserver->LeaderboardCount, 1);
    TestEqual(TEXT("Career receives one valid result"), CareerObserver->StatsCount, 1);
    TestEqual(TEXT("Installed page displays current Career data"), Menu->CareerPage->TextBlock_Username->GetText().ToString(), FString(TEXT("Current")));
    TestEqual(TEXT("Installed leaderboard displays its row"), Menu->LeaderboardPage->ScrollBox_Leaderboard->GetChildrenCount(), 1);
    Complete(Requests[0], CareerBody);
    TestEqual(TEXT("Duplicate completion cannot redisplay data"), CareerObserver->StatsCount, 1);

    Menu->CareerButton->OnClicked.Broadcast();
    Menu->LeaderboardButton->OnClicked.Broadcast();
    TestEqual(TEXT("Completed pages refresh on reopen"), Requests.Num(), 4);
    auto OldCareer = Requests[2];
    auto OldLeaderboard = Requests[3];
    const auto LateCareer = OldCareer->OnProcessRequestComplete();
    const auto LateLeaderboard = OldLeaderboard->OnProcessRequestComplete();
    Menu->NativeDestruct();
    TestTrue(TEXT("Closing dashboard cancels both pending reads"), OldCareer->bCancelled && OldLeaderboard->bCancelled);
    TestFalse(TEXT("Closing dashboard removes page click binding"), Menu->CareerButton->OnClicked.IsBound());
    TestFalse(TEXT("Closing dashboard detaches Career data"), Manager->OnRetrieveMatchStatsResponseReceived.IsAlreadyBound(Menu->CareerPage.Get(), &UCareerPage::OnRetrieveMatchStats));
    TestFalse(TEXT("Closing dashboard detaches leaderboard status"), Manager->RetrieveLeaderboardStatusMessage.IsAlreadyBound(Menu->LeaderboardPage.Get(), &ULeaderboardPage::SetStatusMessage));
    Menu->NativeConstruct();
    TestTrue(TEXT("Reconstruction reuses its configured manager"), Menu->GameStatsManager == Manager);
    Menu->CareerButton->OnClicked.Broadcast();
    Menu->LeaderboardButton->OnClicked.Broadcast();
    auto CurrentCareer = Manager->MatchStatsRequest;
    auto CurrentLeaderboard = Manager->LeaderboardRequest;
    const int32 CareerStatus = CareerObserver->StatusCount;
    const int32 LeaderboardStatus = LeaderboardObserver->StatusCount;
    LateCareer.ExecuteIfBound(OldCareer, MakeShared<FTestResponse>(200, TEXT("{\"databaseid\":\"old\",\"username\":\"Old\"}")), true);
    LateLeaderboard.ExecuteIfBound(OldLeaderboard, nullptr, false);
    TestEqual(TEXT("Late result cannot overwrite Career"), CareerObserver->StatsCount, 1);
    TestEqual(TEXT("Late Career completion cannot end newer loading"), CareerObserver->StatusCount, CareerStatus);
    TestEqual(TEXT("Late leaderboard failure cannot end newer loading"), LeaderboardObserver->StatusCount, LeaderboardStatus);
    TestTrue(TEXT("Late callbacks leave new requests tracked"), Manager->MatchStatsRequest == CurrentCareer && Manager->LeaderboardRequest == CurrentLeaderboard);
    Complete(CurrentCareer, CareerBody);
    Complete(CurrentLeaderboard, LeaderboardBody);
    TestEqual(TEXT("New response after reconstruction is received once"), CareerObserver->StatsCount, 2);

    for (int32 Cycle = 0; Cycle < 3; ++Cycle)
    {
        Menu->NativeDestruct();
        Menu->NativeConstruct();
        const int32 Before = Requests.Num();
        Menu->CareerButton->OnClicked.Broadcast();
        Menu->CareerButton->OnClicked.Broadcast();
        TestEqual(TEXT("Recreated dashboard has one effective click handler"), Requests.Num(), Before + 1);
        Complete(Manager->MatchStatsRequest, CareerBody);
        Menu->GameButton->OnClicked.Broadcast();
    }

    // All terminal failures release the slot and allow a fresh request.
    AddExpectedError(TEXT("Failed to Retrieve Leaderboard."), EAutomationExpectedErrorFlags::Contains, 3);
    for (bool bCareer : {true, false})
    {
        auto* Observer = bCareer ? CareerObserver.Get() : LeaderboardObserver.Get();
        auto Start = [&]() { if (bCareer) Manager->RetrieveMatchStats(); else Manager->RetrieveLeaderboard(); };
        auto Pending = [&]() { return bCareer ? Manager->MatchStatsRequest : Manager->LeaderboardRequest; };
        for (bool bSynchronous : {false, true})
        {
            bStartSucceeds = false;
            bCompleteDuringStart = bSynchronous;
            const int32 Before = Observer->StatusCount;
            Start();
            TestFalse(TEXT("Submission failure releases pending read"), Pending().IsValid());
            TestEqual(TEXT("Submission failure produces loading then one terminal error"), Observer->StatusCount, Before + 2);
        }
        bStartSucceeds = true;
        bCompleteDuringStart = false;
        Start();
        auto Failed = Pending();
        Failed->OnProcessRequestComplete().ExecuteIfBound(Failed, nullptr, false);
        TestFalse(TEXT("Network failure releases pending read"), Pending().IsValid());
        Start();
        Complete(Pending(), TEXT("{}"));
        TestFalse(TEXT("Schema failure releases pending read"), Pending().IsValid());
        Start();
        Complete(Pending(), bCareer ? CareerBody : LeaderboardBody);
        TestTrue(TEXT("Retry after failure clears error"), Observer->Message.IsEmpty());
    }

    Manager->RetrieveMatchStats();
    auto BeforeSignOut = Manager->MatchStatsRequest;
    const int32 BeforeSignOutCount = CareerObserver->StatsCount;
    Local->ClearSession();
    Complete(BeforeSignOut, CareerBody);
    TestEqual(TEXT("Response after logout cannot publish old account data"), CareerObserver->StatsCount, BeforeSignOutCount);
    TestFalse(TEXT("Response after logout ends pending state"), Manager->MatchStatsRequest.IsValid());
    Local->InitializeToken(Auth, TScriptInterface<IPortalManagement>());
    Manager->RetrieveMatchStats();
    auto PreviousLogin = Manager->MatchStatsRequest;
    const auto PreviousLoginCallback = PreviousLogin->OnProcessRequestComplete();
    Local->InitializeToken(Auth, TScriptInterface<IPortalManagement>());
    Manager->RetrieveMatchStats();
    TestTrue(TEXT("New login replaces previous login's request"), PreviousLogin != Manager->MatchStatsRequest);
    PreviousLoginCallback.ExecuteIfBound(PreviousLogin, MakeShared<FTestResponse>(200, CareerBody), true);
    TestEqual(TEXT("Previous login's queued response ignored"), CareerObserver->StatsCount, BeforeSignOutCount);
    Local->UpdateTokens(TEXT("refreshed-fixture-access"), TEXT("fixture-id"));
    Complete(Manager->MatchStatsRequest, CareerBody);
    TestEqual(TEXT("Normal token refresh preserves in-flight read"), CareerObserver->StatsCount, BeforeSignOutCount + 1);

    // Starting a new read from a data listener must not have its loading state
    // cleared by the trailing status message of the completed request.
    CareerObserver->AfterStats = [&]() { Manager->RetrieveMatchStats(); };
    Manager->RetrieveMatchStats();
    Complete(Manager->MatchStatsRequest, CareerBody);
    CareerObserver->AfterStats = nullptr;
    TestTrue(TEXT("Reentrant Career refresh keeps loading status"), Manager->MatchStatsRequest.IsValid() && !CareerObserver->Message.IsEmpty());
    Complete(Manager->MatchStatsRequest, CareerBody);
    LeaderboardObserver->AfterLeaderboard = [&]() { Manager->RetrieveLeaderboard(); };
    Manager->RetrieveLeaderboard();
    Complete(Manager->LeaderboardRequest, LeaderboardBody);
    LeaderboardObserver->AfterLeaderboard = nullptr;
    TestTrue(TEXT("Reentrant leaderboard refresh keeps loading status"), Manager->LeaderboardRequest.IsValid() && !LeaderboardObserver->Message.IsEmpty());
    Complete(Manager->LeaderboardRequest, LeaderboardBody);

    CareerObserver->AfterStats = [&]() { Manager->SetAPIData(nullptr); Manager->RetrieveMatchStats(); };
    Manager->RetrieveMatchStats();
    Complete(Manager->MatchStatsRequest, CareerBody);
    CareerObserver->AfterStats = nullptr;
    TestTrue(TEXT("Completed response cannot clear a newer prerequisite error"), !CareerObserver->Message.IsEmpty() && CareerObserver->bReset);
    Manager->SetAPIData(Data);
    LeaderboardObserver->AfterLeaderboard = [&]() { Manager->SetAPIData(nullptr); Manager->RetrieveLeaderboard(); };
    Manager->RetrieveLeaderboard();
    Complete(Manager->LeaderboardRequest, LeaderboardBody);
    LeaderboardObserver->AfterLeaderboard = nullptr;
    TestTrue(TEXT("Completed leaderboard cannot clear newer prerequisite error"), !LeaderboardObserver->Message.IsEmpty());
    Manager->SetAPIData(Data);

    Manager->RetrieveMatchStats();
    Manager->RetrieveLeaderboard();
    auto DestroyedCareer = StaticCastSharedPtr<FTestRequest>(Manager->MatchStatsRequest);
    auto DestroyedLeaderboard = StaticCastSharedPtr<FTestRequest>(Manager->LeaderboardRequest);
    Menu->NativeDestruct();
    TestTrue(TEXT("Final removal releases both read slots"), !Manager->MatchStatsRequest && !Manager->LeaderboardRequest);
    TestTrue(TEXT("Final removal cancels transports"), DestroyedCareer->bCancelled && DestroyedLeaderboard->bCancelled);
    Manager->RequestFactory = nullptr;
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCareerResponseVerification, "DedicatedServers.HTTP.CareerResponseValidation",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCareerResponseVerification::RunTest(const FString& Parameters)
{
    const FString ValidBody = TEXT("{\"databaseid\":\"fixture-player\",\"username\":\"Career Player\",\"email\":\"player@example.com\","
        "\"hits\":64,\"misses\":74,\"highestStreak\":11,\"dethroneElims\":1,\"gotFirstBlood\":5,\"defeats\":21,"
        "\"scoredElims\":12,\"revengeElims\":2,\"matchLosses\":4,\"showstopperElims\":3,\"headShotElims\":6,\"matchWins\":7}");
    auto ReadObject = [](const FString& Body)
    {
        TSharedPtr<FJsonObject> Object;
        FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Body), Object);
        return Object;
    };
    auto SameStats = [](const FDSRetrieveMatchStatsResponse& A, const FDSRetrieveMatchStatsResponse& B)
    {
        return FDSRetrieveMatchStatsResponse::StaticStruct()->CompareScriptStruct(&A, &B, 0);
    };
    const auto ValidObject = ReadObject(ValidBody);
    if (!TestTrue(TEXT("Valid fixture JSON"), ValidObject.IsValid())) return false;
    FDSRetrieveMatchStatsResponse Full;
    if (!TestTrue(TEXT("Complete direct record accepted"), UGameStatsManager::ParseMatchStatsResponse(ValidObject.ToSharedRef(), Full))) return false;
    TestEqual(TEXT("Record identity preserved"), Full.databaseid, FString(TEXT("fixture-player")));
    TestEqual(TEXT("Username preserved without format restrictions"), Full.username, FString(TEXT("Career Player")));
    TestEqual(TEXT("Email preserved"), Full.email, FString(TEXT("player@example.com")));
    struct FCounterCase { const TCHAR* Name; int32 FDSRetrieveMatchStatsResponse::* Member; int32 Expected; };
    const FCounterCase Counters[] = {
        {TEXT("hits"), &FDSRetrieveMatchStatsResponse::hits, 64},
        {TEXT("misses"), &FDSRetrieveMatchStatsResponse::misses, 74},
        {TEXT("highestStreak"), &FDSRetrieveMatchStatsResponse::highestStreak, 11},
        {TEXT("dethroneElims"), &FDSRetrieveMatchStatsResponse::dethroneElims, 1},
        {TEXT("gotFirstBlood"), &FDSRetrieveMatchStatsResponse::gotFirstBlood, 5},
        {TEXT("defeats"), &FDSRetrieveMatchStatsResponse::defeats, 21},
        {TEXT("scoredElims"), &FDSRetrieveMatchStatsResponse::scoredElims, 12},
        {TEXT("revengeElims"), &FDSRetrieveMatchStatsResponse::revengeElims, 2},
        {TEXT("matchLosses"), &FDSRetrieveMatchStatsResponse::matchLosses, 4},
        {TEXT("showstopperElims"), &FDSRetrieveMatchStatsResponse::showstopperElims, 3},
        {TEXT("headShotElims"), &FDSRetrieveMatchStatsResponse::headShotElims, 6},
        {TEXT("matchWins"), &FDSRetrieveMatchStatsResponse::matchWins, 7}
    };
    const auto SparseObject = ReadObject(TEXT("{\"databaseid\":\"new-player\"}"));
    FDSRetrieveMatchStatsResponse Sparse = Full;
    TestTrue(TEXT("Identity-only stored record accepted"), UGameStatsManager::ParseMatchStatsResponse(SparseObject.ToSharedRef(), Sparse));
    FDSRetrieveMatchStatsResponse ExpectedSparse;
    ExpectedSparse.databaseid = TEXT("new-player");
    TestTrue(TEXT("Absent strings and counters use fresh defaults, not previous values"), SameStats(Sparse, ExpectedSparse));
    auto FutureObject = ReadObject(TEXT("{\"databaseid\":\"new-player\",\"username\":\"\",\"email\":\"\",\"futureStats\":{\"extra\":[1,2]}}"));
    TestTrue(TEXT("Optional empty strings and unknown future fields accepted"), UGameStatsManager::ParseMatchStatsResponse(FutureObject.ToSharedRef(), Sparse));
    TestTrue(TEXT("Future fields do not change known stats"), SameStats(Sparse, ExpectedSparse));

    TArray<FString> InvalidBodies = {
        TEXT("{}"), TEXT("{\"username\":\"Player\",\"hits\":5}"),
        TEXT("{\"databaseid\":\"\"}"), TEXT("{\"databaseid\":\"  \\t\"}"),
        TEXT("{\"statusCode\":200,\"body\":\"{\\\"databaseid\\\":\\\"player\\\"}\"}")
    };
    for (const TCHAR* Name : {TEXT("databaseid"), TEXT("username"), TEXT("email")})
    {
        for (const TCHAR* Value : {TEXT("5"), TEXT("true"), TEXT("false"), TEXT("null"), TEXT("[]"), TEXT("{}")})
        {
            const FString Prefix = FString(Name) == TEXT("databaseid") ? TEXT("{") : TEXT("{\"databaseid\":\"player\",");
            InvalidBodies.Add(Prefix + FString::Printf(TEXT("\"%s\":%s}"), Name, Value));
        }
    }
    for (const FCounterCase& Counter : Counters)
    {
        TestEqual(FString::Printf(TEXT("%s maps to its existing counter"), Counter.Name), Full.*(Counter.Member), Counter.Expected);
        for (double Value : {0., 1., static_cast<double>(MAX_int32)})
        {
            auto Object = ReadObject(ValidBody);
            Object->SetNumberField(Counter.Name, Value);
            FDSRetrieveMatchStatsResponse Parsed;
            TestTrue(FString::Printf(TEXT("%s accepts boundary %.0f"), Counter.Name, Value),
                UGameStatsManager::ParseMatchStatsResponse(Object.ToSharedRef(), Parsed));
            auto Expected = Full;
            Expected.*(Counter.Member) = static_cast<int32>(Value);
            TestTrue(TEXT("Boundary changes only the intended counter"), SameStats(Parsed, Expected));
        }
        for (const TCHAR* Value : {TEXT("-1"), TEXT("-0.5"), TEXT("0.5"), TEXT("2147483648"), TEXT("1e100"),
            TEXT("\"5\""), TEXT("\"\""), TEXT("true"), TEXT("false"), TEXT("null"), TEXT("[]"), TEXT("{}")})
        {
            InvalidBodies.Add(FString::Printf(TEXT("{\"databaseid\":\"player\",\"%s\":%s}"), Counter.Name, Value));
        }
        for (double Value : {std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity(),
            -std::numeric_limits<double>::infinity()})
        {
            auto Object = ReadObject(ValidBody);
            Object->SetNumberField(Counter.Name, Value);
            auto Output = Full;
            TestFalse(FString::Printf(TEXT("%s rejects nonfinite values"), Counter.Name),
                UGameStatsManager::ParseMatchStatsResponse(Object.ToSharedRef(), Output));
            TestTrue(TEXT("Nonfinite rejection leaves the whole output untouched"), SameStats(Output, Full));
        }
        auto MissingCounter = ReadObject(ValidBody);
        MissingCounter->RemoveField(Counter.Name);
        auto Output = Full;
        TestTrue(TEXT("Omitted counter accepted in an otherwise complete record"),
            UGameStatsManager::ParseMatchStatsResponse(MissingCounter.ToSharedRef(), Output));
        auto Expected = Full;
        Expected.*(Counter.Member) = 0;
        TestTrue(TEXT("Omission defaults only that counter to zero"), SameStats(Output, Expected));
    }
    // Invalid late fields must not leak earlier, successfully parsed values.
    InvalidBodies.Add(TEXT("{\"databaseid\":\"different-player\",\"username\":\"Other\",\"hits\":123,\"matchWins\":-1}"));
    for (const FString& Body : InvalidBodies)
    {
        auto Object = ReadObject(Body);
        if (!TestTrue(TEXT("Invalid-contract fixture is still a JSON object"), Object.IsValid())) return false;
        auto Output = Full;
        TestFalse(FString::Printf(TEXT("Reject invalid record: %s"), *Body),
            UGameStatsManager::ParseMatchStatsResponse(Object.ToSharedRef(), Output));
        TestTrue(TEXT("Rejected response leaves the whole output untouched"), SameStats(Output, Full));
    }

    struct FFixture
    {
        UGameInstance* Instance = NewObject<UGameInstance>(GEngine);
        UWorld* World = nullptr;
        FFixture()
        {
            Instance->InitializeStandalone();
            World = Instance->GetWorld();
            auto* Viewport = NewObject<UGameViewportClient>(GEngine);
            Instance->GetWorldContext()->GameViewport = Viewport;
            Viewport->Init(*Instance->GetWorldContext(), Instance, false);
        }
        ~FFixture()
        {
            Instance->Shutdown();
            World->DestroyWorld(false);
            GEngine->DestroyWorldContext(World);
        }
    } Fixture;
    auto* CareerClass = LoadClass<UShooterCareerPage>(nullptr,
        TEXT("/Game/DedicatedServers/Portal/Design/WBP_MenuCareerPage.WBP_MenuCareerPage_C"));
    if (!TestNotNull(TEXT("Installed Career class"), CareerClass)) return false;
    TStrongObjectPtr<UShooterCareerPage> Career(CreateWidget<UShooterCareerPage>(Fixture.Instance, CareerClass));
    if (!TestNotNull(TEXT("Installed Career page"), Career.Get())) return false;
    auto SlateCareer = Career->TakeWidget();
    TStrongObjectPtr<UGameStatsManager> Manager(NewObject<UGameStatsManager>(Career.Get()));
    TStrongObjectPtr<UHTTPFailureTestReceiver> Observer(NewObject<UHTTPFailureTestReceiver>());
    // Use the base-class bindings made by the real dashboard, including virtual dispatch.
    Manager->OnRetrieveMatchStatsResponseReceived.AddDynamic(Career.Get(), &UCareerPage::OnRetrieveMatchStats);
    Manager->RetrieveMatchStatusMessage.AddDynamic(Career.Get(), &UCareerPage::SetStatusMessage);
    Manager->OnRetrieveMatchStatsResponseReceived.AddDynamic(Observer.Get(), &UHTTPFailureTestReceiver::Stats);
    Manager->RetrieveMatchStatusMessage.AddDynamic(Observer.Get(), &UHTTPFailureTestReceiver::Status);
    auto Respond = [&](const FString& Body)
    {
        Manager->MatchStatsRequest = MakeShared<FTestRequest>();
        Manager->RetrieveMatchStats_Response(Manager->MatchStatsRequest, MakeShared<FTestResponse>(200, Body), true);
    };
    auto ExpectUnavailable = [&]()
    {
        TestTrue(TEXT("Error ends loading with reset status"), Observer->bReset && !Observer->Message.IsEmpty());
        TestEqual(TEXT("Error explains retry through Career navigation"), Observer->Message,
            FString(TEXT("Unable to load career statistics. Reopen Career to try again.")));
        TestEqual(TEXT("Page receives terminal error"), Career->TextBlock_StatusMessage->GetText().ToString(), Observer->Message);
        for (UTextBlock* Text : {Career->TextBlock_Wins.Get(), Career->TextBlock_Losses.Get(), Career->TextBlock_Hits.Get(),
            Career->TextBlock_Misses.Get(), Career->TextBlock_Defeats.Get(), Career->TextBlock_ScoredElims.Get()})
        {
            TestEqual(TEXT("Unavailable total uses a dash"), Text->GetText().ToString(), FString(TEXT("\u2014")));
        }
        TestTrue(TEXT("Stale username cleared"), Career->TextBlock_Username->GetText().IsEmpty());
        TestEqual(TEXT("Stale achievement rows cleared"), Career->ScrollBox_Achievements->GetChildrenCount(), 0);
        TestTrue(TEXT("Error does not claim no achievements"), Career->TextBlock_AchievementsEmpty->GetVisibility() == ESlateVisibility::Collapsed);
        TestTrue(TEXT("Error clears scroll hint"), Career->TextBlock_ScrollHint->GetVisibility() == ESlateVisibility::Collapsed);
    };
    Respond(ValidBody);
    TestTrue(TEXT("Success broadcasts the exact complete record"), SameStats(Observer->LastStats, Full));
    TestEqual(TEXT("Valid record populates achievements"), Career->ScrollBox_Achievements->GetChildrenCount(), 6);
    TestEqual(TEXT("Valid record populates combat total"), Career->TextBlock_Hits->GetText().ToString(), FString(TEXT("64")));
    TestTrue(TEXT("Success clears status"), Observer->Message.IsEmpty() && !Observer->bReset);
    for (const FString& Body : InvalidBodies)
    {
        Manager->RetrieveMatchStatusMessage.Broadcast(TEXT("Retrieving match stats..."), false);
        const int32 BeforeStatus = Observer->StatusCount;
        const int32 BeforeStats = Observer->StatsCount;
        Respond(Body);
        TestEqual(TEXT("Malformed record ends loading exactly once"), Observer->StatusCount, BeforeStatus + 1);
        TestEqual(TEXT("Malformed record emits no successful data"), Observer->StatsCount, BeforeStats);
        ExpectUnavailable();
    }
    // Returned AWS errors are HTTP 200 objects in this Lambda's catch path.
    for (const TCHAR* Marker : {TEXT("errorType"), TEXT("errorMessage"), TEXT("$fault"), TEXT("__type")})
    {
        const int32 Before = Observer->StatsCount;
        Respond(FString::Printf(TEXT("{\"databaseid\":\"player\",\"%s\":{}}"), Marker));
        TestEqual(TEXT("Service fault cannot be a successful record"), Observer->StatsCount, Before);
        ExpectUnavailable();
    }
    for (bool bSynchronousCompletion : {false, true})
    {
        auto Request = MakeShared<FTestRequest>();
        Request->bCompleteDuringStart = bSynchronousCompletion;
        Request->OnProcessRequestComplete().BindUObject(Manager.Get(), &UGameStatsManager::RetrieveMatchStats_Response);
        Manager->MatchStatsRequest = Request;
        const int32 Before = Observer->StatusCount;
        UHTTPRequestManager::StartRequest(Request);
        Request->OnProcessRequestComplete().ExecuteIfBound(Request, nullptr, false);
        TestEqual(TEXT("Immediate start failure reports once, including duplicate completion"), Observer->StatusCount, Before + 1);
        ExpectUnavailable();
    }
    Manager->APIData = NewObject<UAPIData>(Manager.Get());
    TestNull(TEXT("Initial fixture has no local player"), Manager->GetDSLocalPlayerSubsystem());
    int32 Before = Observer->StatusCount;
    Manager->RetrieveMatchStats();
    TestEqual(TEXT("Missing local player ends loading"), Observer->StatusCount, Before + 2);
    ExpectUnavailable();
    FString Error;
    auto* Player = Fixture.Instance->CreateLocalPlayer(0, Error, false);
    if (!TestNotNull(TEXT("Local player fixture"), Player)) return false;
    auto* Controller = Fixture.World->SpawnActor<APlayerController>();
    if (!TestNotNull(TEXT("Controller fixture"), Controller)) return false;
    Controller->Player = Player;
    Player->PlayerController = Controller;
    Fixture.World->AddController(Controller);
    auto* Local = Player->GetSubsystem<UDSLocalPlayerSubsystem>();
    if (!TestNotNull(TEXT("Account subsystem"), Local) ||
        !TestTrue(TEXT("Career manager resolves local player"), Manager->GetDSLocalPlayerSubsystem() == Local)) return false;
    Before = Observer->StatusCount;
    Manager->RetrieveMatchStats();
    TestEqual(TEXT("Missing access token ends loading before submission"), Observer->StatusCount, Before + 2);
    ExpectUnavailable();
    FDSAuthenticationResult Auth;
    Auth.AccessToken = TEXT("fixture-access");
    Local->InitializeToken(Auth, TScriptInterface<IPortalManagement>());
    Manager->APIData = nullptr;
    Before = Observer->StatusCount;
    Manager->RetrieveMatchStats();
    TestEqual(TEXT("Missing API data ends loading before submission"), Observer->StatusCount, Before + 2);
    ExpectUnavailable();

    const int32 BeforeRecovery = Observer->StatsCount;
    Respond(TEXT("{\"databaseid\":\"new-player\"}"));
    TestEqual(TEXT("Later valid sparse record recovers"), Observer->StatsCount, BeforeRecovery + 1);
    TestTrue(TEXT("Sparse success has the correct default record"), SameStats(Observer->LastStats, ExpectedSparse));
    TestTrue(TEXT("Recovery clears error status"), Career->TextBlock_StatusMessage->GetText().IsEmpty() && !Observer->bReset);
    TestEqual(TEXT("Real new-player zero is displayed"), Career->TextBlock_Hits->GetText().ToString(), FString(TEXT("0")));
    TestTrue(TEXT("Real empty achievements are displayed"), Career->TextBlock_AchievementsEmpty->GetVisibility() == ESlateVisibility::HitTestInvisible);
    Respond(ValidBody);
    TestEqual(TEXT("Later complete record restores all achievement rows"), Career->ScrollBox_Achievements->GetChildrenCount(), 6);
    TestTrue(TEXT("Complete recovery preserves all data"), SameStats(Observer->LastStats, Full));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSignOutRecoveryVerification, "DedicatedServers.HTTP.SignOutRecovery",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSignOutRecoveryVerification::RunTest(const FString& Parameters)
{
    struct FFixture
    {
        UGameInstance* Instance = NewObject<UGameInstance>(GEngine);
        UWorld* World = nullptr;
        FFixture()
        {
            Instance->InitializeStandalone();
            World = Instance->GetWorld();
            auto* Viewport = NewObject<UGameViewportClient>(GEngine);
            Instance->GetWorldContext()->GameViewport = Viewport;
            Viewport->Init(*Instance->GetWorldContext(), Instance, false);
        }
        ~FFixture()
        {
            Instance->Shutdown();
            World->DestroyWorld(false);
            GEngine->DestroyWorldContext(World);
        }
    } Fixture;
    FString Error;
    ULocalPlayer* Player = Fixture.Instance->CreateLocalPlayer(0, Error, false);
    if (!TestNotNull(TEXT("Local player fixture"), Player)) return false;
    auto* Local = Player->GetSubsystem<UDSLocalPlayerSubsystem>();
    auto* Controller = Fixture.World->SpawnActor<APlayerController>();
    if (!TestNotNull(TEXT("Account subsystem"), Local) || !TestNotNull(TEXT("Controller"), Controller)) return false;
    Controller->Player = Player;
    Player->PlayerController = Controller;
    // InitializeStandalone does not initialize actors for play. Widget player contexts
    // resolve controllers through the world's list, unlike the manager's direct lookup.
    Fixture.World->AddController(Controller);
    // This isolated world has no RPC dispatch; attach its HUD directly.
    Controller->ClientSetHUD_Implementation(ASignOutVerificationHUD::StaticClass());
    auto* HUD = Cast<ASignOutVerificationHUD>(Controller->GetHUD());
    if (!TestNotNull(TEXT("Logout HUD observer"), HUD)) return false;

    UClass* AccountClass = LoadClass<UAccountDropdown_Expanded>(nullptr,
        TEXT("/Game/DedicatedServers/Portal/Design/WBP_MenuAccountExpanded.WBP_MenuAccountExpanded_C"));
    if (!TestNotNull(TEXT("Installed account dropdown"), AccountClass)) return false;
    TStrongObjectPtr<UAccountDropdown_Expanded> Account(CreateWidget<UAccountDropdown_Expanded>(Controller, AccountClass));
    if (!TestNotNull(TEXT("Live account dropdown"), Account.Get())) return false;
    auto SlateAccount = Account->TakeWidget();
    UPortalManager* Manager = Account->PortalManager;
    if (!TestNotNull(TEXT("Configured logout manager"), Manager)) return false;
    TestTrue(TEXT("Manager resolves the owning account"), Manager->GetDSLocalPlayerSubsystem() == Local);
    if (!TestTrue(TEXT("Widget resolves the owning account"), Account->GetLocalPlayerSubsystem() == Local)) return false;
    auto* Observer = NewObject<UHTTPFailureTestReceiver>(Account.Get());
    Manager->SignOutStatusMessageDelegate.AddDynamic(Observer, &UHTTPFailureTestReceiver::Status);
    const FText OriginalLabel = Account->TextBlock_ButtonSignOut->GetText();
    const FSlateBrush OriginalBrush = Account->Button_SignOut->GetStyle().Normal;
    auto SeedAccount = [&]()
    {
        FDSAuthenticationResult Auth;
        Auth.AccessToken = TEXT("fixture-access");
        Auth.IdToken = TEXT("fixture-identity");
        Auth.RefreshToken = TEXT("fixture-refresh");
        Local->InitializeToken(Auth, Manager);
        Local->Username = TEXT("fixture-user");
        Local->Email = TEXT("fixture@example.com");
        Local->Password = TEXT("fixture-password");
    };
    SeedAccount();
    const uint64 Generation = Local->GetAuthenticationGeneration();
    auto ExpectAccountRetained = [&]()
    {
        TestEqual(TEXT("Access token retained after failure"), Local->GetAuthResult().AccessToken, FString(TEXT("fixture-access")));
        TestEqual(TEXT("Identity token retained after failure"), Local->GetAuthResult().IdToken, FString(TEXT("fixture-identity")));
        TestEqual(TEXT("Refresh token retained after failure"), Local->GetAuthResult().RefreshToken, FString(TEXT("fixture-refresh")));
        TestEqual(TEXT("Username retained after failure"), Local->Username, FString(TEXT("fixture-user")));
        TestEqual(TEXT("Email retained after failure"), Local->Email, FString(TEXT("fixture@example.com")));
        TestEqual(TEXT("Password retained after failure"), Local->Password, FString(TEXT("fixture-password")));
        TestEqual(TEXT("Failure does not change account generation"), Local->GetAuthenticationGeneration(), Generation);
        TestEqual(TEXT("Failure does not transition the HUD"), HUD->SignOutCount, 0);
    };
    auto Response = [](int32 Code, const TCHAR* Body) -> FHttpResponsePtr { return MakeShared<FTestResponse>(Code, Body); };
    const TArray<FHttpResponsePtr> Failures = {
        nullptr, Response(401, TEXT("{}")), Response(429, TEXT("{}")),
        Response(500, TEXT("<html>error</html>")), Response(200, TEXT("{")),
        Response(200, TEXT("")), Response(200, TEXT("null")), Response(200, TEXT("[]")),
        Response(200, TEXT("{\"$fault\":\"client\"}"))
    };
    for (const auto& Failure : Failures)
    {
        Manager->bSignOutInFlight = true;
        Manager->SignOutStatusMessageDelegate.Broadcast(TEXT("Signing out..."), false);
        const int32 Before = Observer->StatusCount;
        TestFalse(TEXT("Pending logout disables button"), Account->Button_SignOut->GetIsEnabled());
        Manager->SignOut_Response(nullptr, Failure, Failure.IsValid());
        TestEqual(TEXT("One failure notification"), Observer->StatusCount, Before + 1);
        TestFalse(TEXT("Failure clears pending state"), Manager->IsSignOutInFlight());
        TestTrue(TEXT("Failure restores retry button"), Account->Button_SignOut->GetIsEnabled());
        TestEqual(TEXT("Failure tooltip explains recovery"), Account->Button_SignOut->GetToolTipText().ToString(),
            FString(TEXT("Unable to sign out. Please try again.")));
        ExpectAccountRetained();
    }
    for (bool bSynchronousCompletion : {false, true})
    {
        auto Request = MakeShared<FTestRequest>();
        Request->bCompleteDuringStart = bSynchronousCompletion;
        Request->OnProcessRequestComplete().BindUObject(Manager, &UPortalManager::SignOut_Response);
        Manager->bSignOutInFlight = true;
        Manager->SignOutStatusMessageDelegate.Broadcast(TEXT("Signing out..."), false);
        const int32 Before = Observer->StatusCount;
        UHTTPRequestManager::StartRequest(Request);
        TestTrue(TEXT("Immediate submission failure restores retry"), Account->Button_SignOut->GetIsEnabled());
        TestEqual(TEXT("Immediate failure notifies only once"), Observer->StatusCount, Before + 1);
        ExpectAccountRetained();
    }

    // Exercise actual clicks with a missing configuration: no request can reach the network.
    auto* ConfiguredAPI = Manager->APIData.Get();
    Manager->APIData = nullptr;
    const int32 BeforeClicks = Observer->StatusCount;
    Account->Button_SignOut->OnClicked.Broadcast();
    TestTrue(TEXT("Missing configuration restores clicked button"), Account->Button_SignOut->GetIsEnabled());
    Account->Button_SignOut->OnClicked.Broadcast();
    TestEqual(TEXT("A second click can retry"), Observer->StatusCount, BeforeClicks + 2);
    Manager->APIData = ConfiguredAPI;
    ExpectAccountRetained();
    Manager->SignOut(TEXT(""));
    TestTrue(TEXT("Missing access token is recoverable"), Account->Button_SignOut->GetIsEnabled());
    TestFalse(TEXT("Missing token does not leave a pending request"), Manager->IsSignOutInFlight());
    ExpectAccountRetained();

    Manager->bSignOutInFlight = true;
    Manager->SignOutStatusMessageDelegate.Broadcast(TEXT("Signing out..."), false);
    const int32 BeforeDuplicate = Observer->StatusCount;
    Account->Button_SignOut->OnClicked.Broadcast();
    Manager->SignOut(TEXT("fixture-access"));
    TestEqual(TEXT("Duplicate clicks cannot start another logout"), Observer->StatusCount, BeforeDuplicate);
    Account->NativeDestruct();
    TestFalse(TEXT("Removed widget unbinds recovery notification"),
        Manager->SignOutStatusMessageDelegate.IsAlreadyBound(Account.Get(), &UAccountDropdown_Expanded::SetSignOutStatusMessage));
    Account->NativeConstruct();
    TestTrue(TEXT("Reopened widget keeps existing manager"), Account->PortalManager == Manager);
    TestFalse(TEXT("Reopened widget respects pending logout"), Account->Button_SignOut->GetIsEnabled());
    TestTrue(TEXT("Reopened widget rebinds recovery notification"),
        Manager->SignOutStatusMessageDelegate.IsAlreadyBound(Account.Get(), &UAccountDropdown_Expanded::SetSignOutStatusMessage));
    Manager->SignOut_Response(nullptr, nullptr, false);
    TestTrue(TEXT("Reopened widget recovers on failure"), Account->Button_SignOut->GetIsEnabled());
    ExpectAccountRetained();

    Account->PortalManager = nullptr;
    Account->Button_SignOut->OnClicked.Broadcast();
    TestTrue(TEXT("Missing manager does not strand button"), Account->Button_SignOut->GetIsEnabled());
    Account->PortalManager = Manager;
    auto* MissingPlayer = NewObject<UAccountDropdown_Expanded>();
    MissingPlayer->Button_SignOut = NewObject<UButton>(MissingPlayer);
    MissingPlayer->PortalManager = Manager;
    MissingPlayer->SignOutButton_OnClicked();
    TestTrue(TEXT("Missing owning player does not strand button"), MissingPlayer->Button_SignOut->GetIsEnabled());
    TestTrue(TEXT("Button label unchanged"), Account->TextBlock_ButtonSignOut->GetText().EqualTo(OriginalLabel));
    TestTrue(TEXT("Button styling unchanged"), Account->Button_SignOut->GetStyle().Normal == OriginalBrush);

    auto Success = MakeShared<FTestRequest>();
    Success->bStartSucceeds = true;
    Success->OnProcessRequestComplete().BindUObject(Manager, &UPortalManager::SignOut_Response);
    Manager->bSignOutInFlight = true;
    Manager->SignOutStatusMessageDelegate.Broadcast(TEXT("Signing out..."), false);
    const int32 BeforeSuccess = Observer->StatusCount;
    UHTTPRequestManager::StartRequest(Success);
    Success->OnProcessRequestComplete().ExecuteIfBound(Success, Response(200, TEXT("{}")), true);
    Success->OnProcessRequestComplete().ExecuteIfBound(Success, Response(200, TEXT("{}")), true);
    TestFalse(TEXT("Successful logout clears pending state"), Manager->IsSignOutInFlight());
    TestTrue(TEXT("Successful logout clears all credentials"), Local->GetAuthResult().AccessToken.IsEmpty() &&
        Local->GetAuthResult().IdToken.IsEmpty() && Local->GetAuthResult().RefreshToken.IsEmpty() &&
        Local->Username.IsEmpty() && Local->Email.IsEmpty() && Local->Password.IsEmpty());
    TestEqual(TEXT("Successful logout clears the session exactly once"), Local->GetAuthenticationGeneration(), Generation + 1);
    TestEqual(TEXT("Successful logout triggers the existing HUD transition exactly once"), HUD->SignOutCount, 1);
    TestEqual(TEXT("Success emits no failure notification"), Observer->StatusCount, BeforeSuccess);
    TestFalse(TEXT("No accidental retry during the successful HUD transition"), Account->Button_SignOut->GetIsEnabled());
    Account->NativeDestruct();
    return true;
}

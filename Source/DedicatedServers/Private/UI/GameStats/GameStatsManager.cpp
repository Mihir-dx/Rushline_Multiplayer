#include "UI/GameStats/GameStatsManager.h"
#include "HttpModule.h"
#include "JsonObjectConverter.h"
#include "Data/API/APIData.h"
#include "DedicatedServers/DedicatedServers.h"
#include "Interfaces/IHttpRequest.h"
#include "Interfaces/IHttpResponse.h"
#include "Player/DSLocalPlayerSubsystem.h"
#include "UI/HTTP/HTTPRequestTypes.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/CommandLine.h"

FHttpRequestRef UGameStatsManager::CreateReadRequest()
{
	return FHttpModule::Get().CreateRequest();
}

FHttpRequestRef UGameStatsManager::CreateResultRequest()
{
    return FHttpModule::Get().CreateRequest();
}

void UGameStatsManager::CancelReadRequest(FHttpRequestPtr& Request)
{
	FHttpRequestPtr Cancelled = MoveTemp(Request);
	Request.Reset();
	if (!Cancelled.IsValid()) return;
	Cancelled->OnProcessRequestComplete().Unbind();
	Cancelled->CancelRequest();
}

void UGameStatsManager::CancelReadRequests()
{
	++MatchStatsRevision;
	++LeaderboardRevision;
	CancelReadRequest(MatchStatsRequest);
	CancelReadRequest(LeaderboardRequest);
}

void UGameStatsManager::BeginDestroy()
{
    CancelPeerResults();
	CancelReadRequests();
	Super::BeginDestroy();
}

FString UGameStatsManager::PendingResultPath() const
{
    FGuid Account;
    if (!FGuid::Parse(PeerAccountId, Account) || !Account.IsValid()) return {};
    return FPaths::ProjectSavedDir() / TEXT("MatchResults") /
        (Account.ToString(EGuidFormats::Digits) + TEXT(".json"));
}

void UGameStatsManager::PersistPeerResults() const
{
    const FString Path = PendingResultPath();
    if (Path.IsEmpty()) return;
    TArray<TSharedPtr<FJsonValue>> Values;
    for (const auto& Pending : PendingPeerResults)
    {
        TSharedRef<FJsonObject> Object = MakeShared<FJsonObject>();
        FJsonObjectConverter::UStructToJsonObject(FDSRecordMatchStatsInput::StaticStruct(), &Pending, Object);
        Object->RemoveField(TEXT("accessToken"));
        Values.Add(MakeShared<FJsonValueObject>(Object));
    }
    TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
    Root->SetArrayField(TEXT("results"), Values);
    FString Json;
    FJsonSerializer::Serialize(Root, TJsonWriterFactory<>::Create(&Json));
    IFileManager::Get().MakeDirectory(*FPaths::GetPath(Path), true);
    if (FFileHelper::SaveStringToFile(Json, *(Path + TEXT(".tmp"))))
        IFileManager::Get().Move(*Path, *(Path + TEXT(".tmp")), true, true);
}

void UGameStatsManager::ResumePeerResults()
{
    auto* Local = Cast<UDSLocalPlayerSubsystem>(GetOuter());
    if (!Local || Local->GetAuthResult().AccessToken.IsEmpty()) return;
    PeerAccountId = Local->GetAccountId();
    PeerAuthenticationGeneration = Local->GetAuthenticationGeneration();
    FString Json;
    TSharedPtr<FJsonObject> Root;
    const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
    const FString Path = PendingResultPath();
    if (!Path.IsEmpty() && FFileHelper::LoadFileToString(Json, *Path) &&
        FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root) && Root &&
        Root->TryGetArrayField(TEXT("results"), Values))
    {
        for (const auto& Value : *Values)
        {
            FDSRecordMatchStatsInput Result;
            FGuid Match;
            if (Value->Type == EJson::Object && FJsonObjectConverter::JsonObjectToUStruct(Value->AsObject().ToSharedRef(), &Result) &&
                FGuid::Parse(Result.matchId, Match) && Match.IsValid())
            {
                Result.accessToken.Reset();
                PendingPeerResults.Add(Result);
            }
        }
    }
    StartPeerResult();
}

void UGameStatsManager::QueuePeerResult(const FDSRecordMatchStatsInput& Result)
{
    FGuid Match;
    auto* Local = Cast<UDSLocalPlayerSubsystem>(GetOuter());
    if (!Local || !FGuid::Parse(Result.matchId, Match) || !Match.IsValid()) return;
    if (LastPeerMatchId == Result.matchId || PendingPeerResults.ContainsByPredicate(
        [&Result](const FDSRecordMatchStatsInput& Pending) { return Pending.matchId == Result.matchId; })) return;
    PeerAccountId = Local->GetAccountId();
    PeerAuthenticationGeneration = Local->GetAuthenticationGeneration();
    FDSRecordMatchStatsInput Copy = Result;
    Copy.username = Local->GetAccountUsername();
    Copy.accessToken.Reset();
    PendingPeerResults.Add(Copy);
    PersistPeerResults();
    StartPeerResult();
}

void UGameStatsManager::StartPeerResult()
{
    if (PeerResultRequest || PendingPeerResults.IsEmpty()) return;
    auto* Local = Cast<UDSLocalPlayerSubsystem>(GetOuter());
    if (!Local || Local->GetAuthenticationGeneration() != PeerAuthenticationGeneration || !APIData) return;
    FTSTicker::GetCoreTicker().RemoveTicker(PeerRetryTicker);
    PeerSaveAttempts = FMath::Min(PeerSaveAttempts + 1, 4);
    FDSRecordMatchStatsInput Input = PendingPeerResults[0];
    Input.accessToken = Local->GetAuthResult().AccessToken;
    Input.username = Local->GetAccountUsername();
    FString Body;
    if (bUpdatingPeerLeaderboard)
        Body = SerializeJsonContent({{TEXT("accessToken"), Input.accessToken}, {TEXT("username"), Input.username}});
    else
        FJsonObjectConverter::UStructToJsonObjectString(Input, Body);
    PeerResultRequest = CreateResultRequest();
    PeerResultRequest->SetURL(APIData->GetAPIEndpoint(bUpdatingPeerLeaderboard ?
        DedicatedServersTags::GameStatsAPI::UpdateLeaderboard : DedicatedServersTags::GameStatsAPI::RecordMatchStats));
    PeerResultRequest->SetVerb(TEXT("POST"));
    PeerResultRequest->SetHeader(TEXT("Content-Type"), TEXT("application/json"));
    PeerResultRequest->SetContentAsString(Body);
    PeerResultRequest->OnProcessRequestComplete().BindUObject(this, &ThisClass::PeerResultComplete);
    PeerResultStatus = bUpdatingPeerLeaderboard ? TEXT("Stats saved. Updating leaderboard...") : TEXT("Saving career stats...");
    StartRequest(PeerResultRequest);
}

void UGameStatsManager::PeerResultComplete(FHttpRequestPtr Request, FHttpResponsePtr Response, bool bSucceeded)
{
    if (Request != PeerResultRequest || PendingPeerResults.IsEmpty()) return;
    PeerResultRequest.Reset();
    auto* Local = Cast<UDSLocalPlayerSubsystem>(GetOuter());
    if (!Local || Local->GetAuthenticationGeneration() != PeerAuthenticationGeneration) return;
    TSharedPtr<FJsonObject> Object;
    bool bSaved = false;
    if (ReadJsonResponse(Response, bSucceeded, Object) && Object->TryGetBoolField(TEXT("ok"), bSaved) && bSaved)
    {
#if !UE_BUILD_SHIPPING
        if (!bUpdatingPeerLeaderboard && FParse::Param(FCommandLine::Get(), TEXT("RushlineVerifyResultRetry")))
        {
            if (PeerVerificationStep == 0)
            {
                PeerVerificationStep = 1;
                StartPeerResult();
                return;
            }
            if (PeerVerificationStep == 1)
            {
                bool bDuplicate = false;
                if (!Object->TryGetBoolField(TEXT("duplicate"), bDuplicate) || !bDuplicate)
                {
                    PeerResultStatus = TEXT("Result retry verification failed. Please check the game log.");
                    UE_LOG(LogDedicatedServers, Error, TEXT("Peer result retry did not return duplicate=true."));
                    return;
                }
                PeerVerificationStep = 2;
                UE_LOG(LogDedicatedServers, Display, TEXT("Peer result retry verified. MatchId=%s Duplicate=true"), *PendingPeerResults[0].matchId);
            }
        }
#endif
        if (!bUpdatingPeerLeaderboard)
        {
            bUpdatingPeerLeaderboard = true;
            PeerSaveAttempts = 0;
            StartPeerResult();
            return;
        }
        LastPeerMatchId = PendingPeerResults[0].matchId;
        PendingPeerResults.RemoveAt(0);
        PersistPeerResults();
        bUpdatingPeerLeaderboard = false;
        PeerSaveAttempts = 0;
#if !UE_BUILD_SHIPPING
        PeerVerificationStep = 0;
#endif
        PeerResultStatus = TEXT("Career stats and leaderboard saved.");
        UE_LOG(LogDedicatedServers, Display, TEXT("Peer match result saved. MatchId=%s"), *LastPeerMatchId);
        StartPeerResult();
        return;
    }
    FString Code;
    if (Object) Object->TryGetStringField(TEXT("code"), Code);
    PeerResultStatus = TEXT("Save delayed. Your result is queued for retry.");
    if (Code == TEXT("INVALID_RESULT") || Code == TEXT("ACCOUNT_MISMATCH") || Code == TEXT("RESULT_CONFLICT"))
    {
        PeerResultStatus = TEXT("Career result was rejected. Please check the game log.");
        UE_LOG(LogDedicatedServers, Warning, TEXT("Peer result rejected. MatchId=%s Code=%s"), *PendingPeerResults[0].matchId, *Code);
        return;
    }
    if (Code == TEXT("UNAUTHORIZED")) Local->RequestTokenRefresh();
    PeerRetryTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(this, [this](float)
    {
        StartPeerResult();
        return false;
    }), PeerSaveAttempts < 3 ? 2.f : 30.f);
}

FString UGameStatsManager::GetPeerResultStatus(const FString& MatchId) const
{
    if (MatchId.IsEmpty() || MatchId == LastPeerMatchId ||
        (!PendingPeerResults.IsEmpty() && PendingPeerResults[0].matchId == MatchId)) return PeerResultStatus;
    if (PendingPeerResults.ContainsByPredicate([&MatchId](const FDSRecordMatchStatsInput& Result) { return Result.matchId == MatchId; }))
        return TEXT("Career result queued for save.");
    return {};
}

void UGameStatsManager::CancelPeerResults()
{
    PersistPeerResults();
    FTSTicker::GetCoreTicker().RemoveTicker(PeerRetryTicker);
    CancelReadRequest(PeerResultRequest);
    PendingPeerResults.Reset();
    PeerResultStatus.Reset();
    PeerAccountId.Reset();
    LastPeerMatchId.Reset();
    bUpdatingPeerLeaderboard = false;
    PeerSaveAttempts = 0;
#if !UE_BUILD_SHIPPING
    PeerVerificationStep = 0;
#endif
}

void UGameStatsManager::RecordMatchStats(const FDSRecordMatchStatsInput& RecordMatchStatsInput)
{
	FString JsonString;
	FJsonObjectConverter::UStructToJsonObjectString(FDSRecordMatchStatsInput::StaticStruct(), &RecordMatchStatsInput, JsonString);
	TSharedRef<IHttpRequest> Request = FHttpModule::Get().CreateRequest();
	const FString ApiUrl = APIData->GetAPIEndpoint(DedicatedServersTags::GameStatsAPI::RecordMatchStats);
	Request->OnProcessRequestComplete().BindUObject(this, &UGameStatsManager::RecordMatchStats_Response);
	Request->SetURL(ApiUrl);
	Request->SetVerb("POST");
	Request->SetHeader("Content-Type", "application/json");
	Request->SetContentAsString(JsonString);
	StartRequest(Request);
}

void UGameStatsManager::RecordMatchStats_Response(FHttpRequestPtr Request, FHttpResponsePtr Response, bool bWasSuccessful)
{
    TSharedPtr<FJsonObject> JsonObject;
    if (!ReadJsonResponse(Response, bWasSuccessful, JsonObject))
    {
        UE_LOG(LogDedicatedServers, Warning, TEXT("RecordMatchStats failed; match results were not confirmed saved."));
        return;
    }
}

void UGameStatsManager::RetrieveMatchStats()
{
	UDSLocalPlayerSubsystem* LocalPlayerSubsystem = GetDSLocalPlayerSubsystem();
	if (MatchStatsRequest.IsValid())
	{
		if (IsValid(LocalPlayerSubsystem) && MatchStatsPlayer.Get() == LocalPlayerSubsystem &&
			MatchStatsAuthenticationGeneration == LocalPlayerSubsystem->GetAuthenticationGeneration()) return;
		// A new login must never reuse a request sent for the previous account.
		++MatchStatsRevision;
		CancelReadRequest(MatchStatsRequest);
	}
	++MatchStatsRevision;
	if (!IsValid(LocalPlayerSubsystem) || !IsValid(APIData) || LocalPlayerSubsystem->GetAuthResult().AccessToken.IsEmpty())
    {
        RetrieveMatchStatusMessage.Broadcast(TEXT("Retrieving match stats..."), false);
        ReportRetrieveMatchStatsFailure();
        return;
    }
	
	FHttpRequestRef Request = CreateReadRequest();
	MatchStatsRequest = Request;
	MatchStatsPlayer = LocalPlayerSubsystem;
	MatchStatsAuthenticationGeneration = LocalPlayerSubsystem->GetAuthenticationGeneration();
	const FString ApiUrl = APIData->GetAPIEndpoint(DedicatedServersTags::GameStatsAPI::RetrieveMatchStats);
	Request->OnProcessRequestComplete().BindWeakLambda(this,
		[this, Player = MatchStatsPlayer, Generation = MatchStatsAuthenticationGeneration]
		(FHttpRequestPtr CompletedRequest, FHttpResponsePtr Response, bool bSucceeded)
		{
			const bool bSameSession = Player.IsValid() && Player->GetAuthenticationGeneration() == Generation;
			RetrieveMatchStats_Response(CompletedRequest, Response, bSucceeded && bSameSession);
		});
	Request->SetURL(ApiUrl);
	Request->SetVerb("POST");
	Request->SetHeader("Content-Type", "application/json");
	
	TMap<FString, FString> Params = {
		{TEXT("accessToken"), LocalPlayerSubsystem->GetAuthResult().AccessToken},
	};
	const FString Content = SerializeJsonContent(Params);
	
	Request->SetContentAsString(Content);
	RetrieveMatchStatusMessage.Broadcast(TEXT("Retrieving match stats..."), false);
	// A listener may remove the dashboard during its loading notification.
	if (MatchStatsRequest == Request) StartRequest(Request);
}

void UGameStatsManager::RetrieveMatchStats_Response(FHttpRequestPtr Request, FHttpResponsePtr Response, bool bWasSuccessful)
{
    if (!Request.IsValid() || Request != MatchStatsRequest) return;
    MatchStatsRequest.Reset();
    const uint64 CompletedRevision = MatchStatsRevision;
    TSharedPtr<FJsonObject> JsonObject;
    FDSRetrieveMatchStatsResponse Stats;
    if (!ReadJsonResponse(Response, bWasSuccessful, JsonObject) ||
        !ParseMatchStatsResponse(JsonObject.ToSharedRef(), Stats))
    {
        ReportRetrieveMatchStatsFailure();
        return;
    }
    OnRetrieveMatchStatsResponseReceived.Broadcast(Stats);
    if (CompletedRevision == MatchStatsRevision) RetrieveMatchStatusMessage.Broadcast(TEXT(""), false);
}

bool UGameStatsManager::ParseMatchStatsResponse(const TSharedRef<FJsonObject>& Object, FDSRetrieveMatchStatsResponse& Stats)
{
    FDSRetrieveMatchStatsResponse Parsed;
    // RetrieveMatchStats returns a direct Players record, or {} when none exists.
    // Only its partition key is guaranteed; older/new records may omit counters.
    const auto Identity = Object->TryGetField(TEXT("databaseid"));
    if (!Identity.IsValid() || Identity->Type != EJson::String ||
        !Identity->TryGetString(Parsed.databaseid) || Parsed.databaseid.TrimStartAndEnd().IsEmpty()) return false;

    const auto ReadOptionalString = [&Object](const TCHAR* Name, FString& Value)
    {
        if (!Object->HasField(Name)) return true;
        const auto Field = Object->TryGetField(Name);
        return Field.IsValid() && Field->Type == EJson::String && Field->TryGetString(Value);
    };
    if (!ReadOptionalString(TEXT("username"), Parsed.username) ||
        !ReadOptionalString(TEXT("email"), Parsed.email)) return false;

    struct FCounterField
    {
        const TCHAR* Name;
        int32 FDSRetrieveMatchStatsResponse::* Member;
    };
    static const FCounterField Counters[] = {
        {TEXT("hits"), &FDSRetrieveMatchStatsResponse::hits},
        {TEXT("misses"), &FDSRetrieveMatchStatsResponse::misses},
        {TEXT("highestStreak"), &FDSRetrieveMatchStatsResponse::highestStreak},
        {TEXT("dethroneElims"), &FDSRetrieveMatchStatsResponse::dethroneElims},
        {TEXT("gotFirstBlood"), &FDSRetrieveMatchStatsResponse::gotFirstBlood},
        {TEXT("defeats"), &FDSRetrieveMatchStatsResponse::defeats},
        {TEXT("scoredElims"), &FDSRetrieveMatchStatsResponse::scoredElims},
        {TEXT("revengeElims"), &FDSRetrieveMatchStatsResponse::revengeElims},
        {TEXT("matchLosses"), &FDSRetrieveMatchStatsResponse::matchLosses},
        {TEXT("showstopperElims"), &FDSRetrieveMatchStatsResponse::showstopperElims},
        {TEXT("headShotElims"), &FDSRetrieveMatchStatsResponse::headShotElims},
        {TEXT("matchWins"), &FDSRetrieveMatchStatsResponse::matchWins}
    };
    for (const FCounterField& Counter : Counters)
    {
        if (!Object->HasField(Counter.Name)) continue;
        const auto Field = Object->TryGetField(Counter.Name);
        double Value = 0.;
        // Check the JSON type explicitly: conversion helpers can accept numeric strings.
        if (!Field.IsValid() || Field->Type != EJson::Number || !Field->TryGetNumber(Value) ||
            !FMath::IsFinite(Value) || Value < 0. || Value > MAX_int32 || FMath::FloorToDouble(Value) != Value) return false;
        Parsed.*(Counter.Member) = static_cast<int32>(Value);
    }
    // Never publish or overwrite the caller's record with a partially valid response.
    Stats = MoveTemp(Parsed);
    return true;
}

void UGameStatsManager::ReportRetrieveMatchStatsFailure()
{
    // A failed load is not a successful record containing zero statistics.
    RetrieveMatchStatusMessage.Broadcast(TEXT("Unable to load career statistics. Reopen Career to try again."), true);
}

void UGameStatsManager::UpdateLeaderboard(const TArray<FString>& WinnerUsernames)
{
	check(APIData);
	
	TSharedRef<IHttpRequest> Request = FHttpModule::Get().CreateRequest();
	const FString ApiUrl = APIData->GetAPIEndpoint(DedicatedServersTags::GameStatsAPI::UpdateLeaderboard);
	Request->OnProcessRequestComplete().BindUObject(this, &UGameStatsManager::UpdateLeaderboard_Response);
	Request->SetURL(ApiUrl);
	Request->SetVerb("POST");
	Request->SetHeader("Content-Type", "application/json");
	
	TSharedPtr<FJsonObject> JsonObject = MakeShareable(new FJsonObject());
	TArray<TSharedPtr<FJsonValue>> PlayerIdJsonArray;
	
	for (const FString& Username: WinnerUsernames)
	{
		PlayerIdJsonArray.Add(MakeShareable(new FJsonValueString(Username)));
	}
	JsonObject->SetArrayField(TEXT("playerIds"), PlayerIdJsonArray);
	
	FString Content;
	TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Content);
	FJsonSerializer::Serialize(JsonObject.ToSharedRef(), Writer);
	
	Request->SetContentAsString(Content);
	StartRequest(Request);
}

void UGameStatsManager::UpdateLeaderboard_Response(FHttpRequestPtr Request, FHttpResponsePtr Response, bool bWasSuccessful)
{
    TSharedPtr<FJsonObject> JsonObject;
    if (!ReadJsonResponse(Response, bWasSuccessful, JsonObject)) return;
    OnUpdateLeaderboardSucceeded.Broadcast();
}

void UGameStatsManager::RetrieveLeaderboard()
{
	if (LeaderboardRequest.IsValid()) return;
	++LeaderboardRevision;
	if (!APIData)
	{
		RetrieveLeaderboardStatusMessage.Broadcast(TEXT("Retrieving leaderboard..."), true);
		RetrieveLeaderboardStatusMessage.Broadcast(HTTPStatusMessages::SomethingWentWrong, false);
		return;
	}
	FHttpRequestRef Request = CreateReadRequest();
	LeaderboardRequest = Request;
	const FString ApiUrl = APIData->GetAPIEndpoint(DedicatedServersTags::GameStatsAPI::RetrieveLeaderboard);
	Request->OnProcessRequestComplete().BindUObject(this, &UGameStatsManager::RetrieveLeaderboard_Response);
	Request->SetURL(ApiUrl);
	Request->SetVerb("GET");
	Request->SetHeader("Content-Type", "application/json");
	RetrieveLeaderboardStatusMessage.Broadcast(TEXT("Retrieving leaderboard..."), true);
	if (LeaderboardRequest == Request) StartRequest(Request);
}

void UGameStatsManager::RetrieveLeaderboard_Response(FHttpRequestPtr Request, FHttpResponsePtr Response,
	bool bWasSuccessful)
{
	if (!Request.IsValid() || Request != LeaderboardRequest) return;
	LeaderboardRequest.Reset();
	const uint64 CompletedRevision = LeaderboardRevision;
	if (!bWasSuccessful || !Response.IsValid() || !EHttpResponseCodes::IsOk(Response->GetResponseCode()))
	{
		RetrieveLeaderboardStatusMessage.Broadcast(HTTPStatusMessages::SomethingWentWrong, false);
		UE_LOG(LogDedicatedServers, Error, TEXT("Failed to Retrieve Leaderboard."))
		return;
	}
	
	TArray<FDSLeaderboardItem> LeaderboardItems;
	if (!ParseLeaderboardResponse(Response->GetContentAsString(), LeaderboardItems))
	{
		RetrieveLeaderboardStatusMessage.Broadcast(HTTPStatusMessages::SomethingWentWrong, false);
		return;
	}
	OnRetrieveLeaderboard.Broadcast(LeaderboardItems);
	if (CompletedRevision == LeaderboardRevision) RetrieveLeaderboardStatusMessage.Broadcast(TEXT(""), false);
}

bool UGameStatsManager::ParseLeaderboardResponse(const FString& Content, TArray<FDSLeaderboardItem>& Items)
{
	Items.Reset();
	TSharedPtr<FJsonObject> Object;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Content), Object) || !Object.IsValid()) return false;
	if (Object->HasField(TEXT("errorType")) || Object->HasField(TEXT("errorMessage")) || Object->HasField(TEXT("$fault"))) return false;
	const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
	if (!Object->TryGetArrayField(TEXT("Leaderboard"), Values)) return false;
	TArray<FDSLeaderboardItem> Parsed;
	for (const auto& Value : *Values)
	{
		if (!Value.IsValid() || Value->Type != EJson::Object) return false;
		const auto Row = Value->AsObject();
		FDSLeaderboardItem Item;
		double Wins = 0.;
		if (!Row.IsValid() || !Row->TryGetStringField(TEXT("username"), Item.username) ||
			!Row->TryGetStringField(TEXT("databaseid"), Item.databaseid) ||
			!Row->TryGetNumberField(TEXT("matchWins"), Wins) || !FMath::IsFinite(Wins) || Wins < 0. || Wins > MAX_int32 || FMath::FloorToDouble(Wins) != Wins) return false;
		Item.matchWins = static_cast<int32>(Wins);
		Parsed.Add(MoveTemp(Item));
	}
	Items = MoveTemp(Parsed);
	return true;
}

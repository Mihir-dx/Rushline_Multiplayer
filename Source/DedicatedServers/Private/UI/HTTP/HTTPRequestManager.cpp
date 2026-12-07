// Fill out your copyright notice in the Description page of Project Settings.


#include "UI/HTTP/HTTPRequestManager.h"
#include "JsonObjectConverter.h"
#include "DedicatedServers/DedicatedServers.h"
#include "UI/HTTP/HTTPRequestTypes.h"
#include "Player/DSLocalPlayerSubsystem.h"
#include "Interfaces/IHttpResponse.h"
#include "HAL/ThreadSafeCounter.h"

void UHTTPRequestManager::StartRequest(const FHttpRequestPtr& Request)
{
	const FHttpRequestCompleteDelegate Completion = Request->OnProcessRequestComplete();
	const auto CompletionCount = MakeShared<FThreadSafeCounter, ESPMode::ThreadSafe>();
	Request->SetDelegateThreadPolicy(EHttpRequestDelegateThreadPolicy::CompleteOnGameThread);
	Request->OnProcessRequestComplete().BindLambda(
		[Completion, CompletionCount](FHttpRequestPtr CompletedRequest, FHttpResponsePtr Response, bool bSucceeded)
		{
			if (CompletionCount->Increment() == 1)
			{
				Completion.ExecuteIfBound(CompletedRequest, Response, bSucceeded);
			}
		});
	// Some HTTP implementations also invoke completion synchronously when returning false.
	if (!Request->ProcessRequest())
	{
		Request->OnProcessRequestComplete().ExecuteIfBound(Request, nullptr, false);
	}
}

bool UHTTPRequestManager::ReadJsonResponse(const FHttpResponsePtr& Response, bool bWasSuccessful,
	TSharedPtr<FJsonObject>& JsonObject, bool bUnwrapBody)
{
	JsonObject.Reset();
	if (!bWasSuccessful || !Response.IsValid())
	{
		UE_LOG(LogDedicatedServers, Warning, TEXT("API request failed: no successful transport response."));
		return false;
	}
	const bool bValidJson = FJsonSerializer::Deserialize(
		TJsonReaderFactory<>::Create(Response->GetContentAsString()), JsonObject) && JsonObject.IsValid();
	if (!EHttpResponseCodes::IsOk(Response->GetResponseCode()) || !bValidJson)
	{
		UE_LOG(LogDedicatedServers, Warning, TEXT("API request failed: HTTP %d or invalid JSON object."), Response->GetResponseCode());
		return false;
	}
	if (ContainsErrors(JsonObject)) return false;
	if (bUnwrapBody && JsonObject->HasField(TEXT("body")))
	{
		double StatusCode = 0;
		if (JsonObject->HasField(TEXT("statusCode")) &&
			(!JsonObject->TryGetNumberField(TEXT("statusCode"), StatusCode) ||
			 StatusCode < 200 || StatusCode >= 300 || FMath::FloorToDouble(StatusCode) != StatusCode))
		{
			UE_LOG(LogDedicatedServers, Warning, TEXT("API request failed: invalid or unsuccessful wrapped status."));
			return false;
		}
		FString Body;
		TSharedPtr<FJsonObject> BodyObject;
		if (!JsonObject->TryGetStringField(TEXT("body"), Body) ||
			!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Body), BodyObject) || !BodyObject.IsValid())
		{
			UE_LOG(LogDedicatedServers, Warning, TEXT("API request failed: invalid wrapped JSON body."));
			return false;
		}
		JsonObject = BodyObject;
		if (ContainsErrors(JsonObject)) return false;
	}
	return true;
}

UDSLocalPlayerSubsystem* UHTTPRequestManager::GetDSLocalPlayerSubsystem() const
{
	if (!GEngine || !GetWorld()) return nullptr;
	APlayerController* LocalPlayerController = GEngine->GetFirstLocalPlayerController(GetWorld());
	if (IsValid(LocalPlayerController))
	{
		ULocalPlayer* LocalPlayer = Cast<ULocalPlayer>(LocalPlayerController->Player);
		if (IsValid(LocalPlayer))
		{
			return LocalPlayer->GetSubsystem<UDSLocalPlayerSubsystem>();
		}
	}
	return nullptr;
}

bool UHTTPRequestManager::ContainsErrors(TSharedPtr<FJsonObject> JsonObject)
{
	if (!JsonObject.IsValid()) return true;
	if (JsonObject->HasField(TEXT("errorType")) || JsonObject->HasField(TEXT("errorMessage")) ||
		JsonObject->HasField(TEXT("$fault")) || JsonObject->HasField(TEXT("__type")))
	{
		// Error fields are untrusted too; do not read them with checked getters or log raw bodies.
		UE_LOG(LogDedicatedServers, Warning, TEXT("API request failed: service returned an error."));
		return true;
	}
	return false;
}

void UHTTPRequestManager::DumpMetaData(TSharedPtr<FJsonObject> JsonObject)
{
	// MetaData Parsing
	const TSharedPtr<FJsonObject>* MetaDataJsonObject = nullptr;
	if (JsonObject.IsValid() && JsonObject->TryGetObjectField(TEXT("$metadata"), MetaDataJsonObject) && MetaDataJsonObject->IsValid())
	{
		FDSMetaData DSMetaData;
		if (FJsonObjectConverter::JsonObjectToUStruct(MetaDataJsonObject->ToSharedRef(), &DSMetaData)) DSMetaData.Dump();
	}
}

FString UHTTPRequestManager::SerializeJsonContent(const TMap<FString, FString>& Params)
{
	TSharedPtr<FJsonObject> ContentJsonObject = MakeShareable(new FJsonObject);

	for (const auto& Param: Params)
	{
		ContentJsonObject->SetStringField(Param.Key, Param.Value);
	}

	FString Content;
	TSharedRef<TJsonWriter<>> JsonWriter = TJsonWriterFactory<>::Create(&Content);
	FJsonSerializer::Serialize(ContentJsonObject.ToSharedRef(), JsonWriter);

	return Content;
}

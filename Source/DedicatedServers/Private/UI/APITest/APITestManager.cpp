// Fill out your copyright notice in the Description page of Project Settings.


#include "UI/APITest/APITestManager.h"
#include "HttpModule.h"
#include "JsonObjectConverter.h"
#include "Data/API/APIData.h"
#include "GameplayTags/DedicatedServersTags.h"
#include "Interfaces/IHttpResponse.h"
#include "UI/HTTP/HTTPRequestTypes.h"

void UAPITestManager::ListFleets()
{
	check(APIData);
	TSharedPtr<IHttpRequest> Request = FHttpModule::Get().CreateRequest();
	Request->OnProcessRequestComplete().BindUObject(this, &UAPITestManager::ListFleets_Response);
	const FString APIUrl = APIData->GetAPIEndpoint(DedicatedServersTags::GameSessionsAPI::ListFleets);
	Request->SetURL(APIUrl);
	Request->SetVerb(TEXT("GET"));
	Request->SetHeader(TEXT("Content-Type"), TEXT("application/json"));
	StartRequest(Request);
}

void UAPITestManager::ListFleets_Response(FHttpRequestPtr Request, FHttpResponsePtr Response, bool bWasSuccessful)
{
    TSharedPtr<FJsonObject> JsonObject;
    FDListFleetsResponse Fleets;
    const TArray<TSharedPtr<FJsonValue>>* FleetIds = nullptr;
    if (!ReadJsonResponse(Response, bWasSuccessful, JsonObject) ||
        !JsonObject->TryGetArrayField(TEXT("FleetIds"), FleetIds) ||
        !FJsonObjectConverter::JsonObjectToUStruct(JsonObject.ToSharedRef(), &Fleets))
    {
        OnListFleetsResponseReceived.Broadcast(FDListFleetsResponse(), false);
        return;
    }
    DumpMetaData(JsonObject);
    OnListFleetsResponseReceived.Broadcast(Fleets, true);
}

#pragma once

#include "CoreMinimal.h"
#include "Interfaces/IHttpRequest.h"
#include "UObject/Object.h"
#include "HTTPRequestManager.generated.h"

class UAPIData;
class FJsonObject;
class UDSLocalPlayerSubsystem;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FAPIStatusMessage, const FString&, StatusMessage, bool, bShouldResetResetWidgets);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnAPIRequestSucceeded);

UCLASS(Blueprintable)
class DEDICATEDSERVERS_API UHTTPRequestManager : public UObject
{
	GENERATED_BODY()

public:
	
	UDSLocalPlayerSubsystem* GetDSLocalPlayerSubsystem() const;
	
protected:
	friend class FHTTPFailureVerification;
	friend class FSignOutRecoveryVerification;
	friend class FCareerResponseVerification;

	// One completion, including a failure to start; callbacks remain on the game thread.
	static void StartRequest(const FHttpRequestPtr& Request);
	bool ReadJsonResponse(const FHttpResponsePtr& Response, bool bWasSuccessful,
		TSharedPtr<FJsonObject>& JsonObject, bool bUnwrapBody = false);

	UPROPERTY(EditDefaultsOnly)
	TObjectPtr<UAPIData> APIData;

	bool ContainsErrors(TSharedPtr<FJsonObject> JsonObject);
	void DumpMetaData(TSharedPtr<FJsonObject> JsonObject);
	
	FString SerializeJsonContent(const TMap<FString, FString>& Params);
};

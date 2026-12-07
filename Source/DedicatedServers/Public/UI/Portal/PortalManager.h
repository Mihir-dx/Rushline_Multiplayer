#pragma once

#include "CoreMinimal.h"
#include "Interfaces/IHttpRequest.h"
#include "Interfaces/PortalManagement.h"
#include "UI/HTTP/HTTPRequestManager.h"
#include "UI/HTTP/HTTPRequestTypes.h"
#include "PortalManager.generated.h"

class UDSLocalPlayerSubsystem;

UCLASS()
class DEDICATEDSERVERS_API UPortalManager : public UHTTPRequestManager, public IPortalManagement
{
	GENERATED_BODY()

public:
    virtual UWorld* GetWorld() const override;

	UPROPERTY(BlueprintAssignable)
	FAPIStatusMessage SignUpStatusMessageDelegate;
	
	UPROPERTY(BlueprintAssignable)
	FAPIStatusMessage ConfirmStatusMessageDelegate;
	
	UPROPERTY(BlueprintAssignable)
	FAPIStatusMessage SignInStatusMessageDelegate;

	UPROPERTY(BlueprintAssignable)
	FAPIStatusMessage SignOutStatusMessageDelegate;
	
	UPROPERTY(BlueprintAssignable)
	FOnAPIRequestSucceeded OnSignUpSucceeded;
	
	UPROPERTY(BlueprintAssignable)
	FOnAPIRequestSucceeded OnConfirmSucceeded;
	
	void SignIn(const FString& Username, const FString& Password);
	void SignUp(const FString& Username, const FString& Password, const FString& Email);
	void Confirm(const FString& ConfirmationCode);
	void SignOut(const FString& AccessToken);
	bool IsSignOutInFlight() const { return bSignOutInFlight; }
	// Form requests belong to the sign-in overlay; refresh/logout belong to the session.
	void CancelAccountRequests();
	
	//IPortalManagement
	virtual void RefreshTokens(const FString& RefreshToken) override;
	
	UFUNCTION()
	void QuitGame();
	
	FDSSignUpResponse LastSignUpResponse;
	FString LastUsername;
	
protected:
	virtual FHttpRequestRef CreateAccountRequest();
	virtual void BeginDestroy() override;

private:
    TWeakObjectPtr<UDSLocalPlayerSubsystem> AuthenticatedPlayer;
	friend class FAccountRequestLifecycleVerification;
	TArray<FHttpRequestPtr> AccountRequests;
	friend class FHTTPFailureVerification;
	friend class FSignOutRecoveryVerification;
	bool bSignOutInFlight = false;
	bool bRefreshInFlight = false;
	FHttpRequestPtr RefreshRequest;
	uint64 RefreshAuthenticationGeneration = 0;
	
	void SignUp_Response(FHttpRequestPtr Request, FHttpResponsePtr Response, bool bWasSuccessful);
	void Confirm_Response(FHttpRequestPtr Request, FHttpResponsePtr Response, bool bWasSuccessful);
	void SignIn_Response(FHttpRequestPtr Request, FHttpResponsePtr Response, bool bWasSuccessful);
	void RefreshToken_Response(FHttpRequestPtr Request, FHttpResponsePtr Response, bool bWasSuccessful);
	void SignOut_Response(FHttpRequestPtr Request, FHttpResponsePtr Response, bool bWasSuccessful);
};

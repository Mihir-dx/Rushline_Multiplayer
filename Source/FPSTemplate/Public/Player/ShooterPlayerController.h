#pragma once

#include "CoreMinimal.h"
#include "InputCoreTypes.h"
#include "Player/DSPlayerController.h"
#include "ShooterPlayerController.generated.h"

struct FInputActionValue;
class UInputMappingContext;
class UEnhancedInputLocalPlayerSubsystem;
class UInputAction;
class AMatchGameState;
class AGameStateBase;
class UScorecardWidget;
class URushlineUserSettings;

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnPlayerStateReplicated);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnQuitMenuOpen, bool, bOpen);

namespace SettingsRuntime { class FFlow; }
namespace ReleaseValidation { class FFlow; }

UCLASS()
class FPSTEMPLATE_API AShooterPlayerController : public ADSPlayerController
{
	GENERATED_BODY()
    friend class SettingsRuntime::FFlow;
    friend class ReleaseValidation::FFlow;
    friend class FMouseSettingsTest;
public:
	AShooterPlayerController();
    virtual bool UsesGameplayFrameRateLimit() const override { return true; }
	bool bPawnAlive;
	virtual void OnPossess(APawn* InPawn) override;
	virtual void OnUnPossess() override;
	virtual void OnRep_PlayerState() override;
	virtual void EnableInput(class APlayerController* PlayerController) override;
	virtual void DisableInput(class APlayerController* PlayerController) override;
	virtual void PostSeamlessTravel() override;
	virtual void ReceivedGameModeClass(TSubclassOf<AGameModeBase> GameModeClass) override;
	virtual void ClientSetHUD_Implementation(TSubclassOf<AHUD> NewHUDClass) override;
	virtual void PreClientTravel(const FString& PendingURL, ETravelType TravelType, bool bIsSeamlessTravel) override;
	virtual void PostProcessInput(const float DeltaTime, const bool bGamePaused) override;
	virtual void UpdateRotation(float DeltaTime) override;
	bool CanUseWeaponInput() const;
	void ReleaseHeldCrouch();

	UFUNCTION(BlueprintCallable, Category="Scorecard")
	void CancelScorecardHold();
	void RefreshScorecardPresentation();

	UPROPERTY(BlueprintAssignable)
	FOnPlayerStateReplicated OnPlayerStateReplicated;
	
	UPROPERTY(BlueprintAssignable)
	FOnQuitMenuOpen OnQuitMenuOpen;
protected:
	virtual void BeginPlay() override;
	virtual void SetupInputComponent() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
private:
	UPROPERTY(EditDefaultsOnly, Category="Input|Scorecard")
	TObjectPtr<UInputAction> ScorecardAction;

	void Input_ScorecardPressed();
	void Input_ScorecardReleased();
	void Input_ScorecardPageUp();
	void Input_ScorecardPageDown();
	void InitializeScorecardPresentation();
	void CleanupScorecardPresentation();
	void OnScorecardGameStateSet(AGameStateBase* NewGameState);
	void OnApplicationActivationChanged(bool bActive);
	UFUNCTION()
	void OnScorecardMappingsRebuilt();
	TWeakObjectPtr<AMatchGameState> ScorecardGameState;
	TWeakObjectPtr<UWorld> ScorecardWorld;
	TWeakObjectPtr<UScorecardWidget> FocusedFinalScorecard;
	FDelegateHandle ApplicationActivationHandle;
	bool bScorecardHeld = false;
	bool bFinalScorecard = false;
	bool bScorecardTravelling = false;
	bool bScorecardLifecycleBound = false;

	UPROPERTY(EditAnywhere, Category="Input")
	TObjectPtr<UInputMappingContext> ShooterIMC;
    bool bOwnsInputContext = false;
    void ConfigureInputContext(UEnhancedInputLocalPlayerSubsystem* Subsystem);
    UFUNCTION() void OnControlPreferencesChanged();
    void ApplyBindingOverrides();
    bool IsScorecardActionDown() const;
    TMap<int32, FName> EditableBindingIds;
    TMap<FName, FKey> AppliedBindingOverrides;
    TWeakObjectPtr<URushlineUserSettings> BoundControlSettings;

	UPROPERTY(EditAnywhere, Category="Input")
	TObjectPtr<UInputAction> MoveAction;

	UPROPERTY(EditAnywhere, Category="Input")
	TObjectPtr<UInputAction> LookAction;

	UPROPERTY(EditAnywhere, Category="Input")
	TObjectPtr<UInputAction> CrouchAction;
	
	UPROPERTY(EditAnywhere, Category="Input")
	TObjectPtr<UInputAction> JumpAction;	

	UPROPERTY(EditAnywhere, Category="Input")
	TObjectPtr<UInputAction> QuitAction;
	
	void Input_Move(const FInputActionValue& InputActionValue);
	void Input_Look(const FInputActionValue& InputActionValue);
	void Input_Crouch();
    bool bHoldingCrouch = false;
	void Input_Jump();
	void Input_Quit();
	bool bQuitMenuOpen;
	bool bApplicationActive = true;
	void StopLocalWeaponFeedback();

	
};

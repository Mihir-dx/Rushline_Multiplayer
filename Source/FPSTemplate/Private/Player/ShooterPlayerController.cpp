// Fill out your copyright notice in the Description page of Project Settings.


#include "Player/ShooterPlayerController.h"

#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "InputMappingContext.h"
#include "Settings/RushlineUserSettings.h"
#include "Settings/RushlineBindings.h"
#include "EnhancedPlayerInput.h"
#include "Input/RushlineMouseSettingsModifier.h"
#include "Interfaces/PlayerInterface.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "Game/MatchGameState.h"
#include "InputCoreTypes.h"
#include "Camera/PlayerCameraManager.h"
#include "Character/ShooterCharacter.h"
#include "Combat/CombatComponent.h"
#include "UI/Settings/RushlineSettingsLauncher.h"
#include "Combat/WeaponRecoilComponent.h"
#include "Components/SceneComponent.h"
#include "UI/ShooterHUD.h"
#include "UI/Scorecard/ScorecardWidget.h"

AShooterPlayerController::AShooterPlayerController()
{
	bReplicates = true;
	bPawnAlive = true;
	bQuitMenuOpen = false;
}

void AShooterPlayerController::OnPossess(APawn* InPawn)
{
	Super::OnPossess(InPawn);
	bPawnAlive = true;
	InitializeScorecardPresentation();
}

void AShooterPlayerController::OnUnPossess()
{
	StopLocalWeaponFeedback();
	Super::OnUnPossess();
}

void AShooterPlayerController::OnRep_PlayerState()
{
	Super::OnRep_PlayerState();
	OnPlayerStateReplicated.Broadcast();
	InitializeScorecardPresentation();
}

void AShooterPlayerController::EnableInput(APlayerController* PlayerController)
{
	if (IsLocalController() && ScorecardWorld.Get() != GetWorld()) InitializeScorecardPresentation();
	if (bFinalScorecard || (ScorecardGameState.IsValid() && ScorecardGameState->GetPostMatchResults().bFinalized))
	{
		DisableInput(PlayerController);
		return;
	}
	Super::EnableInput(PlayerController);
	if (IsValid(GetPawn()) && GetPawn()->Implements<UPlayerInterface>())
	{
		IPlayerInterface::Execute_EnableGameActions(GetPawn(), true);
	}
}

void AShooterPlayerController::DisableInput(APlayerController* PlayerController)
{
	CancelScorecardHold();
	Super::DisableInput(PlayerController);
	if (IsValid(GetPawn()) && GetPawn()->Implements<UPlayerInterface>())
	{
		IPlayerInterface::Execute_EnableGameActions(GetPawn(), false);
	}
}

void AShooterPlayerController::BeginPlay()
{
	Super::BeginPlay();

	UEnhancedInputLocalPlayerSubsystem* Subsystem = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(GetLocalPlayer());
	if (Subsystem)
	{
		ConfigureInputContext(Subsystem);
	}
	InitializeScorecardPresentation();
}

void AShooterPlayerController::ConfigureInputContext(UEnhancedInputLocalPlayerSubsystem* Subsystem)
{
    if (!ShooterIMC) return;
    if (!bOwnsInputContext)
    {
        ShooterIMC = DuplicateObject<UInputMappingContext>(ShooterIMC, this);
        bOwnsInputContext = true;
        for (int32 Index = 0; Index < ShooterIMC->GetMappings().Num(); ++Index)
        {
            auto& Mapping = ShooterIMC->GetMapping(Index);
            for (const auto& Definition : RushlineBindings::Catalog())
                if (Mapping.Action && Mapping.Action->GetFName() == Definition.ActionName && Mapping.Key == Definition.DefaultKey)
                    EditableBindingIds.Add(Index, Definition.Id);
            const bool bMouseAxis = Mapping.Key == EKeys::Mouse2D || Mapping.Key == EKeys::MouseX || Mapping.Key == EKeys::MouseY;
            if (Mapping.Action == LookAction && bMouseAxis)
                Mapping.Modifiers.Add(NewObject<URushlineMouseSettingsModifier>(ShooterIMC));
        }
        if (auto* Settings = URushlineUserSettings::GetRushlineUserSettings())
        {
            BoundControlSettings = Settings;
            Settings->OnPreferencesChanged.AddUniqueDynamic(this, &ThisClass::OnControlPreferencesChanged);
        }
        ApplyBindingOverrides();
    }
    if (!Subsystem->HasMappingContext(ShooterIMC)) Subsystem->AddMappingContext(ShooterIMC, 0);
}

void AShooterPlayerController::ApplyBindingOverrides()
{
    const auto* Settings = BoundControlSettings.Get();
    AppliedBindingOverrides = Settings ? Settings->GetAppliedPreferences().KeyBindings : TMap<FName, FKey>();
    for (const auto& Pair : EditableBindingIds)
        ShooterIMC->GetMapping(Pair.Key).Key = RushlineBindings::GetKey(AppliedBindingOverrides, Pair.Value);
}

void AShooterPlayerController::OnControlPreferencesChanged()
{
    if (!bOwnsInputContext || !BoundControlSettings.IsValid() ||
        AppliedBindingOverrides.OrderIndependentCompareEqual(BoundControlSettings->GetAppliedPreferences().KeyBindings)) return;
    StopLocalWeaponFeedback();
    CancelScorecardHold();
    ApplyBindingOverrides();
    if (auto* Subsystem = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(GetLocalPlayer()))
        Subsystem->RequestRebuildControlMappings(FModifyContextOptions(), EInputMappingRebuildType::RebuildWithFlush);
}

bool AShooterPlayerController::IsScorecardActionDown() const
{
    const auto* Subsystem = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(GetLocalPlayer());
    if (!Subsystem || !ScorecardAction) return false;
    // During Started, GetActionValue deliberately returns zero until Triggered.
    // Read the effective rebuilt mappings so the initial press and rebound keys agree.
    for (const FKey& Key : Subsystem->QueryKeysMappedToAction(ScorecardAction))
        if (IsInputKeyDown(Key)) return true;
    return false;
}

void AShooterPlayerController::SetupInputComponent()
{
	Super::SetupInputComponent();

	UEnhancedInputComponent* ShooterInputComponent = CastChecked<UEnhancedInputComponent>(InputComponent);
	ShooterInputComponent->BindAction(MoveAction, ETriggerEvent::Triggered, this, &AShooterPlayerController::Input_Move);
	ShooterInputComponent->BindAction(LookAction, ETriggerEvent::Triggered, this, &AShooterPlayerController::Input_Look);
	ShooterInputComponent->BindAction(CrouchAction, ETriggerEvent::Started, this, &AShooterPlayerController::Input_Crouch);
    ShooterInputComponent->BindAction(CrouchAction, ETriggerEvent::Completed, this, &AShooterPlayerController::ReleaseHeldCrouch);
    ShooterInputComponent->BindAction(CrouchAction, ETriggerEvent::Canceled, this, &AShooterPlayerController::ReleaseHeldCrouch);
	ShooterInputComponent->BindAction(JumpAction, ETriggerEvent::Started, this, &AShooterPlayerController::Input_Jump);
	ShooterInputComponent->BindAction(QuitAction, ETriggerEvent::Started, this, &AShooterPlayerController::Input_Quit);
	if (ScorecardAction)
	{
		ShooterInputComponent->BindAction(ScorecardAction, ETriggerEvent::Started, this, &ThisClass::Input_ScorecardPressed);
		ShooterInputComponent->BindAction(ScorecardAction, ETriggerEvent::Completed, this, &ThisClass::Input_ScorecardReleased);
		ShooterInputComponent->BindAction(ScorecardAction, ETriggerEvent::Canceled, this, &ThisClass::Input_ScorecardReleased);
	}
	
}

void AShooterPlayerController::Input_Move(const FInputActionValue& InputActionValue)
{
	if (!bPawnAlive) return;
	const FVector2D InputAxisVector = InputActionValue.Get<FVector2D>();
	const FRotator Rotation = GetControlRotation();
	const FRotator YawRotation(0.f, Rotation.Yaw, 0.f);

	const FVector ForwardDirection = FRotationMatrix(YawRotation).GetUnitAxis(EAxis::X);
	const FVector RightDirection = FRotationMatrix(YawRotation).GetUnitAxis(EAxis::Y);

	if (APawn* ControlledPawn = GetPawn<APawn>())
	{
		ControlledPawn->AddMovementInput(ForwardDirection, InputAxisVector.Y);
		ControlledPawn->AddMovementInput(RightDirection, InputAxisVector.X);
	}
}

void AShooterPlayerController::Input_Look(const FInputActionValue& InputActionValue)
{
	const FVector2D InputAxisVector = InputActionValue.Get<FVector2D>();
	AddYawInput(InputAxisVector.X);
	AddPitchInput(InputAxisVector.Y);
}

bool AShooterPlayerController::CanUseWeaponInput() const
{
	const AShooterCharacter* ShooterPawn = Cast<AShooterCharacter>(GetPawn());
	return IsLocalController() && InputEnabled() && bPawnAlive && bApplicationActive &&
		!bQuitMenuOpen && !bFinalScorecard && !bScorecardTravelling && ShooterPawn && ShooterPawn->AreGameActionsEnabled();
}

void AShooterPlayerController::StopLocalWeaponFeedback()
{
    ReleaseHeldCrouch();
	if (AShooterCharacter* ShooterPawn = Cast<AShooterCharacter>(GetPawn()))
	{
		ShooterPawn->GetWeaponRecoil()->ResetRecoil();
        if (UCombatComponent* Combat = UCombatComponent::FindCombatComponent(ShooterPawn))
        {
            ShooterPawn->ReleaseAimForUI();
            Combat->Initiate_FireWeapon_Released();
        }
	}
}

void AShooterPlayerController::UpdateRotation(float DeltaTime)
{
	const FRotator BeforeInput = GetControlRotation();
	Super::UpdateRotation(DeltaTime);
	AShooterCharacter* ShooterPawn = Cast<AShooterCharacter>(GetPawn());
	if (!ShooterPawn || !IsLocalController()) return;
	UWeaponRecoilComponent* Recoil = ShooterPawn->GetWeaponRecoil();
	if (!CanUseWeaponInput() || IsLookInputIgnored() || GetViewTarget() != ShooterPawn ||
		IPlayerInterface::Execute_IsDeadOrDying(ShooterPawn))
	{
		Recoil->ResetRecoil();
		return;
	}
	if (GetWorld()->IsPaused()) return;
	const FRotator AfterInput = GetControlRotation();
	// Super has applied sensitivity/inversion and view limits. Recoil is an additional angular change.
	const FRotator ActualPlayerLook = (AfterInput - BeforeInput).GetNormalized();
	const FVector2D PitchLimits = PlayerCameraManager
		? FVector2D(PlayerCameraManager->ViewPitchMin, PlayerCameraManager->ViewPitchMax) : FVector2D(-89.9, 89.9);
	const FVector2D YawLimits = PlayerCameraManager
		? FVector2D(PlayerCameraManager->ViewYawMin, PlayerCameraManager->ViewYawMax) : FVector2D(0., 359.999);
	const FRotator WithRecoil = Recoil->AdvanceView(GetWorld()->GetTimeSeconds(), ActualPlayerLook, AfterInput, PitchLimits, YawLimits);
	if (!WithRecoil.Equals(AfterInput, 1.e-8) && IsValidControlRotation(WithRecoil))
	{
		// AController::SetControlRotation ignores deltas below 0.001 degrees. Recovery
		// produces smaller increments near its end; dropping them causes permanent drift.
		// Preserve the setter's validation/root update, with full precision for recoil only.
		ControlRotation = WithRecoil;
		if (RootComponent && RootComponent->IsUsingAbsoluteRotation())
			RootComponent->SetWorldRotation(ControlRotation);
		ShooterPawn->FaceRotation(WithRecoil, DeltaTime);
	}
}

void AShooterPlayerController::Input_Crouch()
{
    if (!CanUseWeaponInput()) return;
    const auto* Settings = URushlineUserSettings::GetRushlineUserSettings();
    bHoldingCrouch = Settings && !Settings->GetAppliedPreferences().bToggleCrouch;
    if (bHoldingCrouch)
    {
        if (auto* ShooterCharacter = Cast<ACharacter>(GetPawn())) ShooterCharacter->Crouch();
        return;
    }
	if (!bPawnAlive) return;
	if (GetPawn() == nullptr || !GetPawn()->Implements<UPlayerInterface>()) return;
	IPlayerInterface::Execute_Initiate_Crouch(GetPawn());
}

void AShooterPlayerController::ReleaseHeldCrouch()
{
    if (!bHoldingCrouch) return;
    bHoldingCrouch = false;
    if (auto* ShooterCharacter = Cast<ACharacter>(GetPawn())) ShooterCharacter->UnCrouch();
}

void AShooterPlayerController::Input_Jump()
{
	if (!bPawnAlive) return;
	if (GetPawn() == nullptr || !GetPawn()->Implements<UPlayerInterface>()) return;
	IPlayerInterface::Execute_Initiate_Jump(GetPawn());
}

void AShooterPlayerController::Input_Quit()
{
    if (SettingsLauncher && SettingsLauncher->IsEditing())
    {
        SettingsLauncher->CloseSettings();
        return;
    }
	if (bFinalScorecard) return;
	CancelScorecardHold();
	bQuitMenuOpen = !bQuitMenuOpen;
	if (bQuitMenuOpen)
	{
		StopLocalWeaponFeedback();
		FInputModeGameAndUI InputMode;
		SetInputMode(InputMode);
		SetShowMouseCursor(true);
        if (AShooterCharacter* ShooterPawn = Cast<AShooterCharacter>(GetPawn()))
        {
            ShooterPawn->ReleaseAimForUI();
        }
		OnQuitMenuOpen.Broadcast(true);
        ShowSettingsEntry(true);
	}
	else
	{
		FInputModeGameOnly InputMode;
		SetInputMode(InputMode);
		SetShowMouseCursor(false);
		OnQuitMenuOpen.Broadcast(false);
        RemoveSettingsEntry();
	}
}

void AShooterPlayerController::Input_ScorecardPressed()
{
	if (!IsLocalController() || bFinalScorecard || bQuitMenuOpen || bScorecardTravelling) return;
	bScorecardHeld = true;
	RefreshScorecardPresentation();
}

void AShooterPlayerController::Input_ScorecardReleased()
{
	CancelScorecardHold();
}

void AShooterPlayerController::CancelScorecardHold()
{
	bScorecardHeld = false;
	if (AShooterHUD* HUD = GetHUD<AShooterHUD>()) HUD->HideLiveScorecard();
}

void AShooterPlayerController::Input_ScorecardPageUp()
{
	if (bScorecardHeld)
		if (AShooterHUD* HUD = GetHUD<AShooterHUD>()) HUD->ScrollScorecard(-1);
}

void AShooterPlayerController::Input_ScorecardPageDown()
{
	if (bScorecardHeld)
		if (AShooterHUD* HUD = GetHUD<AShooterHUD>()) HUD->ScrollScorecard(1);
}

void AShooterPlayerController::InitializeScorecardPresentation()
{
    ShowTelemetry();
	if (!IsLocalController() || !GetWorld()) return;
	if (bScorecardTravelling && ScorecardWorld.Get() == GetWorld()) return;
	if (!bScorecardLifecycleBound || ScorecardWorld.Get() != GetWorld())
	{
		CleanupScorecardPresentation();
		ScorecardWorld = GetWorld();
		bScorecardTravelling = false;
		bScorecardLifecycleBound = true;
		GetWorld()->GameStateSetEvent.AddUObject(this, &ThisClass::OnScorecardGameStateSet);
		if (FSlateApplication::IsInitialized())
			ApplicationActivationHandle = FSlateApplication::Get().OnApplicationActivationStateChanged()
				.AddUObject(this, &ThisClass::OnApplicationActivationChanged);
		if (UEnhancedInputLocalPlayerSubsystem* Subsystem = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(GetLocalPlayer()))
		{
			Subsystem->ControlMappingsRebuiltDelegate.AddUniqueDynamic(this, &ThisClass::OnScorecardMappingsRebuilt);
			if (ShooterIMC && !Subsystem->HasMappingContext(ShooterIMC)) ConfigureInputContext(Subsystem);
		}
	}
	OnScorecardGameStateSet(GetWorld()->GetGameState());
}

void AShooterPlayerController::OnScorecardGameStateSet(AGameStateBase* NewGameState)
{
	AMatchGameState* NewMatchState = Cast<AMatchGameState>(NewGameState);
	if (ScorecardGameState.Get() != NewMatchState)
	{
        const bool bKeepPendingHold = bScorecardHeld && !bFinalScorecard && !bQuitMenuOpen && IsScorecardActionDown();
		if (ScorecardGameState.IsValid()) ScorecardGameState->OnScorecardResultsChanged.RemoveAll(this);
		CancelScorecardHold();
		if (AShooterHUD* HUD = GetHUD<AShooterHUD>()) HUD->ReleaseScorecard();
		if (FocusedFinalScorecard.IsValid())
		{
			SetInputMode(FInputModeGameOnly());
			SetShowMouseCursor(false);
		}
		FocusedFinalScorecard.Reset();
		bFinalScorecard = false;
		ScorecardGameState = NewMatchState;
		bScorecardHeld = bKeepPendingHold;
		if (NewMatchState)
			NewMatchState->OnScorecardResultsChanged.AddUObject(this, &ThisClass::RefreshScorecardPresentation);
	}
	RefreshScorecardPresentation();
}

void AShooterPlayerController::RefreshScorecardPresentation()
{
	if (!IsLocalController() || bScorecardTravelling) return;
	AMatchGameState* State = ScorecardGameState.Get();
	if (!State) return;
	AShooterHUD* HUD = GetHUD<AShooterHUD>();
	if (State->GetPostMatchResults().bFinalized)
	{
		if (!bFinalScorecard)
		{
			bFinalScorecard = true;
			DisableInput(this);
			if (bQuitMenuOpen) { bQuitMenuOpen = false; OnQuitMenuOpen.Broadcast(false); RemoveSettingsEntry(); }
		}
		if (HUD)
		{
			if (UScorecardWidget* Widget = HUD->ShowFinalScorecard(State))
			{
				if (FocusedFinalScorecard.Get() != Widget)
				{
					FInputModeUIOnly Mode;
					Mode.SetWidgetToFocus(Widget->TakeWidget());
					Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
					SetInputMode(Mode);
					SetShowMouseCursor(true);
					FocusedFinalScorecard = Widget;
				}
			}
		}
	}
	else if (bScorecardHeld && !bQuitMenuOpen && IsScorecardActionDown())
	{
		if (HUD)
		{
			HUD->ShowLiveScorecard(State);
			SetInputMode(FInputModeGameOnly());
			SetShowMouseCursor(false);
		}
	}
	else
	{
		CancelScorecardHold();
	}
}

void AShooterPlayerController::OnApplicationActivationChanged(bool bActive)
{
	bApplicationActive = bActive;
	if (!bActive) StopLocalWeaponFeedback();
	if (!bActive) CancelScorecardHold();
	else if (AShooterHUD* HUD = GetHUD<AShooterHUD>()) HUD->RefreshMatchTiming();
}

void AShooterPlayerController::OnScorecardMappingsRebuilt()
{
	CancelScorecardHold();
}

void AShooterPlayerController::PostProcessInput(const float DeltaTime, const bool bGamePaused)
{
	Super::PostProcessInput(DeltaTime, bGamePaused);
	if (bScorecardHeld && (!IsScorecardActionDown() || bGamePaused)) CancelScorecardHold();
	if (bScorecardHeld)
	{
		if (WasInputKeyJustPressed(EKeys::PageUp)) Input_ScorecardPageUp();
		if (WasInputKeyJustPressed(EKeys::PageDown)) Input_ScorecardPageDown();
	}
}

void AShooterPlayerController::CleanupScorecardPresentation()
{
	const bool bOwnedFinalInput = FocusedFinalScorecard.IsValid();
	CancelScorecardHold();
	if (AShooterHUD* HUD = GetHUD<AShooterHUD>()) HUD->ReleaseScorecard();
	if (ScorecardGameState.IsValid()) ScorecardGameState->OnScorecardResultsChanged.RemoveAll(this);
	if (ScorecardWorld.IsValid()) ScorecardWorld->GameStateSetEvent.RemoveAll(this);
	if (FSlateApplication::IsInitialized() && ApplicationActivationHandle.IsValid())
		FSlateApplication::Get().OnApplicationActivationStateChanged().Remove(ApplicationActivationHandle);
	ApplicationActivationHandle.Reset();
	if (GetLocalPlayer())
		if (UEnhancedInputLocalPlayerSubsystem* Subsystem = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(GetLocalPlayer()))
			Subsystem->ControlMappingsRebuiltDelegate.RemoveDynamic(this, &ThisClass::OnScorecardMappingsRebuilt);
	ScorecardGameState.Reset();
	if (bOwnedFinalInput)
	{
		SetInputMode(FInputModeGameOnly());
		SetShowMouseCursor(false);
	}
	FocusedFinalScorecard.Reset();
	bFinalScorecard = false;
	bScorecardLifecycleBound = false;
}

void AShooterPlayerController::ClientSetHUD_Implementation(TSubclassOf<AHUD> NewHUDClass)
{
	Super::ClientSetHUD_Implementation(NewHUDClass);
	InitializeScorecardPresentation();
}

void AShooterPlayerController::ReceivedGameModeClass(TSubclassOf<AGameModeBase> GameModeClass)
{
	Super::ReceivedGameModeClass(GameModeClass);
	InitializeScorecardPresentation();
}

void AShooterPlayerController::PostSeamlessTravel()
{
	Super::PostSeamlessTravel();
	bScorecardTravelling = false;
	InitializeScorecardPresentation();
}

void AShooterPlayerController::PreClientTravel(const FString& PendingURL, ETravelType TravelType, bool bIsSeamlessTravel)
{
	StopLocalWeaponFeedback();
	CleanupScorecardPresentation();
	if (AShooterHUD* HUD = GetHUD<AShooterHUD>()) HUD->PrepareForMatchTravel();
	bScorecardTravelling = true;
	Super::PreClientTravel(PendingURL, TravelType, bIsSeamlessTravel);
}

void AShooterPlayerController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    if (BoundControlSettings.IsValid()) BoundControlSettings->OnPreferencesChanged.RemoveAll(this);
    BoundControlSettings.Reset();
    if (bOwnsInputContext)
        if (auto* Subsystem = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(GetLocalPlayer()))
            Subsystem->RemoveMappingContext(ShooterIMC);
	StopLocalWeaponFeedback();
	CleanupScorecardPresentation();
	Super::EndPlay(EndPlayReason);
}



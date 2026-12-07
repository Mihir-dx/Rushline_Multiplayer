// Fill out your copyright notice in the Description page of Project Settings.


#include "Character/ShooterCharacter.h"

#include "EnhancedInputComponent.h"
#include "Engine/World.h"
#include "Camera/CameraComponent.h"
#include "Character/ShooterHealthComponent.h"
#include "Character/PlayerColorComponent.h"
#include "Player/MatchPlayerState.h"
#include "Data/WeaponData.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/SpringArmComponent.h"
#include "Combat/CombatComponent.h"
#include "Combat/ShooterDamageDirectionComponent.h"
#include "Combat/WeaponRecoilComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/TimelineComponent.h"
#include "UObject/UnrealType.h"
#include "Elimination/EliminationComponent.h"
#include "FPSTemplate/FPSTemplate.h"
#include "Game/ShooterGameModeBase.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Kismet/KismetMathLibrary.h"
#include "Player/ShooterPlayerController.h"
#include "UI/Nameplates/PlayerNameplateComponent.h"
#include "Weapon/Weapon.h"
#include "Tags/ShooterGameplayTags.h"
#include "Settings/RushlineUserSettings.h"

AShooterCharacter::AShooterCharacter()
{
	PrimaryActorTick.bCanEverTick = true;

	SpringArm = CreateDefaultSubobject<USpringArmComponent>("SpringArm");
	SpringArm->SetupAttachment(GetRootComponent());
	SpringArm->TargetArmLength = 0.f;
	SpringArm->bEnableCameraLag = true;
	SpringArm->CameraLagSpeed = 15.f;
	SpringArm->bUsePawnControlRotation = true;
	
	FirstPersonCamera = CreateDefaultSubobject<UCameraComponent>("FirstPersonCamera");
	FirstPersonCamera->SetupAttachment(SpringArm);
	FirstPersonCamera->bUsePawnControlRotation = false;

	RecoilPivot = CreateDefaultSubobject<USceneComponent>(TEXT("RecoilPivot"));
	RecoilPivot->SetupAttachment(FirstPersonCamera);
	WeaponRecoil = CreateDefaultSubobject<UWeaponRecoilComponent>(TEXT("WeaponRecoil"));
	Mesh1P = CreateDefaultSubobject<USkeletalMeshComponent>("Mesh1P");
	Mesh1P->SetupAttachment(RecoilPivot);
	Mesh1P->bOnlyOwnerSee = true;
	Mesh1P->bOwnerNoSee = false;
	Mesh1P->bCastDynamicShadow = false;
	Mesh1P->bReceivesDecals = false;
	Mesh1P->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::OnlyTickPoseWhenRendered;
	Mesh1P->PrimaryComponentTick.TickGroup = TG_PrePhysics;

	GetMesh()->bOnlyOwnerSee = false;
	GetMesh()->bOwnerNoSee = true;
	GetMesh()->bReceivesDecals = false;

	Combat = CreateDefaultSubobject<UCombatComponent>("Combat");
	Combat->SetIsReplicated(true);

	HealthComponent = CreateDefaultSubobject<UShooterHealthComponent>("Health");
	HealthComponent->SetIsReplicated(true);
	DamageDirection = CreateDefaultSubobject<UShooterDamageDirectionComponent>(TEXT("DamageDirection"));

	EliminationComponent = CreateDefaultSubobject<UEliminationComponent>("EliminationComponent");
	EliminationComponent->SetIsReplicated(false);

	PlayerNameplate = CreateDefaultSubobject<UPlayerNameplateComponent>(TEXT("PlayerNameplate"));
	PlayerNameplate->SetupAttachment(GetRootComponent());
	PlayerColor = CreateDefaultSubobject<UPlayerColorComponent>(TEXT("PlayerColor"));

	DefaultFieldOfView = 90.f;
	TurningStatus = ETurningInPlace::NotTurning;
	bWeaponFirstReplicated = false;
	bEnableGameActions = true;
}

void AShooterCharacter::PreRegisterAllComponents()
{
	Super::PreRegisterAllComponents();
	if (GetWorld() && GetWorld()->GetNetMode() == NM_Client && GetMesh())
	{
		// Replicated body meshes evaluate their first pose on the animation tick.
		// Running the same graph during packet processing stalls the spawn frame.
		GetMesh()->bUseRefPoseOnInitAnim = true;
	}
}

void AShooterCharacter::OnDeathStarted(AActor* DyingActor, AActor* DeathInstigator)
{
	ReleaseAimForUI();
	StopAimTransition();
	if (auto* ShooterController = Cast<AShooterPlayerController>(GetController()))
		ShooterController->ReleaseHeldCrouch();
	WeaponRecoil->ResetRecoil();
	int32 Index = FMath::RandRange(0, DeathMontages.Num() - 1);
	UAnimMontage* DeathMontage = DeathMontages[Index];
	AShooterPlayerController* VictimController = Cast<AShooterPlayerController>(GetController());
	if (HasAuthority() && IsValid(VictimController))
	{
		if (IsValid(Combat))
		{
			Combat->DestroyInventory();
		}
		if (AShooterGameModeBase* GameMode = Cast<AShooterGameModeBase>(UGameplayStatics::GetGameMode(this)))
		{
			ACharacter* InstigatorCharacter = Cast<ACharacter>(DeathInstigator);
			if (IsValid(InstigatorCharacter))
			{
				APlayerController* InstigatorController = Cast<APlayerController>(InstigatorCharacter->GetController());
				if (IsValid(InstigatorController))
				{
					GameMode->StartPlayerElimination(DeathMontage->GetPlayLength(), this, VictimController, InstigatorController);
				}
			}
		}
	}
	if (GetNetMode() != NM_DedicatedServer)
	{
		DeathEffects(DeathInstigator, DeathMontage);
		if (IsValid(VictimController))
		{
			DisableInput(VictimController);
			if (IsLocallyControlled())
			{
				VictimController->bPawnAlive = false;
			}
		}
	}
	GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
	GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_Weapon, ECR_Ignore);
	GetMesh()->SetCollisionResponseToChannel(ECC_Weapon, ECR_Ignore);
}

void AShooterCharacter::BeginPlay()
{
	Super::BeginPlay();
	if (HasAuthority())
	{
		// Server pellet traces use the animated physics bodies, including on a
		// dedicated server and on a listen host whose own body is never drawn.
		GetMesh()->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
	}
    CameraSettings = URushlineUserSettings::GetRushlineUserSettings();
    if (CameraSettings.IsValid()) CameraSettings->OnPreferencesChanged.AddUniqueDynamic(this, &ThisClass::ApplyCameraPreferences);
    ApplyCameraPreferences();
	WeaponRecoil->SetVisualPivot(RecoilPivot);

	if (IsValid(HealthComponent))
	{
		HealthComponent->OnDeathStarted.AddDynamic(this, &AShooterCharacter::OnDeathStarted);
	}
	AShooterPlayerController* VictimController = Cast<AShooterPlayerController>(GetController());
	if (IsLocallyControlled() && IsValid(VictimController))
	{
		VictimController->bPawnAlive = true;
	}
	StartingAimRotation = FRotator(0.f, GetBaseAimRotation().Yaw, 0.f);

	if (IsValid(Combat) && IsValid(EliminationComponent) && HasAuthority())
	{
		Combat->OnRoundReported.AddDynamic(EliminationComponent, &UEliminationComponent::OnRoundReported);
	}
	FTimerDelegate InitializeWidgetsDelegate;
	InitializeWidgetsDelegate.BindWeakLambda(this, [this]
	{
		if (IsValid(Combat) && IsLocallyControlled())
		{
			Combat->InitializeWeaponWidgets();
		}
	});
	GetWorldTimerManager().SetTimer(InitiializeWidgets_Timer, InitializeWidgetsDelegate, 0.5f, false);
	PlayerColor->InitializePresentation(GetMesh(), Mesh1P);
	if (IsValid(HealthComponent) && GetNetMode() != NM_DedicatedServer)
	{
		HealthComponent->OnSpawnProtectionChanged.AddUObject(this, &ThisClass::UpdateSpawnProtectionGlow);
		// Initial replication may arrive before BeginPlay and player-colour material setup.
		UpdateSpawnProtectionGlow(HealthComponent->IsSpawnProtected());
	}
}

void AShooterCharacter::UpdateSpawnProtectionGlow(bool bProtected)
{
	if (GetNetMode() == NM_DedicatedServer) return;
	static const FName StrengthParameter(TEXT("SpawnProtectionGlowStrength"));
	static const FName ColorParameter(TEXT("SpawnProtectionGlowColor"));
	const float Strength = bProtected && FMath::IsFinite(SpawnProtectionGlowStrength)
		? FMath::Max(0.f, SpawnProtectionGlowStrength) : 0.f;
	for (USkeletalMeshComponent* CharacterMesh : {GetMesh(), Mesh1P.Get()})
	{
		if (!CharacterMesh) continue;
		for (int32 Index = 0; Index < CharacterMesh->GetNumMaterials(); ++Index)
		{
			UMaterialInterface* Material = CharacterMesh->GetMaterial(Index);
			float ExistingStrength = 0.f;
			// Preserve custom replacements that do not support this effect.
			if (!Material || !Material->GetScalarParameterValue(FMaterialParameterInfo(StrengthParameter), ExistingStrength)) continue;
			auto* MID = Cast<UMaterialInstanceDynamic>(Material);
			if (!MID && Strength > 0.f) MID = CharacterMesh->CreateDynamicMaterialInstance(Index);
			if (!MID) continue;
			// Reuse the colour/death-effects MID. Late colour setup copies these runtime overrides.
			if (Strength > 0.f) MID->SetVectorParameterValue(ColorParameter, SpawnProtectionGlowColor);
			MID->SetScalarParameterValue(StrengthParameter, Strength);
		}
	}
}

void AShooterCharacter::OnPlayerStateChanged(APlayerState* NewPlayerState, APlayerState* OldPlayerState)
{
	Super::OnPlayerStateChanged(NewPlayerState, OldPlayerState);
	if (PlayerColor) PlayerColor->BindPlayerState(Cast<AMatchPlayerState>(NewPlayerState));
}

void AShooterCharacter::SetupPlayerInputComponent(UInputComponent* PlayerInputComponent)
{
	Super::SetupPlayerInputComponent(PlayerInputComponent);

	UEnhancedInputComponent* ShooterInputComponent = CastChecked<UEnhancedInputComponent>(PlayerInputComponent);
	
	ShooterInputComponent->BindAction(CycleWeaponAction, ETriggerEvent::Started, this, &AShooterCharacter::Input_CycleWeapon);
	if (MeleeAction) ShooterInputComponent->BindAction(MeleeAction, ETriggerEvent::Started, this, &ThisClass::Input_Melee);
	if (SelectPistolAction) ShooterInputComponent->BindAction(SelectPistolAction, ETriggerEvent::Started, this, &ThisClass::Input_SelectWeapon, ShooterTags::TAG_WeaponType_Pistol.GetTag());
	if (SelectRifleAction) ShooterInputComponent->BindAction(SelectRifleAction, ETriggerEvent::Started, this, &ThisClass::Input_SelectWeapon, ShooterTags::TAG_WeaponType_Rifle.GetTag());
	if (SelectShotgunAction) ShooterInputComponent->BindAction(SelectShotgunAction, ETriggerEvent::Started, this, &ThisClass::Input_SelectWeapon, ShooterTags::TAG_WeaponType_Shotgun.GetTag());
	ShooterInputComponent->BindAction(FireWeaponAction, ETriggerEvent::Started, this, &AShooterCharacter::Input_FireWeapon_Pressed);
	ShooterInputComponent->BindAction(FireWeaponAction, ETriggerEvent::Completed, this, &AShooterCharacter::Input_FireWeapon_Released);
	ShooterInputComponent->BindAction(ReloadWeaponAction, ETriggerEvent::Started, this, &AShooterCharacter::Input_ReloadWeapon);
	ShooterInputComponent->BindAction(AimAction, ETriggerEvent::Started, this, &AShooterCharacter::Input_Aim_Pressed);
	ShooterInputComponent->BindAction(AimAction, ETriggerEvent::Completed, this, &AShooterCharacter::Input_Aim_Released);
    ShooterInputComponent->BindAction(AimAction, ETriggerEvent::Canceled, this, &AShooterCharacter::ReleaseAimForUI);
}

void AShooterCharacter::PossessedBy(AController* NewController)
{
	Super::PossessedBy(NewController);
	if (IsValid(Combat))
	{
		Combat->SpawnDefaultInventory();
	}
	APlayerController* PlayerController = Cast<APlayerController>(NewController);
	if (IsValid(PlayerController))
	{
		EnableInput(PlayerController);
	}
    ApplyCameraPreferences();
}

void AShooterCharacter::PawnClientRestart()
{
    Super::PawnClientRestart();
    ApplyCameraPreferences();
}

void AShooterCharacter::ApplyCameraPreferences()
{
    const auto* Settings = URushlineUserSettings::GetRushlineUserSettings();
    if (!Settings || !IsLocallyControlled() || !FirstPersonCamera) return;
    const float NewFOV = Settings->GetAppliedPreferences().BaseFOV;
    if (FMath::IsNearlyEqual(NewFOV, DefaultFieldOfView)) return;
    // The Blueprint timeline reads DefaultFieldOfView on every update. Preserve
    // its current blend instead of interrupting ADS or leaving the old hip FOV.
    const float Alpha = GetRecoilADSAlpha();
    DefaultFieldOfView = NewFOV;
    const float AimFOV = Combat && Combat->CurrentWeapon ? Combat->CurrentWeapon->AimFieldOfView : NewFOV;
    FirstPersonCamera->SetFieldOfView(FMath::Lerp(NewFOV, AimFOV, Alpha));
}

void AShooterCharacter::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

	FVector Velocity = GetVelocity();
	Velocity.Z = 0.f;
	float Speed = Velocity.Size();
	bool bIsInAir = GetCharacterMovement()->IsFalling();
	if (Speed == 0.f && !bIsInAir) // standing still, not jumping
	{
		FRotator CurrentAimRotation = FRotator(0.f, GetBaseAimRotation().Yaw, 0.f);
		FRotator DeltaAimRotation = UKismetMathLibrary::NormalizedDeltaRotator(CurrentAimRotation, StartingAimRotation);
		AO_Yaw = DeltaAimRotation.Yaw;
		if (TurningStatus == ETurningInPlace::NotTurning)
		{
			InterpAO_Yaw = AO_Yaw;
		}
		TurnInPlace(DeltaTime);
	}
	if (Speed > 0.f || bIsInAir) // running, or jumping
	{
		StartingAimRotation = FRotator(0.f, GetBaseAimRotation().Yaw, 0.f);
		AO_Yaw = 0.f;
		bUseControllerRotationYaw = true;
		
		FRotator AimRotation = GetBaseAimRotation();
		FRotator MovementRotation = UKismetMathLibrary::MakeRotFromX(GetVelocity());
		MovementOffsetYaw = UKismetMathLibrary::NormalizedDeltaRotator(MovementRotation,AimRotation).Yaw;
		TurningStatus = ETurningInPlace::NotTurning;
	}

	if (IsValid(Combat) && IsValid(Combat->CurrentWeapon) && IsValid(Combat->CurrentWeapon->GetMesh3P()))
	{
		FABRIK_SocketTransform = Combat->CurrentWeapon->GetMesh3P()->GetSocketTransform(FName("FABRIK_Socket"), RTS_World);
		FVector OutLocation;
		FRotator OutRotation;
		GetMesh()->TransformToBoneSpace(FName("hand_r"), FABRIK_SocketTransform.GetLocation(), FABRIK_SocketTransform.GetRotation().Rotator(), OutLocation, OutRotation);
		FABRIK_SocketTransform.SetLocation(OutLocation);
		FABRIK_SocketTransform.SetRotation(OutRotation.Quaternion());
	}

	AO_Yaw *= -1.f;
}

void AShooterCharacter::OnRep_PlayerState()
{
	Super::OnRep_PlayerState();
}

void AShooterCharacter::BeginDestroy()
{
	Super::BeginDestroy();

	if (IsValid(Combat))
	{
		Combat->DestroyInventory();
	}
}

void AShooterCharacter::UnPossessed()
{
	ReleaseAimForUI();
	StopAimTransition();
	WeaponRecoil->ResetRecoil();
	if (IsValid(Combat))
	{
		Combat->DestroyInventory();
	}
	Super::UnPossessed();
}

void AShooterCharacter::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    if (CameraSettings.IsValid()) CameraSettings->OnPreferencesChanged.RemoveDynamic(this, &ThisClass::ApplyCameraPreferences);
	GetWorldTimerManager().ClearTimer(InitiializeWidgets_Timer);
	if (HealthComponent) HealthComponent->OnSpawnProtectionChanged.RemoveAll(this);
	WeaponRecoil->ResetRecoil();
	Super::EndPlay(EndPlayReason);
}

float AShooterCharacter::GetRecoilADSAlpha() const
{
	if (!Combat || !Combat->CurrentWeapon || !FirstPersonCamera) return 0.f;
	const float FOVRange = DefaultFieldOfView - Combat->CurrentWeapon->AimFieldOfView;
	return FOVRange > KINDA_SMALL_NUMBER
		? FMath::Clamp((DefaultFieldOfView - FirstPersonCamera->FieldOfView) / FOVRange, 0.f, 1.f)
		: (Combat->bAiming ? 1.f : 0.f);
}

void AShooterCharacter::TurnInPlace(float DeltaTime)
{
	if (AO_Yaw > 90.f)
	{
		TurningStatus = ETurningInPlace::Right;
	}
	else if (AO_Yaw < -90.f)
	{
		TurningStatus = ETurningInPlace::Left;
	}
	if (TurningStatus != ETurningInPlace::NotTurning)
	{
		InterpAO_Yaw = FMath::FInterpTo(InterpAO_Yaw, 0.f, DeltaTime, 4.f);
		AO_Yaw = InterpAO_Yaw;
		if (FMath::Abs(AO_Yaw) < 5.f)
		{
			TurningStatus = ETurningInPlace::NotTurning;
			StartingAimRotation = FRotator(0.f, GetBaseAimRotation().Yaw, 0.f);
		}
	}
}

FName AShooterCharacter::GetWeaponAttachPoint_Implementation(const FGameplayTag& WeaponType) const
{
	checkf(Combat->WeaponData, TEXT("No Weapon Data Asset - Please fill out BP_ShooterCharacter"));
	return Combat->WeaponData->GripPoints.FindChecked(WeaponType);
}

USkeletalMeshComponent* AShooterCharacter::GetSpecifcPawnMesh_Implementation(bool WantFirstPerson) const
{
	return WantFirstPerson == true ? Mesh1P.Get() : GetMesh();
}

USkeletalMeshComponent* AShooterCharacter::GetPawnMesh_Implementation() const
{
	return IsLocalFirstPerson() ? Mesh1P.Get() : GetMesh();
}

bool AShooterCharacter::IsFirstPerson_Implementation() const
{
	return IsLocalFirstPerson();
}

bool AShooterCharacter::DoDamage_Implementation(float DamageAmount, AActor* DamageInstigator)
{
	if (!HasAuthority() || !IsValid(HealthComponent) || !FMath::IsFinite(DamageAmount) || DamageAmount <= 0.f) return false;

	const float PreviousHealth = HealthComponent->GetHealth();
	const bool bLethal = HealthComponent->ChangeHealthByAmount(-DamageAmount, DamageInstigator);
	if (HealthComponent->GetHealth() < PreviousHealth && !HitReacts.IsEmpty())
	{
		const int32 MontageSelection = FMath::RandRange(0, HitReacts.Num() - 1);
		Multicast_HitReact(MontageSelection);
	}
	return bLethal;
}

void AShooterCharacter::AddAmmo_Implementation(const FGameplayTag& WeaponType, int32 AmmoAmount)
{
	if (HasAuthority() && IsValid(Combat))
	{
		Combat->AddAmmo(WeaponType, AmmoAmount);
	}
}

AWeapon* AShooterCharacter::GetCurrentWeapon_Implementation()
{
	if (!IsValid(Combat)) return nullptr;
	return Combat->CurrentWeapon;
}

int32 AShooterCharacter::GetCarriedAmmo_Implementation()
{
	if (!IsValid(Combat)) return -1;
	return Combat->CarriedAmmo;
}

void AShooterCharacter::InitializeWidgets_Implementation()
{
	if (!IsValid(Combat)) return;
	return Combat->InitializeWeaponWidgets();
}

void AShooterCharacter::Multicast_HitReact_Implementation(int32 MontageIndex)
{
	if (GetNetMode() != NM_DedicatedServer && !IsLocallyControlled() && !(Combat && Combat->IsMeleeActive()))
	{
		GetMesh()->GetAnimInstance()->Montage_Play(HitReacts[MontageIndex]);
	}
}

FRotator AShooterCharacter::GetFixedAimRotation() const
{
	FRotator AimRotation = GetBaseAimRotation();
	if (AimRotation.Pitch > 90.f && !IsLocallyControlled())
	{
		// map pitch from [270, 360) to [-90, 0)
		const FVector2D InRange(270.f, 360.f);
		const FVector2D OutRange(-90.f, 0.f);
		AimRotation.Pitch = FMath::GetMappedRangeValueClamped(InRange, OutRange, AimRotation.Pitch);
	}
	return AimRotation;
}

bool AShooterCharacter::IsLocalFirstPerson() const
{
	return IsValid(Controller) && Controller->IsLocalPlayerController();
}

void AShooterCharacter::Input_CycleWeapon()
{
	if (!bEnableGameActions) return;
	Combat->Initiate_CycleWeapon();
}

void AShooterCharacter::Input_SelectWeapon(FGameplayTag WeaponType)
{
	if (bEnableGameActions) Combat->SelectWeaponType(WeaponType);
}

void AShooterCharacter::Notify_ReloadWeapon_Implementation()
{
	Combat->Notify_ReloadWeapon();
}

void AShooterCharacter::Input_FireWeapon_Pressed()
{
	if (!bEnableGameActions) return;
	Combat->Initiate_FireWeapon_Pressed();
}

void AShooterCharacter::Input_FireWeapon_Released()
{
	if (!bEnableGameActions) return;
	Combat->Initiate_FireWeapon_Released();
}

void AShooterCharacter::Input_Melee()
{
	const auto* PC = Cast<AShooterPlayerController>(GetController());
	if (bEnableGameActions && PC && PC->CanUseWeaponInput()) Combat->InitiateMelee();
}

void AShooterCharacter::Input_ReloadWeapon()
{
	if (!bEnableGameActions) return;
	Combat->Initiate_ReloadWeapon();
}

void AShooterCharacter::Input_Aim_Pressed()
{
	if (!bEnableGameActions) return;
    const auto* ShooterController = Cast<AShooterPlayerController>(GetController());
    if (ShooterController && !ShooterController->CanUseWeaponInput()) return;
    const auto* Settings = URushlineUserSettings::GetRushlineUserSettings();
    const bool bToggle = Settings && Settings->GetAppliedPreferences().bToggleAim;
    bReleaseAimOnKeyUp = !bToggle;
    if (bToggle && Combat->bAiming)
    {
        ReleaseAimForUI();
        return;
    }
    if (Combat->IsMeleeActive()) return;
    Combat->Initiate_AimPressed();
    OnAim(true);
}

void AShooterCharacter::Input_Aim_Released()
{
    if (bReleaseAimOnKeyUp) ReleaseAimForUI();
}

void AShooterCharacter::ReleaseAimForUI()
{
    bReleaseAimOnKeyUp = true;
	// Cleanup can run during preparation, menu entry and travel, including more than once.
	// Do not start Blueprint camera/reticle work when no aim is active.
	if (!IsValid(Combat) || !Combat->bAiming) return;
	Combat->Initiate_AimReleased();
	OnAim(false);
}

void AShooterCharacter::StopAimTransition()
{
	// The saved Blueprint's ADS timeline reads CurrentWeapon on every update.
	// Stop only that timeline before inventory destruction; death effects use other timelines.
	if (const auto* Property = FindFProperty<FObjectPropertyBase>(GetClass(), TEXT("AimTimeline")))
		if (auto* Timeline = Cast<UTimelineComponent>(Property->GetObjectPropertyValue_InContainer(this)))
			Timeline->Stop();
	FirstPersonCamera->SetFieldOfView(DefaultFieldOfView);
}

void AShooterCharacter::Initiate_Crouch_Implementation()
{
	GetCharacterMovement()->bWantsToCrouch = !GetCharacterMovement()->bWantsToCrouch;
}

void AShooterCharacter::Initiate_Jump_Implementation()
{
	if (GetCharacterMovement()->bWantsToCrouch)
	{
		GetCharacterMovement()->bWantsToCrouch = false;
	}
	else
	{
		Jump();
	}
}

bool AShooterCharacter::IsDeadOrDying_Implementation()
{
	if (IsValid(HealthComponent))
	{
		return HealthComponent->IsDeadOrDying();
	}
	return true;
}

void AShooterCharacter::WeaponReplicated_Implementation()
{
	if (!bWeaponFirstReplicated)
	{
		bWeaponFirstReplicated = true;
		OnWeaponFirstReplicated.Broadcast(Combat->CurrentWeapon);
	}
}

void AShooterCharacter::EnableGameActions_Implementation(bool bEnable)
{
	bEnableGameActions = bEnable;
	
	if (!bEnable)
	{
		if (auto* ShooterController = Cast<AShooterPlayerController>(GetController()))
			ShooterController->ReleaseHeldCrouch();
		WeaponRecoil->ResetRecoil();
		if (IsValid(Combat))
        {
            Combat->Initiate_FireWeapon_Released();
            ReleaseAimForUI();
        }
	}
		
}





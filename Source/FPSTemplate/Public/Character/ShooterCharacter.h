// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "GameplayTagContainer.h"
#include "Interfaces/PlayerInterface.h"
#include "ShooterTypes/ShooterTypes.h"
#include "ShooterCharacter.generated.h"

class UEliminationComponent;
class UShooterHealthComponent;
class UShooterOverlay;
class UShooterHUDComponent;
class USpringArmComponent;
class UCameraComponent;
class UWeaponData;
class AWeapon;
class UCombatComponent;
class UShooterDamageDirectionComponent;
class UInputAction;
class UPlayerNameplateComponent;
class UWeaponRecoilComponent;
class UPlayerColorComponent;
class URushlineUserSettings;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FWeaponFirstReplicated, AWeapon*, Weapon);

UCLASS()
class FPSTEMPLATE_API AShooterCharacter : public ACharacter, public IPlayerInterface
{
	GENERATED_BODY()
    friend class FMouseSettingsTest;
    void StopAimTransition();

public:
	AShooterCharacter();
	virtual void PreRegisterAllComponents() override;
	virtual void SetupPlayerInputComponent(class UInputComponent* PlayerInputComponent) override;
	virtual void PossessedBy(AController* NewController) override;
    virtual void PawnClientRestart() override;
    UFUNCTION() void ApplyCameraPreferences();
	virtual void Tick(float DeltaTime) override;
	virtual void OnRep_PlayerState() override;
	virtual void BeginDestroy() override;
	virtual void UnPossessed() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	UWeaponRecoilComponent* GetWeaponRecoil() const { return WeaponRecoil; }
	float GetRecoilADSAlpha() const;
	bool AreGameActionsEnabled() const { return bEnableGameActions; }

	FRotator StartingAimRotation;

	UPROPERTY(BlueprintReadOnly)
	float AO_Yaw;
	
	float InterpAO_Yaw;

	UPROPERTY(BlueprintReadOnly)
	float MovementOffsetYaw;

	UPROPERTY(BlueprintReadOnly)
	FTransform FABRIK_SocketTransform;

	UPROPERTY(BlueprintReadOnly)
	ETurningInPlace TurningStatus;

	void TurnInPlace(float DeltaTime);

	/** PlayerInterface */
	virtual FName GetWeaponAttachPoint_Implementation(const FGameplayTag& WeaponType) const override;
	virtual USkeletalMeshComponent* GetSpecifcPawnMesh_Implementation(bool WantFirstPerson) const override;
	virtual USkeletalMeshComponent* GetPawnMesh_Implementation() const override;
	virtual bool IsFirstPerson_Implementation() const override;
	virtual bool DoDamage_Implementation(float DamageAmount, AActor* DamageInstigator) override;
	virtual void AddAmmo_Implementation(const FGameplayTag& WeaponType, int32 AmmoAmount) override;
	virtual AWeapon* GetCurrentWeapon_Implementation() override;
	virtual int32 GetCarriedAmmo_Implementation() override;
	virtual void InitializeWidgets_Implementation() override;
	virtual void Notify_ReloadWeapon_Implementation() override;
	virtual void Initiate_Crouch_Implementation() override;
	virtual void Initiate_Jump_Implementation() override;
	virtual bool IsDeadOrDying_Implementation() override;
	virtual void WeaponReplicated_Implementation() override;
	virtual void EnableGameActions_Implementation(bool bEnable) override;
	/** <end> PlayerInterface */

	UFUNCTION(BlueprintCallable)
	FRotator GetFixedAimRotation() const;
    void ReleaseAimForUI();

	bool bWeaponFirstReplicated;

	UPROPERTY(BlueprintAssignable)
	FWeaponFirstReplicated OnWeaponFirstReplicated;
	
protected:
	virtual void BeginPlay() override;
	virtual void OnPlayerStateChanged(APlayerState* NewPlayerState, APlayerState* OldPlayerState) override;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Aiming")
	float DefaultFieldOfView;

	/** Brightness of the protective rim. Zero hides the indicator without changing immunity. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Spawn Protection", meta=(ClampMin="0.0", UIMax="5.0"))
	float SpawnProtectionGlowStrength = 2.f;

	/** Shared protection colour; the player's assigned surface colour remains unchanged. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Spawn Protection", meta=(HideAlphaChannel))
	FLinearColor SpawnProtectionGlowColor = FLinearColor(0.35f, 0.75f, 1.f);
	
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Death")
	TArray<TObjectPtr<UAnimMontage>> DeathMontages;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "HitReact")
	TArray<TObjectPtr<UAnimMontage>> HitReacts;
	
	UFUNCTION(BlueprintImplementableEvent)
	void OnAim(bool bIsAiming);
	
	UFUNCTION(BlueprintImplementableEvent)
	void DeathEffects(AActor* DeathInstigator, UAnimMontage* DeathMontage);
	
	UFUNCTION(NetMulticast, Reliable)
	void Multicast_HitReact(int32 MontageIndex);
	
private:
    TWeakObjectPtr<URushlineUserSettings> CameraSettings;
	void Input_CycleWeapon();
	void Input_SelectWeapon(FGameplayTag WeaponType);
	void Input_FireWeapon_Pressed();
	void Input_FireWeapon_Released();
	void Input_ReloadWeapon();
	void Input_Melee();
	void Input_Aim_Pressed();
	void Input_Aim_Released();
    bool bReleaseAimOnKeyUp = true;
	bool IsLocalFirstPerson() const;
	void UpdateSpawnProtectionGlow(bool bProtected);
	
	UFUNCTION()
	void OnDeathStarted(AActor* DyingActor, AActor* DeathInstigator);
	
	/** 1st person view */
	UPROPERTY(VisibleDefaultsOnly, BlueprintReadOnly, Category = Mesh, meta = (AllowPrivateAccess = "true"))
	TObjectPtr<USkeletalMeshComponent> Mesh1P;

	UPROPERTY(VisibleDefaultsOnly, BlueprintReadOnly, Category="Recoil", meta=(AllowPrivateAccess="true"))
	TObjectPtr<USceneComponent> RecoilPivot;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Recoil", meta=(AllowPrivateAccess="true"))
	TObjectPtr<UWeaponRecoilComponent> WeaponRecoil;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UCombatComponent> Combat;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UShooterHealthComponent> HealthComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Damage Direction", meta=(AllowPrivateAccess="true"))
	TObjectPtr<UShooterDamageDirectionComponent> DamageDirection;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UEliminationComponent> EliminationComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="UI", meta=(AllowPrivateAccess="true"))
	TObjectPtr<UPlayerNameplateComponent> PlayerNameplate;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Player Colors", meta=(AllowPrivateAccess="true"))
	TObjectPtr<UPlayerColorComponent> PlayerColor;

	UPROPERTY(VisibleDefaultsOnly, BlueprintReadOnly, meta = (AllowPrivateAccess = "true"))
	TObjectPtr<USpringArmComponent> SpringArm;

	UPROPERTY(VisibleDefaultsOnly, BlueprintReadOnly, meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UCameraComponent> FirstPersonCamera;

	UPROPERTY(EditAnywhere, Category="Input")
	TObjectPtr<UInputAction> CycleWeaponAction;

	UPROPERTY(EditDefaultsOnly, Category="Input")
	TObjectPtr<UInputAction> SelectPistolAction;

	UPROPERTY(EditDefaultsOnly, Category="Input")
	TObjectPtr<UInputAction> SelectRifleAction;

	UPROPERTY(EditDefaultsOnly, Category="Input")
	TObjectPtr<UInputAction> SelectShotgunAction;

	UPROPERTY(EditDefaultsOnly, Category="Input")
	TObjectPtr<UInputAction> MeleeAction;

	UPROPERTY(EditAnywhere, Category="Input")
	TObjectPtr<UInputAction> FireWeaponAction;

	UPROPERTY(EditAnywhere, Category="Input")
	TObjectPtr<UInputAction> ReloadWeaponAction;

	UPROPERTY(EditAnywhere, Category="Input")
	TObjectPtr<UInputAction> AimAction;
	
	FTimerHandle InitiializeWidgets_Timer;
	
	bool bEnableGameActions;
};


// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Combat/CartridgeImpact.h"
#include "GameplayTagContainer.h"
#include "ShooterTypes/ShooterTypes.h"
#include "Animation/AnimNotifies/AnimNotify.h"
#include "CombatComponent.generated.h"

UENUM()
enum class ECombatAction : uint8 { Reload, Equip, Melee };

class UAudioComponent;
class UAnimNotify_WeaponReloadSound;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FReticleChangedDelegate, UMaterialInstanceDynamic*, ReticleDynMatInst, const FReticleParams&, ReticleParams, bool, bCurrentlyTargetingPlayer);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FAmmoCounterChangedDelegate, UMaterialInstanceDynamic*, AmmoCounterDynMatInst, int32, RoundsCurrent, int32, RoundsMax);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FTargetingPlayerStatusChangedDelegate, bool, bIsTargetingPlayer);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FRoundFiredDelegate, int32, RoundsCurrent, int32, RoundsMax, int32, RoundsCarried);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FAimingStatusChangedDelegate, bool, bIsAiming);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FCarriedAmmoChangedDelegate, UMaterialInstanceDynamic*, WeaponIconDynMatInst, int32, InCarriedAmmo, int32, RoundsInWeapon);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_FiveParams(FRoundReportedDelegate, AActor*, Attacker, AActor*, Victim, bool, bHit, bool, bHeadShot, bool, bLethal);

class UShooterOverlay;
class UWeaponData;
namespace ReleaseValidation { class FFlow; }
namespace DamageDirectionPIE { class FFlow; }

UCLASS( ClassGroup=(Custom), meta=(BlueprintSpawnableComponent) )
class FPSTEMPLATE_API UCombatComponent : public UActorComponent
{
	GENERATED_BODY()
	friend class ReleaseValidation::FFlow;
	friend class DamageDirectionPIE::FFlow;
	friend class FShotgunAuthorityTest;

public:	
	UCombatComponent();

	void InitiateMelee();
	bool IsMeleeActive() const;
	void Initiate_CycleWeapon();
	void SelectWeaponType(FGameplayTag Type);
	void Notify_ReloadWeapon();
	void PlayReloadSound(const UAnimNotify_WeaponReloadSound* Cue, const FBranchingPointNotifyPayload& Payload);
	void Initiate_FireWeapon_Pressed();
	void Initiate_FireWeapon_Released();
	void Initiate_ReloadWeapon();
	void Initiate_AimPressed();
	void Initiate_AimReleased();

	UFUNCTION(BlueprintImplementableEvent)
	void OnAim(bool bIsAiming);	
	
	UFUNCTION(BlueprintPure, Category = "Shooter|Health")
	static UCombatComponent* FindCombatComponent(const AActor* Actor) { return (Actor ? Actor->FindComponentByClass<UCombatComponent>() : nullptr); }
	
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	void AddAmmo(FGameplayTag WeaponType, int32 AmmoAmount);
	void InitializeWeaponWidgets() const;
	void SpawnDefaultInventory();
	AWeapon* GrantPickupWeapon(TSubclassOf<AWeapon> WeaponClass);
	void RetirePickupWeapon(AWeapon* Weapon);
	void DestroyInventory();
	
	UPROPERTY(BlueprintReadOnly, Replicated)
	bool bAiming;

	UPROPERTY(BlueprintAssignable, Category=Combat)
	FReticleChangedDelegate OnReticleChanged;

	UPROPERTY(BlueprintAssignable, Category=Combat)
	FAmmoCounterChangedDelegate OnAmmoCounterChanged;

	UPROPERTY(BlueprintAssignable, Category=Combat)
	FTargetingPlayerStatusChangedDelegate OnTargetingPlayerStatusChanged;

	UPROPERTY(BlueprintAssignable, Category=Combat)
	FRoundFiredDelegate OnRoundFired;

	UPROPERTY(BlueprintAssignable, Category=Combat)
	FAimingStatusChangedDelegate OnAimingStatusChanged;

	UPROPERTY(BlueprintAssignable, Category=Combat)
	FCarriedAmmoChangedDelegate OnCarriedAmmoChanged;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Weapon")
	TObjectPtr<UWeaponData> WeaponData;
	
	UPROPERTY(ReplicatedUsing = OnRep_CarriedAmmo)
	int32 CarriedAmmo;

	TMap<FGameplayTag, int32> CarriedAmmoMap;
	
	UPROPERTY(EditDefaultsOnly, Category = Inventory)
	TArray<TSubclassOf<AWeapon>> DefaultInventoryClasses;
	
	UPROPERTY(Transient, Replicated)
	TArray<AWeapon*> Inventory;
	
	UPROPERTY(Transient, ReplicatedUsing = OnRep_CurrentWeapon, BlueprintReadOnly)
	TObjectPtr<AWeapon> CurrentWeapon;
	
	UPROPERTY(EditDefaultsOnly)
	float TraceLength;
	
	UPROPERTY(BlueprintReadOnly)
	FPlayerHitResult Local_PlayerHitResult;

	UPROPERTY(BlueprintAssignable)
	FRoundReportedDelegate OnRoundReported;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

private:
	bool CanHearReload() const;
	void StopReloadSounds();
	TArray<TWeakObjectPtr<UAudioComponent>, TInlineAllocator<3>> ActiveReloadSounds;

	void SetCurrentWeapon(AWeapon* NewWeapon, AWeapon* LastWeapon = nullptr);
	void AddWeapon(AWeapon* Weapon);
	void EquipWeapon(AWeapon* Weapon);
	void RequestWeaponSwitch(AWeapon* Target);
	void FireTimerFinished();	
	void Local_Aim(bool bPressed);
	bool GetReticleRay(FVector& OutStart, FVector& OutDirection) const;
	bool HitScanTrace(float SweepRadius, FHitResult& OutHit, FVector& OutStart);
	bool CanFireLocally() const;
	
	UFUNCTION(Server, Reliable)
	void ServerSwitchWeapon(AWeapon* From, AWeapon* Target);

	UFUNCTION(NetMulticast, Reliable)
	void MulticastStartWeaponAction(AWeapon* From, AWeapon* SwitchTarget, uint32 Serial, ECombatAction Kind);

	UFUNCTION()
	void HandleActionMarker(FName Name, const FBranchingPointNotifyPayload& Payload);

	UFUNCTION(NetMulticast, Reliable)
	void MulticastFinishWeaponAction(uint32 Serial, bool bInterrupted);

	UFUNCTION(Client, Reliable)
	void ClientActionRejected();

	struct FWeaponAction
	{
		uint32 Serial = 0;
		ECombatAction Kind = ECombatAction::Reload;
		bool bCommitted = false;
		TWeakObjectPtr<AWeapon> From;
		TWeakObjectPtr<AWeapon> Target;
		TWeakObjectPtr<UAnimInstance> Body;
		TWeakObjectPtr<UAnimMontage> Montage;
		int32 InstanceID = INDEX_NONE;
		TArray<const UAnimNotify*, TInlineAllocator<3>> PlayedSounds;
	};
	FWeaponAction Action;
	uint32 LastActionSerial = 0;
	bool bAwaitingAction = false;
	ECombatAction RequestedAction = ECombatAction::Reload;
	void StartWeaponAction(AWeapon* From, AWeapon* SwitchTarget, ECombatAction Kind);
	TWeakObjectPtr<UAnimMontage> PredictedMelee;
	bool bMeleeBuffered = false;
	FTimerHandle MeleeRecoveryTimer;
	void FinishMeleeRecovery(uint32 Serial);
	UFUNCTION(Server, Reliable)
	void ServerMelee(AWeapon* RequestedWeapon);
	UFUNCTION(Client, Reliable)
	void ClientRejectMelee();
	void ResolveMelee();
	UFUNCTION(NetMulticast, Unreliable)
	void MulticastMeleeImpact(FVector_NetQuantize Location);
	void ClearWeaponAction(bool bStopMontages);
	void OnActionBlendingOut(UAnimMontage* Montage, bool bInterrupted, uint32 Serial);
	void OnActionEnded(UAnimMontage* Montage, bool bInterrupted, uint32 Serial);
	void CommitReload();

	void Local_FireWeapon();

	UFUNCTION(Server, Reliable)
	void ServerFireCartridge(AWeapon* FiredWeapon, uint32 Serial, FVector_NetQuantizeNormal Aim);
	void ResolveCartridge(AWeapon* FiredWeapon, const FVector& Direction, int32 Seed);

	UFUNCTION(Client, Reliable)
	void ClientCartridgeAmmo(AWeapon* FiredWeapon, uint32 Serial, int32 ServerAmmo);

	UFUNCTION(NetMulticast, Reliable)
	void MulticastCartridgeEffects(AWeapon* FiredWeapon, const TArray<struct FCartridgeImpact>& Impacts);

	uint32 LocalCartridgeSerial = 0;
	uint32 ServerCartridgeSerial = 0;
	FRandomStream CartridgeSeeds;
	double NextServerCartridgeTime = 0.;
	TMap<uint32, TWeakObjectPtr<AWeapon>> PendingCartridges;

	UFUNCTION(Server, Reliable)
	void Server_FireWeapon(const FVector_NetQuantize& TraceStart, const FHitResult& Impact, bool bScoredHit, bool bHeadShot);

	UFUNCTION(NetMulticast, Reliable)
	void Multicast_FireWeapon(const FHitResult& Impact, int32 AuthAmmo);

	UFUNCTION(Server, Reliable)
	void Server_ReloadWeapon(AWeapon* RequestedWeapon);

	UFUNCTION(Client, Reliable)
	void Client_ReloadWeapon(AWeapon* Weapon, uint32 Serial, int32 NewWeaponAmmo, int32 NewCarriedAmmo);

	UFUNCTION(Server, Reliable)
	void Server_Aim(bool bPressed);

	UFUNCTION()
	void OnRep_CurrentWeapon(AWeapon* LastWeapon);

	UFUNCTION()
	void OnRep_CarriedAmmo();
	
	bool bTriggerPressed;
	FTimerHandle FireTimer;
	double NextLocalFireTime = 0.;

};

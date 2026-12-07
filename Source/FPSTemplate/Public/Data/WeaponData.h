// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "Engine/DataAsset.h"
#include "WeaponData.generated.h"

class USoundBase;
class USoundAttenuation;

USTRUCT(BlueprintType)
struct FPlayerAnims
{
	GENERATED_BODY()

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly)
	TObjectPtr<UAnimSequence> IdleAnim = nullptr;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly)
	TObjectPtr<UAnimSequence> AimIdleAnim = nullptr;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly)
	TObjectPtr<UAnimSequence> CrouchIdleAnim = nullptr;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly)
	TObjectPtr<UAnimSequence> SprintAnim = nullptr;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly)
	TObjectPtr<UBlendSpace> AimOffset_Hip = nullptr;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly)
	TObjectPtr<UBlendSpace> AimOffset_Aim = nullptr;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly)
	TObjectPtr<UBlendSpace> Strafe_Standing = nullptr;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly)
	TObjectPtr<UBlendSpace> Strafe_Crouching = nullptr;
	
};

USTRUCT(BlueprintType)
struct FMontageData
{
	GENERATED_BODY()

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly)
	TObjectPtr<UAnimMontage> EquipMontage = nullptr;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly)
	TObjectPtr<UAnimMontage> ReloadMontage = nullptr;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly)
	TObjectPtr<UAnimMontage> FireMontage = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	TObjectPtr<UAnimMontage> MeleeMontage = nullptr;
};

UCLASS()
class FPSTEMPLATE_API UWeaponData : public UDataAsset
{
	GENERATED_BODY()
public:
	/** Shared by every equipped weapon. Reach includes the sweep's leading edge. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Melee", meta=(ClampMin="0"))
	float MeleeDamage = 50.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Melee", meta=(ClampMin="0", Units="cm"))
	float MeleeReach = 150.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Melee", meta=(ClampMin="0", Units="cm"))
	float MeleeRadius = 20.f;

	/** Full animation playback time for both views. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Melee", meta=(ClampMin="0.01", Units="s"))
	float MeleeDuration = 1.07f;

	/** Seconds after contact before the next combat action is allowed. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Melee", meta=(ClampMin="0.01", Units="s"))
	float MeleeRecovery = 0.20f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Melee|Audio")
	TObjectPtr<USoundBase> MeleeSwingSound;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Melee|Audio")
	TObjectPtr<USoundBase> MeleeImpactSound;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Melee|Audio")
	TObjectPtr<USoundAttenuation> MeleeAttenuation;

	bool HasEquipData(FGameplayTag WeaponType) const;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "WeaponData|FirstPerson")
	TMap<FGameplayTag, FPlayerAnims> FirstPersonAnims;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "WeaponData|ThirdPerson")
	TMap<FGameplayTag, FPlayerAnims> ThirdPersonAnims;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "WeaponData|Weapons")
	TMap<FGameplayTag, FMontageData> WeaponMontages;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "WeaponData|Weapons")
	TMap<FGameplayTag, FName> GripPoints;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "WeaponData|FirstPerson")
	TMap<FGameplayTag, FMontageData> FirstPersonMontages;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "WeaponData|ThirdPerson")
	TMap<FGameplayTag, FMontageData> ThirdPersonMontages;
};

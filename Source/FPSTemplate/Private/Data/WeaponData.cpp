// Fill out your copyright notice in the Description page of Project Settings.


#include "Data/WeaponData.h"

bool UWeaponData::HasEquipData(FGameplayTag WeaponType) const
{
	const FName* Grip = GripPoints.Find(WeaponType);
	const FMontageData* FirstPerson = FirstPersonMontages.Find(WeaponType);
	const FMontageData* ThirdPerson = ThirdPersonMontages.Find(WeaponType);
	return Grip && !Grip->IsNone() && FirstPerson && FirstPerson->EquipMontage &&
		ThirdPerson && ThirdPerson->EquipMontage && FirstPersonAnims.Contains(WeaponType) &&
		ThirdPersonAnims.Contains(WeaponType) && WeaponMontages.Contains(WeaponType);
}

// Fill out your copyright notice in the Description page of Project Settings.


#include "UI/ShooterAmmoCounter.h"

#include "Character/ShooterCharacter.h"
#include "Combat/CombatComponent.h"
#include "Interfaces/PlayerInterface.h"
#include "Weapon/Weapon.h"
#include "Components/Image.h"
#include "Components/TextBlock.h"

void UShooterAmmoCounter::NativeConstruct()
{
	Super::NativeConstruct();
	ClearBindings();
	BoundController = GetOwningPlayer();
	if (BoundController.IsValid())
	{
		BoundController->OnPossessedPawnChanged.AddUniqueDynamic(this, &UShooterAmmoCounter::OnPossessedPawnChanged);
		OnPossessedPawnChanged(nullptr, BoundController->GetPawn());
	}
}

void UShooterAmmoCounter::NativeDestruct()
{
	ClearBindings();
	Super::NativeDestruct();
}

void UShooterAmmoCounter::ClearBindings()
{
	if (BoundController.IsValid())
		BoundController->OnPossessedPawnChanged.RemoveDynamic(this, &UShooterAmmoCounter::OnPossessedPawnChanged);
	BoundController.Reset();
	OnPossessedPawnChanged(BoundPawn.Get(), nullptr);
}

void UShooterAmmoCounter::OnWeaponFirstReplicated(AWeapon* Weapon)
{
	if (!IsValid(Weapon) || !BoundPawn.IsValid()) return;
	OnCarriedAmmoChanged(Weapon->GetWeaponIconDynamicMaterialInstance(), IPlayerInterface::Execute_GetCarriedAmmo(BoundPawn.Get()), Weapon->Ammo);
}

void UShooterAmmoCounter::OnPossessedPawnChanged(APawn* OldPawn, APawn* NewPawn)
{
	// Use the actual subscribed pawn, even if ownership changed while detached.
	APawn* PreviousPawn = BoundPawn.Get();
	if (auto* PreviousCharacter = Cast<AShooterCharacter>(PreviousPawn))
		PreviousCharacter->OnWeaponFirstReplicated.RemoveDynamic(this, &UShooterAmmoCounter::OnWeaponFirstReplicated);
	UCombatComponent* OldPawnCombat = UCombatComponent::FindCombatComponent(PreviousPawn);
	if (IsValid(OldPawnCombat))
	{
		OldPawnCombat->OnCarriedAmmoChanged.RemoveDynamic(this, &UShooterAmmoCounter::OnCarriedAmmoChanged);
		OldPawnCombat->OnRoundFired.RemoveDynamic(this, &UShooterAmmoCounter::OnRoundFired);
	}
	BoundPawn = NewPawn;
	UCombatComponent* NewPawnCombat = UCombatComponent::FindCombatComponent(NewPawn);
	Image_WeaponIcon->SetRenderOpacity(IsValid(NewPawnCombat) ? 1.f : 0.f);
	Text_Ammo->SetRenderOpacity(IsValid(NewPawnCombat) ? 1.f : 0.f);
	if (IsValid(NewPawnCombat))
	{
		NewPawnCombat->OnCarriedAmmoChanged.AddUniqueDynamic(this, &UShooterAmmoCounter::OnCarriedAmmoChanged);
		NewPawnCombat->OnRoundFired.AddUniqueDynamic(this, &UShooterAmmoCounter::OnRoundFired);
	}
	if (auto* Character = Cast<AShooterCharacter>(NewPawn))
	{
		if (Character->bWeaponFirstReplicated)
			OnWeaponFirstReplicated(IPlayerInterface::Execute_GetCurrentWeapon(Character));
		else Character->OnWeaponFirstReplicated.AddUniqueDynamic(this, &UShooterAmmoCounter::OnWeaponFirstReplicated);
	}
}

void UShooterAmmoCounter::OnCarriedAmmoChanged(UMaterialInstanceDynamic* WeaponIconDynMatInst, int32 InCarriedAmmo, int32 RoundsInWeapon)
{
	CurrentWeaponIcon_DynMatInst = WeaponIconDynMatInst;
	FSlateBrush Brush;
	Brush.SetResourceObject(CurrentWeaponIcon_DynMatInst);
	if (IsValid(Image_WeaponIcon))
	{
		Image_WeaponIcon->SetBrush(Brush);
	}
	TotalAmmo = InCarriedAmmo + RoundsInWeapon;
	if (IsValid(Text_Ammo))
	{
		FText AmmoText = FText::Format(NSLOCTEXT("AmmoText", "AmmoKey", "{0}"), TotalAmmo);
		Text_Ammo->SetText(AmmoText);
	}
}

void UShooterAmmoCounter::OnRoundFired(int32 RoundsCurrent, int32 RoundsMax, int32 RoundsCarried)
{
	TotalAmmo = RoundsCarried + RoundsCurrent;
	if (IsValid(Text_Ammo))
	{
		FText AmmoText = FText::Format(NSLOCTEXT("AmmoText", "AmmoKey", "{0}"), TotalAmmo);
		Text_Ammo->SetText(AmmoText);
	}
}


// Fill out your copyright notice in the Description page of Project Settings.


#include "UI/ShooterReticle.h"

#include "Character/ShooterCharacter.h"
#include "Components/Image.h"
#include "Combat/CombatComponent.h"
#include "Weapon/Weapon.h"
#include "Interfaces/PlayerInterface.h"
#include "Engine/LocalPlayer.h"
#include "SceneView.h"
#include "Tags/ShooterGameplayTags.h"
#include "Blueprint/WidgetLayoutLibrary.h"

namespace Reticle
{
	const FName Inner_RGBA = FName("Inner_RGBA");
	const FName RoundedCornerScale = FName("RoundedCornerScale");
	const FName ShapeCutThickness = FName("ShapeCutThickness");
}

namespace Ammo
{
	const FName Rounds_Current = FName("Rounds_Current");
	const FName Rounds_Max = FName("Rounds_Max");
}

void UShooterReticle::NativeConstruct()
{
	Super::NativeConstruct();
	ClearBindings();
	BoundController = GetOwningPlayer();
	if (BoundController.IsValid())
	{
		BoundController->OnPossessedPawnChanged.AddUniqueDynamic(this, &UShooterReticle::OnPossessedPawnChanged);
		OnPossessedPawnChanged(nullptr, BoundController->GetPawn());
	}
}

void UShooterReticle::NativeDestruct()
{
	ClearBindings();
	Super::NativeDestruct();
}

void UShooterReticle::ClearBindings()
{
	if (BoundController.IsValid())
		BoundController->OnPossessedPawnChanged.RemoveDynamic(this, &UShooterReticle::OnPossessedPawnChanged);
	BoundController.Reset();
	OnPossessedPawnChanged(BoundPawn.Get(), nullptr);
}

void UShooterReticle::OnWeaponFirstReplicated(AWeapon* Weapon)
{
	if (!IsValid(Weapon) || !BoundPawn.IsValid()) return;
	OnReticleChange(Weapon->GetReticleDynamicMaterialInstance(), Weapon->ReticleParams);
	OnAmmoCounterChange(Weapon->GetAmmoCounterDynamicMaterialInstance(), Weapon->Ammo, Weapon->MagCapacity);
}

void UShooterReticle::OnPossessedPawnChanged(APawn* OldPawn, APawn* NewPawn)
{
	APawn* PreviousPawn = BoundPawn.Get();
	if (auto* PreviousCharacter = Cast<AShooterCharacter>(PreviousPawn))
		PreviousCharacter->OnWeaponFirstReplicated.RemoveDynamic(this, &UShooterReticle::OnWeaponFirstReplicated);
	UCombatComponent* OldPawnCombat = UCombatComponent::FindCombatComponent(PreviousPawn);
	if (IsValid(OldPawnCombat))
	{
		OldPawnCombat->OnReticleChanged.RemoveDynamic(this, &UShooterReticle::OnReticleChange);
		OldPawnCombat->OnAmmoCounterChanged.RemoveDynamic(this, &UShooterReticle::OnAmmoCounterChange);
		OldPawnCombat->OnTargetingPlayerStatusChanged.RemoveDynamic(this, &UShooterReticle::OnTargetingPlayerStatusChanged);
		OldPawnCombat->OnRoundFired.RemoveDynamic(this, &UShooterReticle::OnRoundFired);
		OldPawnCombat->OnAimingStatusChanged.RemoveDynamic(this, &UShooterReticle::OnAimingStatusChanged);
	}
	BoundPawn = NewPawn;
	UCombatComponent* NewPawnCombat = UCombatComponent::FindCombatComponent(NewPawn);
	Image_Reticle->SetRenderOpacity(IsValid(NewPawnCombat) ? 1.f : 0.f);
	Image_AmmoCounter->SetRenderOpacity(IsValid(NewPawnCombat) ? 1.f : 0.f);
	if (IsValid(NewPawnCombat))
	{
		NewPawnCombat->OnReticleChanged.AddUniqueDynamic(this, &UShooterReticle::OnReticleChange);
		NewPawnCombat->OnAmmoCounterChanged.AddUniqueDynamic(this, &UShooterReticle::OnAmmoCounterChange);
		NewPawnCombat->OnTargetingPlayerStatusChanged.AddUniqueDynamic(this, &UShooterReticle::OnTargetingPlayerStatusChanged);
		NewPawnCombat->OnRoundFired.AddUniqueDynamic(this, &UShooterReticle::OnRoundFired);
		NewPawnCombat->OnAimingStatusChanged.AddUniqueDynamic(this, &UShooterReticle::OnAimingStatusChanged);
	}
	if (auto* Character = Cast<AShooterCharacter>(NewPawn))
	{
		if (Character->bWeaponFirstReplicated)
			OnWeaponFirstReplicated(IPlayerInterface::Execute_GetCurrentWeapon(Character));
		else Character->OnWeaponFirstReplicated.AddUniqueDynamic(this, &UShooterReticle::OnWeaponFirstReplicated);
	}
}

void UShooterReticle::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);

	_BaseCornerScaleFactor_TargetingPlayer = FMath::FInterpTo(_BaseCornerScaleFactor_TargetingPlayer, bTargetingPlayer ? CurrentReticleParams.ScaleFactor_Targeting : CurrentReticleParams.ScaleFactor_NotTargeting, InDeltaTime, CurrentReticleParams.TargetingPlayerInterpSpeed);
	_BaseCornerScaleFactor_Aiming = FMath::FInterpTo(_BaseCornerScaleFactor_Aiming, bAiming ? CurrentReticleParams.ScaleFactor_Aiming : CurrentReticleParams.ScaleFactor_NotAiming, InDeltaTime, CurrentReticleParams.AimingInterpSpeed);
	_BaseCornerScaleFactor_RoundFired = FMath::FInterpTo(_BaseCornerScaleFactor_RoundFired, 0.f, InDeltaTime, CurrentReticleParams.RoundFiredInterpSpeed);

	_BaseShapeCutFactor_Aiming = FMath::FInterpTo(_BaseShapeCutFactor_Aiming, bAiming ? CurrentReticleParams.ShapeCutFactor_Aiming : CurrentReticleParams.ShapeCutFactor_NotAiming, InDeltaTime, CurrentReticleParams.AimingInterpSpeed);
	_BaseShapeCutFactor_RoundFired = FMath::FInterpTo(_BaseShapeCutFactor_RoundFired, 0.f, InDeltaTime, CurrentReticleParams.RoundFiredInterpSpeed);

	BaseCornerScaleFactor = _BaseCornerScaleFactor_TargetingPlayer + _BaseCornerScaleFactor_Aiming + _BaseCornerScaleFactor_RoundFired;
	BaseShapeCutFactor = _BaseShapeCutFactor_Aiming + _BaseShapeCutFactor_RoundFired;
	if (IsValid(CurrentReticle_DynMatInst))
	{
		CurrentReticle_DynMatInst->SetScalarParameterValue(Reticle::RoundedCornerScale, BaseCornerScaleFactor);
		CurrentReticle_DynMatInst->SetScalarParameterValue(Reticle::ShapeCutThickness, BaseShapeCutFactor);
	}
}

void UShooterReticle::OnReticleChange(UMaterialInstanceDynamic* ReticleDynMatInst, const FReticleParams& ReticleParams,
	bool bCurrentlyTargetingPlayer)
{
	CurrentReticleParams = ReticleParams;
	// A new weapon/pawn must not inherit the previous weapon's firing bloom or ADS shape.
	const UCombatComponent* Combat = UCombatComponent::FindCombatComponent(BoundPawn.Get());
	SpreadWeapon = Combat && Combat->CurrentWeapon && Combat->CurrentWeapon->WeaponType == ShooterTags::TAG_WeaponType_Shotgun
		? Combat->CurrentWeapon.Get() : nullptr;
	bAiming = Combat && Combat->bAiming;
	_BaseCornerScaleFactor_RoundFired = _BaseShapeCutFactor_RoundFired = 0.f;
	_BaseCornerScaleFactor_TargetingPlayer = bCurrentlyTargetingPlayer ? ReticleParams.ScaleFactor_Targeting : ReticleParams.ScaleFactor_NotTargeting;
	_BaseCornerScaleFactor_Aiming = bAiming ? ReticleParams.ScaleFactor_Aiming : ReticleParams.ScaleFactor_NotAiming;
	_BaseShapeCutFactor_Aiming = bAiming ? ReticleParams.ShapeCutFactor_Aiming : ReticleParams.ShapeCutFactor_NotAiming;
	
	CurrentReticle_DynMatInst = ReticleDynMatInst;
	FSlateBrush Brush;
	Brush.SetResourceObject(ReticleDynMatInst);
	if (IsValid(Image_Reticle))
	{
		Image_Reticle->SetBrush(Brush);
	}
	
	OnTargetingPlayerStatusChanged(bCurrentlyTargetingPlayer);
}

void UShooterReticle::OnAmmoCounterChange(UMaterialInstanceDynamic* AmmoCounterDynMatInst, int32 RoundsCurrent,
	int32 RoundsMax)
{
	CurrentAmmoCounter_DynMatInst = AmmoCounterDynMatInst;
	if (IsValid(CurrentAmmoCounter_DynMatInst))
	{
		CurrentAmmoCounter_DynMatInst->SetScalarParameterValue(Ammo::Rounds_Current, RoundsCurrent);
		CurrentAmmoCounter_DynMatInst->SetScalarParameterValue(Ammo::Rounds_Max, RoundsMax);
	}
	FSlateBrush Brush;
	Brush.SetResourceObject(CurrentAmmoCounter_DynMatInst);

	if (IsValid(Image_AmmoCounter))
	{
		Image_AmmoCounter->SetBrush(Brush);
	}
}

void UShooterReticle::OnTargetingPlayerStatusChanged(bool bIsTargetingPlayer)
{
	if (IsValid(CurrentReticle_DynMatInst))
	{
		FLinearColor ReticleColor = bIsTargetingPlayer ? FLinearColor::Red : FLinearColor::White;
		CurrentReticle_DynMatInst->SetVectorParameterValue(Reticle::Inner_RGBA, ReticleColor);
	}
	bTargetingPlayer = bIsTargetingPlayer;
}

void UShooterReticle::OnRoundFired(int32 RoundsCurrent, int32 RoundsMax, int32 RoundsCarried)
{
	_BaseCornerScaleFactor_RoundFired += CurrentReticleParams.ScaleFactor_RoundFired;
	_BaseShapeCutFactor_RoundFired += CurrentReticleParams.ShapeCutFactor_RoundFired;

	if (IsValid(CurrentAmmoCounter_DynMatInst))
	{
		CurrentAmmoCounter_DynMatInst->SetScalarParameterValue(Ammo::Rounds_Current, RoundsCurrent);
		CurrentAmmoCounter_DynMatInst->SetScalarParameterValue(Ammo::Rounds_Max, RoundsMax);
	}
}

void UShooterReticle::OnAimingStatusChanged(bool bIsAiming)
{
	bAiming = bIsAiming;
}

int32 UShooterReticle::NativePaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Cull,
	FSlateWindowElementList& Elements, int32 Layer, const FWidgetStyle& Style, bool bEnabled) const
{
	Layer = Super::NativePaint(Args, Geometry, Cull, Elements, Layer, Style, bEnabled);
	const AWeapon* Weapon = SpreadWeapon.Get();
	const ULocalPlayer* Player = GetOwningLocalPlayer();
	if (!Weapon || !BoundPawn.IsValid() || !Player || !Player->ViewportClient || !Image_Reticle ||
		!Player->ViewportClient->Viewport || Image_Reticle->GetRenderOpacity() <= 0.f) return Layer;
	FSceneViewProjectionData Projection;
	if (!Player->GetProjectionData(Player->ViewportClient->Viewport, Projection)) return Layer;
	const double Pixels = .5 * Projection.GetConstrainedViewRect().Width() * Projection.ProjectionMatrix.M[0][0]
		* FMath::Tan(Weapon->GetSpreadHalfAngle(bAiming));
	const double Radius = Pixels / FMath::Max(.01f, UWidgetLayoutLibrary::GetViewportScale(this));
	const FGeometry& Image = Image_Reticle->GetCachedGeometry();
	const FVector2D Center = Geometry.AbsoluteToLocal(Image.LocalToAbsolute(Image.GetLocalSize() * .5));
	const FLinearColor Color = (bTargetingPlayer ? FLinearColor::Red : FLinearColor::White) * Style.GetColorAndOpacityTint();
	++Layer;
	for (int32 Corner = 0; Corner < 4; ++Corner)
	{
		TArray<FVector2D> Arc;
		for (int32 Segment = 0; Segment <= 6; ++Segment)
		{
			const double Angle = FMath::DegreesToRadians(45. + 90. * Corner + (Segment - 3) * 6.);
			Arc.Add(Center + Radius * FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)));
		}
		FSlateDrawElement::MakeLines(Elements, Layer, Geometry.ToPaintGeometry(), Arc, ESlateDrawEffect::None, Color, true, 1.5f);
	}
	return Layer;
}


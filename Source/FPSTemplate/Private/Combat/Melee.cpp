#include "Combat/CombatComponent.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Camera/CameraComponent.h"
#include "Character/ShooterCharacter.h"
#include "Character/ShooterHealthComponent.h"
#include "Combat/ShooterDamageDirectionComponent.h"
#include "Data/WeaponData.h"
#include "Elimination/EliminationComponent.h"
#include "FPSTemplate/FPSTemplate.h"
#include "Game/ShooterGameModeBase.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundBase.h"
#include "Weapon/Weapon.h"

bool UCombatComponent::IsMeleeActive() const
{
	return PredictedMelee.IsValid() || (Action.Serial && Action.Kind == ECombatAction::Melee);
}

void UCombatComponent::InitiateMelee()
{
	AShooterCharacter* Pawn = Cast<AShooterCharacter>(GetOwner());
	if (!Pawn || !Pawn->IsLocallyControlled() || !IsValid(CurrentWeapon) || !WeaponData ||
		(bAwaitingAction && RequestedAction != ECombatAction::Reload) || Action.Kind == ECombatAction::Equip ||
		IPlayerInterface::Execute_IsDeadOrDying(Pawn)) return;
	if (IsMeleeActive())
	{
		bMeleeBuffered = true;
		return;
	}
	const FMontageData* Arms = WeaponData->FirstPersonMontages.Find(CurrentWeapon->WeaponType);
	if (!Arms || !Arms->MeleeMontage || WeaponData->MeleeDuration <= 0.f) return;
	Pawn->ReleaseAimForUI();
	if (!Pawn->HasAuthority())
	{
		USkeletalMeshComponent* Mesh = IPlayerInterface::Execute_GetSpecifcPawnMesh(Pawn, true);
		UAnimInstance* Anim = Mesh ? Mesh->GetAnimInstance() : nullptr;
		UAnimMontage* Montage = Arms->MeleeMontage;
		if (!Anim || Montage->RateScale <= 0.f) return;
		const float Rate = Montage->GetPlayLength() / (WeaponData->MeleeDuration * Montage->RateScale);
		if (Anim->Montage_Play(Montage, Rate) <= 0.f) return;
		PredictedMelee = Montage;
	}
	ServerMelee(CurrentWeapon);
}

void UCombatComponent::ClientRejectMelee_Implementation()
{
	if (UAnimMontage* Montage = PredictedMelee.Get())
	{
		USkeletalMeshComponent* Mesh = IPlayerInterface::Execute_GetSpecifcPawnMesh(GetOwner(), true);
		if (Mesh && Mesh->GetAnimInstance()) Mesh->GetAnimInstance()->Montage_Stop(Montage->BlendOut.GetBlendTime(), Montage);
	}
	bMeleeBuffered = false;
	PredictedMelee.Reset();
}

void UCombatComponent::ServerMelee_Implementation(AWeapon* RequestedWeapon)
{
	const AShooterGameModeBase* Mode = GetWorld()->GetAuthGameMode<AShooterGameModeBase>();
	AShooterCharacter* Pawn = Cast<AShooterCharacter>(GetOwner());
	const FMontageData* Body = WeaponData && IsValid(RequestedWeapon) ? WeaponData->ThirdPersonMontages.Find(RequestedWeapon->WeaponType) : nullptr;
	UShooterHealthComponent* Health = UShooterHealthComponent::FindHealthComponent(Pawn);
	if (!Pawn || !Pawn->IsPlayerControlled() || !Mode || Mode->MatchStatus != EMatchStatus::Match ||
		!Health || Health->IsDeadOrDying() || !Body || !Body->MeleeMontage || WeaponData->MeleeDuration <= 0.f ||
		RequestedWeapon != CurrentWeapon || RequestedWeapon->GetOwner() != Pawn || !Inventory.Contains(RequestedWeapon) ||
		(Action.Serial && Action.Kind != ECombatAction::Reload))
	{
		ClientRejectMelee();
		return;
	}
	if (Action.Serial) MulticastFinishWeaponAction(Action.Serial, true);
	if (bAiming) Local_Aim(false);
	StartWeaponAction(RequestedWeapon, nullptr, ECombatAction::Melee);
	if (IsMeleeActive()) Health->EndSpawnProtection();
}

void UCombatComponent::ResolveMelee()
{
	AShooterCharacter* Pawn = CastChecked<AShooterCharacter>(GetOwner());
	const AShooterGameModeBase* Mode = GetWorld()->GetAuthGameMode<AShooterGameModeBase>();
	if (!Mode || Mode->MatchStatus != EMatchStatus::Match || !WeaponData || WeaponData->MeleeReach <= 0.f ||
		WeaponData->MeleeDamage <= 0.f) return;
	const UCameraComponent* Camera = Pawn->FindComponentByClass<UCameraComponent>();
	const FVector Start = Camera ? Camera->GetComponentLocation() : Pawn->GetPawnViewLocation();
	const float Radius = FMath::Clamp(WeaponData->MeleeRadius, 0.f, WeaponData->MeleeReach);
	const FVector End = Start + Pawn->GetBaseAimRotation().Vector() * (WeaponData->MeleeReach - Radius);
	FCollisionQueryParams Query(SCENE_QUERY_STAT(MeleeContact), false, Pawn);
	for (AWeapon* Weapon : Inventory) Query.AddIgnoredActor(Weapon);
	FCollisionResponseParams Responses(ECR_Ignore);
	for (ECollisionChannel Channel : {ECC_Pawn, ECC_WorldStatic, ECC_WorldDynamic, ECC_PhysicsBody})
		Responses.CollisionResponse.SetResponse(Channel, ECR_Block);
	FHitResult Hit;
	if (!GetWorld()->SweepSingleByChannel(Hit, Start, End, FQuat::Identity, ECC_Weapon,
		FCollisionShape::MakeSphere(Radius), Query, Responses)) return;
	AShooterCharacter* Victim = Cast<AShooterCharacter>(Hit.GetActor());
	UShooterHealthComponent* Health = UShooterHealthComponent::FindHealthComponent(Victim);
	if (!Victim || !Health || Health->IsDeadOrDying() || Health->IsSpawnProtected()) return;
	const float Before = Health->GetHealth();
	const bool bLethal = IPlayerInterface::Execute_DoDamage(Victim, WeaponData->MeleeDamage, Pawn);
	const float Lost = Before - Health->GetHealth();
	if (Lost <= 0.f) return;
	if (auto* Feedback = UShooterDamageDirectionComponent::Find(Victim))
		Feedback->NotifyAcceptedDamage(Lost, Start);
	if (bLethal)
		if (auto* Scoring = Pawn->FindComponentByClass<UEliminationComponent>())
			Scoring->CreditLethalHit(Pawn, Victim, false);
	MulticastMeleeImpact(Hit.ImpactPoint);
}

void UCombatComponent::MulticastMeleeImpact_Implementation(FVector_NetQuantize Location)
{
	if (GetNetMode() != NM_DedicatedServer && WeaponData && WeaponData->MeleeImpactSound)
		UGameplayStatics::PlaySoundAtLocation(this, WeaponData->MeleeImpactSound, Location, FRotator::ZeroRotator,
			1.f, 1.f, 0.f, WeaponData->MeleeAttenuation);
}

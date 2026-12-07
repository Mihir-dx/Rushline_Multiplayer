#include "Combat/CombatComponent.h"
#include "Camera/CameraComponent.h"
#include "Character/ShooterCharacter.h"
#include "Character/ShooterHealthComponent.h"
#include "Combat/ShooterDamageDirectionComponent.h"
#include "Data/WeaponData.h"
#include "Elimination/EliminationComponent.h"
#include "FPSTemplate/FPSTemplate.h"
#include "Game/ShooterGameModeBase.h"
#include "Interfaces/PlayerInterface.h"
#include "PhysicalMaterials/PhysicalMaterial.h"
#include "Tags/ShooterGameplayTags.h"
#include "Weapon/Weapon.h"

namespace
{
	struct FVictimDamage
	{
		AShooterCharacter* Victim;
		float InitialHealth;
		float Total = 0.f;
		bool bLethalHead = false;

		void AddPellet(float Damage, bool bHead)
		{
			const float Before = Total;
			Total += Damage;
			if (Before < InitialHealth && Total >= InitialHealth) bLethalHead = bHead;
		}
	};
}

void UCombatComponent::ServerFireCartridge_Implementation(AWeapon* FiredWeapon, uint32 Serial, FVector_NetQuantizeNormal Aim)
{
	AShooterCharacter* Shooter = Cast<AShooterCharacter>(GetOwner());
	if (!Shooter || !IsValid(FiredWeapon) || FiredWeapon->GetOwner() != Shooter ||
		FiredWeapon->WeaponType != ShooterTags::TAG_WeaponType_Shotgun || !Inventory.Contains(FiredWeapon)) return;
	// Reliable requests and their owner acknowledgements are ordered on this component.
	if (static_cast<int32>(Serial - ServerCartridgeSerial) <= 0) return;
	ServerCartridgeSerial = Serial;
	const AShooterGameModeBase* Mode = GetWorld()->GetAuthGameMode<AShooterGameModeBase>();
	UShooterHealthComponent* Health = UShooterHealthComponent::FindHealthComponent(Shooter);
	const double Now = GetWorld()->GetTimeSeconds();
	const FVector Direction = Aim.GetSafeNormal();
	if (!Mode || Mode->MatchStatus != EMatchStatus::Match || !Shooter->IsPlayerControlled() || !Health ||
		Health->IsDeadOrDying() || CurrentWeapon != FiredWeapon || Action.Serial || FiredWeapon->Ammo <= 0 ||
		FiredWeapon->GetWeaponState() != EWeaponState::Idle || FiredWeapon->FireTime <= 0.f ||
		Now + FMath::Min(.05f, FiredWeapon->FireTime * .1f) < NextServerCartridgeTime ||
		Direction.ContainsNaN() || FVector::DotProduct(Direction, Shooter->GetBaseAimRotation().Vector()) < FMath::Cos(FMath::DegreesToRadians(15.f)))
	{
		ClientCartridgeAmmo(FiredWeapon, Serial, FiredWeapon->Ammo);
		return;
	}
	NextServerCartridgeTime = FMath::Max(Now, NextServerCartridgeTime) + FiredWeapon->FireTime;
	Health->EndSpawnProtection();
	ClientCartridgeAmmo(FiredWeapon, Serial, FiredWeapon->Auth_Fire());
	ResolveCartridge(FiredWeapon, Direction, CartridgeSeeds.GetUnsignedInt());
	if (FiredWeapon->Ammo == 0 && CarriedAmmoMap.FindRef(FiredWeapon->WeaponType) == 0)
		RetirePickupWeapon(FiredWeapon);
}

void UCombatComponent::ResolveCartridge(AWeapon* FiredWeapon, const FVector& Direction, int32 Seed)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(Rushline_ShotgunCartridge);
	AShooterCharacter* Shooter = CastChecked<AShooterCharacter>(GetOwner());
	const UCameraComponent* Camera = Shooter->FindComponentByClass<UCameraComponent>();
	const FVector Start = Camera ? Camera->GetComponentLocation() : Shooter->GetPawnViewLocation();
	const float Range = FiredWeapon->MaxPelletRange > 0.f ? FiredWeapon->MaxPelletRange : TraceLength;
	const int32 Count = FMath::Clamp(FiredWeapon->PelletsPerShot, 1, 32);
	const float HalfAngle = FiredWeapon->GetSpreadHalfAngle(bAiming);
	const FRichCurve* Curve = FiredWeapon->DistanceDamageMultiplier.GetRichCurveConst();
	FRandomStream Stream(Seed);
	FCollisionQueryParams Query(SCENE_QUERY_STAT(ShotgunCartridge), false, Shooter);
	Query.bReturnPhysicalMaterial = true;
	for (AWeapon* Weapon : Inventory) Query.AddIgnoredActor(Weapon);
	FCollisionResponseParams Responses(ECR_Ignore);
	for (ECollisionChannel Channel : {ECC_Pawn, ECC_WorldStatic, ECC_WorldDynamic, ECC_PhysicsBody})
		Responses.CollisionResponse.SetResponse(Channel, ECR_Block);
	TArray<FVictimDamage, TInlineAllocator<4>> Victims;
	TArray<FCartridgeImpact> Effects;
	for (int32 Index = 0; Index < Count; ++Index)
	{
		const FVector Ray = Stream.VRandCone(Direction, HalfAngle);
		const FVector End = Start + Range * Ray;
		FHitResult Hit;
		const bool bBlocked = GetWorld()->LineTraceSingleByChannel(Hit, Start, End, ECC_Weapon, Query, Responses);
		AShooterCharacter* Victim = Cast<AShooterCharacter>(Hit.GetActor());
		if (Effects.Num() < 9)
		{
			FCartridgeImpact& Effect = Effects.AddDefaulted_GetRef();
			Effect.bBlocking = bBlocked;
			Effect.Point = bBlocked ? Hit.ImpactPoint : End;
			Effect.Normal = bBlocked ? Hit.ImpactNormal : -Ray;
			// Some skeletal bodies return the default material. The impact
			// Blueprint maps SurfaceType1 to the character spark system.
			Effect.Surface = Victim ? SurfaceType1 : UPhysicalMaterial::DetermineSurfaceType(Hit.PhysMaterial.Get());
		}
		if (!Shooter->HasAuthority()) continue; // Local traces drive the muzzle and tracers only.
		const UShooterHealthComponent* TargetHealth = UShooterHealthComponent::FindHealthComponent(Victim);
		if (!Victim || !TargetHealth || TargetHealth->IsDeadOrDying() || TargetHealth->IsSpawnProtected()) continue;
		FVictimDamage* Group = Victims.FindByPredicate([Victim](const FVictimDamage& Entry){ return Entry.Victim == Victim; });
		if (!Group) Group = &Victims.Add_GetRef({Victim, TargetHealth->GetHealth()});
		const bool bHead = Hit.BoneName == TEXT("head");
		const float Scale = Curve && Curve->GetNumKeys() ? FMath::Max(0.f, Curve->Eval(Hit.Distance)) : 1.f;
		Group->AddPellet(Scale * (bHead ? FiredWeapon->HeadShotDamage : FiredWeapon->Damage), bHead);
	}

	if (!Shooter->HasAuthority())
	{
		FiredWeapon->PresentCartridge(Effects, true, AWeapon::ECartridgePresentation::Discharge);
		return;
	}
	MulticastCartridgeEffects(FiredWeapon, Effects);

	bool bAnyDamage = false;
	for (const FVictimDamage& Group : Victims)
	{
		const bool bLethal = IPlayerInterface::Execute_DoDamage(Group.Victim, Group.Total, Shooter);
		const float Lost = Group.InitialHealth - UShooterHealthComponent::FindHealthComponent(Group.Victim)->GetHealth();
		if (Lost <= 0.f) continue;
		bAnyDamage = true;
		if (auto* Feedback = UShooterDamageDirectionComponent::Find(Group.Victim))
			Feedback->NotifyAcceptedDamage(Lost, Start);
		if (bLethal)
			if (auto* Scoring = Shooter->FindComponentByClass<UEliminationComponent>())
				Scoring->CreditLethalHit(Shooter, Group.Victim, Group.bLethalHead);
	}
	OnRoundReported.Broadcast(Shooter, nullptr, bAnyDamage, false, false);
}

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FShotgunMixedPellets, "Rushline.Shotgun.MixedLethalPellets",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FShotgunMixedPellets::RunTest(const FString& Parameters)
{
	FVictimDamage HeadFinish{nullptr, 30.f};
	HeadFinish.AddPellet(12.f, false);
	HeadFinish.AddPellet(18.f, true);
	HeadFinish.AddPellet(12.f, false);
	TestTrue(TEXT("The head pellet that reaches zero earns the headshot"), HeadFinish.bLethalHead);
	FVictimDamage BodyFinish{nullptr, 30.f};
	BodyFinish.AddPellet(18.f, true);
	BodyFinish.AddPellet(12.f, false);
	BodyFinish.AddPellet(18.f, true);
	TestFalse(TEXT("A following head pellet cannot change a body elimination"), BodyFinish.bLethalHead);
	return true;
}
#endif

void UCombatComponent::ClientCartridgeAmmo_Implementation(AWeapon* FiredWeapon, uint32 Serial, int32 ServerAmmo)
{
	if (!PendingCartridges.Remove(Serial) || !IsValid(FiredWeapon)) return;
	int32 Pending = 0;
	for (const auto& Entry : PendingCartridges)
		if (Entry.Value.Get() == FiredWeapon) ++Pending;
	FiredWeapon->Ammo = FMath::Clamp(ServerAmmo - Pending, 0, FiredWeapon->MagCapacity);
	if (CurrentWeapon == FiredWeapon) OnRep_CarriedAmmo();
}

void UCombatComponent::MulticastCartridgeEffects_Implementation(AWeapon* FiredWeapon, const TArray<FCartridgeImpact>& Impacts)
{
	AShooterCharacter* Pawn = Cast<AShooterCharacter>(GetOwner());
	if (GetNetMode() == NM_DedicatedServer || !Pawn || !IsValid(FiredWeapon) || CurrentWeapon != FiredWeapon) return;
	const bool bOwnerView = Pawn->IsLocallyControlled();
	const bool bPredicted = bOwnerView && !Pawn->HasAuthority();
	FiredWeapon->PresentCartridge(Impacts, bOwnerView, bPredicted ? AWeapon::ECartridgePresentation::Impacts : AWeapon::ECartridgePresentation::Full);
	if (!bOwnerView && IsValid(WeaponData))
		if (const FMontageData* Row = WeaponData->ThirdPersonMontages.Find(FiredWeapon->WeaponType))
			Pawn->PlayAnimMontage(Row->FireMontage);
}

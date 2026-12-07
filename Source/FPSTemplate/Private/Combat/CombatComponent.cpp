// Fill out your copyright notice in the Description page of Project Settings.


#include "Combat/CombatComponent.h"
#include "Combat/AnimNotify_WeaponReloadSound.h"
#include "Components/AudioComponent.h"
#include "Sound/SoundBase.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Game/ShooterGameModeBase.h"

#include "Character/ShooterCharacter.h"
#include "Character/ShooterHealthComponent.h"
#include "Combat/WeaponRecoilComponent.h"
#include "Combat/ShooterDamageDirectionComponent.h"
#include "Player/ShooterPlayerController.h"
#include "Data/WeaponData.h"
#include "Tags/ShooterGameplayTags.h"
#include "Net/UnrealNetwork.h"
#include "Weapon/Weapon.h"
#include "TimerManager.h"
#include "FPSTemplate/FPSTemplate.h"
#include "Kismet/GameplayStatics.h"

#include "Engine/World.h"

DEFINE_LOG_CATEGORY_STATIC(LogShooterInventory, Log, All);

UCombatComponent::UCombatComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	CarriedAmmo = 0;
	bTriggerPressed = false;
	bAiming = false;
	TraceLength = 20'000.f;
}

void UCombatComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME_CONDITION(UCombatComponent, CarriedAmmo, COND_OwnerOnly);

	DOREPLIFETIME(UCombatComponent, Inventory);
	DOREPLIFETIME(UCombatComponent, CurrentWeapon);
	DOREPLIFETIME_CONDITION(UCombatComponent, bAiming, COND_SkipOwner);
}

void UCombatComponent::AddAmmo(FGameplayTag WeaponType, int32 AmmoAmount)
{
	if (IsValid(GetOwner()) && GetOwner()->HasAuthority() && IsValid(CurrentWeapon))
	{
		int32* Reserve = CarriedAmmoMap.Find(WeaponType);
		if (!Reserve || AmmoAmount <= 0) return;
		*Reserve = static_cast<int32>(FMath::Min<int64>(static_cast<int64>(*Reserve) + AmmoAmount, MAX_int32));
		if (CurrentWeapon->WeaponType.MatchesTagExact(WeaponType))
		{
			CarriedAmmo = *Reserve;
			if (CurrentWeapon->Ammo == 0 && CarriedAmmo > 0)
			{
				if (!Action.Serial) Server_ReloadWeapon(CurrentWeapon);
			}
		}

		OnAmmoCounterChanged.Broadcast(CurrentWeapon->GetAmmoCounterDynamicMaterialInstance(), CurrentWeapon->Ammo, CurrentWeapon->MagCapacity);
		OnCarriedAmmoChanged.Broadcast(CurrentWeapon->GetWeaponIconDynamicMaterialInstance(), CarriedAmmo, CurrentWeapon->Ammo);
	}
}

void UCombatComponent::InitializeWeaponWidgets() const
{
	if (IsValid(CurrentWeapon))
	{
		OnReticleChanged.Broadcast(CurrentWeapon->GetReticleDynamicMaterialInstance(), CurrentWeapon->ReticleParams, Local_PlayerHitResult.bHitPlayer);
		OnAmmoCounterChanged.Broadcast(CurrentWeapon->GetAmmoCounterDynamicMaterialInstance(), CurrentWeapon->Ammo, CurrentWeapon->MagCapacity);
		OnCarriedAmmoChanged.Broadcast(CurrentWeapon->GetWeaponIconDynamicMaterialInstance(), CarriedAmmo, CurrentWeapon->Ammo);
	}
}

void UCombatComponent::SpawnDefaultInventory()
{
	AActor* OwningActor = GetOwner();
	if (!IsValid(OwningActor)) return;
	if (OwningActor->GetLocalRole() < ROLE_Authority)
	{
		return;
	}

	for (const TSubclassOf<AWeapon>& WeaponClass : DefaultInventoryClasses)
	{
		const AWeapon* Defaults = WeaponClass.GetDefaultObject();
		if (!Defaults || WeaponClass->HasAnyClassFlags(CLASS_Abstract))
		{
			UE_LOG(LogShooterInventory, Warning, TEXT("%s has an empty or abstract default weapon class"), *GetNameSafe(OwningActor));
			continue;
		}
		const FGameplayTag Type = Defaults->WeaponType;
		if (!Type.IsValid() || Type == ShooterTags::TAG_WeaponType_None ||
			Type == ShooterTags::TAG_WeaponType_Shotgun || CarriedAmmoMap.Contains(Type) ||
			!IsValid(WeaponData) || !WeaponData->HasEquipData(Type))
		{
			UE_LOG(LogShooterInventory, Warning, TEXT("Skipping default weapon %s (%s). Check for pickup-only, duplicate or invalid tags and missing weapon data."), *GetNameSafe(WeaponClass.Get()), *Type.ToString());
			continue;
		}
		FActorSpawnParameters SpawnInfo;
		SpawnInfo.Instigator = Cast<APawn>(OwningActor);
		SpawnInfo.Owner = OwningActor;
		SpawnInfo.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		AWeapon* NewWeapon = GetWorld()->SpawnActor<AWeapon>(WeaponClass, SpawnInfo);
		if (!IsValid(NewWeapon))
		{
			UE_LOG(LogShooterInventory, Warning, TEXT("Could not spawn default weapon %s"), *GetNameSafe(WeaponClass.Get()));
			continue;
		}
		
		CarriedAmmoMap.Add(NewWeapon->WeaponType, NewWeapon->StartingCarriedAmmo);
		
		AddWeapon(NewWeapon);
	}

	// equip first weapon in inventory
	if (!IsValid(CurrentWeapon) && Inventory.Num() > 0)
	{
		EquipWeapon(Inventory[0]);
	}
}

AWeapon* UCombatComponent::GrantPickupWeapon(TSubclassOf<AWeapon> WeaponClass)
{
	APawn* Pawn = Cast<APawn>(GetOwner());
	const AWeapon* Defaults = WeaponClass.GetDefaultObject();
	if (!Pawn || !Pawn->HasAuthority() || !Pawn->IsPlayerControlled() || !Defaults ||
		WeaponClass->HasAnyClassFlags(CLASS_Abstract) || Defaults->WeaponType != ShooterTags::TAG_WeaponType_Shotgun ||
		!IsValid(CurrentWeapon) || CarriedAmmoMap.Contains(Defaults->WeaponType) ||
		!WeaponData || !WeaponData->HasEquipData(Defaults->WeaponType) || IPlayerInterface::Execute_IsDeadOrDying(Pawn)) return nullptr;
	FActorSpawnParameters Params;
	Params.Owner = Params.Instigator = Pawn;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AWeapon* Weapon = GetWorld()->SpawnActor<AWeapon>(WeaponClass, Params);
	if (!IsValid(Weapon)) return nullptr;
	CarriedAmmoMap.Add(Weapon->WeaponType, Weapon->StartingCarriedAmmo);
	AddWeapon(Weapon);
	Pawn->ForceNetUpdate();
	return Weapon;
}

void UCombatComponent::RetirePickupWeapon(AWeapon* Weapon)
{
	if (!GetOwner()->HasAuthority() || !IsValid(Weapon) || Weapon->WeaponType != ShooterTags::TAG_WeaponType_Shotgun ||
		!Inventory.RemoveSingle(Weapon)) return;
	if (Action.Serial && (Action.From == Weapon || Action.Target == Weapon))
		MulticastFinishWeaponAction(Action.Serial, true);
	if (Weapon == CurrentWeapon)
	{
		bTriggerPressed = false;
		SetCurrentWeapon(Inventory.IsEmpty() ? nullptr : Inventory[0], Weapon);
		InitializeWeaponWidgets();
	}
	CarriedAmmoMap.Remove(Weapon->WeaponType);
	// Keep the actor reference alive for the final cartridge effects and ammo acknowledgement.
	Weapon->SetLifeSpan(FMath::Max(Weapon->FireTime, 0.1f));
	GetOwner()->ForceNetUpdate();
}

void UCombatComponent::DestroyInventory()
{
	PendingCartridges.Reset();
	bMeleeBuffered = false;
	PredictedMelee.Reset();
	if (UWorld* World = GetWorld()) World->GetTimerManager().ClearTimer(FireTimer);
	bTriggerPressed = false;
	bAwaitingAction = false;
	ClearWeaponAction(true);
	for (AWeapon* Weapon : Inventory)
	{
		if (IsValid(Weapon))
		{
			Weapon->Destroy();
		}
	}
	Inventory.Reset();
	CarriedAmmoMap.Reset();
	CurrentWeapon = nullptr;
	CarriedAmmo = 0;
}

void UCombatComponent::OnRep_CurrentWeapon(AWeapon* LastWeapon)
{
	SetCurrentWeapon(CurrentWeapon, LastWeapon);
	InitializeWeaponWidgets();
	check(GetOwner());
	check(GetOwner()->Implements<UPlayerInterface>());
	IPlayerInterface::Execute_WeaponReplicated(GetOwner());
}

void UCombatComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	StopReloadSounds();
	ClearWeaponAction(false);
	Super::EndPlay(Reason);
}

void UCombatComponent::BeginPlay()
{
	Super::BeginPlay();
	if (GetOwner()->HasAuthority()) CartridgeSeeds.GenerateNewSeed();
}

void UCombatComponent::OnRep_CarriedAmmo()
{
	if (IsValid(CurrentWeapon))
	{
		OnAmmoCounterChanged.Broadcast(CurrentWeapon->GetAmmoCounterDynamicMaterialInstance(), CurrentWeapon->Ammo, CurrentWeapon->MagCapacity);
		OnCarriedAmmoChanged.Broadcast(CurrentWeapon->GetWeaponIconDynamicMaterialInstance(), CarriedAmmo, CurrentWeapon->Ammo);
	}
}

void UCombatComponent::SetCurrentWeapon(AWeapon* NewWeapon, AWeapon* LastWeapon)
{
	if (NewWeapon != CurrentWeapon || IsValid(LastWeapon))
	{
		GetWorld()->GetTimerManager().ClearTimer(FireTimer);
		NextLocalFireTime = 0.;
		if (AShooterCharacter* Character = Cast<AShooterCharacter>(GetOwner())) Character->GetWeaponRecoil()->ResetRecoil();
	}
	AWeapon* LocalLastWeapon = nullptr;

	if (IsValid(LastWeapon))
	{
		LocalLastWeapon = LastWeapon;
	}
	else if (NewWeapon != CurrentWeapon)
	{
		LocalLastWeapon = CurrentWeapon;
	}

	// unequip previous
	if (IsValid(LocalLastWeapon))
	{
		LocalLastWeapon->OnUnEquip();
	}

	CurrentWeapon = NewWeapon;
	APawn* OwningPawn = Cast<APawn>(GetOwner());	
	if (IsValid(OwningPawn) && OwningPawn->HasAuthority() && IsValid(CurrentWeapon))
	{
		CarriedAmmo = CarriedAmmoMap.FindChecked(CurrentWeapon->WeaponType);
	}

	// equip new one
	if (IsValid(NewWeapon))
	{
		NewWeapon->SetOwningPawn(Cast<APawn>(GetOwner()));
		NewWeapon->OnEquip(LastWeapon);
	}
	
	if (IsValid(CurrentWeapon) && CurrentWeapon->Ammo == 0 && CarriedAmmo > 0 && IsValid(OwningPawn) && OwningPawn->IsLocallyControlled())
		Initiate_ReloadWeapon();
}

void UCombatComponent::AddWeapon(AWeapon* Weapon)
{
	if (IsValid(Weapon) && IsValid(GetOwner()) && GetOwner()->GetLocalRole() == ROLE_Authority)
	{
		Weapon->OnEnterInventory(Cast<APawn>(GetOwner()));
		Inventory.AddUnique(Weapon);
	}
}

void UCombatComponent::EquipWeapon(AWeapon* Weapon)
{
	if (!IsValid(Weapon) || !IsValid(GetOwner()) || !Inventory.Contains(Weapon)) return;
	if (GetOwner()->GetLocalRole() == ROLE_Authority)
	{
		if (!CarriedAmmoMap.Contains(Weapon->WeaponType) || !IsValid(WeaponData) || !WeaponData->HasEquipData(Weapon->WeaponType))
		{
			UE_LOG(LogShooterInventory, Warning, TEXT("Cannot equip %s. Check its registered reserve and weapon data for %s."), *GetNameSafe(Weapon), *Weapon->WeaponType.ToString());
			return;
		}
		SetCurrentWeapon(Weapon, CurrentWeapon);
	}
}

void UCombatComponent::Initiate_CycleWeapon()
{
	const int32 Index = Inventory.IndexOfByKey(CurrentWeapon.Get());
	if (Index != INDEX_NONE && Inventory.Num() > 1)
		RequestWeaponSwitch(Inventory[(Index + 1) % Inventory.Num()]);
}

void UCombatComponent::SelectWeaponType(FGameplayTag Type)
{
	for (AWeapon* Weapon : Inventory)
	{
		if (IsValid(Weapon) && Weapon->WeaponType == Type)
		{
			RequestWeaponSwitch(Weapon);
			return;
		}
	}
}

void UCombatComponent::RequestWeaponSwitch(AWeapon* Target)
{
	AShooterCharacter* Pawn = Cast<AShooterCharacter>(GetOwner());
	if (!Pawn || !Pawn->IsLocallyControlled() || !IsValid(CurrentWeapon) || !IsValid(Target) ||
		Target == CurrentWeapon || IsMeleeActive() || bAwaitingAction || Action.Kind == ECombatAction::Equip ||
		IPlayerInterface::Execute_IsDeadOrDying(Pawn)) return;
	Pawn->ReleaseAimForUI();
	RequestedAction = ECombatAction::Equip;
	bAwaitingAction = !Pawn->HasAuthority();
	ServerSwitchWeapon(CurrentWeapon, Target);
}

void UCombatComponent::ServerSwitchWeapon_Implementation(AWeapon* From, AWeapon* Target)
{
	if (!IsValid(From) || From != CurrentWeapon || !IsValid(Target) || From == Target ||
		!Inventory.Contains(Target) || Target->GetOwner() != GetOwner() || (Action.Serial && Action.Kind != ECombatAction::Reload) ||
		!CarriedAmmoMap.Contains(Target->WeaponType) || !IsValid(WeaponData) ||
		!WeaponData->HasEquipData(Target->WeaponType) || IPlayerInterface::Execute_IsDeadOrDying(GetOwner()))
	{
		ClientActionRejected();
		return;
	}
	if (Action.Serial) MulticastFinishWeaponAction(Action.Serial, true);
	StartWeaponAction(From, Target, ECombatAction::Equip);
}

void UCombatComponent::ClientActionRejected_Implementation()
{
	bAwaitingAction = false;
}

static UAnimMontage* GetActionMontage(const FMontageData& Row, ECombatAction Kind)
{
	switch (Kind)
	{
	case ECombatAction::Equip: return Row.EquipMontage;
	case ECombatAction::Melee: return Row.MeleeMontage;
	default: return Row.ReloadMontage;
	}
}

static UAnimInstance* PlayCombatMontage(USkeletalMeshComponent* Mesh, UAnimMontage* Montage, float Duration = 0.f)
{
	UAnimInstance* Instance = IsValid(Mesh) ? Mesh->GetAnimInstance() : nullptr;
	if (!Instance || !Montage) return nullptr;
	if (Duration > 0.f && Montage->RateScale <= 0.f) return nullptr;
	const float Rate = Duration > 0.f ? Montage->GetPlayLength() / (Duration * Montage->RateScale) : 1.f;
	return FMath::IsFinite(Rate) && Rate > 0.f && Instance->Montage_Play(Montage, Rate) > 0.f ? Instance : nullptr;
}

void UCombatComponent::StartWeaponAction(AWeapon* From, AWeapon* SwitchTarget, ECombatAction Kind)
{
	if (++LastActionSerial == 0) ++LastActionSerial;
	const uint32 Serial = LastActionSerial;
	MulticastStartWeaponAction(From, SwitchTarget, Serial, Kind);
	if (Action.Serial == Serial && !Action.Body.IsValid())
		MulticastFinishWeaponAction(Serial, true);
}

void UCombatComponent::MulticastStartWeaponAction_Implementation(AWeapon* From, AWeapon* SwitchTarget, uint32 Serial, ECombatAction Kind)
{
	bAwaitingAction = false;
	if (!IsValid(From) || !IsValid(WeaponData)) return;
	const FGameplayTag Type = SwitchTarget ? SwitchTarget->WeaponType : From->WeaponType;
	const FMontageData* Arms = WeaponData->FirstPersonMontages.Find(Type);
	const FMontageData* Body = WeaponData->ThirdPersonMontages.Find(Type);
	const FMontageData* Gun = WeaponData->WeaponMontages.Find(Type);
	AShooterCharacter* Pawn = Cast<AShooterCharacter>(GetOwner());
	if (!Pawn || !Arms || !Body || !Gun) return;
	ClearWeaponAction(true);
	Action.From = From;
	Action.Target = SwitchTarget;
	Action.Serial = Serial;
	Action.Kind = Kind;
	const bool bMelee = Kind == ECombatAction::Melee;
	const float Duration = bMelee ? WeaponData->MeleeDuration : 0.f;
	From->SetWeaponState(bMelee ? EWeaponState::Melee : SwitchTarget ? EWeaponState::Equipping : EWeaponState::Reloading);
	if (SwitchTarget)
	{
		SwitchTarget->SetWeaponState(EWeaponState::Equipping);
	}
	GetWorld()->GetTimerManager().ClearTimer(FireTimer);
	Pawn->GetWeaponRecoil()->StopForTransition(Kind != ECombatAction::Reload);
	if (Pawn->IsLocallyControlled())
	{
		if (!PredictedMelee.IsValid())
			PlayCombatMontage(IPlayerInterface::Execute_GetSpecifcPawnMesh(Pawn, true), GetActionMontage(*Arms, Kind), Duration);
		if (bMelee) PredictedMelee.Reset();
	}
	if (Kind == ECombatAction::Reload && GetNetMode() != NM_DedicatedServer)
	{
		PlayCombatMontage(Pawn->IsLocallyControlled() ? From->GetMesh1P() : From->GetMesh3P(), Gun->ReloadMontage);
	}
	UAnimMontage* Montage = GetActionMontage(*Body, Kind);
	UAnimInstance* Anim = PlayCombatMontage(Pawn->GetMesh(), Montage, Duration);
	if (!Anim) return;
	FAnimMontageInstance* Instance = Anim->GetActiveInstanceForMontage(Montage);
	if (!Instance) return;
	Action.Body = Anim;
	Action.Montage = Montage;
	Action.InstanceID = Instance->GetInstanceID();
	if (!Pawn->HasAuthority()) return;
	Anim->OnPlayMontageNotifyBegin.AddUniqueDynamic(this, &ThisClass::HandleActionMarker);
	FOnMontageBlendingOutStarted Blend;
	Blend.BindUObject(this, &ThisClass::OnActionBlendingOut, Serial);
	Anim->Montage_SetBlendingOutDelegate(Blend, Montage);
	FOnMontageEnded End;
	End.BindUObject(this, &ThisClass::OnActionEnded, Serial);
	Anim->Montage_SetEndDelegate(End, Montage);
	UE_LOG(LogShooterInventory, Verbose, TEXT("Action %u started on %s for %s montage %s instance %d"),
		Serial, *GetNameSafe(Pawn), *GetNameSafe(From), *GetNameSafe(Montage), Action.InstanceID);
}

void UCombatComponent::HandleActionMarker(FName Name, const FBranchingPointNotifyPayload& Payload)
{
	if (!GetOwner()->HasAuthority() || !Action.Serial || Action.bCommitted ||
		Action.InstanceID != Payload.MontageInstanceID || Action.Montage.Get() != Payload.SequenceAsset ||
		!Action.Body.IsValid() || Action.Body->GetSkelMeshComponent() != Payload.SkelMeshComponent ||
		!IsValid(CurrentWeapon) || CurrentWeapon.Get() != Action.From.Get() || IPlayerInterface::Execute_IsDeadOrDying(GetOwner())) return;
	if (Action.Kind == ECombatAction::Melee && Name == TEXT("MeleeContact"))
	{
		Action.bCommitted = true;
		const uint32 Serial = Action.Serial;
		ResolveMelee();
		if (Action.Serial == Serial)
		{
			FTimerDelegate Finish = FTimerDelegate::CreateUObject(this, &ThisClass::FinishMeleeRecovery, Serial);
			GetWorld()->GetTimerManager().SetTimer(MeleeRecoveryTimer, Finish, FMath::Max(UE_SMALL_NUMBER, WeaponData->MeleeRecovery), false);
		}
	}
	else if (Action.Kind == ECombatAction::Equip && Name == TEXT("EquipCommit") && Action.Target.IsValid() && Inventory.Contains(Action.Target.Get()))
	{
		Action.bCommitted = true;
		EquipWeapon(Action.Target.Get());
		UE_LOG(LogShooterInventory, Verbose, TEXT("Action %u equipped %s"), Action.Serial, *GetNameSafe(CurrentWeapon));
	}
	else if (Action.Kind == ECombatAction::Reload && Name == TEXT("ShotgunReloadCommit") &&
		CurrentWeapon->WeaponType == ShooterTags::TAG_WeaponType_Shotgun)
		CommitReload();
}

void UCombatComponent::OnActionBlendingOut(UAnimMontage* Montage, bool bInterrupted, uint32 Serial)
{
	if (bInterrupted && Serial == Action.Serial) MulticastFinishWeaponAction(Serial, true);
}

bool UCombatComponent::CanHearReload() const
{
	constexpr double ReloadHearingRadiusCm = 200.0;
	for (auto It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		const APlayerController* Controller = It->Get();
		if (!Controller || !Controller->IsLocalController()) continue;
		const APawn* Listener = Controller->GetPawn();
		if (Listener && (Listener == GetOwner() || Listener->GetSquaredDistanceTo(GetOwner()) <= FMath::Square(ReloadHearingRadiusCm)))
			return true;
	}
	return false;
}

void UCombatComponent::PlayReloadSound(const UAnimNotify_WeaponReloadSound* Cue, const FBranchingPointNotifyPayload& Payload)
{
	if (GetNetMode() == NM_DedicatedServer || !Cue || !Cue->Sound || !Cue->Sound->IsOneShot() ||
		!Action.Serial || Action.Kind != ECombatAction::Reload || !Action.From.IsValid() || Action.From.Get() != CurrentWeapon.Get() ||
		!Action.Body.IsValid() || Payload.SkelMeshComponent != Action.Body->GetSkelMeshComponent() ||
		Payload.SequenceAsset != Action.Montage.Get() || Payload.MontageInstanceID != Action.InstanceID ||
		Action.PlayedSounds.Contains(Cue) || !CanHearReload()) return;
	Action.PlayedSounds.Add(Cue);
	USkeletalMeshComponent* Mesh = Payload.SkelMeshComponent;
	UAudioComponent* Audio = Cue->bFollow
		? UGameplayStatics::SpawnSoundAttached(Cue->Sound, Mesh, Cue->AttachName, FVector::ZeroVector,
			EAttachLocation::SnapToTarget, true, Cue->VolumeMultiplier, Cue->PitchMultiplier)
		: UGameplayStatics::SpawnSoundAtLocation(GetWorld(), Cue->Sound, Mesh->GetComponentLocation(),
			FRotator::ZeroRotator, Cue->VolumeMultiplier, Cue->PitchMultiplier);
	if (!Audio) return;
	ActiveReloadSounds.Add(Audio);
	UE_LOG(LogShooterInventory, Verbose, TEXT("Reload cue %s action %u pawn %s world %s"),
		*Cue->GetNotifyName(), Action.Serial, *GetNameSafe(GetOwner()), *GetWorld()->GetPathName());
}

void UCombatComponent::StopReloadSounds()
{
	for (const TWeakObjectPtr<UAudioComponent>& Sound : ActiveReloadSounds)
		if (UAudioComponent* Audio = Sound.Get()) Audio->Stop();
	ActiveReloadSounds.Reset();
}

void UCombatComponent::OnActionEnded(UAnimMontage* Montage, bool bInterrupted, uint32 Serial)
{
	if (Serial == Action.Serial) MulticastFinishWeaponAction(Serial, bInterrupted || !Action.bCommitted);
}

void UCombatComponent::FinishMeleeRecovery(uint32 Serial)
{
	if (Action.Serial == Serial && Action.Kind == ECombatAction::Melee)
		MulticastFinishWeaponAction(Serial, false);
}

void UCombatComponent::ClearWeaponAction(bool bStopMontages)
{
	if (!Action.Serial) return;
	GetWorld()->GetTimerManager().ClearTimer(MeleeRecoveryTimer);
	const FWeaponAction Previous = Action;
	Action = {};
	if (UAnimInstance* Anim = Previous.Body.Get())
		Anim->OnPlayMontageNotifyBegin.RemoveDynamic(this, &ThisClass::HandleActionMarker);
	AWeapon* From = Previous.From.Get();
	AWeapon* Target = Previous.Target.Get();
	if (From) From->SetWeaponState(EWeaponState::Idle);
	if (Target) Target->SetWeaponState(EWeaponState::Idle);
	if (!bStopMontages || !From || !IsValid(WeaponData) || !IsValid(GetOwner())) return;
	const FGameplayTag Type = Target ? Target->WeaponType : From->WeaponType;
	const auto Stop = [](USkeletalMeshComponent* Mesh, UAnimMontage* Montage)
	{
		if (Montage && Mesh && Mesh->GetAnimInstance()) Mesh->GetAnimInstance()->Montage_Stop(.08f, Montage);
	};
	if (const FMontageData* Arms = WeaponData->FirstPersonMontages.Find(Type))
		Stop(IPlayerInterface::Execute_GetSpecifcPawnMesh(GetOwner(), true), GetActionMontage(*Arms, Previous.Kind));
	if (const FMontageData* Body = WeaponData->ThirdPersonMontages.Find(Type))
		Stop(IPlayerInterface::Execute_GetSpecifcPawnMesh(GetOwner(), false), GetActionMontage(*Body, Previous.Kind));
	if (Previous.Kind == ECombatAction::Reload)
		if (const FMontageData* Gun = WeaponData->WeaponMontages.Find(Type))
		{
			Stop(From->GetMesh1P(), Gun->ReloadMontage);
			Stop(From->GetMesh3P(), Gun->ReloadMontage);
		}
}

void UCombatComponent::MulticastFinishWeaponAction_Implementation(uint32 Serial, bool bInterrupted)
{
	if (Action.Serial != Serial) return;
	const bool bSwitched = Action.Kind == ECombatAction::Equip && !bInterrupted;
	const bool bRepeat = bMeleeBuffered && Action.Kind == ECombatAction::Melee && Action.From == CurrentWeapon;
	bMeleeBuffered = false;
	ClearWeaponAction(bInterrupted);
	if (!IsValid(CurrentWeapon)) return;
	InitializeWeaponWidgets();
	const APawn* Pawn = Cast<APawn>(GetOwner());
	if (!Pawn || !Pawn->IsLocallyControlled() || bInterrupted) return;
	if (bRepeat)
	{
		const AShooterCharacter* Character = Cast<AShooterCharacter>(Pawn);
		const AShooterPlayerController* PC = Cast<AShooterPlayerController>(Pawn->GetController());
		if (Character && Character->AreGameActionsEnabled() && PC && PC->CanUseWeaponInput())
		{
			// Dispatch after the finish multicast has reached every connection.
			GetWorld()->GetTimerManager().SetTimerForNextTick(FTimerDelegate::CreateWeakLambda(this, [this, Weapon = TWeakObjectPtr<AWeapon>(CurrentWeapon.Get())]()
			{
				if (Weapon.IsValid() && Weapon.Get() == CurrentWeapon && !Action.Serial && !IsMeleeActive())
					InitiateMelee();
			}));
			return;
		}
	}
	if (bSwitched && CurrentWeapon->Ammo == 0 && CarriedAmmo > 0)
		GetWorld()->GetTimerManager().SetTimerForNextTick(this, &ThisClass::Initiate_ReloadWeapon);
	else if (bTriggerPressed && CurrentWeapon->FireType == EFireType::Auto && CurrentWeapon->Ammo > 0)
		Local_FireWeapon();
}

void UCombatComponent::Initiate_FireWeapon_Pressed()
{
	bTriggerPressed = true;
	if (!IsValid(GetOwner())) return;
	if (GetOwner()->Implements<UPlayerInterface>() && IPlayerInterface::Execute_IsDeadOrDying(GetOwner()))
	{
		bTriggerPressed = false;
		return;
	}

	if (!IsValid(CurrentWeapon)) return;
	if (CurrentWeapon->GetWeaponState() == EWeaponState::Idle && CurrentWeapon->Ammo > 0)
	{
		Local_FireWeapon();
	}
}

void UCombatComponent::Initiate_FireWeapon_Released()
{
	bTriggerPressed = false;
}

bool UCombatComponent::CanFireLocally() const
{
	const APawn* Pawn = Cast<APawn>(GetOwner());
	if (!IsValid(Pawn) || !Pawn->IsLocallyControlled() || !IsValid(CurrentWeapon) || !IsValid(WeaponData)) return false;
	if (const AShooterPlayerController* PC = Cast<AShooterPlayerController>(Pawn->GetController()))
		if (!PC->CanUseWeaponInput()) return false;
	if (IsMeleeActive() || bAwaitingAction || Action.Serial || IPlayerInterface::Execute_IsDeadOrDying(GetOwner()) || CurrentWeapon->Ammo <= 0) return false;
	const EWeaponState::Type State = CurrentWeapon->GetWeaponState();
	return State != EWeaponState::Reloading && State != EWeaponState::Equipping &&
		GetWorld()->GetTimeSeconds() + 1.e-5 >= NextLocalFireTime &&
		FMath::IsFinite(CurrentWeapon->FireTime) && CurrentWeapon->FireTime > 0.f;
}

void UCombatComponent::Local_FireWeapon()
{
	if (!CanFireLocally()) return;
	const bool bCartridge = CurrentWeapon->WeaponType == ShooterTags::TAG_WeaponType_Shotgun;
	FHitResult Hit;
	FVector TraceStart, Aim;
	if (bCartridge)
	{
		if (!GetReticleRay(TraceStart, Aim)) return;
	}
	else if (!HitScanTrace(5.f, Hit, TraceStart)) return;
	NextLocalFireTime = GetWorld()->GetTimeSeconds() + CurrentWeapon->FireTime;
	// Local authority covers standalone and the listen host. Clients end protection
	// through the existing shot RPC, never by changing authoritative health state.
	if (!bCartridge)
		if (UShooterHealthComponent* Health = UShooterHealthComponent::FindHealthComponent(GetOwner()))
			Health->EndSpawnProtection();
	
	UAnimMontage* Montage1P = WeaponData->FirstPersonMontages.FindChecked(CurrentWeapon->WeaponType).FireMontage;
	USkeletalMeshComponent* Mesh1P = IPlayerInterface::Execute_GetSpecifcPawnMesh(GetOwner(), true);
	if (IsValid(Montage1P) && IsValid(Mesh1P))
	{
		Mesh1P->GetAnimInstance()->Montage_Play(Montage1P);
	}

	UAnimMontage* Montage3P = WeaponData->ThirdPersonMontages.FindChecked(CurrentWeapon->WeaponType).FireMontage;
	USkeletalMeshComponent* Mesh3P = IPlayerInterface::Execute_GetSpecifcPawnMesh(GetOwner(), false);
	if (IsValid(Montage3P) && IsValid(Mesh3P))
	{
		Mesh3P->GetAnimInstance()->Montage_Play(Montage3P);
	}

	APawn* OwningPawn = Cast<APawn>(GetOwner());
	if (IsValid(OwningPawn) && OwningPawn->IsLocallyControlled())
	{
		GetWorld()->GetTimerManager().SetTimer(FireTimer, this, &UCombatComponent::FireTimerFinished, CurrentWeapon->FireTime);

		if (bCartridge)
		{
			AWeapon* FiredWeapon = CurrentWeapon;
			const uint32 Serial = ++LocalCartridgeSerial;
			if (!OwningPawn->HasAuthority())
			{
				PendingCartridges.Add(Serial, FiredWeapon);
				--FiredWeapon->Ammo;
				ResolveCartridge(FiredWeapon, Aim, FMath::Rand());
			}
			ServerFireCartridge(FiredWeapon, Serial, Aim);
			if (CurrentWeapon != FiredWeapon) return; // The listen host spent its last shell.
			OnRoundFired.Broadcast(FiredWeapon->Ammo, FiredWeapon->MagCapacity, CarriedAmmo);
			if (AShooterCharacter* Character = Cast<AShooterCharacter>(OwningPawn))
				Character->GetWeaponRecoil()->NotifyLocalShot(FiredWeapon, Character->GetRecoilADSAlpha());
			return;
		}

		// Tell the weapon the impact point, normal, and physical material
		EPhysicalSurface SurfaceType = Hit.PhysMaterial.IsValid(false) ? Hit.PhysMaterial->SurfaceType.GetValue() : EPhysicalSurface::SurfaceType1;
		CurrentWeapon->Local_Fire(Hit.ImpactPoint, Hit.ImpactNormal, SurfaceType, true);

		// Send the server the hit info.
		const bool bHitPlayer = IsValid(Hit.GetActor()) ? Hit.GetActor()->Implements<UPlayerInterface>() : false;
		const bool bHeadShot = Hit.BoneName == "head";
		OnRoundFired.Broadcast(CurrentWeapon->Ammo, CurrentWeapon->MagCapacity, CarriedAmmo);
		if (AShooterCharacter* Character = Cast<AShooterCharacter>(OwningPawn))
			Character->GetWeaponRecoil()->NotifyLocalShot(CurrentWeapon, Character->GetRecoilADSAlpha());

		if (GetNetMode() == NM_Standalone) return;
		Server_FireWeapon(TraceStart, Hit, bHitPlayer, bHeadShot);
	}
}

void UCombatComponent::Server_FireWeapon_Implementation(const FVector_NetQuantize& TraceStart, const FHitResult& Impact, bool bScoredHit, bool bHeadShot)
{
	const AShooterGameModeBase* MatchMode = GetWorld()->GetAuthGameMode<AShooterGameModeBase>();
	if (IsMeleeActive() || !IsValid(MatchMode) || MatchMode->MatchStatus != EMatchStatus::Match) return;
	// Do your server-side rewind validation here...
	if (!IsValid(CurrentWeapon) || !IsValid(GetOwner()) || CurrentWeapon->WeaponType == ShooterTags::TAG_WeaponType_Shotgun) return;
	if (UShooterHealthComponent* Health = UShooterHealthComponent::FindHealthComponent(GetOwner()))
	{
		if (Health->IsDeadOrDying()) return;
		Health->EndSpawnProtection(); // Cancel before applying this shot's outgoing damage, even on a miss.
	}
	float Damage = bHeadShot ? CurrentWeapon->HeadShotDamage : CurrentWeapon->Damage;

	bool bLethal = false;
	bool bHit = false;
	if (IsValid(Impact.GetActor()) && Impact.GetActor()->Implements<UPlayerInterface>())
	{
		const UShooterHealthComponent* TargetHealth = UShooterHealthComponent::FindHealthComponent(Impact.GetActor());
		const float PreviousHealth = TargetHealth ? TargetHealth->GetHealth() : 0.f;
		UShooterDamageDirectionComponent* Feedback = UShooterDamageDirectionComponent::Find(Impact.GetActor());
		FVector SourceLocation = GetOwner()->GetActorLocation();
		FRotator SourceRotation;
		GetOwner()->GetActorEyesViewPoint(SourceLocation, SourceRotation);
		bLethal = IPlayerInterface::Execute_DoDamage(Impact.GetActor(), Damage, GetOwner());
		bHit = !TargetHealth || TargetHealth->GetHealth() < PreviousHealth;
		if (Feedback && TargetHealth && Impact.GetActor() != GetOwner() && bHit)
			Feedback->NotifyAcceptedDamage(PreviousHealth - TargetHealth->GetHealth(), SourceLocation);
	}
	else
	{
		bHit = false;
	}
	OnRoundReported.Broadcast(GetOwner(), Impact.GetActor(), bHit, bHit && bHeadShot, bHit && bLethal);
	
	if (GetNetMode() != NM_ListenServer || !Cast<APawn>(GetOwner())->IsLocallyControlled())
	{
		// We still need to update ammo server-side for non-hosting player-controlled proxies on a listen server
		CurrentWeapon->Auth_Fire();
	}
	Multicast_FireWeapon(Impact, CurrentWeapon->Ammo);
}

void UCombatComponent::Multicast_FireWeapon_Implementation(const FHitResult& Impact, int32 AuthAmmo)
{
	if (!IsValid(CurrentWeapon) || !IsValid(GetOwner())) return;
	if (Cast<APawn>(GetOwner())->IsLocallyControlled())
	{
		CurrentWeapon->Rep_Fire(AuthAmmo);
	}
	else
	{
		EPhysicalSurface SurfaceType = Impact.PhysMaterial.IsValid(false) ? Impact.PhysMaterial->SurfaceType.GetValue() : SurfaceType1;
		if (IsValid(CurrentWeapon))
		{
			CurrentWeapon->Local_Fire(Impact.ImpactPoint, Impact.ImpactNormal, SurfaceType, false);

			if (IsValid(WeaponData))
			{
				UAnimMontage* Montage1P = WeaponData->FirstPersonMontages.FindChecked(CurrentWeapon->WeaponType).FireMontage;
				USkeletalMeshComponent* Mesh1P = IPlayerInterface::Execute_GetSpecifcPawnMesh(GetOwner(), true);
				if (IsValid(Mesh1P) && IsValid(Montage1P))
				{
					Mesh1P->GetAnimInstance()->Montage_Play(Montage1P);
				}
				UAnimMontage* Montage3P = WeaponData->ThirdPersonMontages.FindChecked(CurrentWeapon->WeaponType).FireMontage;
				USkeletalMeshComponent* Mesh3P = IPlayerInterface::Execute_GetSpecifcPawnMesh(GetOwner(), false);
				if (IsValid(Mesh3P) && IsValid(Montage3P))
				{
					Mesh3P->GetAnimInstance()->Montage_Play(Montage3P);
				}

			}
		}
	}
}

void UCombatComponent::FireTimerFinished()
{
	if (!IsValid(GetOwner())) return;
	if (GetOwner()->Implements<UPlayerInterface>() && IPlayerInterface::Execute_IsDeadOrDying(GetOwner()))
	{
		bTriggerPressed = false;
		return;
	}

	if (!IsValid(CurrentWeapon)) return;
	if (IsMeleeActive() || CurrentWeapon->GetWeaponState() == EWeaponState::Reloading || CurrentWeapon->GetWeaponState() == EWeaponState::Equipping) return;
	if (CurrentWeapon->Ammo == 0 && CarriedAmmo > 0 && Cast<APawn>(GetOwner())->IsLocallyControlled())
	{
		Initiate_ReloadWeapon();
		return;
	}
	if (CurrentWeapon->FireType == EFireType::Auto && bTriggerPressed && CurrentWeapon->Ammo > 0)
	{
		Local_FireWeapon();
		return;
	}
	CurrentWeapon->SetWeaponState(EWeaponState::Idle);
}

void UCombatComponent::Initiate_ReloadWeapon()
{
	if (IsMeleeActive() || !IsValid(CurrentWeapon) || Action.Serial || bAwaitingAction || !IsValid(GetOwner()) ||
		CurrentWeapon->Ammo >= CurrentWeapon->MagCapacity || CarriedAmmo <= 0 ||
		IPlayerInterface::Execute_IsDeadOrDying(GetOwner())) return;
	RequestedAction = ECombatAction::Reload;
	bAwaitingAction = !GetOwner()->HasAuthority();
	Server_ReloadWeapon(CurrentWeapon);
}

void UCombatComponent::Server_ReloadWeapon_Implementation(AWeapon* RequestedWeapon)
{
	const int32* Reserve = IsValid(RequestedWeapon) ? CarriedAmmoMap.Find(RequestedWeapon->WeaponType) : nullptr;
	if (!Reserve || *Reserve <= 0 || RequestedWeapon != CurrentWeapon || RequestedWeapon->GetOwner() != GetOwner() ||
		RequestedWeapon->Ammo >= RequestedWeapon->MagCapacity || !Inventory.Contains(RequestedWeapon) ||
		Action.Serial || IPlayerInterface::Execute_IsDeadOrDying(GetOwner()))
	{
		ClientActionRejected();
		return;
	}
	StartWeaponAction(RequestedWeapon, nullptr, ECombatAction::Reload);
}

void UCombatComponent::Notify_ReloadWeapon()
{
	// The original pistol and rifle montages both call the Blueprint interface. Consume one refill per action.
	if (GetOwner()->HasAuthority() && IsValid(CurrentWeapon) && CurrentWeapon->WeaponType != ShooterTags::TAG_WeaponType_Shotgun)
		CommitReload();
}

void UCombatComponent::CommitReload()
{
	if (!Action.Serial || Action.Kind != ECombatAction::Reload || Action.bCommitted || !IsValid(CurrentWeapon) ||
		CurrentWeapon.Get() != Action.From.Get() || CurrentWeapon->GetWeaponState() != EWeaponState::Reloading ||
		IPlayerInterface::Execute_IsDeadOrDying(GetOwner())) return;
	int32* Reserve = CarriedAmmoMap.Find(CurrentWeapon->WeaponType);
	if (!Reserve) return;
	Action.bCommitted = true;
	const int32 Amount = FMath::Max(0, FMath::Min(CurrentWeapon->MagCapacity - CurrentWeapon->Ammo, *Reserve));
	CurrentWeapon->Ammo += Amount;
	*Reserve -= Amount;
	CarriedAmmo = *Reserve;
	UE_LOG(LogShooterInventory, Verbose, TEXT("Action %u reloaded %s instance %d transfer %d magazine %d reserve %d"),
		Action.Serial, *GetNameSafe(CurrentWeapon), Action.InstanceID, Amount, CurrentWeapon->Ammo, CarriedAmmo);
	Client_ReloadWeapon(CurrentWeapon, Action.Serial, CurrentWeapon->Ammo, CarriedAmmo);
}

void UCombatComponent::Client_ReloadWeapon_Implementation(AWeapon* Weapon, uint32 Serial, int32 NewWeaponAmmo, int32 NewCarriedAmmo)
{
	if (!IsValid(Weapon) || Serial != Action.Serial || Weapon != Action.From.Get() || Action.Kind != ECombatAction::Reload) return;
	Weapon->Ammo = NewWeaponAmmo;
	if (CurrentWeapon == Weapon)
	{
		CarriedAmmo = NewCarriedAmmo;
		InitializeWeaponWidgets();
	}
}

void UCombatComponent::Initiate_AimPressed()
{
	if (!IsValid(GetOwner())) return;
	if (GetOwner()->Implements<UPlayerInterface>() && IPlayerInterface::Execute_IsDeadOrDying(GetOwner())) return;
	
	Local_Aim(true);
	Server_Aim(true);
}

void UCombatComponent::Server_Aim_Implementation(bool bPressed)
{
	Local_Aim(bPressed);
}

void UCombatComponent::Initiate_AimReleased()
{
	Local_Aim(false);
	Server_Aim(false);
}

void UCombatComponent::Local_Aim(bool bPressed)
{
	if (bPressed && IsMeleeActive()) return;
	bAiming = bPressed;
	OnAimingStatusChanged.Broadcast(bAiming);
	OnAim(bPressed);
}

void UCombatComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	if (!ActiveReloadSounds.IsEmpty())
	{
		ActiveReloadSounds.RemoveAllSwap([](const TWeakObjectPtr<UAudioComponent>& Sound)
		{
			return !Sound.IsValid() || !Sound->IsPlaying();
		});
		if (!ActiveReloadSounds.IsEmpty() && !CanHearReload())
		{
			UE_LOG(LogShooterInventory, Verbose, TEXT("Stopped reload audio outside hearing range in %s"), *GetWorld()->GetPathName());
			StopReloadSounds();
		}
	}

	APawn* OwningPawn = Cast<APawn>(GetOwner());
	if (!IsValid(OwningPawn) || !OwningPawn->IsLocallyControlled()) return;

	if (APlayerController* PC = Cast<APlayerController>(OwningPawn->GetController()); IsValid(PC))
	{
		FVector ReticleWorldLocation;
		FVector ReticleWorlDirection;
		if (!GetReticleRay(ReticleWorldLocation, ReticleWorlDirection)) return;

		
		Local_PlayerHitResult.Start = ReticleWorldLocation;
		Local_PlayerHitResult.End = Local_PlayerHitResult.Start + ReticleWorlDirection * TraceLength;
		Local_PlayerHitResult.bHitPlayerLastFrame = Local_PlayerHitResult.bHitPlayer;

		FHitResult TraceHit;
		FCollisionQueryParams QueryParams;
		QueryParams.AddIgnoredActor(GetOwner());
		for (AWeapon* Weapon : Inventory)
		{
			QueryParams.AddIgnoredActor(Weapon);
		}
		FCollisionResponseParams ResponseParams;
		ResponseParams.CollisionResponse.SetAllChannels(ECR_Ignore);
		ResponseParams.CollisionResponse.SetResponse(ECC_WorldStatic, ECR_Block);
		ResponseParams.CollisionResponse.SetResponse(ECC_WorldDynamic, ECR_Block);
		ResponseParams.CollisionResponse.SetResponse(ECC_PhysicsBody, ECR_Block);
		ResponseParams.CollisionResponse.SetResponse(ECC_Pawn, ECR_Block);
			
		GetWorld()->LineTraceSingleByChannel(TraceHit, Local_PlayerHitResult.Start, Local_PlayerHitResult.End, ECC_Weapon, QueryParams, ResponseParams);
			
		Local_PlayerHitResult.End = TraceHit.bBlockingHit ? TraceHit.ImpactPoint : Local_PlayerHitResult.End;
		if (IsValid(TraceHit.GetActor()) && TraceHit.GetActor()->Implements<UPlayerInterface>())
		{
			Local_PlayerHitResult.bHitPlayer = true;
		}
		else
		{
			Local_PlayerHitResult.bHitPlayer = false;
		}
		
		Local_PlayerHitResult.bHeadShot = TraceHit.bBlockingHit && TraceHit.BoneName == "head";
			
		if (Local_PlayerHitResult.bHitPlayer != Local_PlayerHitResult.bHitPlayerLastFrame)
		{
			OnTargetingPlayerStatusChanged.Broadcast(Local_PlayerHitResult.bHitPlayer);
		}
	}
}

bool UCombatComponent::GetReticleRay(FVector& OutStart, FVector& OutDirection) const
{
	const APawn* Pawn = Cast<APawn>(GetOwner());
	const APlayerController* PC = Pawn ? Cast<APlayerController>(Pawn->GetController()) : nullptr;
	if (!PC || !PC->IsLocalController()) return false;
	int32 Width = 0, Height = 0;
	PC->GetViewportSize(Width, Height);
	return Width > 0 && Height > 0 &&
		UGameplayStatics::DeprojectScreenToWorld(PC, FVector2D(Width * 0.5, Height * 0.5), OutStart, OutDirection) &&
		!OutStart.ContainsNaN() && !OutDirection.ContainsNaN() && !OutDirection.IsNearlyZero();
}

bool UCombatComponent::HitScanTrace(float SweepRadius, FHitResult& OutHit, FVector& OutStart)
{
	FVector Direction;
	if (!GetReticleRay(OutStart, Direction)) return false;
	FCollisionQueryParams QueryParams;
	QueryParams.bReturnPhysicalMaterial = true;
	QueryParams.AddIgnoredActor(GetOwner());
	for (AWeapon* Weapon : Inventory) QueryParams.AddIgnoredActor(Weapon);
	FCollisionResponseParams ResponseParams;
	ResponseParams.CollisionResponse.SetAllChannels(ECR_Ignore);
	ResponseParams.CollisionResponse.SetResponse(ECC_Pawn, ECR_Block);
	ResponseParams.CollisionResponse.SetResponse(ECC_WorldStatic, ECR_Block);
	ResponseParams.CollisionResponse.SetResponse(ECC_WorldDynamic, ECR_Block);
	ResponseParams.CollisionResponse.SetResponse(ECC_PhysicsBody, ECR_Block);
	const FVector End = OutStart + Direction * TraceLength;
	if (!GetWorld()->SweepSingleByChannel(OutHit, OutStart, End, FQuat::Identity, ECC_Weapon,
		FCollisionShape::MakeSphere(SweepRadius), QueryParams, ResponseParams))
	{
		OutHit.ImpactPoint = End;
		OutHit.ImpactNormal = -Direction;
	}
	return true;
}

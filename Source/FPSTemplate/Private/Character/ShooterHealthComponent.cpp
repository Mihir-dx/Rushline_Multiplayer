// Fill out your copyright notice in the Description page of Project Settings.


#include "Character/ShooterHealthComponent.h"
#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "Net/UnrealNetwork.h"
#include "TimerManager.h"

UShooterHealthComponent::UShooterHealthComponent()
{
	PrimaryComponentTick.bStartWithTickEnabled = false;
	PrimaryComponentTick.bCanEverTick = false;

	SetIsReplicatedByDefault(true);

	Health = 100.f;
	MaxHealth = 100.f;
	DeathState = EDeathState::NotDead;
}

void UShooterHealthComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(UShooterHealthComponent, DeathState);
	DOREPLIFETIME(UShooterHealthComponent, SpawnProtectionEndTime);
	DOREPLIFETIME_CONDITION(UShooterHealthComponent, Health, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(UShooterHealthComponent, MaxHealth, COND_OwnerOnly);
}

float UShooterHealthComponent::GetHealthNormalized() const
{
	return ((MaxHealth > 0.0f) ? (Health / MaxHealth) : 0.0f);
}

double UShooterHealthComponent::GetProtectionTimeSeconds() const
{
	const UWorld* World = GetWorld();
	if (!World) return 0.;
	if (GetOwner() && !GetOwner()->HasAuthority())
		if (const AGameStateBase* GameState = World->GetGameState()) return GameState->GetServerWorldTimeSeconds();
	return World->GetTimeSeconds();
}

float UShooterHealthComponent::GetSpawnProtectionSecondsRemaining() const
{
	if (IsDeadOrDying() || SpawnProtectionEndTime <= 0.) return 0.f;
	return static_cast<float>(FMath::Max(0., SpawnProtectionEndTime - GetProtectionTimeSeconds()));
}

bool UShooterHealthComponent::IsSpawnProtected() const
{
	return GetSpawnProtectionSecondsRemaining() > 0.f;
}

void UShooterHealthComponent::StartSpawnProtection(float Duration)
{
	if (!GetOwner() || !GetOwner()->HasAuthority() || !GetWorld() || IsDeadOrDying()) return;
	if (!FMath::IsFinite(Duration) || Duration <= 0.f) { EndSpawnProtection(); return; }
	SpawnProtectionEndTime = GetWorld()->GetTimeSeconds() + Duration;
	RefreshSpawnProtectionState();
	GetOwner()->ForceNetUpdate();
}

void UShooterHealthComponent::EndSpawnProtection()
{
	if (!GetOwner() || !GetOwner()->HasAuthority() || SpawnProtectionEndTime == 0.) return;
	SpawnProtectionEndTime = 0.;
	RefreshSpawnProtectionState();
	GetOwner()->ForceNetUpdate();
}

void UShooterHealthComponent::OnRep_SpawnProtectionEndTime()
{
	RefreshSpawnProtectionState();
}

void UShooterHealthComponent::RefreshSpawnProtectionState()
{
	const float Remaining = GetSpawnProtectionSecondsRemaining();
	const bool bProtected = Remaining > 0.f;
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(SpawnProtectionTimer);
		if (bProtected)
		{
			// Re-query on wake: a client's synchronized server clock can be corrected in flight.
			World->GetTimerManager().SetTimer(SpawnProtectionTimer, this,
				&ThisClass::RefreshSpawnProtectionState, FMath::Max(Remaining, 0.01f), false);
		}
	}
	if (!bProtected && SpawnProtectionEndTime != 0. && GetOwner() && GetOwner()->HasAuthority())
	{
		// Replicate expiry too, so a client's clock estimate cannot leave the glow stuck on.
		SpawnProtectionEndTime = 0.;
		GetOwner()->ForceNetUpdate();
	}
	if (bNotifiedSpawnProtected != bProtected)
	{
		bNotifiedSpawnProtected = bProtected;
		OnSpawnProtectionChanged.Broadcast(bProtected);
	}
}

void UShooterHealthComponent::StartDeath(AActor* Instigator)
{
	if (DeathState != EDeathState::NotDead)
	{
		return;
	}

	DeathState = EDeathState::DeathStarted;
	EndSpawnProtection();
	// On clients, death can replicate before the cleared protection deadline.
	RefreshSpawnProtectionState();

	AActor* Owner = GetOwner();
	check(Owner);

	OnDeathStarted.Broadcast(Owner, Instigator);

	Owner->ForceNetUpdate();
}

void UShooterHealthComponent::FinishDeath(AActor* Instigator)
{
	if (DeathState != EDeathState::DeathStarted)
	{
		return;
	}

	DeathState = EDeathState::DeathFinished;

	AActor* Owner = GetOwner();
	check(Owner);

	OnDeathFinished.Broadcast(Owner, Instigator);

	Owner->ForceNetUpdate();
}

void UShooterHealthComponent::BeginPlay()
{
	Super::BeginPlay();
	RefreshSpawnProtectionState();
}

void UShooterHealthComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld()) World->GetTimerManager().ClearTimer(SpawnProtectionTimer);
	Super::EndPlay(EndPlayReason);
}

bool UShooterHealthComponent::ChangeHealthByAmount(float Amount, AActor* Instigator)
{
	if (!GetOwner() || !GetOwner()->HasAuthority() || !FMath::IsFinite(Amount) || IsDeadOrDying()) return false;
	// Reject damage before changing health or emitting any health/death notification.
	// Healing remains available during protection.
	if (Amount < 0.f && IsSpawnProtected()) return false;
	float OldValue = Health;
	Health = FMath::Clamp(Health + Amount, 0.f, MaxHealth);
	OnHealthChanged.Broadcast(this, OldValue, Health, Instigator);
	if (Health <= 0.f)
	{
		StartDeath(Instigator);
		return true;
	}
	return false;
}

void UShooterHealthComponent::ChangeMaxHealthByAmount(float Amount, AActor* Instigator)
{
	float OldValue = MaxHealth;
	MaxHealth += Amount;
	OnHealthChanged.Broadcast(this, OldValue, MaxHealth, Instigator);
}

void UShooterHealthComponent::HandleOutOfHealth()
{
	
}

void UShooterHealthComponent::OnRep_DeathState(EDeathState OldDeathState)
{
	const EDeathState NewDeathState = DeathState;
	
	// Revert the death state for now since we rely on StartDeath and FinishDeath to change it.
	DeathState = OldDeathState;

	if (OldDeathState > NewDeathState)
	{
		// The server is trying to set us back but we've already predicted past the server state.
		UE_LOG(LogTemp, Warning, TEXT("HealthComponent: Predicted past server death state [%d] -> [%d] for owner [%s]."), (uint8)OldDeathState, (uint8)NewDeathState, *GetNameSafe(GetOwner()));
		return;
	}

	if (OldDeathState == EDeathState::NotDead)
	{
		if (NewDeathState == EDeathState::DeathStarted)
		{
			StartDeath(nullptr);
		}
		else if (NewDeathState == EDeathState::DeathFinished)
		{
			StartDeath(nullptr);
			FinishDeath(nullptr);
		}
		else
		{
			UE_LOG(LogTemp, Error, TEXT("HealthComponent: Invalid death transition [%d] -> [%d] for owner [%s]."), (uint8)OldDeathState, (uint8)NewDeathState, *GetNameSafe(GetOwner()));
		}
	}
	else if (OldDeathState == EDeathState::DeathStarted)
	{
		if (NewDeathState == EDeathState::DeathFinished)
		{
			FinishDeath(nullptr);
		}
		else
		{
			UE_LOG(LogTemp, Error, TEXT("HealthComponent: Invalid death transition [%d] -> [%d] for owner [%s]."), (uint8)OldDeathState, (uint8)NewDeathState, *GetNameSafe(GetOwner()));
		}
	}
}

void UShooterHealthComponent::OnRep_Health(float OldValue)
{
	OnHealthChanged.Broadcast(this, OldValue, Health, nullptr);
}

void UShooterHealthComponent::OnRep_MaxHealth(float OldValue)
{
	OnMaxHealthChanged.Broadcast(this, OldValue, MaxHealth, nullptr);
}


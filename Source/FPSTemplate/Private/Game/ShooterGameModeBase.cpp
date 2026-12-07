#include "Game/ShooterGameModeBase.h"
#include "Character/ShooterHealthComponent.h"
#include "Combat/CombatComponent.h"
#include "Weapon/Weapon.h"

#include "Game/MatchGameState.h"
#include "GameFramework/Character.h"
#include "GameFramework/PlayerStart.h"
#include "Kismet/GameplayStatics.h"
#include "Player/DSPlayerController.h"
#include "Player/MatchPlayerState.h"

AShooterGameModeBase::AShooterGameModeBase()
{
	RespawnTime = 2.f;
}

void AShooterGameModeBase::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	
}

bool AShooterGameModeBase::IsShotgunAvailable() const
{
	return MatchStatus == EMatchStatus::Match && GetWorld()->GetTimeSeconds() >= NextShotgunTime;
}

bool AShooterGameModeBase::TryCollectShotgun(UCombatComponent* Combat, TSubclassOf<AWeapon> WeaponClass, float Cooldown)
{
	if (!Combat || !IsShotgunAvailable()) return false;
	AWeapon* Weapon = Combat->GrantPickupWeapon(WeaponClass);
	if (!Weapon) return false;
	// Keep the cooldown across pad streaming. Other holders can keep their remaining shells.
	MatchShotguns.RemoveAll([](const TWeakObjectPtr<AWeapon>& Held) { return !Held.IsValid(); });
	MatchShotguns.Add(Weapon);
	NextShotgunTime = GetWorld()->GetTimeSeconds() + FMath::Max(0.f, Cooldown);
	return true;
}

void AShooterGameModeBase::StartPlayerElimination(float ElimTime, ACharacter* ElimmedCharacter,
	APlayerController* VictimController, APlayerController* AttackerController)
{
	if (MatchStatus != EMatchStatus::Match || !IsValid(VictimController)) return;
	if (FTimerHandle* Existing = Timers.Find(VictimController))
	{
		GetWorldTimerManager().ClearTimer(*Existing);
		Timers.Remove(VictimController);
	}
	FTimerDelegate ElimTimerDelegate;
	FTimerHandle TimerHandle;
	const TWeakObjectPtr<ACharacter> WeakCharacter(ElimmedCharacter);
	const TWeakObjectPtr<APlayerController> WeakVictim(VictimController);
	const TWeakObjectPtr<APlayerController> WeakAttacker(AttackerController);
	ElimTimerDelegate.BindWeakLambda(this, [this, WeakCharacter, WeakVictim, WeakAttacker]()
	{
		if (APlayerController* Victim = WeakVictim.Get())
		{
			Timers.Remove(Victim);
			if (MatchStatus == EMatchStatus::Match)
				PlayerEliminated(WeakCharacter.Get(), Victim, WeakAttacker.Get());
		}
	});
	GetWorldTimerManager().SetTimer(TimerHandle, ElimTimerDelegate, ElimTime + RespawnTime, false);
	Timers.Add(VictimController, TimerHandle);
}

void AShooterGameModeBase::PlayerEliminated(ACharacter* ElimmedCharacter, APlayerController* VictimController,
                                            APlayerController* AttackerController)
{
	RequestRespawn(ElimmedCharacter, VictimController);
}

void AShooterGameModeBase::RequestRespawn(ACharacter* ElimmedCharacter, AController* ElimmedController)
{
	if (!HasAuthority() || MatchStatus != EMatchStatus::Match) return;
	if (ElimmedCharacter)
	{
		ElimmedCharacter->Reset();
		ElimmedCharacter->Destroy();
	}
	if (ElimmedController)
	{
		TArray<AActor*> PlayerStarts;
		UGameplayStatics::GetAllActorsOfClass(this, APlayerStart::StaticClass(), PlayerStarts);
		if (PlayerStarts.IsEmpty()) return;
		int32 Selection = FMath::RandRange(0, PlayerStarts.Num() - 1);
		RestartPlayerAtPlayerStart(ElimmedController, PlayerStarts[Selection]);
		// The replacement pawn is possessed now; grant immunity before the next gameplay tick.
		if (UShooterHealthComponent* Health = UShooterHealthComponent::FindHealthComponent(ElimmedController->GetPawn()))
			Health->StartSpawnProtection(SpawnProtectionDuration);
	}
}

void AShooterGameModeBase::OnMatchEnded()
{
	if (!HasAuthority() || bScorecardFinalized) return;
	for (const TWeakObjectPtr<AWeapon>& Held : MatchShotguns)
	{
		if (AWeapon* Weapon = Held.Get())
			if (auto* Combat = UCombatComponent::FindCombatComponent(Weapon->GetOwner())) Combat->RetirePickupWeapon(Weapon);
	}
	MatchShotguns.Reset();
	NextShotgunTime = 0.;
	AMatchGameState* MatchGameState = GetGameState<AMatchGameState>();
	if (!IsValid(MatchGameState))
	{
		UE_LOG(LogTemp, Error, TEXT("Scorecard requires AMatchGameState on the match GameMode."));
		Super::OnMatchEnded();
		return;
	}
	bScorecardFinalized = true;
	Super::OnMatchEnded();
	ClearRespawnTimers();

	TArray<AMatchPlayerState*> Participants;
	int32 HighestKills = 0;
	for (APlayerState* State : MatchGameState->PlayerArray)
	{
		AMatchPlayerState* Player = Cast<AMatchPlayerState>(State);
		if (!AMatchGameState::IsScorecardParticipant(Player)) continue;
		InitializeScorecardIdentity(Player->GetPlayerController());
		Participants.Add(Player);
		HighestKills = FMath::Max(HighestKills, Player->GetScoredElims());
	}

	FPostMatchResults Results;
	TArray<FString> LeaderIds;
	for (AMatchPlayerState* Player : Participants)
	{
		const EScorecardOutcome Outcome = Scorecard::GetOutcome(Player->GetScoredElims(), HighestKills);
		Player->FreezeMatchStats(Outcome);
		FScorecardPlayerRow& Row = Results.Players.AddDefaulted_GetRef();
		Row.PlayerId = Player->GetPlayerId();
		Row.Username = Player->GetPlayerName();
		Row.Stats = Player->GetScorecardStats();
		Row.Outcome = Outcome;
		if (Outcome == EScorecardOutcome::Win)
		{
			if (const ADSPlayerController* PC = Cast<ADSPlayerController>(Player->GetPlayerController());
				IsValid(PC) && !PC->Username.IsEmpty())
			{
				LeaderIds.AddUnique(PC->Username);
			}
		}
	}
	Results.Players.Sort(Scorecard::IsBefore);
	if (const AMatchTimingState* PublishedTiming = GetMatchTimingState())
		Results.MatchId = PublishedTiming->GetSnapshot().MatchId;
	Results.ReturnToLobbyServerTime = GetReturnToLobbyDeadline();
	Results.bFinalized = true;
	MatchGameState->PublishPostMatchResults(Results);

	// Preserve the existing success-driven persistence flow. NoContest is display-only.
	if (!LeaderIds.IsEmpty()) UpdateLeaderboard(LeaderIds);
}

void AShooterGameModeBase::InitializeScorecardIdentity(AController* Controller)
{
	if (!IsValid(Controller)) return;
	AMatchPlayerState* Player = Controller->GetPlayerState<AMatchPlayerState>();
	if (!IsValid(Player)) return;
	const ADSPlayerController* PC = Cast<ADSPlayerController>(Controller);
	if (IsValid(PC) && !PC->Username.IsEmpty())
	{
		if (Player->GetPlayerName() != PC->Username) Player->SetPlayerName(PC->Username);
	}
	else if (Player->GetPlayerName().IsEmpty())
	{
		Player->SetPlayerName(FString::Printf(TEXT("Player %d"), Player->GetPlayerId()));
	}
}

void AShooterGameModeBase::PostLogin(APlayerController* NewPlayer)
{
	Super::PostLogin(NewPlayer);
	InitializeScorecardIdentity(NewPlayer);
	EnsurePlayerColorAssigned(NewPlayer);
}

void AShooterGameModeBase::InitSeamlessTravelPlayer(AController* NewController)
{
	Super::InitSeamlessTravelPlayer(NewController);
	InitializeScorecardIdentity(NewController);
	EnsurePlayerColorAssigned(NewController);
}

void AShooterGameModeBase::EnsurePlayerColorAssigned(AController* Controller)
{
	if (!HasAuthority() || !IsValid(Controller)) return;
	AMatchPlayerState* Player = Controller->GetPlayerState<AMatchPlayerState>();
	if (!IsValid(Player) || Player->IsOnlyASpectator() || Player->IsInactive()) return;
	if (const uint8* Reserved = PlayerColorReservations.Find(Player))
	{
		Player->AssignPlayerColorSlot(*Reserved);
		return;
	}
	const uint8 Slot = PlayerColors::FirstFreeSlot(UsedPlayerColors);
	// Keep departed reservations until this world ends; this match has no backfill.
	PlayerColorReservations.Add(Player, Slot);
	if (!PlayerColors::IsValidSlot(Slot))
	{
		UE_LOG(LogTemp, Warning, TEXT("Player colors: no free slot in this six-player match; retaining default appearance."));
		return;
	}
	UsedPlayerColors |= 1 << Slot;
	Player->AssignPlayerColorSlot(Slot);
}

void AShooterGameModeBase::Logout(AController* Exiting)
{
	if (APlayerController* PC = Cast<APlayerController>(Exiting))
	{
		if (FTimerHandle* Handle = Timers.Find(PC)) GetWorldTimerManager().ClearTimer(*Handle);
		Timers.Remove(PC);
	}
	Super::Logout(Exiting);
}

void AShooterGameModeBase::ClearRespawnTimers()
{
	for (auto& Pair : Timers) GetWorldTimerManager().ClearTimer(Pair.Value);
	Timers.Empty();
}

void AShooterGameModeBase::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	ClearRespawnTimers();
	Super::EndPlay(EndPlayReason);
}

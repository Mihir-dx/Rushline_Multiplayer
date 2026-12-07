// Fill out your copyright notice in the Description page of Project Settings.


#include "Game/MatchGameState.h"

#include "Player/MatchPlayerState.h"
#include "Net/UnrealNetwork.h"


AMatchGameState::AMatchGameState()
{
	Leaders = TArray<TObjectPtr<AMatchPlayerState>>();
	bHasFirstBloodBeenHad = false;
}

AMatchPlayerState* AMatchGameState::GetLeader() const
{
	if (Leaders.Num() == 1)
	{
		return Leaders[0];
	}
	return nullptr;
}

void AMatchGameState::UpdateLeader()
{
	if (!HasAuthority()) return;
	Leaders.Empty();
	int32 HighestScore = INDEX_NONE;
	for (APlayerState* PlayerState : PlayerArray)
	{
		AMatchPlayerState* Player = Cast<AMatchPlayerState>(PlayerState);
		if (!IsScorecardParticipant(Player)) continue;
		const int32 PlayerScore = Player->GetScoredElims();
		if (PlayerScore > HighestScore)
		{
			HighestScore = PlayerScore;
			Leaders.Reset();
			Leaders.Add(Player);
		}
		else if (PlayerScore == HighestScore)
		{
			Leaders.Add(Player);
		}
	}

	bHasFirstBloodBeenHad = true;
}

bool AMatchGameState::IsScorecardParticipant(const AMatchPlayerState* Player)
{
	return IsValid(Player) && !Player->IsOnlyASpectator() && !Player->IsInactive();
}

void AMatchGameState::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AMatchGameState, PostMatchResults);
}

void AMatchGameState::AddPlayerState(APlayerState* PlayerState)
{
	Super::AddPlayerState(PlayerState);
	OnScorecardRosterChanged.Broadcast();
}

void AMatchGameState::RemovePlayerState(APlayerState* PlayerState)
{
	Super::RemovePlayerState(PlayerState);
	OnScorecardRosterChanged.Broadcast();
}

void AMatchGameState::PublishPostMatchResults(const FPostMatchResults& Results)
{
	if (!HasAuthority() || PostMatchResults.bFinalized || !Results.bFinalized) return;
	PostMatchResults = Results;
	OnScorecardResultsChanged.Broadcast();
	ForceNetUpdate();
}

void AMatchGameState::OnRep_PostMatchResults()
{
	OnScorecardResultsChanged.Broadcast();
}

bool AMatchGameState::IsTiedForTheLead(AMatchPlayerState* PlayerState)
{
	if (Leaders.Contains(PlayerState)) return true;
	return false;
}

TArray<AMatchPlayerState*> AMatchGameState::GetLeaders() const
{
	return Leaders;
}

void AMatchGameState::BeginPlay()
{
	Super::BeginPlay();
	
}

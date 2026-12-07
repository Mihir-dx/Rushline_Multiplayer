// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameState.h"
#include "ShooterTypes/ScorecardTypes.h"
#include "MatchGameState.generated.h"

class AMatchPlayerState;
DECLARE_MULTICAST_DELEGATE(FOnScorecardRosterChanged);
DECLARE_MULTICAST_DELEGATE(FOnScorecardResultsChanged);

/**
 * 
 */
UCLASS()
class FPSTEMPLATE_API AMatchGameState : public AGameState
{
	GENERATED_BODY()
public:
	AMatchGameState();
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void AddPlayerState(APlayerState* PlayerState) override;
	virtual void RemovePlayerState(APlayerState* PlayerState) override;
	const FPostMatchResults& GetPostMatchResults() const { return PostMatchResults; }
	void PublishPostMatchResults(const FPostMatchResults& Results);
	static bool IsScorecardParticipant(const AMatchPlayerState* Player);
	FOnScorecardRosterChanged OnScorecardRosterChanged;
	FOnScorecardResultsChanged OnScorecardResultsChanged;

	AMatchPlayerState* GetLeader() const;

	void UpdateLeader();
	bool HasFirstBloodBeenHad() const { return bHasFirstBloodBeenHad; }
	bool IsTiedForTheLead(AMatchPlayerState* PlayerState);
	TArray<AMatchPlayerState*> GetLeaders() const;
	
protected:
	virtual void BeginPlay() override;
private:
	UPROPERTY(ReplicatedUsing=OnRep_PostMatchResults)
	FPostMatchResults PostMatchResults;
	UFUNCTION()
	void OnRep_PostMatchResults();

	UPROPERTY()
	TArray<TObjectPtr<AMatchPlayerState>> Leaders;

	UPROPERTY()
	TArray<TObjectPtr<AMatchPlayerState>> SortedPlayerStates;

	bool bHasFirstBloodBeenHad;
};

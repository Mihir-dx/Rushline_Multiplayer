#pragma once

#include "CoreMinimal.h"
#include "Data/SpecialElimData.h"
#include "Player/DS_MatchPlayerState.h"
#include "ShooterTypes/ScorecardTypes.h"
#include "ShooterTypes/PlayerColorTypes.h"
#include "MatchPlayerState.generated.h"

enum class ESpecialElimType : uint16;
class AMatchPlayerState;

DECLARE_MULTICAST_DELEGATE_TwoParams(FOnScorecardPlayerChanged, AMatchPlayerState*, bool);
DECLARE_MULTICAST_DELEGATE_OneParam(FOnPlayerColorChanged, AMatchPlayerState*);

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnScoreChanged, int32, NewScore);

UCLASS()
class FPSTEMPLATE_API AMatchPlayerState : public ADS_MatchPlayerState
{
	GENERATED_BODY()
public:
	AMatchPlayerState();
	virtual void OnMatchEnded(const FString& Username) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void OnRep_PlayerName() override;
	virtual void OnRep_PlayerId() override;
	virtual void OnRep_bIsInactive() override;

	UFUNCTION(BlueprintPure, Category="Player Colors")
	uint8 GetPlayerColorSlot() const { return PlayerColorSlot; }
	FOnPlayerColorChanged OnPlayerColorChanged;

	UFUNCTION(BlueprintPure, Category="Scorecard")
	const FScorecardStats& GetScorecardStats() const { return ScorecardStats; }
	bool AreScorecardStatsFrozen() const { return bStatsFrozen; }
	EScorecardOutcome GetFinalOutcome() const { return FinalOutcome; }
	void FreezeMatchStats(EScorecardOutcome Outcome);
	FOnScorecardPlayerChanged OnScorecardPlayerChanged;

	void AddScoredElim();
	void AddDefeat();
	void AddHit();
	void AddMiss();
	APlayerState* GetLastAttacker() const { return LastAttacker; }
	void SetLastAttacker(APlayerState* Attacker) { if (HasAuthority() && !bStatsFrozen) LastAttacker = Attacker; }
	bool IsOnStreak() const { return bOnStreak; }
	void SetOnStreak(bool bIsOnStreak) { if (HasAuthority() && !bStatsFrozen) bOnStreak = bIsOnStreak; }
	int32 GetScoredElims() const { return ScoredElims; }

	void AddHeadShotElim();
	void AddSequentialElim(int32 SequenceCount);
	void UpdateHighestStreak(int32 StreakCount);
	void AddRevengeElim();
	void AddDethroneElim();
	void AddShowStopperElim();
	void GotFirstBlood();
	void IsTheWinner();

	UFUNCTION(Client, Reliable)
	void Client_SpecialElim(const ESpecialElimType& SpecialElim, int32 SequentialElimCount, int32 StreakCount, int32 ElimScore);

	UFUNCTION(Client, Reliable)
	void Client_ScoredElim(int32 ElimScore);

	UFUNCTION(Client, Reliable)
	void Client_LostTheLead();

	UPROPERTY(BlueprintAssignable)
	FOnScoreChanged OnScoreChanged;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly)
	TObjectPtr<USpecialElimData> SpecialElimData;

	TArray<ESpecialElimType> DecodeElimBitmask(ESpecialElimType ElimTypeBitmask);

protected:
	
	UPROPERTY(EditDefaultsOnly, Category = "UI")
	TSubclassOf<UUserWidget> SpecialElimWidgetClass;
	
private:
	friend class AShooterGameModeBase;
	friend class FPlayerColorStateTest;
	UPROPERTY(ReplicatedUsing=OnRep_PlayerColorSlot)
	uint8 PlayerColorSlot = PlayerColors::Unassigned;
	void AssignPlayerColorSlot(uint8 Slot);
	UFUNCTION()
	void OnRep_PlayerColorSlot();

	friend class FScorecardCountersTest;
	friend class FShotgunAuthorityTest;
	UPROPERTY(ReplicatedUsing=OnRep_ScorecardStats)
	FScorecardStats ScorecardStats;

	UFUNCTION()
	void OnRep_ScorecardStats(FScorecardStats PreviousStats);
	void RefreshScorecardStats();
	int32 SequentialElimEvents = 0;
	bool bStatsFrozen = false;
	bool bStatsSubmissionStarted = false;
	EScorecardOutcome FinalOutcome = EScorecardOutcome::Unfinalized;

	int32 ScoredElims;
	int32 Defeats;
	int32 Hits;
	int32 Misses;
	bool bOnStreak;

	int32 HeadShotElims;
	TMap<int32, int32> SequentialElims;
	int32 HighestStreak;
	int32 RevengeElims;
	int32 DethroneElims;
	int32 ShowStopperElims;
	bool bFirstBlood;
	bool bWinner;

	UPROPERTY()
	TObjectPtr<APlayerState> LastAttacker;

	TQueue<FSpecialElimInfo> SpecialElimQueue;
	bool bIsProcessingQueue;

	void ProcessNextSpecialElim();
	void ShowSpecialElim(const FSpecialElimInfo& ElimMessageInfo);
};



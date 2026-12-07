// Fill out your copyright notice in the Description page of Project Settings.


#include "Player/MatchPlayerState.h"
#include "ShooterTypes/ShooterTypes.h"
#include "UI/Elims/SpecialElimWidget.h"
#include "DedicatedServers/Public/UI/HTTP/HTTPRequestTypes.h"
#include "Game/MatchGameState.h"
#include "Kismet/GameplayStatics.h"
#include "Net/UnrealNetwork.h"

AMatchPlayerState::AMatchPlayerState()
{
	SetNetUpdateFrequency(100.f);
	
	ScoredElims = 0;
	Defeats = 0;
	Hits = 0;
	Misses = 0;
	bOnStreak = false;
	HeadShotElims = 0;
	SequentialElims = TMap<int32, int32>();
	HighestStreak = 0;
	RevengeElims = 0;
	DethroneElims = 0;
	ShowStopperElims = 0;
	bFirstBlood = false;
	bWinner = false;
}

void AMatchPlayerState::OnMatchEnded(const FString& Username)
{
	if (!HasAuthority() || !bStatsFrozen || bStatsSubmissionStarted || Username.IsEmpty()
		|| FinalOutcome == EScorecardOutcome::Unfinalized
		|| FinalOutcome == EScorecardOutcome::NoContest) return;
	bStatsSubmissionStarted = true;
	Super::OnMatchEnded(Username);
	
	FDSRecordMatchStatsInput RecordMatchStatsInput;
	RecordMatchStatsInput.username = Username;
    if (const AMatchGameState* State = GetWorld()->GetGameState<AMatchGameState>())
        RecordMatchStatsInput.matchId = State->GetPostMatchResults().MatchId.ToString(EGuidFormats::Digits).ToLower();
	
	RecordMatchStatsInput.matchStats.scoredElims = ScoredElims;
	RecordMatchStatsInput.matchStats.defeats = Defeats;
	RecordMatchStatsInput.matchStats.hits = Hits;
	RecordMatchStatsInput.matchStats.misses = Misses;
	RecordMatchStatsInput.matchStats.headShotElims = HeadShotElims;
	RecordMatchStatsInput.matchStats.highestStreak = HighestStreak;
	RecordMatchStatsInput.matchStats.revengeElims = RevengeElims;
	RecordMatchStatsInput.matchStats.dethroneElims = DethroneElims;
	RecordMatchStatsInput.matchStats.showstopperElims = ShowStopperElims;
	RecordMatchStatsInput.matchStats.gotFirstBlood = bFirstBlood ? 1 : 0;
	RecordMatchStatsInput.matchStats.matchWins = FinalOutcome == EScorecardOutcome::Win ? 1 : 0;
	RecordMatchStatsInput.matchStats.matchLosses = FinalOutcome == EScorecardOutcome::Loss ? 1 : 0;
	
	RecordMatchStats(RecordMatchStatsInput);
}

void AMatchPlayerState::AddScoredElim()
{
	if (!HasAuthority() || bStatsFrozen) return;
	++ScoredElims;
	RefreshScorecardStats();
}

void AMatchPlayerState::AddDefeat()
{
	if (!HasAuthority() || bStatsFrozen) return;
	++Defeats;
	RefreshScorecardStats();
}

void AMatchPlayerState::AddHit()
{
	if (!HasAuthority() || bStatsFrozen) return;
	++Hits;
}

void AMatchPlayerState::AddMiss()
{
	if (!HasAuthority() || bStatsFrozen) return;
	++Misses;
}

void AMatchPlayerState::AddHeadShotElim()
{
	if (!HasAuthority() || bStatsFrozen) return;
	++HeadShotElims;
}

void AMatchPlayerState::AddSequentialElim(int32 SequenceCount)
{
	if (!HasAuthority() || bStatsFrozen || SequenceCount < 2) return;
	if (SequenceCount == 2)
	{
		++SequentialElimEvents;
		++SequentialElims.FindOrAdd(2);
	}
	else
	{
		int32* PreviousBucket = SequentialElims.Find(SequenceCount - 1);
		if (!ensureMsgf(PreviousBucket && *PreviousBucket > 0,
			TEXT("Sequential elimination chain has no previous bucket"))) return;
		--(*PreviousBucket);
		++SequentialElims.FindOrAdd(SequenceCount);
	}
}

void AMatchPlayerState::UpdateHighestStreak(int32 StreakCount)
{
	if (!HasAuthority() || bStatsFrozen) return;
	if (StreakCount > HighestStreak)
	{
		HighestStreak = StreakCount;
		RefreshScorecardStats();
	}
}

void AMatchPlayerState::AddRevengeElim()
{
	if (!HasAuthority() || bStatsFrozen) return;
	++RevengeElims;
}

void AMatchPlayerState::AddDethroneElim()
{
	if (!HasAuthority() || bStatsFrozen) return;
	++DethroneElims;
	RefreshScorecardStats();
}

void AMatchPlayerState::AddShowStopperElim()
{
	if (!HasAuthority() || bStatsFrozen) return;
	++ShowStopperElims;
}

void AMatchPlayerState::GotFirstBlood()
{
	if (!HasAuthority() || bStatsFrozen) return;
	bFirstBlood = true;
}

void AMatchPlayerState::IsTheWinner()
{
	if (!HasAuthority() || bStatsFrozen) return;
	bWinner = true;
}

void AMatchPlayerState::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AMatchPlayerState, ScorecardStats);
	DOREPLIFETIME(AMatchPlayerState, PlayerColorSlot);
}

void AMatchPlayerState::AssignPlayerColorSlot(uint8 Slot)
{
	if (!HasAuthority() || !PlayerColors::IsValidSlot(Slot) || PlayerColorSlot == Slot) return;
	PlayerColorSlot = Slot;
	OnPlayerColorChanged.Broadcast(this);
	ForceNetUpdate();
}

void AMatchPlayerState::OnRep_PlayerColorSlot()
{
	OnPlayerColorChanged.Broadcast(this);
}

void AMatchPlayerState::RefreshScorecardStats()
{
	if (!HasAuthority()) return;
	FScorecardStats Updated;
	Updated.Kills = ScoredElims;
	Updated.Deaths = Defeats;
	Updated.BestStreak = HighestStreak;
	Updated.Dethrones = DethroneElims;
	if (Updated == ScorecardStats) return;
	const bool bOrderMayChange = Updated.Kills != ScorecardStats.Kills;
	ScorecardStats = Updated;
	OnScorecardPlayerChanged.Broadcast(this, bOrderMayChange);
}

void AMatchPlayerState::OnRep_ScorecardStats(FScorecardStats PreviousStats)
{
	OnScorecardPlayerChanged.Broadcast(this, PreviousStats.Kills != ScorecardStats.Kills);
}

void AMatchPlayerState::OnRep_PlayerName()
{
	Super::OnRep_PlayerName();
	OnScorecardPlayerChanged.Broadcast(this, false);
}

void AMatchPlayerState::OnRep_PlayerId()
{
	Super::OnRep_PlayerId();
	OnScorecardPlayerChanged.Broadcast(this, true);
}

void AMatchPlayerState::OnRep_bIsInactive()
{
	Super::OnRep_bIsInactive();
	OnScorecardPlayerChanged.Broadcast(this, true);
}

void AMatchPlayerState::FreezeMatchStats(EScorecardOutcome Outcome)
{
	if (!HasAuthority() || bStatsFrozen || Outcome == EScorecardOutcome::Unfinalized) return;
	RefreshScorecardStats();
	FinalOutcome = Outcome;
	bWinner = Outcome == EScorecardOutcome::Win;
	bStatsFrozen = true;
}

TArray<ESpecialElimType> AMatchPlayerState::DecodeElimBitmask(ESpecialElimType ElimTypeBitmask)
{
	TArray<ESpecialElimType> ValidElims;
	uint8 BitmaskValue = static_cast<uint8>(ElimTypeBitmask);

	for(uint8 i = 0; i < 16; i++) // Assuming 8 bits since ESpecialElimType is a uint16
	{
		if (BitmaskValue & (1 << i))
		{
			ESpecialElimType EnumValue = static_cast<ESpecialElimType>(1 << i);
			ValidElims.Add(EnumValue);
		}
	}

	return ValidElims;
}

void AMatchPlayerState::ProcessNextSpecialElim()
{
	FSpecialElimInfo ElimInfo;
	if (SpecialElimQueue.Dequeue(ElimInfo))
	{
		bIsProcessingQueue = true;
		ShowSpecialElim(ElimInfo);

		// Schedule the next elimination processing after a delay
		GetWorldTimerManager().SetTimerForNextTick([this]()
		{
			constexpr float ElimDisplayTime = 0.5f; // Adjust the time in seconds as needed
			FTimerHandle TimerHandle;
			GetWorldTimerManager().SetTimer(TimerHandle, this, &AMatchPlayerState::ProcessNextSpecialElim, ElimDisplayTime, false);
		});
	}
	else
	{
		bIsProcessingQueue = false;
	}
}

void AMatchPlayerState::ShowSpecialElim(const FSpecialElimInfo& ElimMessageInfo)
{
	FString ElimMessageString = ElimMessageInfo.ElimMessage;
	if (ElimMessageInfo.ElimType == ESpecialElimType::Sequential)
	{
		FString Msg = ElimMessageInfo.ElimMessage;
		
		int32 Seq = ElimMessageInfo.SequentialElimCount;
		int32 Streak = ElimMessageInfo.StreakCount;
		
		if (ElimMessageInfo.SequentialElimCount == 2) ElimMessageString = FString("Double Elim!");
		else if (ElimMessageInfo.SequentialElimCount == 3) ElimMessageString = FString("Triple Elim!");
		else if (ElimMessageInfo.SequentialElimCount == 4) ElimMessageString = FString("Quad Elim!");
		else if (ElimMessageInfo.SequentialElimCount > 4) ElimMessageString = FString::Printf(TEXT("Rampage x%d!"), ElimMessageInfo.SequentialElimCount);
	}
	if (ElimMessageInfo.ElimType == ESpecialElimType::Streak) ElimMessageString = FString::Printf(TEXT("Streak x%d!"), ElimMessageInfo.StreakCount);
		
	if (SpecialElimWidgetClass)
	{
		USpecialElimWidget* ElimWidget = CreateWidget<USpecialElimWidget>(GetWorld(), SpecialElimWidgetClass);
		if (IsValid(ElimWidget))
		{
			ElimWidget->InitializeWidget(ElimMessageString, ElimMessageInfo.ElimIcon);
			ElimWidget->AddToViewport();
		}
	}
}

void AMatchPlayerState::Client_ScoredElim_Implementation(int32 ElimScore)
{
	OnScoreChanged.Broadcast(ElimScore);
}

void AMatchPlayerState::Client_SpecialElim_Implementation(const ESpecialElimType& SpecialElim, int32 SequentialElimCount, int32 StreakCount, int32 ElimScore)
{
	OnScoreChanged.Broadcast(ElimScore);
	
	if (!IsValid(SpecialElimData)) return;

	TArray<ESpecialElimType> ElimTypes = DecodeElimBitmask(SpecialElim);
	for (ESpecialElimType ElimType : ElimTypes)
	{
		FSpecialElimInfo& ElimInfo = SpecialElimData->SpecialElimInfo.FindChecked(ElimType);
		if (ElimType == ESpecialElimType::Sequential)
		{
			ElimInfo.SequentialElimCount = SequentialElimCount;
		}
		if (ElimType == ESpecialElimType::Streak)
		{
			ElimInfo.StreakCount = StreakCount;
		}
		ElimInfo.ElimType = ElimType;
		SpecialElimQueue.Enqueue(ElimInfo);
	}
	if (!bIsProcessingQueue)
	{
		ProcessNextSpecialElim();
	}
}

void AMatchPlayerState::Client_LostTheLead_Implementation()
{
	UE_LOG(LogTemp, Warning, TEXT("%s Lost the Lead"), *GetName());
	if (!IsValid(SpecialElimData)) return;
	auto& ElimMessageInfo = SpecialElimData->SpecialElimInfo.FindChecked(ESpecialElimType::LostTheLead);
	
	if (SpecialElimWidgetClass)
	{
		USpecialElimWidget* ElimWidget = CreateWidget<USpecialElimWidget>(GetWorld(), SpecialElimWidgetClass);
		if (IsValid(ElimWidget))
		{
			ElimWidget->InitializeWidget(ElimMessageInfo.ElimMessage, ElimMessageInfo.ElimIcon);
			ElimWidget->AddToViewport();
		}
	}
}

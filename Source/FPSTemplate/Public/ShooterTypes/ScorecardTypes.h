#pragma once

#include "CoreMinimal.h"
#include "ScorecardTypes.generated.h"

UENUM(BlueprintType)
enum class EScorecardOutcome : uint8
{
    Unfinalized,
    Win,
    Loss,
    NoContest
};

USTRUCT(BlueprintType)
struct FPSTEMPLATE_API FScorecardStats
{
    GENERATED_BODY()

    UPROPERTY(BlueprintReadOnly) int32 Kills = 0;
    UPROPERTY(BlueprintReadOnly) int32 Deaths = 0;
    // Highest number of credited kills in one life during this match.
    UPROPERTY(BlueprintReadOnly) int32 BestStreak = 0;
    UPROPERTY(BlueprintReadOnly) int32 Dethrones = 0;

    bool operator==(const FScorecardStats& Other) const
    {
        return Kills == Other.Kills && Deaths == Other.Deaths
            && BestStreak == Other.BestStreak && Dethrones == Other.Dethrones;
    }
    bool operator!=(const FScorecardStats& Other) const { return !(*this == Other); }
};

USTRUCT(BlueprintType)
struct FPSTEMPLATE_API FScorecardPlayerRow
{
    GENERATED_BODY()

    UPROPERTY(BlueprintReadOnly) int32 PlayerId = INDEX_NONE;
    UPROPERTY(BlueprintReadOnly) FString Username;
    UPROPERTY(BlueprintReadOnly) FScorecardStats Stats;
    UPROPERTY(BlueprintReadOnly) EScorecardOutcome Outcome = EScorecardOutcome::Unfinalized;
};

USTRUCT(BlueprintType)
struct FPSTEMPLATE_API FPostMatchResults
{
    GENERATED_BODY()

    UPROPERTY(BlueprintReadOnly) bool bFinalized = false;
    UPROPERTY(BlueprintReadOnly) FGuid MatchId;
    // Server monotonic deadline, shared with AMatchTimingState (not world time).
    UPROPERTY(BlueprintReadOnly) double ReturnToLobbyServerTime = 0.0;
    UPROPERTY(BlueprintReadOnly) TArray<FScorecardPlayerRow> Players;
};

namespace Scorecard
{
    inline bool IsBefore(const FScorecardPlayerRow& A, const FScorecardPlayerRow& B)
    {
        return A.Stats.Kills != B.Stats.Kills
            ? A.Stats.Kills > B.Stats.Kills : A.PlayerId < B.PlayerId;
    }

    inline EScorecardOutcome GetOutcome(int32 Kills, int32 HighestKills)
    {
        return HighestKills <= 0 ? EScorecardOutcome::NoContest
            : (Kills == HighestKills ? EScorecardOutcome::Win : EScorecardOutcome::Loss);
    }
}

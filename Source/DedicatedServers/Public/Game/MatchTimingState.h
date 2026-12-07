#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Info.h"
#include "Types/DSTypes.h"
#include "MatchTimingState.generated.h"

UENUM(BlueprintType)
enum class EMatchPreparationFailure : uint8
{
    None,
    NotEnoughPlayers,
    LoadingTimedOut,
    InvalidConfiguration,
    TravelFailed
};

/** All deadlines use server monotonic seconds, never client simulation/world time. */
USTRUCT(BlueprintType)
struct DEDICATEDSERVERS_API FMatchTimingSnapshot
{
    GENERATED_BODY()
    UPROPERTY(BlueprintReadOnly) FGuid MatchId;
    UPROPERTY(BlueprintReadOnly) EMatchStatus Phase = EMatchStatus::WaitingForPlayers;
    UPROPERTY(BlueprintReadOnly) double Deadline = 0.0;
    UPROPERTY(BlueprintReadOnly) float Duration = 0.f;
    UPROPERTY(BlueprintReadOnly) int32 ExpectedPlayers = 0;
    UPROPERTY(BlueprintReadOnly) int32 ReadyPlayers = 0;
    UPROPERTY(BlueprintReadOnly) bool bPreparationFailed = false;
    UPROPERTY(BlueprintReadOnly) EMatchPreparationFailure FailureReason = EMatchPreparationFailure::None;
    UPROPERTY(BlueprintReadOnly) bool bReturningToMainMenu = false;

    double Remaining(double ServerNow) const { return FMath::Max(0.0, Deadline - ServerNow); }
};

/** Tracks the lowest pre-match second already observed on this client. */
struct DEDICATEDSERVERS_API FPreMatchCountdownAudio
{
    bool Consume(const FMatchTimingSnapshot& Snapshot, double ServerNow);
private:
    double CountdownDeadline = 0.0;
    int32 NextSecond = 3;
};

/** Per-client clock; explicit times make stall, latency and travel handling testable. */
struct DEDICATEDSERVERS_API FMatchClock
{
    void Reset(const FGuid& InMatchId);
    bool ApplySample(const FGuid& SampleMatchId, double SentAt, double ReceivedAt, double ServerAtReply);
    bool IsValid() const { return bValid; }
    double Now(double LocalNow) const { return ServerAnchor + FMath::Max(0.0, LocalNow - LocalAnchor); }
    double GetRoundTripSeconds() const { return LastRoundTrip; }
private:
    FGuid MatchId;
    bool bValid = false;
    double ServerAnchor = 0.0;
    double LocalAnchor = 0.0;
    double LastRequest = -1.0;
    double BestRoundTrip = 1.0;
    double QualityWindowStart = 0.0;
    double LastRoundTrip = 0.0;
};

UCLASS(NotBlueprintable)
class DEDICATEDSERVERS_API AMatchTimingState : public AInfo
{
    GENERATED_BODY()
public:
    AMatchTimingState();
    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
    const FMatchTimingSnapshot& GetSnapshot() const { return Snapshot; }
    void Publish(const FMatchTimingSnapshot& NewSnapshot);
private:
    UPROPERTY(Replicated) FMatchTimingSnapshot Snapshot;
};

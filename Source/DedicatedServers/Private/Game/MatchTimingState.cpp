#include "Game/MatchTimingState.h"
#include "Net/UnrealNetwork.h"

void FMatchClock::Reset(const FGuid& InMatchId)
{
    *this = FMatchClock();
    MatchId = InMatchId;
}

bool FMatchClock::ApplySample(const FGuid& SampleMatchId, double SentAt, double ReceivedAt, double ServerAtReply)
{
    const double RoundTrip = ReceivedAt - SentAt;
    if (!MatchId.IsValid() || SampleMatchId != MatchId || !FMath::IsFinite(SentAt)
        || !FMath::IsFinite(ReceivedAt) || !FMath::IsFinite(ServerAtReply)
        || RoundTrip < 0.0 || RoundTrip > 1.0 || SentAt <= LastRequest) return false;
    // Discard queued replies after a stall. Periodically relearn the latency baseline.
    if (!bValid || ReceivedAt - QualityWindowStart > 5.0)
    {
        BestRoundTrip = RoundTrip;
        QualityWindowStart = ReceivedAt;
    }
    if (RoundTrip > BestRoundTrip + 0.1) return false;
    BestRoundTrip = FMath::Min(BestRoundTrip, RoundTrip);
    LastRoundTrip = RoundTrip;
    LastRequest = SentAt;
    LocalAnchor = ReceivedAt;
    ServerAnchor = ServerAtReply + RoundTrip * 0.5;
    bValid = true;
    return true;
}

bool FPreMatchCountdownAudio::Consume(const FMatchTimingSnapshot& Snapshot, double ServerNow)
{
    if (Snapshot.Phase != EMatchStatus::PreMatch || Snapshot.bPreparationFailed || Snapshot.bReturningToMainMenu)
    {
        *this = {};
        return false;
    }
    if (CountdownDeadline != Snapshot.Deadline)
    {
        CountdownDeadline = Snapshot.Deadline;
        NextSecond = 3;
    }
    const double Remaining = Snapshot.Remaining(ServerNow);
    if (Remaining <= 0.0 || Remaining > NextSecond) return false;
    const int32 Second = FMath::CeilToInt32(Remaining);
    NextSecond = Second - 1;
    // Skip a stale onset after a hitch or late clock sync instead of bunching ticks together.
    return Second - Remaining <= 0.15;
}

AMatchTimingState::AMatchTimingState()
{
    bReplicates = true;
    bAlwaysRelevant = true;
    bNetLoadOnClient = false;
    SetNetUpdateFrequency(10.f);
    NetPriority = 10.f;
}

void AMatchTimingState::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME(AMatchTimingState, Snapshot);
}

void AMatchTimingState::Publish(const FMatchTimingSnapshot& NewSnapshot)
{
    if (!HasAuthority()) return;
    Snapshot = NewSnapshot;
    ForceNetUpdate();
}

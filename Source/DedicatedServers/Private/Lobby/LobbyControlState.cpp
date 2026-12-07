#include "Lobby/LobbyControlState.h"

float FLobbyControlState::GetRemaining(double ServerTime) const
{
    if (Status == ELobbyStatus::Paused) return FMath::Max(0.f, PausedRemainingSeconds);
    if (Status == ELobbyStatus::WaitingForPlayers) return CountdownDuration;
    return Status == ELobbyStatus::CountdownToSeamlessTravel
        ? static_cast<float>(FMath::Max(0.0, CountdownEndServerTime - ServerTime)) : 0.f;
}

bool FLobbyControlState::CanStart() const
{
    return bIsLobby && bRosterReady && bAdmissionReady && Leader != nullptr
        && MinPlayers >= 2 && PlayerCount >= MinPlayers && PlayerCount <= MaxPlayers
        && FMath::IsFinite(CountdownDuration) && CountdownDuration > 0.f;
}

bool FLobbyControlState::Start(double ServerTime)
{
    if (Status != ELobbyStatus::WaitingForPlayers || !CanStart() || !FMath::IsFinite(ServerTime)) return false;
    Status = ELobbyStatus::CountdownToSeamlessTravel;
    CountdownEndServerTime = ServerTime + CountdownDuration;
    PausedRemainingSeconds = 0.f;
    StatusMessage.Reset();
    return true;
}

bool FLobbyControlState::Pause(double ServerTime)
{
    if (Status != ELobbyStatus::CountdownToSeamlessTravel || !FMath::IsFinite(ServerTime)) return false;
    const float Remaining = GetRemaining(ServerTime);
    if (Remaining <= 0.f) return false;
    PausedRemainingSeconds = Remaining;
    CountdownEndServerTime = 0.0;
    Status = ELobbyStatus::Paused;
    return true;
}

bool FLobbyControlState::Resume(double ServerTime)
{
    if (Status != ELobbyStatus::Paused || !CanStart() || !FMath::IsFinite(ServerTime)
        || !FMath::IsFinite(PausedRemainingSeconds) || PausedRemainingSeconds <= 0.f) return false;
    CountdownEndServerTime = ServerTime + PausedRemainingSeconds;
    PausedRemainingSeconds = 0.f;
    Status = ELobbyStatus::CountdownToSeamlessTravel;
    return true;
}

void FLobbyControlState::Reset()
{
    Status = ELobbyStatus::WaitingForPlayers;
    PausedRemainingSeconds = 0.f;
    CountdownEndServerTime = 0.0;
}

void FLobbyControlState::AdvanceRevision()
{
    Revision = Revision == MAX_int32 ? 0 : Revision + 1;
}

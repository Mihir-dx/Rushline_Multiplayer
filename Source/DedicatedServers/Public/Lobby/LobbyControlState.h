#pragma once

#include "CoreMinimal.h"
#include "Types/DSTypes.h"
#include "LobbyControlState.generated.h"

class APlayerState;

/** One snapshot describes the lobby even for clients that missed earlier events. */
USTRUCT(BlueprintType)
struct DEDICATEDSERVERS_API FLobbyControlState
{
    GENERATED_BODY()

    UPROPERTY(BlueprintReadOnly) bool bIsLobby = false;
    UPROPERTY(BlueprintReadOnly) ELobbyStatus Status = ELobbyStatus::WaitingForPlayers;
    UPROPERTY(BlueprintReadOnly) TObjectPtr<APlayerState> Leader = nullptr;
    UPROPERTY(BlueprintReadOnly) FString LeaderUsername;
    UPROPERTY(BlueprintReadOnly) int32 PlayerCount = 0;
    UPROPERTY(BlueprintReadOnly) int32 MinPlayers = 2;
    UPROPERTY(BlueprintReadOnly) int32 MaxPlayers = 6;
    UPROPERTY(BlueprintReadOnly) float CountdownDuration = 10.f;
    UPROPERTY(BlueprintReadOnly) double CountdownEndServerTime = 0.0;
    UPROPERTY(BlueprintReadOnly) float PausedRemainingSeconds = 0.f;
    UPROPERTY(BlueprintReadOnly) bool bRosterReady = false;
    UPROPERTY(BlueprintReadOnly) bool bAdmissionReady = false;
    UPROPERTY(BlueprintReadOnly) int32 Revision = 0;
    UPROPERTY(BlueprintReadOnly) FString StatusMessage;

    float GetRemaining(double ServerTime) const;
    bool CanStart() const;
    bool Start(double ServerTime);
    bool Pause(double ServerTime);
    bool Resume(double ServerTime);
    void Reset();
    void AdvanceRevision();
};

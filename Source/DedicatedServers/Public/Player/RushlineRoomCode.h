#pragma once

#include "CoreMinimal.h"
#include "Types/DSTypes.h"

namespace RushlineRooms
{
    // Bump when a playable build changes its multiplayer contract.
    inline constexpr const TCHAR* BuildVersion = TEXT("EOSRooms-20261126-3");
    DEDICATEDSERVERS_API bool IsNumericCode(const FString& Code);
    DEDICATEDSERVERS_API FString Encode(const FString& HostId, const FString& Ticket);
    DEDICATEDSERVERS_API bool Decode(const FString& Code, FString& HostId, FString& Ticket);
    DEDICATEDSERVERS_API FString ValidateInvitation(const FString& HostTicket, const FString& Options);
    DEDICATEDSERVERS_API bool IsStarting(ELobbyStatus Status);
}

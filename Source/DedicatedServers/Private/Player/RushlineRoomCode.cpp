#include "Player/RushlineRoomCode.h"
#include "Algo/AllOf.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/Base64.h"

namespace RushlineRooms
{
    bool IsNumericCode(const FString& Input)
    {
        const FString Code = Input.TrimStartAndEnd();
        return Code.Len() == 4 && Code[0] >= TEXT('1') && Code[0] <= TEXT('9')
            && Algo::AllOf(FStringView(Code), [](TCHAR C) { return C >= TEXT('0') && C <= TEXT('9'); });
    }

    bool IsId(const FString& Id)
    {
        FGuid Value;
        return Id.Len() == 32 && Algo::AllOf(FStringView(Id), [](TCHAR C) { return FChar::IsHexDigit(C); })
            && FGuid::ParseExact(Id, EGuidFormats::Digits, Value) && Value.IsValid();
    }

    FString Encode(const FString& HostId, const FString& Ticket)
    {
        if (!IsId(HostId) || !IsId(Ticket)) return {};
        TArray<uint8> Bytes;
        Bytes.SetNumUninitialized(32);
        HexToBytes(HostId + Ticket, Bytes.GetData());
        return TEXT("RL3-") + FBase64::Encode(Bytes, EBase64Mode::UrlSafe);
    }

    bool Decode(const FString& Input, FString& HostId, FString& Ticket)
    {
        HostId.Reset(); Ticket.Reset();
        const FString Code = Input.TrimStartAndEnd();
        TArray<uint8> Bytes;
        if (!Code.StartsWith(TEXT("RL3-"), ESearchCase::CaseSensitive) || Code.Len() != 48 ||
            !FBase64::Decode(Code.Mid(4), Bytes, EBase64Mode::UrlSafe) || Bytes.Num() != 32 ||
            FBase64::Encode(Bytes, EBase64Mode::UrlSafe) != Code.Mid(4)) return false;
        const FString Hex = BytesToHex(Bytes.GetData(), Bytes.Num()).ToLower();
        if (!IsId(Hex.Left(32)) || !IsId(Hex.Mid(32))) return false;
        HostId = Hex.Left(32); Ticket = Hex.Mid(32);
        return true;
    }

    FString ValidateInvitation(const FString& HostTicket, const FString& Options)
    {
        if (HostTicket.IsEmpty() || !HostTicket.Equals(UGameplayStatics::ParseOption(Options, TEXT("RushlineTicket")), ESearchCase::CaseSensitive))
            return TEXT("ROOM_CLOSED: This code is invalid or expired. Ask the host for a fresh room code.");
        if (UGameplayStatics::ParseOption(Options, TEXT("RushlineVersion")) != BuildVersion)
            return TEXT("BUILD_MISMATCH: Both players must use the same Rushline download.");
        return {};
    }

    bool IsStarting(ELobbyStatus Status)
    {
        return Status == ELobbyStatus::CountdownToSeamlessTravel || Status == ELobbyStatus::PreparingMatch
            || Status == ELobbyStatus::SeamlessTravelling;
    }
}

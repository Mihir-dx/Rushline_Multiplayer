#include "Lobby/LobbyState.h"
#include "Net/UnrealNetwork.h"
#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "Player/DSPlayerController.h"

ALobbyState::ALobbyState()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;
	bAlwaysRelevant = true;
}

void ALobbyState::GetLifetimeReplicatedProps(TArray<class FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ALobbyState, PlayerInfoArray);	// Marked for Replication
	DOREPLIFETIME(ALobbyState, ControlState);
}

void ALobbyState::AddPlayerInfo(const FLobbyPlayerInfo& PlayerInfo)
{
	if (!HasAuthority() || PlayerInfo.Username.IsEmpty()) return;
	PlayerInfoArray.AddPlayer(PlayerInfo);
	OnRep_LobbyPlayerInfo();
	ForceNetUpdate();
}

void ALobbyState::RemovePlayerInfo(const FString& Username)
{
	if (!HasAuthority()) return;
	PlayerInfoArray.RemovePlayer(Username);
	OnRep_LobbyPlayerInfo();
	ForceNetUpdate();
}

void ALobbyState::SetControlState(const FLobbyControlState& NewState)
{
	if (!HasAuthority()) return;
	ControlState = NewState;
	ForceNetUpdate();
	OnRep_ControlState();
}

void ALobbyState::OnRep_ControlState()
{
	OnLobbyControlChanged.Broadcast();
	if (ControlState.bIsLobby && GetWorld())
		for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
			if (ADSPlayerController* Controller = Cast<ADSPlayerController>(It->Get())) Controller->RefreshLobbyPresentation();
}

float ALobbyState::GetCountdownRemaining() const
{
	const AGameStateBase* State = GetWorld() ? GetWorld()->GetGameState() : nullptr;
	return ControlState.GetRemaining(State ? State->GetServerWorldTimeSeconds() : 0.0);
}

TArray<FLobbyPlayerInfo> ALobbyState::GetPlayers() const
{
	return PlayerInfoArray.Players;
}

void ALobbyState::OnRep_LobbyPlayerInfo()
{
	FLobbyPlayerInfoDelta Delta = ComputePlayerInfoDelta(LastPlayerInfoArray.Players, PlayerInfoArray.Players);
	for (const auto& PlayerInfo : Delta.AddedPlayers)
	{
		OnPlayerInfoAdded.Broadcast(PlayerInfo);
	}
	for (const auto& PlayerInfo : Delta.RemovedPlayers)
	{
		OnPlayerInfoRemoved.Broadcast(PlayerInfo);
	}
	
	LastPlayerInfoArray = PlayerInfoArray;
}

FLobbyPlayerInfoDelta ALobbyState::ComputePlayerInfoDelta(const TArray<FLobbyPlayerInfo>& OldArray,
	const TArray<FLobbyPlayerInfo>& NewArray)
{
	FLobbyPlayerInfoDelta Delta;
	
	TMap<FString, const FLobbyPlayerInfo*> OldMap;
	TMap<FString, const FLobbyPlayerInfo*> NewMap;
	
	for (const auto& PlayerInfo : OldArray)
	{
		OldMap.Add(PlayerInfo.Username, &PlayerInfo);
	}
	for (const auto& PlayerInfo : NewArray)
	{
		NewMap.Add(PlayerInfo.Username, &PlayerInfo);
	}
	
	for (const auto& OldPlayerInfo : OldArray)
	{
		if (!NewMap.Contains(OldPlayerInfo.Username))
		{
			Delta.RemovedPlayers.Add(OldPlayerInfo);
		}
	}
	for (const auto& NewPlayerInfo : NewArray)
	{
		if (!OldMap.Contains(NewPlayerInfo.Username))
		{
			Delta.AddedPlayers.Add(NewPlayerInfo);
		}
	}
	
	return Delta;
}

#pragma once

#include "CoreMinimal.h"
#include "LobbyPlayerInfo.h"
#include "Lobby/LobbyControlState.h"
#include "GameFramework/Info.h"
#include "LobbyState.generated.h"

USTRUCT()
struct FLobbyPlayerInfoDelta
{
	GENERATED_BODY()
	
	UPROPERTY()
	TArray<FLobbyPlayerInfo> AddedPlayers{};
	
	UPROPERTY()
	TArray<FLobbyPlayerInfo> RemovedPlayers{};
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnPlayerInfoChanged, const FLobbyPlayerInfo&, PlayerInfo);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnLobbyControlChanged);

UCLASS()
class DEDICATEDSERVERS_API ALobbyState : public AInfo
{
	GENERATED_BODY()

public:
	// Sets default values for this actor's properties
	ALobbyState();
	virtual void GetLifetimeReplicatedProps(TArray<class FLifetimeProperty>& OutLifetimeProps) const override;

	UPROPERTY(BlueprintAssignable)
	FOnPlayerInfoChanged OnPlayerInfoAdded;
	
	UPROPERTY(BlueprintAssignable)
	FOnPlayerInfoChanged OnPlayerInfoRemoved;

	UPROPERTY(BlueprintAssignable, Category="Lobby")
	FOnLobbyControlChanged OnLobbyControlChanged;

	UFUNCTION(BlueprintPure, Category="Lobby")
	FLobbyControlState GetControlState() const { return ControlState; }

	UFUNCTION(BlueprintPure, Category="Lobby")
	float GetCountdownRemaining() const;

	void SetControlState(const FLobbyControlState& NewState);
	
	void AddPlayerInfo(const FLobbyPlayerInfo& PlayerInfo);
	void RemovePlayerInfo(const FString& Username);
	
	TArray<FLobbyPlayerInfo> GetPlayers() const;
	
protected:
	
	UFUNCTION()
	void OnRep_LobbyPlayerInfo();
	
private:
	UPROPERTY(ReplicatedUsing=OnRep_ControlState)
	FLobbyControlState ControlState;

	UFUNCTION()
	void OnRep_ControlState();
		
	UPROPERTY(ReplicatedUsing=OnRep_LobbyPlayerInfo)
	FLobbyPlayerInfoArray PlayerInfoArray;
	
	FLobbyPlayerInfoArray LastPlayerInfoArray;
	
	FLobbyPlayerInfoDelta ComputePlayerInfoDelta(const TArray<FLobbyPlayerInfo>& OldArray, const TArray<FLobbyPlayerInfo>& NewArray);
};

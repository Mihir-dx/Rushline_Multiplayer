#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameState.h"
#include "DS_GameState.generated.h"

class ALobbyState;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnLobbyStateInitialized, ALobbyState*, LobbyState);

UCLASS()
class DEDICATEDSERVERS_API ADS_GameState : public AGameState
{
	GENERATED_BODY()
	
public:
	ADS_GameState();
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	
	UPROPERTY(ReplicatedUsing=OnRep_LobbyState, BlueprintReadOnly, Category="Lobby")
	TObjectPtr<ALobbyState> LobbyState;

	void EnsureLobbyState();
	
	UPROPERTY(BlueprintAssignable)
	FOnLobbyStateInitialized OnLobbyStateInitialized;
	
protected:
	virtual void BeginPlay() override;
	void CreateLobbyState();
	
private:
	
	UFUNCTION()
	void OnRep_LobbyState();
};

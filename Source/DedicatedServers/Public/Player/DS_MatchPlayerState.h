#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerState.h"
#include "UI/HTTP/HTTPRequestTypes.h"
#include "DS_MatchPlayerState.generated.h"

struct FDSRecordMatchStatsInput;
class UGameStatsManager;

UCLASS()
class DEDICATEDSERVERS_API ADS_MatchPlayerState : public APlayerState
{
	GENERATED_BODY()
	
public:
    UFUNCTION(Client, Reliable)
    void Client_RecordPeerResult(const FDSRecordMatchStatsInput& Result);
	virtual void OnMatchEnded(const FString &Username);
	
	UPROPERTY(EditDefaultsOnly)
	TSubclassOf<UGameStatsManager> GameStatsManagerClass;
	
protected:
	virtual void BeginPlay() override;
	void RecordMatchStats(const FDSRecordMatchStatsInput& RecordMatchStatsInput);
	
private:
	UPROPERTY()
	TObjectPtr<UGameStatsManager> GameStatsManager;
};

#include "Player/DS_MatchPlayerState.h"
#include "UI/GameStats/GameStatsManager.h"
#include "Player/DSLocalPlayerSubsystem.h"
#include "Engine/LocalPlayer.h"
#include "GameFramework/PlayerController.h"

void ADS_MatchPlayerState::OnMatchEnded(const FString& Username)
{
	
}

void ADS_MatchPlayerState::BeginPlay()
{
	Super::BeginPlay();
	
	GameStatsManager = NewObject<UGameStatsManager>(this, GameStatsManagerClass);
}

void ADS_MatchPlayerState::RecordMatchStats(const FDSRecordMatchStatsInput& RecordMatchStatsInput)
{
#if !defined(WITH_GAMELIFT) || !WITH_GAMELIFT
    Client_RecordPeerResult(RecordMatchStatsInput);
#else
	check(IsValid(GameStatsManager));
	GameStatsManager->RecordMatchStats(RecordMatchStatsInput);
#endif
}

void ADS_MatchPlayerState::Client_RecordPeerResult_Implementation(const FDSRecordMatchStatsInput& Result)
{
    APlayerController* Controller = GetPlayerController();
    if (!Controller || !Controller->IsLocalController() || !Controller->GetLocalPlayer()) return;
    auto* Local = Controller->GetLocalPlayer()->GetSubsystem<UDSLocalPlayerSubsystem>();
    if (Local)
        if (UGameStatsManager* Manager = Local->GetResultManager(GameStatsManagerClass)) Manager->QueuePeerResult(Result);
}

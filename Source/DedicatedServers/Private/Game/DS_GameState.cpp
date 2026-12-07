#include "Game/DS_GameState.h"

#include "Lobby/LobbyState.h"
#include "Net/UnrealNetwork.h"
#include "Player/DSPlayerController.h"

void ADS_GameState::BeginPlay()
{
	Super::BeginPlay();
	
	EnsureLobbyState();
}

void ADS_GameState::EnsureLobbyState()
{
	if (!HasAuthority() || IsValid(LobbyState)) return;
	CreateLobbyState();
	if (IsValid(LobbyState))
	{
		ForceNetUpdate();
		OnLobbyStateInitialized.Broadcast(LobbyState);
	}
}

ADS_GameState::ADS_GameState()
{
	bReplicates = true;
}

void ADS_GameState::CreateLobbyState()
{
	if (UWorld* World = GetWorld(); IsValid(World))
	{
		FActorSpawnParameters SpawnParams;
		LobbyState = World->SpawnActor<ALobbyState>(
			ALobbyState::StaticClass(),
			FVector::ZeroVector,
			FRotator::ZeroRotator,
			SpawnParams
			);
		
		if (IsValid(LobbyState))
			LobbyState->SetOwner(this);
	}
}

void ADS_GameState::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	
	DOREPLIFETIME(ADS_GameState, LobbyState);
}

void ADS_GameState::OnRep_LobbyState()
{
	OnLobbyStateInitialized.Broadcast(LobbyState);
	if (GetWorld())
		for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
			if (ADSPlayerController* Controller = Cast<ADSPlayerController>(It->Get())) Controller->RefreshLobbyPresentation();
}

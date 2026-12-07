#include "Game/DS_GameModeBase.h"
#include "Kismet/GameplayStatics.h"
#include "Player/DSPlayerController.h"
#include "Game/DS_GameInstanceSubsystem.h"
#include "Misc/PackageName.h"
#if defined(WITH_GAMELIFT) && WITH_GAMELIFT
#include "GameLiftServerSDK.h"
#endif

void ADS_GameModeBase::StartCountdownTimer(FCountdownTimerHandle& CountdownTimerHandle)
{
	CountdownTimerHandle.TimerFinishedDelegate.BindWeakLambda(this, [&]()
	{
		OnCountdownTimerFinished(CountdownTimerHandle.Type);
	});
	
	GetWorldTimerManager().SetTimer(
		CountdownTimerHandle.TimerFinishedHandle,
		CountdownTimerHandle.TimerFinishedDelegate,
		CountdownTimerHandle.CountdownTime,
		false);
	
	CountdownTimerHandle.TimerUpdateDelegate.BindWeakLambda(this, [&]()
	{
		UpdateCountdownTimer(CountdownTimerHandle);
	});
	
	GetWorldTimerManager().SetTimer(
		CountdownTimerHandle.TimerUpdateHandle,
		CountdownTimerHandle.TimerUpdateDelegate,
		CountdownTimerHandle.CountdownUpdateInterval,
		true);
	UpdateCountdownTimer(CountdownTimerHandle);
}

void ADS_GameModeBase::StopCountdownTimer(FCountdownTimerHandle& CountdownTimerHandle)
{
	CountdownTimerHandle.State = ECountdownTimerState::Stopped;
	GetWorldTimerManager().ClearTimer(CountdownTimerHandle.TimerFinishedHandle);
	GetWorldTimerManager().ClearTimer(CountdownTimerHandle.TimerUpdateHandle);
	
	if (CountdownTimerHandle.TimerFinishedDelegate.IsBound())
		CountdownTimerHandle.TimerFinishedDelegate.Unbind();
	
	if (CountdownTimerHandle.TimerUpdateDelegate.IsBound())
		CountdownTimerHandle.TimerUpdateDelegate.Unbind();
	
	//Loops over every player controller connected to the server
	for (FConstPlayerControllerIterator Iterator = GetWorld()->GetPlayerControllerIterator(); Iterator; ++Iterator)
	{
		ADSPlayerController* DSPlayerController = Cast<ADSPlayerController>(Iterator->Get());
		if (IsValid(DSPlayerController))
		{
			DSPlayerController->Client_TimerStopped(0.f, CountdownTimerHandle.Type);
		}
	}
}

void ADS_GameModeBase::UpdateCountdownTimer(const FCountdownTimerHandle& CountdownTimerHandle)
{
	for (FConstPlayerControllerIterator Iterator = GetWorld()->GetPlayerControllerIterator(); Iterator; ++Iterator)
	{
		ADSPlayerController* DSPlayerController = Cast<ADSPlayerController>(Iterator->Get());
		if (IsValid(DSPlayerController))
		{
			const float CountdownTimeLeft = CountdownTimerHandle.CountdownTime - GetWorldTimerManager().GetTimerElapsed(CountdownTimerHandle.TimerFinishedHandle);
			DSPlayerController->Client_TimerUpdated(CountdownTimeLeft, CountdownTimerHandle.Type);
		}
	}
}

void ADS_GameModeBase::OnCountdownTimerFinished(ECountdownTimerType Type)
{
	
}

bool ADS_GameModeBase::TrySeamlessTravel(TSoftObjectPtr<UWorld> DestinationMap)
{
	const FString MapName = DestinationMap.ToSoftObjectPath().GetLongPackageName();
	if (MapName.IsEmpty() || !FPackageName::IsValidLongPackageName(MapName) || !FPackageName::DoesPackageExist(MapName))
	{
		UE_LOG(LogTemp, Error, TEXT("Travel destination is missing or unavailable: %s"), *MapName);
		return false;
	}
	if (GetNetMode() == NM_Standalone)
	{
		UGameplayStatics::OpenLevelBySoftObjectPtr(this, DestinationMap);
		return true;
	}
	return GetWorld()->ServerTravel(MapName);
}

void ADS_GameModeBase::RemovePlayerSession(AController* Exiting)
{
	ADSPlayerController* DSPlayerController = Cast<ADSPlayerController>(Exiting);
	if (!IsValid(DSPlayerController) || DSPlayerController->bConnectionTransferred) return;
	if (UGameInstance* Instance = GetGameInstance())
		if (UDS_GameInstanceSubsystem* Subsystem = Instance->GetSubsystem<UDS_GameInstanceSubsystem>())
		{
			Subsystem->ForgetConnection(DSPlayerController);
			Subsystem->ReleasePlayerSession(DSPlayerController->PlayerSessionId);
		}
	DSPlayerController->PlayerSessionId.Reset();
}

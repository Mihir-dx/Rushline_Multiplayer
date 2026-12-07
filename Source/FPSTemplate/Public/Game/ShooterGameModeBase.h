#pragma once

#include "CoreMinimal.h"
#include "Game/DS_MatchGameMode.h"
#include "ShooterGameModeBase.generated.h"

UCLASS()
class FPSTEMPLATE_API AShooterGameModeBase : public ADS_MatchGameMode
{
	GENERATED_BODY()
public:
	AShooterGameModeBase();
	virtual void PostLogin(APlayerController* NewPlayer) override;
	virtual void InitSeamlessTravelPlayer(AController* NewController) override;
	virtual void Logout(AController* Exiting) override;
	virtual void Tick(float DeltaTime) override;
	virtual void StartPlayerElimination(float ElimTime, ACharacter* ElimmedCharacter, class APlayerController* VictimController, APlayerController* AttackerController);
	
	UPROPERTY()
	TMap<APlayerController*, FTimerHandle> Timers;
	
	virtual void PlayerEliminated(ACharacter* ElimmedCharacter, class APlayerController* VictimController, APlayerController* AttackerController);
	virtual void RequestRespawn(ACharacter* ElimmedCharacter, AController* ElimmedController);
	bool IsShotgunAvailable() const;
	bool TryCollectShotgun(class UCombatComponent* Combat, TSubclassOf<class AWeapon> WeaponClass, float Cooldown);
	
	UPROPERTY(EditDefaultsOnly, Category="Respawning")
	float RespawnTime;

	/** Damage immunity after a successful respawn. Ends early on the first shot; 0 disables it. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Respawning", meta=(ClampMin="0", ClampMax="10", Units="s"))
	float SpawnProtectionDuration = 3.f;
	
protected:
	virtual void OnMatchEnded() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	TArray<TWeakObjectPtr<AWeapon>> MatchShotguns;
	double NextShotgunTime = 0.;
	friend class FPlayerColorAllocationTest;
	void EnsurePlayerColorAssigned(AController* Controller);
	TMap<TWeakObjectPtr<class AMatchPlayerState>, uint8> PlayerColorReservations;
	uint8 UsedPlayerColors = 0;
	void InitializeScorecardIdentity(AController* Controller);
	void ClearRespawnTimers();
	bool bScorecardFinalized = false;
};

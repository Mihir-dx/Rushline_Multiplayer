#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "ShotgunPickupComponent.generated.h"

class AWeapon;
class USphereComponent;
class UStaticMeshComponent;

/** The authority grants one weapon per cooldown on the rotating arena pad. */
UCLASS(ClassGroup=(Combat), meta=(BlueprintSpawnableComponent))
class FPSTEMPLATE_API UShotgunPickupComponent : public UActorComponent
{
	GENERATED_BODY()
public:
	UShotgunPickupComponent();
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& Out) const override;
	virtual void TickComponent(float Delta, ELevelTick Type, FActorComponentTickFunction* Tick) override;

	UPROPERTY(EditDefaultsOnly, Category="Pickup")
	TSubclassOf<AWeapon> WeaponClass;

	UPROPERTY(EditDefaultsOnly, Category="Pickup", meta=(ClampMin="0", Units="s"))
	float Cooldown = 120.f;

	UPROPERTY(ReplicatedUsing=RefreshDisplay, BlueprintReadOnly, Category="Pickup")
	bool bAvailable = false;

protected:
	virtual void BeginPlay() override;
private:
	UPROPERTY(Transient)
	TObjectPtr<USphereComponent> Sphere;
	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> Display;
	UFUNCTION()
	void RefreshDisplay();
	void SetAvailable(bool bNewAvailable);
};

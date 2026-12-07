#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Engine/NetSerialization.h"
#include "ShooterTypes/DamageDirectionTypes.h"
#include "ShooterDamageDirectionComponent.generated.h"

class APlayerController;
class UShooterHealthComponent;
DECLARE_MULTICAST_DELEGATE(FShooterDamageDirectionUpdated);

/** Only the victim's owning connection receives damage direction. No replicated UI state. */
UCLASS(ClassGroup=(Combat), meta=(BlueprintSpawnableComponent))
class FPSTEMPLATE_API UShooterDamageDirectionComponent : public UActorComponent
{
    GENERATED_BODY()
public:
    UShooterDamageDirectionComponent();
    static UShooterDamageDirectionComponent* Find(const AActor* Actor);
    void NotifyAcceptedDamage(float AppliedDamage, const FVector& Source);
    void EnableLocalPresentation(APlayerController* Controller, const FDamageDirectionSettings& Settings, UObject* InPresentationOwner);
    void DisableLocalPresentation(const UObject* RequestingOwner = nullptr);
    const UObject* GetPresentationOwner() const { return PresentationOwner.Get(); }
    const TArray<FDamageDirectionMarkerState>& GetMarkers() const { return Pool.GetMarkers(); }
    int32 GetActiveMarkerCount() const { return Pool.GetActiveCount(); }
    uint32 GetReceivedCueCount() const { return ReceivedCueCount; }
    uint32 GetPresentationUpdateCount() const { return PresentationUpdateCount; }
    FShooterDamageDirectionUpdated OnPresentationUpdated;
    virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

protected:
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
    UFUNCTION(Client, Reliable)
    void Client_ReceiveGunHit(const FVector_NetQuantize& Source, double ServerHitTime, uint32 Sequence);
    UFUNCTION()
    void OnDeathStarted(AActor* DyingActor, AActor* Instigator);
    void ReceiveGunHit(const FVector& Source, double ServerHitTime, uint32 Sequence);
    bool GetLocalView(FVector& Location, float& Yaw) const;
    double GetHitClock() const;
    void ClearPresentation();

    FDamageDirectionPool Pool;
    TWeakObjectPtr<APlayerController> PresentationController;
    TWeakObjectPtr<UObject> PresentationOwner;
    TWeakObjectPtr<UShooterHealthComponent> Health;
    bool bPresentationEnabled = false;
    bool bHasSequence = false;
    uint32 NextServerSequence = 0;
    uint32 LastClientSequence = 0;
    uint32 ReceivedCueCount = 0;
    uint32 PresentationUpdateCount = 0;
};

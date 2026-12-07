#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Combat/WeaponRecoilTypes.h"
#include "WeaponRecoilComponent.generated.h"

class AWeapon;
class USceneComponent;

/** Owner-only recoil. Advanced by the controller after ordinary look input, never by a weapon tick/RPC. */
UCLASS(ClassGroup=(Combat), meta=(BlueprintSpawnableComponent))
class FPSTEMPLATE_API UWeaponRecoilComponent : public UActorComponent
{
    GENERATED_BODY()
public:
    UWeaponRecoilComponent();
    void SetVisualPivot(USceneComponent* InPivot);
    void NotifyLocalShot(AWeapon* Weapon, float ADSAlpha);
    FRotator AdvanceView(double Now, const FRotator& PlayerLook, FRotator View,
        FVector2D PitchLimits, FVector2D YawLimits);
    void StopForTransition(bool bClearRecovery);
    void ResetRecoil();
    uint32 GetLocalShotCount() const { return LocalShotCount; }
    bool IsRecoilActive() const { return State.IsActive(); }
    static bool IsEnabled();
protected:
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
private:
    void ApplyVisual();
    FWeaponRecoilState State;
    TWeakObjectPtr<AWeapon> ActiveWeapon;
    TWeakObjectPtr<USceneComponent> VisualPivot;
    uint32 LocalShotCount = 0;
};

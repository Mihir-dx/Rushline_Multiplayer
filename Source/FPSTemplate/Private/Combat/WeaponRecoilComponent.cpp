#include "Combat/WeaponRecoilComponent.h"
#include "Components/SceneComponent.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "HAL/IConsoleManager.h"
#include "Weapon/Weapon.h"

static TAutoConsoleVariable<int32> CVarWeaponRecoil(TEXT("shooter.Recoil.Enabled"), 1,
    TEXT("Enable local weapon recoil. 0 clears recoil without changing current aim."), ECVF_Cheat);

UWeaponRecoilComponent::UWeaponRecoilComponent()
{
    PrimaryComponentTick.bCanEverTick = false;
    SetIsReplicatedByDefault(false);
}

bool UWeaponRecoilComponent::IsEnabled() { return CVarWeaponRecoil.GetValueOnGameThread() != 0; }

void UWeaponRecoilComponent::SetVisualPivot(USceneComponent* InPivot) { VisualPivot = InPivot; }

void UWeaponRecoilComponent::NotifyLocalShot(AWeapon* Weapon, float ADSAlpha)
{
    const APawn* Pawn = Cast<APawn>(GetOwner());
    if (!IsEnabled() || !IsValid(Weapon) || !Pawn || !Pawn->IsLocallyControlled() || GetNetMode() == NM_DedicatedServer) return;
    if (ActiveWeapon.Get() != Weapon)
    {
        State.Configure(Weapon->RecoilSettings);
        ActiveWeapon = Weapon;
    }
    else
    {
        // Read the current instance profile each shot: tuning is no longer cached until re-equip.
        // Previously emitted impulses retain their own kick duration and recovery fraction.
        State.UpdateSettings(Weapon->RecoilSettings);
    }
    if (!Weapon->RecoilSettings.IsValid())
        UE_LOG(LogTemp, Warning, TEXT("Invalid recoil settings on %s; check the active tuning controls."), *GetNameSafe(Weapon));
    if (State.AddShot(GetWorld()->GetTimeSeconds(), ADSAlpha)) ++LocalShotCount;
    ApplyVisual();
}

FRotator UWeaponRecoilComponent::AdvanceView(double Now, const FRotator& PlayerLook, FRotator View,
    FVector2D PitchLimits, FVector2D YawLimits)
{
    if (!IsEnabled() || !ActiveWeapon.IsValid()) { ResetRecoil(); return View; }
    if (State.IsActive())
    {
        View = State.Advance(Now, PlayerLook, View, PitchLimits, YawLimits);
        ApplyVisual();
    }
    return View;
}

void UWeaponRecoilComponent::ApplyVisual()
{
    if (USceneComponent* Pivot = VisualPivot.Get())
    {
        const FVector2D Visual = State.GetVisual();
        Pivot->SetRelativeLocationAndRotation(FVector(-Visual.X, 0., 0.), FRotator(Visual.Y, 0., 0.));
    }
}

void UWeaponRecoilComponent::StopForTransition(bool bClearRecovery)
{
    State.Stop(bClearRecovery);
}

void UWeaponRecoilComponent::ResetRecoil()
{
    State.Reset();
    ActiveWeapon.Reset();
    if (USceneComponent* Pivot = VisualPivot.Get())
        if (!Pivot->GetRelativeTransform().Equals(FTransform::Identity)) Pivot->SetRelativeTransform(FTransform::Identity);
}

void UWeaponRecoilComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    ResetRecoil();
    Super::EndPlay(EndPlayReason);
}

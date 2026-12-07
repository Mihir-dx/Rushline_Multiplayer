#pragma once

#include "CoreMinimal.h"
#include "WeaponRecoilTypes.generated.h"

/** Angular recoil is in degrees, visual displacement in cm, all times in seconds. */
USTRUCT(BlueprintType)
struct FPSTEMPLATE_API FWeaponRecoilSettings
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Recoil")
    bool bEnabled = false;

    /** Three controls for a straight-up kick. Turn off to author a per-shot pattern. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Recoil", meta=(DisplayName="Simple Tuning"))
    bool bUseSimpleSettings = false;

    /** Return all uncorrected aim recoil after firing. Player correction is never applied twice. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Recoil", meta=(DisplayName="Return Aim After Firing"))
    bool bReturnToAim = false;

    /** Actual upward camera/reticle kick per shot. 0 disables aim kick. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Recoil", meta=(EditCondition="bUseSimpleSettings", EditConditionHides, ClampMin="0", ClampMax="3", Units="deg", DisplayName="Aim Kick"))
    float SimpleAimKick = 0.25f;

    /** Backward movement of the hands/gun; visual pitch is automatically twice this value in degrees. 0 disables procedural gun movement. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Recoil", meta=(EditCondition="bUseSimpleSettings", EditConditionHides, ClampMin="0", ClampMax="3", Units="cm", DisplayName="Gun Kick"))
    float SimpleGunKick = 0.35f;

    /** Seconds from the final shot until aim has fully returned. Lower = faster. Includes a 0.06-second kick/hold. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Recoil", meta=(EditCondition="bUseSimpleSettings", EditConditionHides, ClampMin="0.15", ClampMax="1", Units="s", DisplayName="Return Time"))
    float SimpleReturnTime = 0.25f;

    /** Per-shot (pitch up, yaw right) increments. These override SustainedKick until the opening ends. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Recoil|Aim", meta=(EditCondition="!bUseSimpleSettings", EditConditionHides))
    TArray<FVector2D> OpeningPattern;

    /** Only used after OpeningPattern, or on every shot if OpeningPattern is empty. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Recoil|Aim", meta=(EditCondition="!bUseSimpleSettings", EditConditionHides))
    FVector2D SustainedKick = FVector2D(0.28, 0.02);

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Recoil|Aim", meta=(EditCondition="!bUseSimpleSettings", EditConditionHides, ClampMin="0.005", ClampMax="0.1"))
    float KickDuration = 0.03f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Recoil|Aim", meta=(EditCondition="!bUseSimpleSettings", EditConditionHides, ClampMin="0.1", ClampMax="2.0"))
    float PatternResetDelay = 0.3f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Recoil|Recovery", meta=(EditCondition="!bUseSimpleSettings && !bReturnToAim", EditConditionHides, ClampMin="0", ClampMax="1"))
    float RecoveryFraction = 0.3f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Recoil|Recovery", meta=(EditCondition="!bUseSimpleSettings", EditConditionHides, ClampMin="0.005", ClampMax="1"))
    float RecoveryDelay = 0.16f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Recoil|Recovery", meta=(EditCondition="!bUseSimpleSettings", EditConditionHides, ClampMin="0.01", ClampMax="1"))
    float RecoveryHalfLife = 0.12f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Recoil|ADS", meta=(EditCondition="!bUseSimpleSettings", EditConditionHides, ClampMin="0", ClampMax="1"))
    float ADSAimMultiplier = 0.8f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Recoil|ADS", meta=(EditCondition="!bUseSimpleSettings", EditConditionHides, ClampMin="0", ClampMax="1"))
    float ADSVisualMultiplier = 0.65f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Recoil|Visual", meta=(EditCondition="!bUseSimpleSettings", EditConditionHides, ClampMin="0", ClampMax="3"))
    float VisualKickBack = 0.45f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Recoil|Visual", meta=(EditCondition="!bUseSimpleSettings", EditConditionHides, ClampMin="0", ClampMax="8"))
    float VisualPitch = 1.1f;

    /** Peak time of an isolated critically damped velocity impulse. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Recoil|Visual", meta=(EditCondition="!bUseSimpleSettings", EditConditionHides, ClampMin="0.015", ClampMax="0.15"))
    float VisualPeakTime = 0.04f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Recoil|Visual", meta=(EditCondition="!bUseSimpleSettings", EditConditionHides, ClampMin="0.1", ClampMax="5"))
    float MaxVisualKickBack = 2.f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Recoil|Visual", meta=(EditCondition="!bUseSimpleSettings", EditConditionHides, ClampMin="0.1", ClampMax="12"))
    float MaxVisualPitch = 5.f;

    bool IsValid() const;
    FWeaponRecoilSettings Resolve() const;
};

/** Plain state shared by the local component and deterministic automation tests. No world/input dependencies. */
class FPSTEMPLATE_API FWeaponRecoilState
{
public:
    void Configure(const FWeaponRecoilSettings& InSettings);
    void UpdateSettings(const FWeaponRecoilSettings& InSettings);
    bool AddShot(double Now, float ADSAlpha);
    FRotator Advance(double Now, const FRotator& PlayerLook, FRotator View,
        FVector2D PitchLimits = FVector2D(-89.9, 89.9), FVector2D YawLimits = FVector2D(0., 359.999));
    void Stop(bool bClearRecovery);
    void Reset();
    FVector2D GetRecovery() const { return Recovery; }
    FVector2D GetVisual() const { return Visual; }
    int32 GetPatternIndex() const { return PatternIndex; }
    bool IsActive() const;

private:
    struct FImpulse { FVector2D Kick; double Time; double Duration; double RecoveryFraction; double Delivered = 0.; };
    void AdvanceVisual(double Now);
    FWeaponRecoilSettings Settings;
    TArray<FImpulse, TInlineAllocator<4>> Impulses;
    FVector2D Recovery = FVector2D::ZeroVector;
    FVector2D Visual = FVector2D::ZeroVector; // backward cm, pitch degrees
    FVector2D VisualVelocity = FVector2D::ZeroVector;
    double LastShotTime = -1.;
    double LastAdvanceTime = -1.;
    double VisualTime = -1.;
    int32 PatternIndex = 0;
    bool bConfigured = false;
};

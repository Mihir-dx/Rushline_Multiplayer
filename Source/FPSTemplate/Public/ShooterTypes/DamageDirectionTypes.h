#pragma once

#include "CoreMinimal.h"
#include "DamageDirectionTypes.generated.h"

/** Numeric, local presentation settings. Visual assets stay on the widget/style. */
USTRUCT(BlueprintType)
struct FPSTEMPLATE_API FDamageDirectionSettings
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Markers", meta=(ClampMin="1", ClampMax="32", UIMax="8"))
    int32 MaximumMarkers = 4;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Timing", meta=(ClampMin="0", Units="s"))
    float RiseSeconds = 0.08f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Timing", meta=(ClampMin="0", Units="s"))
    float HoldSeconds = 0.17f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Timing", meta=(ClampMin="0.001", Units="s"))
    float FadeSeconds = 0.65f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Timing", meta=(ClampMin="0.1"))
    float FadeExponent = 1.5f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Merging", meta=(ClampMin="0", ClampMax="180", Units="deg"))
    float MergeAngleDegrees = 20.f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Merging", meta=(ClampMin="0", Units="s"))
    float MergeWindowSeconds = 0.2f;

    FDamageDirectionSettings Sanitized() const;
    double Lifetime() const { return double(RiseSeconds) + HoldSeconds + FadeSeconds; }
};

struct FDamageDirectionMarkerState
{
    FVector Source = FVector::ZeroVector;
    double LastHitTime = 0.;
    float AngleDegrees = 0.f;
    float Opacity = 0.f;
    float RefreshStartOpacity = 0.f;
    bool bActive = false;
};

/** A bounded pool independent of actors and widgets, using the synchronized hit clock. */
class FPSTEMPLATE_API FDamageDirectionPool
{
public:
    void Configure(const FDamageDirectionSettings& InSettings);
    void Clear();
    bool AddHit(const FVector& Source, double HitTime, double Now, const FVector& CameraLocation, float CameraYaw);
    bool Update(double Now, const FVector& CameraLocation, float CameraYaw);
    const TArray<FDamageDirectionMarkerState>& GetMarkers() const { return Markers; }
    int32 GetActiveCount() const;
    static bool GetBearing(const FVector& Source, const FVector& CameraLocation, float CameraYaw, float& OutAngle);

private:
    FDamageDirectionSettings Settings;
    TArray<FDamageDirectionMarkerState> Markers;
};

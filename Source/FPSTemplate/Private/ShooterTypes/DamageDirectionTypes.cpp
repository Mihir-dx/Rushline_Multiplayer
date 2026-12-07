#include "ShooterTypes/DamageDirectionTypes.h"

namespace
{
    float FinitePositive(float Value, float Fallback, float Minimum = 0.f)
    {
        return FMath::IsFinite(Value) ? FMath::Max(Minimum, Value) : Fallback;
    }
}

FDamageDirectionSettings FDamageDirectionSettings::Sanitized() const
{
    FDamageDirectionSettings Result = *this;
    const FDamageDirectionSettings Defaults;
    Result.MaximumMarkers = FMath::Clamp(MaximumMarkers, 1, 32);
    Result.RiseSeconds = FinitePositive(RiseSeconds, Defaults.RiseSeconds);
    Result.HoldSeconds = FinitePositive(HoldSeconds, Defaults.HoldSeconds);
    Result.FadeSeconds = FinitePositive(FadeSeconds, Defaults.FadeSeconds, 0.001f);
    Result.FadeExponent = FinitePositive(FadeExponent, Defaults.FadeExponent, 0.1f);
    Result.MergeAngleDegrees = FMath::Clamp(FinitePositive(MergeAngleDegrees, Defaults.MergeAngleDegrees), 0.f, 180.f);
    Result.MergeWindowSeconds = FinitePositive(MergeWindowSeconds, Defaults.MergeWindowSeconds);
    return Result;
}

void FDamageDirectionPool::Configure(const FDamageDirectionSettings& InSettings)
{
    Settings = InSettings.Sanitized();
    Markers.SetNum(Settings.MaximumMarkers);
    Clear();
}

void FDamageDirectionPool::Clear()
{
    for (FDamageDirectionMarkerState& Marker : Markers) Marker = FDamageDirectionMarkerState();
}

bool FDamageDirectionPool::GetBearing(const FVector& Source, const FVector& CameraLocation, float CameraYaw, float& OutAngle)
{
    if (Source.ContainsNaN() || CameraLocation.ContainsNaN() || !FMath::IsFinite(CameraYaw)) return false;
    FVector ToSource = Source - CameraLocation;
    ToSource.Z = 0.;
    if (ToSource.IsNearlyZero()) return false;
    const double Radians = FMath::DegreesToRadians(double(CameraYaw));
    const FVector Forward(FMath::Cos(Radians), FMath::Sin(Radians), 0.);
    const FVector Right(-Forward.Y, Forward.X, 0.);
    OutAngle = float(FMath::RadiansToDegrees(FMath::Atan2(FVector::DotProduct(ToSource, Right), FVector::DotProduct(ToSource, Forward))));
    return FMath::IsFinite(OutAngle);
}

bool FDamageDirectionPool::AddHit(const FVector& Source, double HitTime, double Now, const FVector& CameraLocation, float CameraYaw)
{
    float Angle;
    if (Markers.IsEmpty() || !FMath::IsFinite(HitTime) || !FMath::IsFinite(Now)
        || Now - HitTime >= Settings.Lifetime() || !GetBearing(Source, CameraLocation, CameraYaw, Angle)) return false;
    Update(Now, CameraLocation, CameraYaw);
    int32 Chosen = INDEX_NONE;
    float Nearest = Settings.MergeAngleDegrees;
    for (int32 Index = 0; Index < Markers.Num(); ++Index)
    {
        const auto& Marker = Markers[Index];
        const float Delta = FMath::Abs(FMath::FindDeltaAngleDegrees(Marker.AngleDegrees, Angle));
        if (Marker.bActive && HitTime >= Marker.LastHitTime && HitTime - Marker.LastHitTime <= Settings.MergeWindowSeconds && Delta <= Nearest)
        {
            Chosen = Index;
            Nearest = Delta;
        }
    }
    if (Chosen == INDEX_NONE)
    {
        for (int32 Index = 0; Index < Markers.Num(); ++Index)
            if (!Markers[Index].bActive) { Chosen = Index; break; }
    }
    if (Chosen == INDEX_NONE)
    {
        Chosen = 0;
        for (int32 Index = 1; Index < Markers.Num(); ++Index)
            if (Markers[Index].LastHitTime < Markers[Chosen].LastHitTime) Chosen = Index;
        Markers[Chosen].bActive = false;
    }
    auto& Marker = Markers[Chosen];
    Marker.RefreshStartOpacity = Marker.bActive ? Marker.Opacity : 0.f;
    Marker.Source = Source;
    Marker.LastHitTime = HitTime;
    Marker.AngleDegrees = Angle;
    Marker.bActive = true;
    Update(Now, CameraLocation, CameraYaw);
    return true;
}

bool FDamageDirectionPool::Update(double Now, const FVector& CameraLocation, float CameraYaw)
{
    if (!FMath::IsFinite(Now)) { Clear(); return false; }
    bool bActive = false;
    for (auto& Marker : Markers)
    {
        if (!Marker.bActive) continue;
        const double Age = FMath::Max(0., Now - Marker.LastHitTime);
        if (Age >= Settings.Lifetime()) { Marker.bActive = false; Marker.Opacity = 0.f; continue; }
        float NewAngle;
        if (GetBearing(Marker.Source, CameraLocation, CameraYaw, NewAngle)) Marker.AngleDegrees = NewAngle;
        if (Settings.RiseSeconds > 0.f && Age < Settings.RiseSeconds)
        {
            const float T = float(Age / Settings.RiseSeconds);
            Marker.Opacity = FMath::Lerp(Marker.RefreshStartOpacity, 1.f, T * T * (3.f - 2.f * T));
        }
        else if (Age < double(Settings.RiseSeconds) + Settings.HoldSeconds) Marker.Opacity = 1.f;
        else
        {
            const float Remaining = float(1. - (Age - Settings.RiseSeconds - Settings.HoldSeconds) / Settings.FadeSeconds);
            Marker.Opacity = FMath::Pow(FMath::Clamp(Remaining, 0.f, 1.f), Settings.FadeExponent);
        }
        bActive = true;
    }
    return bActive;
}

int32 FDamageDirectionPool::GetActiveCount() const
{
    int32 Count = 0;
    for (const auto& Marker : Markers) Count += Marker.bActive ? 1 : 0;
    return Count;
}

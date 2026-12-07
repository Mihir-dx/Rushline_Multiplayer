#include "Combat/WeaponRecoilTypes.h"

namespace
{
    bool InRange(double Value, double Min, double Max)
    {
        return FMath::IsFinite(Value) && Value >= Min - 1.e-7 && Value <= Max + 1.e-7;
    }

    bool ValidKick(FVector2D Kick)
    {
        return InRange(Kick.X, 0., 10.) && InRange(Kick.Y, -5., 5.);
    }

    void ConsumeCorrection(double& Input, double& Budget)
    {
        if (Input * Budget < 0.)
        {
            const double Amount = FMath::Min(FMath::Abs(Input), FMath::Abs(Budget));
            const double Correction = FMath::Sign(Input) * Amount;
            Budget += Correction;
            Input -= Correction;
        }
    }

    double ApplyAngle(double& Angle, double Delta, FVector2D Limits)
    {
        const double Before = Angle;
        Angle = FMath::ClampAngle(Angle + Delta, Limits.X, Limits.Y);
        return FMath::FindDeltaAngleDegrees(Before, Angle);
    }
}

bool FWeaponRecoilSettings::IsValid() const
{
    if (bUseSimpleSettings)
        return InRange(SimpleAimKick, 0., 3.) && InRange(SimpleGunKick, 0., 3.) &&
            InRange(SimpleReturnTime, 0.15, 1.);
    if (!ValidKick(SustainedKick) || OpeningPattern.Num() > 128) return false;
    for (FVector2D Kick : OpeningPattern) if (!ValidKick(Kick)) return false;
    return InRange(KickDuration, 0.005, 0.1) && InRange(PatternResetDelay, 0.1, 2.) &&
        (bReturnToAim || InRange(RecoveryFraction, 0., 1.)) && InRange(RecoveryDelay, 0.005, 1.) &&
        RecoveryDelay >= KickDuration && InRange(RecoveryHalfLife, 0.01, 1.) &&
        InRange(ADSAimMultiplier, 0., 1.) && InRange(ADSVisualMultiplier, 0., 1.) &&
        InRange(VisualKickBack, 0., 3.) && InRange(VisualPitch, 0., 8.) &&
        InRange(VisualPeakTime, 0.015, 0.15) && InRange(MaxVisualKickBack, 0.1, 5.) &&
        InRange(MaxVisualPitch, 0.1, 12.);
}

FWeaponRecoilSettings FWeaponRecoilSettings::Resolve() const
{
    if (!bUseSimpleSettings) return *this;
    // Hidden advanced values must never override (or invalidate) the three simple controls.
    FWeaponRecoilSettings Result;
    Result.bEnabled = bEnabled;
    Result.bReturnToAim = bReturnToAim;
    Result.SustainedKick = FVector2D(SimpleAimKick, 0.);
    Result.VisualKickBack = SimpleGunKick;
    Result.VisualPitch = SimpleGunKick * 2.f;
    Result.MaxVisualKickBack = FMath::Max(2.f, Result.VisualKickBack);
    Result.MaxVisualPitch = FMath::Max(5.f, Result.VisualPitch);
    Result.RecoveryFraction = 0.4f;
    Result.RecoveryDelay = 0.06f;
    Result.RecoveryHalfLife = (SimpleReturnTime - Result.RecoveryDelay) / 8.f;
    return Result;
}

void FWeaponRecoilState::Configure(const FWeaponRecoilSettings& InSettings)
{
    Reset();
    UpdateSettings(InSettings);
}

void FWeaponRecoilState::UpdateSettings(const FWeaponRecoilSettings& InSettings)
{
    if (!InSettings.bEnabled || !InSettings.IsValid()) { Reset(); return; }
    Settings = InSettings.Resolve();
    bConfigured = true;
}

void FWeaponRecoilState::Reset()
{
    Impulses.Reset();
    Recovery = Visual = VisualVelocity = FVector2D::ZeroVector;
    LastShotTime = LastAdvanceTime = VisualTime = -1.;
    PatternIndex = 0;
    bConfigured = false;
}

void FWeaponRecoilState::Stop(bool bClearRecovery)
{
    Impulses.Reset();
    if (bClearRecovery) Recovery = FVector2D::ZeroVector;
    VisualVelocity = FVector2D::ZeroVector;
    PatternIndex = 0;
}

bool FWeaponRecoilState::AddShot(double Now, float ADSAlpha)
{
    if (!bConfigured || !FMath::IsFinite(Now) || !FMath::IsFinite(ADSAlpha) ||
        Now < LastAdvanceTime || Impulses.Num() >= 32) return false;
    if (LastShotTime < 0. || Now - LastShotTime >= Settings.PatternResetDelay) PatternIndex = 0;
    const FVector2D Kick = Settings.OpeningPattern.IsValidIndex(PatternIndex)
        ? Settings.OpeningPattern[PatternIndex] : Settings.SustainedKick;
    const float Alpha = FMath::Clamp(ADSAlpha, 0.f, 1.f);
    Impulses.Add({Kick * FMath::Lerp(1.f, Settings.ADSAimMultiplier, Alpha), Now,
        Settings.KickDuration, Settings.bReturnToAim ? 1. : Settings.RecoveryFraction});
    PatternIndex = FMath::Min(PatternIndex + 1, 129);
    AdvanceVisual(Now);
    const double Scale = FMath::Lerp(1.f, Settings.ADSVisualMultiplier, Alpha);
    // For x(0)=0 and velocity v, x(t)=v*t*exp(-omega*t), whose peak is v/(omega*e).
    VisualVelocity += FVector2D(Settings.VisualKickBack, Settings.VisualPitch) *
        (Scale * UE_EULERS_NUMBER / Settings.VisualPeakTime);
    LastShotTime = Now;
    if (LastAdvanceTime < 0.) LastAdvanceTime = Now;
    return true;
}

void FWeaponRecoilState::AdvanceVisual(double Now)
{
    if (VisualTime >= 0. && Now > VisualTime)
    {
        const double Dt = Now - VisualTime;
        const double Omega = 1. / Settings.VisualPeakTime;
        const double Decay = FMath::Exp(-Omega * Dt);
        const FVector2D C = VisualVelocity + Visual * Omega;
        Visual = (Visual + C * Dt) * Decay;
        VisualVelocity = (VisualVelocity - C * (Omega * Dt)) * Decay;
        for (int32 Axis = 0; Axis < 2; ++Axis)
        {
            const double Limit = Axis == 0 ? Settings.MaxVisualKickBack : Settings.MaxVisualPitch;
            if (Visual[Axis] > Limit) { Visual[Axis] = Limit; VisualVelocity[Axis] = FMath::Min(0., VisualVelocity[Axis]); }
            if (FMath::Abs(Visual[Axis]) < 1.e-5 && FMath::Abs(VisualVelocity[Axis]) < 1.e-4)
                Visual[Axis] = VisualVelocity[Axis] = 0.;
        }
    }
    VisualTime = Now;
}

FRotator FWeaponRecoilState::Advance(double Now, const FRotator& PlayerLook, FRotator View,
    FVector2D PitchLimits, FVector2D YawLimits)
{
    if (!bConfigured || !FMath::IsFinite(Now) || View.ContainsNaN() || PlayerLook.ContainsNaN()) return View;
    if (LastAdvanceTime > Now) { Reset(); return View; }
    FVector2D Correction(PlayerLook.Pitch, PlayerLook.Yaw);
    ConsumeCorrection(Correction.X, Recovery.X);
    ConsumeCorrection(Correction.Y, Recovery.Y);
    for (FImpulse& Impulse : Impulses)
    {
        const double T = FMath::Clamp((Now - Impulse.Time) / Impulse.Duration, 0., 1.);
        const double Fraction = 1. - FMath::Pow(1. - T, 3.);
        const FVector2D Delta = Impulse.Kick * (Fraction - Impulse.Delivered);
        const FVector2D Applied(ApplyAngle(View.Pitch, Delta.X, PitchLimits), ApplyAngle(View.Yaw, Delta.Y, YawLimits));
        Recovery += Applied * Impulse.RecoveryFraction;
        Impulse.Delivered = Fraction; // Clipped kick is discarded, never stored for a later jump.
    }
    Impulses.RemoveAll([](const FImpulse& Impulse) { return Impulse.Delivered >= 1. - 1.e-8; });
    ConsumeCorrection(Correction.X, Recovery.X);
    ConsumeCorrection(Correction.Y, Recovery.Y);
    const double RecoveryStart = FMath::Max(LastAdvanceTime, LastShotTime + Settings.RecoveryDelay);
    if (LastShotTime >= 0. && Now > RecoveryStart)
    {
        // Finish the tiny exponential tail explicitly so repeated taps do not leave permanent drift.
        const bool bFinishReturn = Settings.bReturnToAim &&
            Now >= LastShotTime + Settings.RecoveryDelay + 8. * Settings.RecoveryHalfLife;
        const double Alpha = bFinishReturn ? 1. : 1. - FMath::Exp2(-(Now - RecoveryStart) / Settings.RecoveryHalfLife);
        const FVector2D Delta = -Recovery * Alpha;
        ApplyAngle(View.Pitch, Delta.X, PitchLimits);
        ApplyAngle(View.Yaw, Delta.Y, YawLimits);
        // Discard any blocked recovery too: it must not return when the player leaves a view limit.
        Recovery += Delta;
    }
    for (int32 Axis = 0; Axis < 2; ++Axis)
    {
        // Full return must retain all applied recoil, including sustained bursts over ten degrees.
        if (!Settings.bReturnToAim) Recovery[Axis] = FMath::Clamp(Recovery[Axis], -10., 10.);
        if (FMath::Abs(Recovery[Axis]) < 1.e-5) Recovery[Axis] = 0.;
    }
    AdvanceVisual(Now);
    LastAdvanceTime = Now;
    return View;
}

bool FWeaponRecoilState::IsActive() const
{
    return !Impulses.IsEmpty() || !Recovery.IsNearlyZero(1.e-5) ||
        !Visual.IsNearlyZero(1.e-5) || !VisualVelocity.IsNearlyZero(1.e-4);
}

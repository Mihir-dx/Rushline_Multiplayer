#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Combat/WeaponRecoilTypes.h"
#include "UI/ShooterReticle.h"

namespace RecoilTests
{
    FWeaponRecoilSettings Profile()
    {
        FWeaponRecoilSettings Settings;
        Settings.bEnabled = true;
        Settings.SustainedKick = FVector2D(2., -0.5);
        Settings.RecoveryFraction = 0.4f;
        return Settings;
    }

    struct FResult { FRotator View; FVector2D Recovery; FVector2D Visual; };
    FResult Simulate(int32 FPS, bool bHitch)
    {
        FWeaponRecoilState State;
        State.Configure(Profile());
        FRotator View = FRotator::ZeroRotator;
        double Time = 0.;
        int32 Shot = 0;
        while (Time < 1. - 1.e-8)
        {
            const double Next = FMath::Min(1., Time + (bHitch && Time >= 0.2 && Time < 0.21 ? 0.18 : 1. / FPS));
            // Feed identical shot timestamps regardless of render/update schedule.
            while (Shot < 5 && Shot * 0.1 <= Next)
            {
                const double ShotTime = Shot * 0.1;
                View = State.Advance(ShotTime, FRotator::ZeroRotator, View);
                State.AddShot(ShotTime, 0.f);
                ++Shot;
            }
            View = State.Advance(Next, FRotator::ZeroRotator, View);
            Time = Next;
        }
        return {View, State.GetRecovery(), State.GetVisual()};
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRecoilTimeTest, "FPSTemplate.Recoil.TimeInvariance",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRecoilTimeTest::RunTest(const FString& Parameters)
{
    const auto Baseline = RecoilTests::Simulate(240, false);
    for (int32 FPS : {30, 60, 120, 240})
    {
        for (bool bHitch : {false, true})
        {
            const auto Result = RecoilTests::Simulate(FPS, bHitch);
            TestTrue(TEXT("Same angular result within 0.001 degree"), Result.View.Equals(Baseline.View, 0.001));
            TestTrue(TEXT("Same recovery budget"), Result.Recovery.Equals(Baseline.Recovery, 0.001));
            TestTrue(TEXT("Same damped visual response"), Result.Visual.Equals(Baseline.Visual, 0.001));
        }
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRecoilCorrectionTest, "FPSTemplate.Recoil.ManualCorrection",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRecoilCorrectionTest::RunTest(const FString& Parameters)
{
    for (double Yaw : {-0.5, 0.5})
    {
        auto Profile = RecoilTests::Profile();
        Profile.SustainedKick.Y = Yaw;
        FWeaponRecoilState State;
        State.Configure(Profile);
        State.AddShot(0., 0.f);
        FRotator View = State.Advance(0.05, FRotator::ZeroRotator, FRotator::ZeroRotator);
        TestTrue(TEXT("Complete pitch impulse"), FMath::IsNearlyEqual(View.Pitch, 2., 1.e-5));
        const FRotator Correction(-0.8, -Yaw * 0.4, 0.);
        View += Correction; // Human input has already been applied by the controller.
        View = State.Advance(0.1, Correction, View);
        TestTrue(TEXT("Manual correction consumes both recovery axes"), State.GetRecovery().IsNearlyZero(1.e-5));
        View = State.Advance(2., FRotator::ZeroRotator, View);
        TestTrue(TEXT("No second downward pull"), FMath::IsNearlyEqual(View.Pitch, 1.2, 1.e-4));
        TestTrue(TEXT("No second sideways pull"), FMath::IsNearlyEqual(View.Yaw, Yaw * 0.6, 1.e-4));
    }
    FWeaponRecoilState State;
    State.Configure(RecoilTests::Profile());
    State.AddShot(0., 0.f);
    FRotator View = State.Advance(0.05, FRotator::ZeroRotator, FRotator::ZeroRotator);
    View.Pitch += 5.;
    View = State.Advance(0.1, FRotator(5., 0., 0.), View);
    View = State.Advance(4., FRotator::ZeroRotator, View);
    TestTrue(TEXT("Same-direction tracking is never automatically undone"), FMath::IsNearlyEqual(View.Pitch, 6.2, 0.001));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRecoilLimitsTest, "FPSTemplate.Recoil.LimitsAndDisabled",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRecoilLimitsTest::RunTest(const FString& Parameters)
{
    auto Profile = RecoilTests::Profile();
    FWeaponRecoilState State;
    State.Configure(Profile);
    State.AddShot(0., 0.f);
    FRotator View = State.Advance(0.05, FRotator::ZeroRotator, FRotator(89.5, 179.9, 0.));
    TestTrue(TEXT("Pitch never crosses camera limit"), FMath::IsNearlyEqual(View.Pitch, 89.9, 0.001));
    TestTrue(TEXT("Only delivered kick is recoverable"), FMath::IsNearlyEqual(State.GetRecovery().X, 0.16, 0.001));
    State.Reset();
    TestFalse(TEXT("Reset state is inactive"), State.IsActive());
    Profile.bEnabled = false;
    State.Configure(Profile);
    TestFalse(TEXT("Disabled profile emits no impulse"), State.AddShot(1., 0.f));
    TestTrue(TEXT("Disabled profile preserves view"), State.Advance(2., FRotator::ZeroRotator, View).Equals(View));
    Profile.bEnabled = true;
    Profile.KickDuration = 0.f;
    TestFalse(TEXT("Invalid duration rejected"), Profile.IsValid());
    State.Configure(Profile);
    TestFalse(TEXT("Invalid settings cannot produce NaN recoil"), State.AddShot(1., 0.f));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRecoilPatternTest, "FPSTemplate.Recoil.PatternADSAndTransitions",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRecoilPatternTest::RunTest(const FString& Parameters)
{
    auto Profile = RecoilTests::Profile();
    Profile.OpeningPattern = {FVector2D(1., 0.)};
    FWeaponRecoilState State;
    State.Configure(Profile);
    State.AddShot(0., 1.f);
    FRotator View = State.Advance(0.05, FRotator::ZeroRotator, FRotator::ZeroRotator);
    TestTrue(TEXT("ADS scales actual kick"), FMath::IsNearlyEqual(View.Pitch, 0.8, 1.e-5));
    State.AddShot(0.1, 0.f);
    View = State.Advance(0.15, FRotator::ZeroRotator, View);
    TestTrue(TEXT("Sustained tail is a per-shot increment"), FMath::IsNearlyEqual(View.Pitch, 2.8, 1.e-5));
    TestEqual(TEXT("Rapid shots retain the pattern"), State.GetPatternIndex(), 2);
    State.AddShot(0.5, 0.f);
    TestEqual(TEXT("True no-shot gap resets the pattern"), State.GetPatternIndex(), 1);
    State.Stop(true);
    const FRotator Before = View;
    View = State.Advance(2., FRotator::ZeroRotator, View);
    TestTrue(TEXT("Transition discards pending kick and recovery without moving aim"), View.Equals(Before));
    TestTrue(TEXT("Visual layer settles to identity after transition"), State.GetVisual().IsNearlyZero(1.e-4));
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRecoilSimpleTuningTest, "FPSTemplate.Recoil.SimpleTuningAndLiveChanges",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRecoilSimpleTuningTest::RunTest(const FString& Parameters)
{
    FWeaponRecoilSettings Profile;
    Profile.bEnabled = Profile.bUseSimpleSettings = Profile.bReturnToAim = true;
    Profile.OpeningPattern = {FVector2D(9., 3.)};
    Profile.KickDuration = 0.f; // Hidden legacy controls cannot override/disable simple tuning.
    TestTrue(TEXT("Simple settings ignore inactive advanced controls"), Profile.IsValid());
    FWeaponRecoilState State;
    State.Configure(Profile);
    State.AddShot(0., 0.f);
    FRotator View = State.Advance(0.015, FRotator::ZeroRotator, FRotator::ZeroRotator);
    TestTrue(TEXT("Simple kick controls the first shot instead of the old opening pattern"), View.Pitch > 0.2 && View.Pitch < 0.25 && FMath::Abs(View.Yaw) < 0.001);
    Profile.SimpleAimKick = 0.1f;
    State.UpdateSettings(Profile);
    State.AddShot(0.02, 0.f);
    View = State.Advance(0.055, FRotator::ZeroRotator, View);
    TestTrue(TEXT("Live changes preserve the old impulse and apply the new kick to the next shot"), FMath::IsNearlyEqual(View.Pitch, 0.35, 0.001));
    View = State.Advance(0.271, FRotator::ZeroRotator, View);
    TestTrue(TEXT("Return Time completes all uncorrected aim recoil"), View.IsNearlyZero(0.001));

    Profile.SimpleAimKick = Profile.SimpleGunKick = 0.f;
    State.UpdateSettings(Profile);
    State.Advance(2., FRotator::ZeroRotator, View);
    State.AddShot(2., 0.f);
    View = State.Advance(2.04, FRotator::ZeroRotator, View);
    TestTrue(TEXT("Zero controls disable their procedural layers"), View.IsNearlyZero(0.001) && State.GetVisual().IsNearlyZero(0.001));
    Profile.SimpleReturnTime = 0.f;
    TestFalse(TEXT("Invalid active simple time is rejected"), Profile.IsValid());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRecoilFullReturnTest, "FPSTemplate.Recoil.FullReturn",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRecoilFullReturnTest::RunTest(const FString& Parameters)
{
    FWeaponRecoilSettings Profile;
    Profile.bEnabled = Profile.bUseSimpleSettings = Profile.bReturnToAim = true;
    for (int32 FPS : {30, 60, 120, 240})
    {
        for (float ADS : {0.f, 1.f})
        {
            FWeaponRecoilState State;
            State.Configure(Profile);
            const FRotator Baseline(5., 179.95, 0.);
            FRotator View = Baseline;
            // Ten settled taps must not accumulate aim or gun offset.
            for (int32 Shot = 0; Shot < 10; ++Shot)
            {
                State.AddShot(Shot, ADS);
                for (int32 Frame = 1; Frame <= FPS; ++Frame)
                    View = State.Advance(Shot + double(Frame) / FPS, FRotator::ZeroRotator, View);
                TestTrue(TEXT("Settled taps return to the original aim at every tested frame rate and ADS state"), View.Equals(Baseline, 0.001));
                TestFalse(TEXT("Settled recoil becomes inactive"), State.IsActive());
            }
        }
    }
    // A long advanced burst used to discard recovery over ten degrees.
    Profile.bUseSimpleSettings = false;
    Profile.SustainedKick = FVector2D(0.5, 0.1);
    FWeaponRecoilState Burst;
    Burst.Configure(Profile);
    FRotator View(0., 179.95, 0.);
    for (int32 Shot = 0; Shot < 30; ++Shot)
    {
        View = Burst.Advance(Shot * 0.1, FRotator::ZeroRotator, View);
        Burst.AddShot(Shot * 0.1, 0.f);
    }
    View = Burst.Advance(2.95, FRotator::ZeroRotator, View);
    TestTrue(TEXT("Full return retains a recovery budget above ten degrees"), Burst.GetRecovery().X > 14.9);
    View = Burst.Advance(5., FRotator::ZeroRotator, View);
    TestTrue(TEXT("Long burst returns both axes across yaw wrap"), View.Equals(FRotator(0., 179.95, 0.), 0.001));

    Profile.bUseSimpleSettings = true;
    for (double Correction : {-0.1, -0.5, 0.5})
    {
        FWeaponRecoilState State;
        State.Configure(Profile);
        State.AddShot(0., 0.f);
        View = State.Advance(0.04, FRotator::ZeroRotator, FRotator::ZeroRotator);
        View.Pitch += Correction;
        View = State.Advance(0.05, FRotator(Correction, 0., 0.), View);
        View = State.Advance(1., FRotator::ZeroRotator, View);
        const double Expected = Correction < 0. ? FMath::Min(0., 0.25 + Correction) : Correction;
        TestTrue(TEXT("Full return respects partial correction, overcorrection and upward tracking"), FMath::IsNearlyEqual(View.Pitch, Expected, 0.001));
    }
    FWeaponRecoilState Limited;
    Limited.Configure(Profile);
    Limited.AddShot(0., 0.f);
    View = Limited.Advance(0.04, FRotator::ZeroRotator, FRotator(89.8, 0., 0.));
    View = Limited.Advance(1., FRotator::ZeroRotator, View);
    TestTrue(TEXT("Full return only removes recoil actually applied at the pitch limit"), FMath::IsNearlyEqual(View.Pitch, 89.8, 0.001));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRecoilReticleReturnTest, "FPSTemplate.Recoil.ReticleBloomReturn",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRecoilReticleReturnTest::RunTest(const FString& Parameters)
{
    UShooterReticle* ReticleWidget = NewObject<UShooterReticle>();
    FReticleParams Params;
    Params.ShapeCutFactor_NotAiming = 2.f;
    Params.ShapeCutFactor_Aiming = 1.f;
    Params.ShapeCutFactor_RoundFired = 0.5f;
    Params.ScaleFactor_RoundFired = 0.5f;
    Params.AimingInterpSpeed = 0.1f; // Slow ADS must not trap the much faster shot bloom.
    Params.RoundFiredInterpSpeed = 20.f;
    for (int32 FPS : {30, 60, 120, 240})
    {
        ReticleWidget->OnReticleChange(nullptr, Params);
        for (int32 Shot = 0; Shot < 5; ++Shot)
        {
            ReticleWidget->OnRoundFired(10 - Shot, 15, 30);
            for (int32 Frame = 0; Frame < FPS / 2; ++Frame)
                ReticleWidget->NativeTick(FGeometry(), 1.f / FPS);
            TestTrue(TEXT("Shot thickness returns independently of slow ADS interpolation"), FMath::IsNearlyEqual(ReticleWidget->BaseShapeCutFactor, 2.f, 0.001f));
            TestTrue(TEXT("Shot spread returns to its resting size"), FMath::IsNearlyEqual(ReticleWidget->BaseCornerScaleFactor, Params.ScaleFactor_NotTargeting + Params.ScaleFactor_NotAiming, 0.001f));
        }
        ReticleWidget->OnRoundFired(1, 15, 30);
        ReticleWidget->OnReticleChange(nullptr, Params);
        TestEqual(TEXT("Weapon changes clear firing spread"), ReticleWidget->_BaseCornerScaleFactor_RoundFired, 0.f);
        TestEqual(TEXT("Weapon changes clear firing thickness"), ReticleWidget->_BaseShapeCutFactor_RoundFired, 0.f);
    }
    return true;
}
#endif

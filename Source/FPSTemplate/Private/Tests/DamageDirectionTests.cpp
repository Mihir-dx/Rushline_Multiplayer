#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "ShooterTypes/DamageDirectionTypes.h"
#include "Character/ShooterCharacter.h"
#include "Combat/ShooterDamageDirectionComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include <limits>

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDamageDirectionBearingTest, "FPSTemplate.DamageDirection.Bearing",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDamageDirectionBearingTest::RunTest(const FString& Parameters)
{
    float Angle = 0;
    const FVector Camera(0, 0, 80);
    for (const auto& Example : TArray<TPair<FVector, float>>{{FVector(100,0,80),0.f},{FVector(0,100,80),90.f},
        {FVector(-100,0,80),180.f},{FVector(0,-100,80),-90.f},{FVector(100,100,500),45.f}})
    {
        TestTrue(TEXT("Horizontal source bearing is valid"), FDamageDirectionPool::GetBearing(Example.Key, Camera, 0.f, Angle));
        TestTrue(TEXT("Marker uses camera-relative clockwise bearing"), FMath::Abs(FMath::FindDeltaAngleDegrees(Angle, Example.Value)) < .01f);
    }
    FDamageDirectionPool::GetBearing(FVector(100,0,80), Camera, 90.f, Angle);
    TestTrue(TEXT("Turning right moves original front source to the left"), FMath::IsNearlyEqual(Angle, -90.f));
    TestFalse(TEXT("Directly above/below has no fabricated horizontal direction"), FDamageDirectionPool::GetBearing(FVector(0,0,900), Camera, 0.f, Angle));
    TestFalse(TEXT("Nonfinite camera yaw is rejected"), FDamageDirectionPool::GetBearing(FVector(100,0,0), Camera, std::numeric_limits<float>::infinity(), Angle));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDamageDirectionPoolTest, "FPSTemplate.DamageDirection.PoolAndExpiry",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDamageDirectionPoolTest::RunTest(const FString& Parameters)
{
    FDamageDirectionSettings Settings;
    Settings.MaximumMarkers = 2;
    FDamageDirectionPool Pool;
    Pool.Configure(Settings);
    TestTrue(TEXT("First front hit enters pool"), Pool.AddHit(FVector(100,0,0), 10., 10., FVector::ZeroVector, 0.f));
    Pool.Update(10.1, FVector::ZeroVector, 0.f);
    const float Before = Pool.GetMarkers()[0].Opacity;
    Pool.AddHit(FVector(120,1,0), 10.1, 10.1, FVector::ZeroVector, 0.f);
    TestEqual(TEXT("Automatic repeat fire merges"), Pool.GetActiveCount(), 1);
    TestTrue(TEXT("A refreshed cue does not blink to invisible"), Pool.GetMarkers()[0].Opacity >= Before - .001f);
    Pool.AddHit(FVector(0,100,0), 10.15, 10.15, FVector::ZeroVector, 0.f);
    TestEqual(TEXT("Separated right hit gets another slot"), Pool.GetActiveCount(), 2);
    Pool.AddHit(FVector(-100,0,0), 10.2, 10.2, FVector::ZeroVector, 0.f);
    TestEqual(TEXT("Full pool stays bounded"), Pool.GetActiveCount(), 2);
    TestTrue(TEXT("Full pool replaces oldest refreshed hit"), Pool.GetMarkers()[0].Source == FVector(-100,0,0));
    Pool.Update(10.3, FVector::ZeroVector, 90.f);
    TestTrue(TEXT("Stored source stays fixed while camera turns"), Pool.GetMarkers()[0].Source == FVector(-100,0,0));
    TestTrue(TEXT("Stored rear source moves to right after a right turn"), FMath::IsNearlyEqual(Pool.GetMarkers()[0].AngleDegrees, 90.f));
    TestFalse(TEXT("Last cue expires after a large hitch"), Pool.Update(12., FVector::ZeroVector, 90.f));
    TestEqual(TEXT("Expired pool has no active entries"), Pool.GetActiveCount(), 0);
    TestFalse(TEXT("Late expired network cue cannot restart a marker"), Pool.AddHit(FVector(100,0,0), 10., 12., FVector::ZeroVector, 0.f));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDamageDirectionWrapTest, "FPSTemplate.DamageDirection.WrapAndConfiguration",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDamageDirectionWrapTest::RunTest(const FString& Parameters)
{
    FDamageDirectionSettings Settings;
    FDamageDirectionPool Pool;
    Pool.Configure(Settings);
    Pool.AddHit(FVector(-100,1,0), 20., 20., FVector::ZeroVector, 0.f);
    Pool.AddHit(FVector(-100,-1,0), 20.05, 20.05, FVector::ZeroVector, 0.f);
    TestEqual(TEXT("Rear directions merge across the 180-degree boundary"), Pool.GetActiveCount(), 1);
    const FVector Snapshot = Pool.GetMarkers()[0].Source;
    Pool.Update(20.1, FVector(0,100,0), 0.f);
    TestTrue(TEXT("Victim movement changes bearing toward the frozen point"), Pool.GetMarkers()[0].AngleDegrees < -130.f);
    TestTrue(TEXT("Victim movement cannot move the captured source"), Pool.GetMarkers()[0].Source == Snapshot);
    Settings.MaximumMarkers = 7;
    Pool.Configure(Settings);
    TestEqual(TEXT("Designer count resizes the reusable slot pool"), Pool.GetMarkers().Num(), 7);
    Settings.MaximumMarkers = 0;
    Settings.FadeSeconds = std::numeric_limits<float>::quiet_NaN();
    Settings.RiseSeconds = -1.f;
    const auto Safe = Settings.Sanitized();
    TestTrue(TEXT("Invalid settings retain a positive finite lifetime"), FMath::IsFinite(Safe.Lifetime()) && Safe.Lifetime() > 0.);
    TestEqual(TEXT("At least one bounded slot remains"), Safe.MaximumMarkers, 1);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDamageDirectionComponentDefaultsTest, "FPSTemplate.DamageDirection.ComponentDefaults",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDamageDirectionComponentDefaultsTest::RunTest(const FString& Parameters)
{
    const auto* Character = GetDefault<AShooterCharacter>();
    auto* Component = UShooterDamageDirectionComponent::Find(Character);
    if (!TestNotNull(TEXT("Shooter inherits a separate component"), Component)) return false;
    TestTrue(TEXT("Component supports the owning-client RPC"), Component->GetIsReplicated());
    TestFalse(TEXT("Presentation begins with no ticking"), Component->PrimaryComponentTick.bStartWithTickEnabled);
    TestEqual(TEXT("There are no default visible markers"), Component->GetActiveMarkerCount(), 0);
    const auto* Function = Component->FindFunction(TEXT("Client_ReceiveGunHit"));
    TestTrue(TEXT("Damage feedback is a client RPC and never a multicast"), Function && Function->HasAllFunctionFlags(FUNC_Net | FUNC_NetClient | FUNC_NetReliable) && !Function->HasAnyFunctionFlags(FUNC_NetMulticast));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDamageDirectionOwnershipTest, "FPSTemplate.DamageDirection.PresentationOwnership",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDamageDirectionOwnershipTest::RunTest(const FString& Parameters)
{
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
    GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
    APlayerController* Controller = World->SpawnActor<APlayerController>();
    Controller->SetAsLocalPlayerController();
    APawn* Pawn = World->SpawnActor<APawn>();
    Controller->Possess(Pawn);
    auto* Component = NewObject<UShooterDamageDirectionComponent>(Pawn);
    Pawn->AddInstanceComponent(Component);
    Component->RegisterComponent();
    UObject* OldWidgetOwner = World->SpawnActor<AActor>();
    UObject* ReplacementOwner = World->SpawnActor<AActor>();
    FDamageDirectionSettings Settings;
    Component->EnableLocalPresentation(Controller, Settings, OldWidgetOwner);
    TestTrue(TEXT("Initial widget owns its local presentation"), Component->GetPresentationOwner() == OldWidgetOwner);
    Component->EnableLocalPresentation(Controller, Settings, ReplacementOwner);
    Component->DisableLocalPresentation(OldWidgetOwner);
    TestTrue(TEXT("Outgoing widget cannot disable a replacement HUD"), Component->GetPresentationOwner() == ReplacementOwner);
    Component->DisableLocalPresentation(ReplacementOwner);
    TestNull(TEXT("Current widget removal releases ownership"), Component->GetPresentationOwner());
    TestFalse(TEXT("Removed display leaves no component tick"), Component->IsComponentTickEnabled());
    World->DestroyWorld(false);
    GEngine->DestroyWorldContext(World);
    return true;
}
#endif

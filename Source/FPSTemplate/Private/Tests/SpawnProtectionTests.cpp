#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Character/ShooterHealthComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "UObject/UnrealType.h"
#include <limits>

namespace SpawnProtectionTests
{
    struct FWorldFixture
    {
        UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
        UShooterHealthComponent* Health;
        FWorldFixture()
        {
            GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
            AActor* Owner = World->SpawnActor<AActor>();
            Health = NewObject<UShooterHealthComponent>(Owner);
            Owner->AddInstanceComponent(Health);
            Health->RegisterComponent();
            World->TimeSeconds = 10.;
        }
        ~FWorldFixture()
        {
            World->DestroyWorld(false);
            GEngine->DestroyWorldContext(World);
        }
    };
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSpawnProtectionHealthTest, "FPSTemplate.SpawnProtection.HealthAndDeadline",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSpawnProtectionHealthTest::RunTest(const FString& Parameters)
{
    SpawnProtectionTests::FWorldFixture Context;
    auto* Health = Context.Health;
    TestFalse(TEXT("New actors do not receive immunity until the server grants a respawn"), Health->IsSpawnProtected());
    Health->ChangeHealthByAmount(-25.f, nullptr);
    Health->StartSpawnProtection(3.f);
    TestEqual(TEXT("Grant lasts three gameplay seconds"), Health->GetSpawnProtectionSecondsRemaining(), 3.f);
    TestFalse(TEXT("Lethal damage is absorbed"), Health->ChangeHealthByAmount(-1000.f, nullptr));
    TestEqual(TEXT("Absorbed damage cannot change health"), Health->GetHealth(), 75.f);
    TestFalse(TEXT("Absorbed damage cannot start death"), Health->IsDeadOrDying());
    Health->ChangeHealthByAmount(10.f, nullptr);
    TestEqual(TEXT("Healing remains possible while protected"), Health->GetHealth(), 85.f);
    Context.World->TimeSeconds = 12.999;
    Health->ChangeHealthByAmount(-10.f, nullptr);
    TestEqual(TEXT("Damage is blocked until the deadline"), Health->GetHealth(), 85.f);
    Context.World->TimeSeconds = 13.;
    TestFalse(TEXT("Protection expires exactly at the deadline without a timer tick"), Health->IsSpawnProtected());
    Health->ChangeHealthByAmount(-10.f, nullptr);
    TestEqual(TEXT("First damage at the deadline is applied"), Health->GetHealth(), 75.f);
    TestTrue(TEXT("Lethal damage works normally after expiry"), Health->ChangeHealthByAmount(-1000.f, nullptr));
    Health->StartSpawnProtection(3.f);
    TestFalse(TEXT("A dead pawn cannot be protected or revived by a grant"), Health->IsSpawnProtected());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSpawnProtectionCancellationTest, "FPSTemplate.SpawnProtection.CancellationAndDisabled",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSpawnProtectionCancellationTest::RunTest(const FString& Parameters)
{
    SpawnProtectionTests::FWorldFixture Context;
    auto* Health = Context.Health;
    Health->StartSpawnProtection(3.f);
    Health->EndSpawnProtection();
    Health->EndSpawnProtection();
    TestFalse(TEXT("Ending protection is immediate and idempotent"), Health->IsSpawnProtected());
    Health->ChangeHealthByAmount(-20.f, nullptr);
    TestEqual(TEXT("Damage applies immediately after firing cancels protection"), Health->GetHealth(), 80.f);
    for (float Duration : {0.f, -1.f, std::numeric_limits<float>::infinity()})
    {
        Health->StartSpawnProtection(Duration);
        TestFalse(TEXT("Disabled/invalid durations cannot grant immunity"), Health->IsSpawnProtected());
    }
    Health->StartSpawnProtection(3.f);
    Context.World->TimeSeconds += 30.;
    TestFalse(TEXT("A hitch cannot prolong protection past its deadline"), Health->IsSpawnProtected());
    TestFalse(TEXT("Protection adds no component tick"), Health->PrimaryComponentTick.bCanEverTick);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSpawnProtectionPresentationTest, "FPSTemplate.SpawnProtection.PresentationEvents",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSpawnProtectionPresentationTest::RunTest(const FString& Parameters)
{
    SpawnProtectionTests::FWorldFixture Context;
    auto* Health = Context.Health;
    TArray<bool> Changes;
    Health->OnSpawnProtectionChanged.AddLambda([&Changes](bool bProtected) { Changes.Add(bProtected); });
    Health->StartSpawnProtection(3.f);
    Health->StartSpawnProtection(4.f);
    TestTrue(TEXT("Grant notifies immediately; extension does not recreate the effect"), Changes.Num() == 1 && Changes[0]);
    Health->EndSpawnProtection();
    Health->EndSpawnProtection();
    TestTrue(TEXT("Cancellation removes the effect exactly once"), Changes.Num() == 2 && !Changes[1]);

    // Exercise incoming replication before death, and the opposite packet/property ordering.
    Health->GetOwner()->SetRole(ROLE_SimulatedProxy);
    auto* Deadline = FindFProperty<FDoubleProperty>(Health->GetClass(), TEXT("SpawnProtectionEndTime"));
    UFunction* Notify = Health->FindFunction(TEXT("OnRep_SpawnProtectionEndTime"));
    if (!TestNotNull(TEXT("Replicated deadline"), Deadline) || !TestNotNull(TEXT("Protection RepNotify"), Notify)) return false;
    Deadline->SetPropertyValue_InContainer(Health, Context.World->GetTimeSeconds() + 3.);
    Health->ProcessEvent(Notify, nullptr);
    TestTrue(TEXT("Remote grant starts presentation"), Changes.Num() == 3 && Changes[2]);
    Health->StartSpawnProtection(60.f);
    Health->EndSpawnProtection();
    TestEqual(TEXT("Unauthorized local changes cannot alter remote presentation"), Changes.Num(), 3);
    Health->StartDeath(nullptr);
    TestTrue(TEXT("Replicated death clears presentation before deadline cancellation arrives"), Changes.Num() == 4 && !Changes[3]);
    Health->ProcessEvent(Notify, nullptr);
    TestEqual(TEXT("A late deadline cannot re-enable a dead pawn's glow"), Changes.Num(), 4);
    Deadline->SetPropertyValue_InContainer(Health, 0.);
    Health->ProcessEvent(Notify, nullptr);
    TestEqual(TEXT("Replicated cancellation remains idempotent"), Changes.Num(), 4);
    Health->OnSpawnProtectionChanged.Clear();
    return true;
}
#endif

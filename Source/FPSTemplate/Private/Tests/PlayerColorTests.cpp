#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Character/PlayerColorComponent.h"
#include "Character/ShooterCharacter.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Game/ShooterGameModeBase.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Player/DSPlayerController.h"
#include "Player/MatchPlayerState.h"
#include <limits>

namespace
{
    struct FColorTestWorld
    {
        UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
        FColorTestWorld() { GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World); }
        ~FColorTestWorld() { World->DestroyWorld(false); GEngine->DestroyWorldContext(World); }
    };
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlayerColorAllocationTest, "FPSTemplate.PlayerColors.Allocation",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPlayerColorAllocationTest::RunTest(const FString& Parameters)
{
    FColorTestWorld Context;
    auto* Mode = Context.World->SpawnActor<AShooterGameModeBase>();
    TArray<ADSPlayerController*> Players;
    for (uint8 I = 0; I < 6; ++I)
    {
        auto* PC = Context.World->SpawnActor<ADSPlayerController>();
        PC->SetPlayerState(Context.World->SpawnActor<AMatchPlayerState>());
        Mode->EnsurePlayerColorAssigned(PC);
        Mode->EnsurePlayerColorAssigned(PC);
        TestEqual(TEXT("One distinct reservation per participant despite repeated initialization"), PC->GetPlayerState<AMatchPlayerState>()->GetPlayerColorSlot(), I);
        Players.Add(PC);
    }
    auto* Extra = Context.World->SpawnActor<ADSPlayerController>();
    Extra->SetPlayerState(Context.World->SpawnActor<AMatchPlayerState>());
    AddExpectedError(TEXT("no free slot in this six-player match"), EAutomationExpectedErrorFlags::Contains, 1);
    Mode->EnsurePlayerColorAssigned(Extra);
    Mode->EnsurePlayerColorAssigned(Extra);
    TestEqual(TEXT("Overflow does not duplicate a color"), Extra->GetPlayerState<AMatchPlayerState>()->GetPlayerColorSlot(), PlayerColors::Unassigned);
    Players[0]->GetPlayerState<AMatchPlayerState>()->Destroy();
    for (uint8 I = 1; I < 6; ++I)
    {
        Mode->EnsurePlayerColorAssigned(Players[I]);
        TestEqual(TEXT("Departure does not recolor survivors"), Players[I]->GetPlayerState<AMatchPlayerState>()->GetPlayerColorSlot(), I);
    }
    auto* NextMatch = Context.World->SpawnActor<AShooterGameModeBase>();
    Extra->GetPlayerState<AMatchPlayerState>()->SetIsOnlyASpectator(true);
    NextMatch->EnsurePlayerColorAssigned(Extra);
    TestEqual(TEXT("Spectator gets no color"), Extra->GetPlayerState<AMatchPlayerState>()->GetPlayerColorSlot(), PlayerColors::Unassigned);
    Extra->GetPlayerState<AMatchPlayerState>()->SetIsOnlyASpectator(false);
    NextMatch->EnsurePlayerColorAssigned(Extra);
    TestEqual(TEXT("Fresh match has a fresh reservation table"), Extra->GetPlayerState<AMatchPlayerState>()->GetPlayerColorSlot(), uint8(0));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlayerColorStateTest, "FPSTemplate.PlayerColors.StateAndPresentation",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPlayerColorStateTest::RunTest(const FString& Parameters)
{
    FColorTestWorld Context;
    auto* State = Context.World->SpawnActor<AMatchPlayerState>();
    int32 Notifications = 0;
    State->OnPlayerColorChanged.AddLambda([&](AMatchPlayerState*) { ++Notifications; });
    State->AssignPlayerColorSlot(255);
    State->AssignPlayerColorSlot(1);
    State->AssignPlayerColorSlot(1);
    TestEqual(TEXT("Only the valid changed value notifies the listen host"), Notifications, 1);
    State->SetRole(ROLE_SimulatedProxy);
    State->AssignPlayerColorSlot(2);
    TestEqual(TEXT("Client cannot assign"), State->GetPlayerColorSlot(), uint8(1));
    State->SetRole(ROLE_Authority);

    UClass* Class = LoadClass<AShooterCharacter>(nullptr, TEXT("/Game/Blueprints/Character/BP_ShooterCharacter.BP_ShooterCharacter_C"));
    if (!TestNotNull(TEXT("Installed character"), Class)) return false;
    auto* Pawn = Context.World->SpawnActor<AShooterCharacter>(Class);
    auto* Component = Pawn->FindComponentByClass<UPlayerColorComponent>();
    auto* Body = Pawn->GetMesh();
    auto* Arms = Pawn->GetSpecifcPawnMesh_Implementation(true);
    Pawn->SetPlayerState(State); // State precedes presentation readiness.
    TestEqual(TEXT("No early material work"), Component->GetManagedMaterialCount(), 0);
    // Protection can replicate before the player colour slot. Its overrides must survive late setup.
    const FLinearColor ProtectionTint(0.35f, 0.75f, 1.f);
    for (auto* Mesh : {Body, Arms})
    {
        Mesh->SetScalarParameterValueOnMaterials(TEXT("SpawnProtectionGlowStrength"), 2.f);
        Mesh->SetVectorParameterValueOnMaterials(TEXT("SpawnProtectionGlowColor"), FVector(ProtectionTint.R, ProtectionTint.G, ProtectionTint.B));
    }
    Component->InitializePresentation(Body, Arms);
    TestEqual(TEXT("Known state applied at initialization"), Component->GetAppliedSlot(), uint8(1));
    if (!TestEqual(TEXT("Four private body/arm material instances"), Component->GetManagedMaterialCount(), 4)) return false;
    const TArray<UMaterialInterface*> OriginalBody = Body->GetMaterials();
    const TArray<UMaterialInterface*> OriginalArms = Arms->GetMaterials();
    TestTrue(TEXT("Arms/body have separate material instances"), OriginalBody[0] != OriginalArms[0] && OriginalBody[1] != OriginalArms[1]);
    Component->BindPlayerState(State);
    State->OnRep_PlayerColorSlot();
    TestTrue(TEXT("Repeated state callbacks reuse existing instances"), Body->GetMaterials() == OriginalBody && Arms->GetMaterials() == OriginalArms);

    FLinearColor OriginalDeathColor;
    Body->GetMaterial(0)->GetVectorParameterValue(FMaterialParameterInfo(TEXT("TeamColor")), OriginalDeathColor);
    Body->SetScalarParameterValueOnMaterials(TEXT("KillAge"), 0.37f);
    Arms->SetScalarParameterValueOnMaterials(TEXT("KillAge"), 0.37f);
    for (uint8 Slot = 0; Slot < 6; ++Slot)
    {
        State->AssignPlayerColorSlot(Slot);
        FLinearColor Expected;
        Component->Palette.TryGet(Slot, Expected);
        for (auto* Mesh : {Body, Arms})
        {
            for (int32 I = 0; I < 2; ++I)
            {
                FLinearColor Surface, Death;
                float Age = 0.f;
                Mesh->GetMaterial(I)->GetVectorParameterValue(FMaterialParameterInfo(TEXT("PlayerSurfaceColor")), Surface);
                Mesh->GetMaterial(I)->GetVectorParameterValue(FMaterialParameterInfo(TEXT("TeamColor")), Death);
                Mesh->GetMaterial(I)->GetScalarParameterValue(FMaterialParameterInfo(TEXT("KillAge")), Age);
                TestTrue(TEXT("Both views use the assigned palette value"), Surface.Equals(Expected));
                TestTrue(TEXT("Death color remains the original orange for every player color"), Death.Equals(OriginalDeathColor));
                TestTrue(TEXT("Color updates never reset death timeline parameters"), FMath::IsNearlyEqual(Age, 0.37f));
                float Glow = 0.f;
                FLinearColor Tint;
                TestTrue(TEXT("Early protection strength survives colour material setup and recolouring"),
                    Mesh->GetMaterial(I)->GetScalarParameterValue(FMaterialParameterInfo(TEXT("SpawnProtectionGlowStrength")), Glow) && FMath::IsNearlyEqual(Glow, 2.f));
                TestTrue(TEXT("Protection keeps its independent tint"),
                    Mesh->GetMaterial(I)->GetVectorParameterValue(FMaterialParameterInfo(TEXT("SpawnProtectionGlowColor")), Tint) && Tint.Equals(ProtectionTint));
            }
        }
    }
    Pawn->SetPlayerState(nullptr);
    State->AssignPlayerColorSlot(0);
    TestEqual(TEXT("Unpossessed body keeps its last surface color"), Component->GetAppliedSlot(), uint8(5));
    auto* Replacement = Context.World->SpawnActor<AShooterCharacter>(Class);
    auto* ReplacementComponent = Replacement->FindComponentByClass<UPlayerColorComponent>();
    ReplacementComponent->InitializePresentation(Replacement->GetMesh(), Replacement->GetSpecifcPawnMesh_Implementation(true));
    TestEqual(TEXT("No state retains baseline materials"), ReplacementComponent->GetManagedMaterialCount(), 0);
    Replacement->SetPlayerState(State);
    TestEqual(TEXT("Late state applies to new pawn"), ReplacementComponent->GetAppliedSlot(), uint8(0));
    TestTrue(TEXT("Respawn does not reuse previous pawn's MID"), Replacement->GetMesh()->GetMaterial(0) != Body->GetMaterial(0));
    const int32 BeforeDestroy = Notifications;
    Replacement->Destroy();
    State->AssignPlayerColorSlot(2);
    TestEqual(TEXT("Destroyed pawn leaves state notifications safe"), Notifications, BeforeDestroy + 1);

    auto* DisabledPawn = Context.World->SpawnActor<AShooterCharacter>(Class);
    auto* Disabled = DisabledPawn->FindComponentByClass<UPlayerColorComponent>();
    Disabled->bEnablePlayerColors = false;
    DisabledPawn->SetPlayerState(State);
    Disabled->InitializePresentation(DisabledPawn->GetMesh(), DisabledPawn->GetSpecifcPawnMesh_Implementation(true));
    TestEqual(TEXT("Disabled component creates no material instances"), Disabled->GetManagedMaterialCount(), 0);
    State->OnPlayerColorChanged.Clear();
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlayerColorPaletteTest, "FPSTemplate.PlayerColors.PaletteValidation",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPlayerColorPaletteTest::RunTest(const FString& Parameters)
{
    FPlayerColorPalette Palette;
    TestTrue(TEXT("Six distinct defaults"), Palette.IsValid());
    FLinearColor Color;
    TestFalse(TEXT("Unassigned is not an array index"), Palette.TryGet(255, Color));
    Palette.Green = Palette.Blue;
    TestFalse(TEXT("Duplicate colors rejected"), Palette.IsValid());
    Palette = FPlayerColorPalette();
    Palette.Red.R = std::numeric_limits<float>::quiet_NaN();
    TestFalse(TEXT("NaN rejected"), Palette.IsValid());
    Palette.Red.R = std::numeric_limits<float>::infinity();
    TestFalse(TEXT("Infinity rejected"), Palette.IsValid());
    return true;
}
#endif

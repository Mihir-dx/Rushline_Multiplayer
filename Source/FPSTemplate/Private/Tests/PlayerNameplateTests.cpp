#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Blueprint/WidgetTree.h"
#include "Camera/PlayerCameraManager.h"
#include "Character/ShooterCharacter.h"
#include "Character/ShooterHealthComponent.h"
#include "Components/BoxComponent.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Engine/Engine.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "Game/MatchGameState.h"
#include "GameFramework/PlayerController.h"
#include "Math/PerspectiveMatrix.h"
#include "Player/MatchPlayerState.h"
#include "UI/Nameplates/PlayerNameplateComponent.h"
#include "UI/Nameplates/PlayerNameplateWidget.h"

namespace PlayerNameplateTests
{
    struct FWorldFixture
    {
        UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
        FWorldFixture() { GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World); }
        ~FWorldFixture() { World->DestroyWorld(false); GEngine->DestroyWorldContext(World); }

        AShooterCharacter* Character(const FVector& Location = FVector::ZeroVector)
        {
            FActorSpawnParameters Params;
            Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
            return World->SpawnActor<AShooterCharacter>(Location, FRotator::ZeroRotator, Params);
        }
    };
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlayerNameplateWidgetTest, "FPSTemplate.Nameplates.WidgetReadability",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPlayerNameplateWidgetTest::RunTest(const FString& Parameters)
{
    PlayerNameplateTests::FWorldFixture Context;
    UPlayerNameplateWidget* Widget = NewObject<UPlayerNameplateWidget>(Context.World);
    Widget->Initialize();
    Widget->SetPlayerName(TEXT("Ghost_07"));
    Widget->TakeWidget();
    if (!TestNotNull(TEXT("Native widget supplies its own name text"), Widget->TextBlock_PlayerName.Get())) return false;
    TestEqual(TEXT("Name set before Slate construction survives"), Widget->TextBlock_PlayerName->GetText().ToString(), FString(TEXT("Ghost_07")));
    TestFalse(TEXT("Label does not take keyboard focus"), Widget->IsFocusable());
    TestTrue(TEXT("Entire label ignores pointer input"), Widget->GetVisibility() == ESlateVisibility::HitTestInvisible);
    TestEqual(TEXT("Fine outline remains one pixel"), Widget->TextBlock_PlayerName->GetFont().OutlineSettings.OutlineSize, 1);
    TestTrue(TEXT("Long names use ellipsis"), Widget->TextBlock_PlayerName->GetTextOverflowPolicy() == ETextOverflowPolicy::Ellipsis);

    Widget->SetPlayerName(TEXT("  Alpha\nBravo\t07\r  "));
    TestEqual(TEXT("Account text cannot create multiple lines"), Widget->TextBlock_PlayerName->GetText().ToString(), FString(TEXT("Alpha Bravo 07")));
    Widget->SetPlayerName(TEXT("MiXeD_Élite_07"));
    TestEqual(TEXT("Case and Unicode identity are preserved"), Widget->TextBlock_PlayerName->GetText().ToString(), FString(TEXT("MiXeD_Élite_07")));
    Widget->SetPlayerName(TEXT("AnExtremelyLongUsernameThatMustStayInsideTheSmallNameplateWithoutWrapping"));
    Widget->ForceLayoutPrepass();
    TestTrue(TEXT("Long name stays within 220 logical pixels"), Widget->GetDesiredSize().X <= 220.1f);
    TestTrue(TEXT("Long name keeps the one-line height"), Widget->GetDesiredSize().Y <= 26.1f);
    Widget->SetPlayerName(TEXT(""));
    TestTrue(TEXT("Missing identity does not display the Designer sample"), Widget->TextBlock_PlayerName->GetText().IsEmpty());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlayerNameplateIdentityTest, "FPSTemplate.Nameplates.ReplicatedIdentityAndRespawn",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPlayerNameplateIdentityTest::RunTest(const FString& Parameters)
{
    PlayerNameplateTests::FWorldFixture Context;
    AShooterCharacter* Character = Context.Character();
    UPlayerNameplateComponent* Component = Character->FindComponentByClass<UPlayerNameplateComponent>();
    if (!TestNotNull(TEXT("Every shooter inherits the nameplate component"), Component)) return false;
    Component->Character = Character;
    Component->RefreshPlayerState();
    TestTrue(TEXT("Pawn can arrive before its PlayerState"), Component->CachedPlayerName.IsEmpty());
    TestFalse(TEXT("Nameplate component adds no network replication"), Component->GetIsReplicated());

    AMatchPlayerState* FirstState = Context.World->SpawnActor<AMatchPlayerState>();
    FirstState->SetPlayerName(TEXT("FirstPlayer"));
    Character->SetPlayerState(FirstState);
    Component->RefreshPlayerState();
    TestEqual(TEXT("Late PlayerState supplies its actual username"), Component->CachedPlayerName, FString(TEXT("FirstPlayer")));

    UPlayerNameplateWidget* Widget = NewObject<UPlayerNameplateWidget>(Context.World);
    Widget->Initialize();
    Widget->TakeWidget();
    Component->SetWidget(Widget);
    Component->RefreshPlayerState();
    UTextBlock* NameText = Cast<UTextBlock>(Widget->GetWidgetFromName(TEXT("TextBlock_PlayerName")));
    if (!TestNotNull(TEXT("Name text exists"), NameText)) return false;
    TestEqual(TEXT("Widget created after identity still gets the name"), NameText->GetText().ToString(), FString(TEXT("FirstPlayer")));
    FirstState->SetPlayerName(TEXT("UpdatedPlayer"));
    TestEqual(TEXT("Listen/standalone SetPlayerName refreshes the label"), NameText->GetText().ToString(), FString(TEXT("UpdatedPlayer")));
    Component->CachedPlayerName.Reset();
    FirstState->OnRep_PlayerName();
    TestEqual(TEXT("Client RepNotify refreshes the cached identity"), Component->CachedPlayerName, FString(TEXT("UpdatedPlayer")));

    AMatchPlayerState* SecondState = Context.World->SpawnActor<AMatchPlayerState>();
    SecondState->SetPlayerName(TEXT("SecondPlayer"));
    Character->SetPlayerState(SecondState);
    Component->RefreshPlayerState();
    FirstState->SetPlayerName(TEXT("OldStateMustNotOverwrite"));
    TestEqual(TEXT("Replaced PlayerState is unbound"), NameText->GetText().ToString(), FString(TEXT("SecondPlayer")));

    AShooterCharacter* Respawned = Context.Character(FVector(300.f, 0.f, 0.f));
    Respawned->SetPlayerState(SecondState);
    UPlayerNameplateComponent* RespawnedComponent = Respawned->FindComponentByClass<UPlayerNameplateComponent>();
    RespawnedComponent->Character = Respawned;
    RespawnedComponent->RefreshPlayerState();
    TestEqual(TEXT("Replacement pawn picks up the persistent match identity"), RespawnedComponent->CachedPlayerName, FString(TEXT("SecondPlayer")));

    Component->UnbindPlayerState();
    SecondState->SetPlayerName(TEXT("AfterCleanup"));
    TestEqual(TEXT("Cleanup removes the old pawn's callback"), Component->CachedPlayerName, FString(TEXT("SecondPlayer")));
    TestEqual(TEXT("New pawn keeps receiving name updates"), RespawnedComponent->CachedPlayerName, FString(TEXT("AfterCleanup")));
    RespawnedComponent->UnbindPlayerState();
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlayerNameplateVisibilityTest, "FPSTemplate.Nameplates.RangeCoverAndLifecycle",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPlayerNameplateVisibilityTest::RunTest(const FString& Parameters)
{
    PlayerNameplateTests::FWorldFixture Context;
    APlayerController* Viewer = Context.World->SpawnActor<APlayerController>();
    ULocalPlayer* LocalPlayer = NewObject<ULocalPlayer>(GEngine);
    Viewer->Player = LocalPlayer;
    LocalPlayer->PlayerController = Viewer;
    Viewer->PlayerCameraManager = Context.World->SpawnActor<APlayerCameraManager>();
    Viewer->PlayerCameraManager->InitializeFor(Viewer);
    AShooterCharacter* LocalPawn = Context.Character();
    Viewer->SetPawn(LocalPawn);
    Viewer->SetViewTarget(LocalPawn);
    AShooterCharacter* Target = Context.Character(FVector(1000.f, 0.f, 100.f));
    AMatchPlayerState* State = Context.World->SpawnActor<AMatchPlayerState>();
    State->SetPlayerName(TEXT("OtherPlayer"));
    Target->SetPlayerState(State);
    UPlayerNameplateComponent* Component = Target->FindComponentByClass<UPlayerNameplateComponent>();
    Component->Character = Target;
    Component->RefreshPlayerState();
    TestTrue(TEXT("Remote identity works without the remote player's controller"), Component->IsEligibleForViewer(Viewer));
    Viewer->SetPawn(Target);
    TestFalse(TEXT("Own pawn's name is suppressed"), Component->IsEligibleForViewer(Viewer));
    Viewer->SetPawn(LocalPawn);
    Viewer->SetViewTarget(Target);
    TestFalse(TEXT("The viewed pawn is suppressed in a spectating camera"), Component->IsEligibleForViewer(Viewer));
    Viewer->SetViewTarget(LocalPawn);
    State->SetIsInactive(true);
    TestFalse(TEXT("Departed player is suppressed"), Component->IsEligibleForViewer(Viewer));
    State->SetIsInactive(false);
    State->SetPlayerName(TEXT("   "));
    TestFalse(TEXT("Unknown/blank identity is suppressed"), Component->IsEligibleForViewer(Viewer));
    State->SetPlayerName(TEXT("OtherPlayer"));

    const FVector Camera(0.f, 0.f, 100.f);
    TestEqual(TEXT("Nearby player has full opacity"), Component->GetDistanceOpacity(Camera), 1.f);
    Target->SetActorLocation(FVector(1600.f, 0.f, 100.f));
    TestEqual(TEXT("Sixteen metres remains full opacity"), Component->GetDistanceOpacity(Camera), 1.f);
    Target->SetActorLocation(FVector(1800.f, 0.f, 100.f));
    TestTrue(TEXT("Eighteen metres is halfway through the fade"), FMath::IsNearlyEqual(Component->GetDistanceOpacity(Camera), .5f));
    Target->SetActorLocation(FVector(2000.f, 0.f, 100.f));
    TestEqual(TEXT("Twenty metres hides the name"), Component->GetDistanceOpacity(Camera), 0.f);
    Target->SetActorLocation(FVector(2100.f, 0.f, 100.f));
    TestEqual(TEXT("Beyond the radius remains hidden"), Component->GetDistanceOpacity(Camera), 0.f);
    Target->SetActorLocation(FVector(1000.f, 0.f, 100.f));
    Component->MaximumDisplayDistance = 0.f;
    TestEqual(TEXT("Zero range disables display without a divide by zero"), Component->GetDistanceOpacity(Camera), 0.f);
    Component->MaximumDisplayDistance = 2000.f;
    Component->bEnableNameplates = false;
    TestFalse(TEXT("Designer can disable the feature"), Component->IsEligibleForViewer(Viewer));
    Component->bEnableNameplates = true;

    const FVector Head = Component->GetHeadLocation();
    TestTrue(TEXT("Clear camera-to-body sightline permits the name"), Component->HasLineOfSight(Viewer, Camera, Head));
    AActor* Wall = Context.World->SpawnActor<AActor>();
    UBoxComponent* Box = NewObject<UBoxComponent>(Wall);
    Wall->SetRootComponent(Box);
    Wall->AddInstanceComponent(Box);
    Box->SetBoxExtent(FVector(20.f, 200.f, 300.f));
    Box->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
    Box->SetCollisionResponseToAllChannels(ECR_Block);
    Box->RegisterComponent();
    Wall->SetActorLocation(FVector(500.f, 0.f, 100.f));
    TestFalse(TEXT("Solid cover hides both head and upper body"), Component->HasLineOfSight(Viewer, Camera, Head));
    Box->SetBoxExtent(FVector(20.f, 200.f, 43.f));
    TestFalse(TEXT("Visible floating space above a wall cannot reveal the hidden player"), Component->HasLineOfSight(Viewer, Camera, Head));
    FCollisionQueryParams Params(SCENE_QUERY_STAT(NameplateCoverTest), true, Target);
    Params.AddIgnoredActor(LocalPawn);
    TestFalse(TEXT("Regression fixture really leaves the label anchor unobstructed"), Context.World->LineTraceTestByChannel(Camera, Head + FVector(0.f, 0.f, Component->HeadOffset), ECC_Visibility, Params));
    Box->SetBoxExtent(FVector(20.f, 200.f, 15.f));
    TestTrue(TEXT("Exposed head above low cover permits identification"), Component->HasLineOfSight(Viewer, Camera, Head));
    Wall->SetActorLocation(FVector(500.f, 600.f, 100.f));
    TestTrue(TEXT("Name can reappear after leaving cover"), Component->HasLineOfSight(Viewer, Camera, Head));

    UShooterHealthComponent::FindHealthComponent(Target)->StartDeath(nullptr);
    TestFalse(TEXT("Death hides the name before the corpse is removed"), Component->IsEligibleForViewer(Viewer));
    AShooterCharacter* Respawned = Context.Character(FVector(1000.f, 0.f, 100.f));
    Respawned->SetPlayerState(State);
    UPlayerNameplateComponent* RespawnedComponent = Respawned->FindComponentByClass<UPlayerNameplateComponent>();
    RespawnedComponent->Character = Respawned;
    RespawnedComponent->RefreshPlayerState();
    TestTrue(TEXT("Living respawn can show its name again"), RespawnedComponent->IsEligibleForViewer(Viewer));
    AMatchGameState* Match = Context.World->SpawnActor<AMatchGameState>();
    Context.World->SetGameState(Match);
    FPostMatchResults Results;
    Results.bFinalized = true;
    Match->PublishPostMatchResults(Results);
    TestFalse(TEXT("Final scorecard suppresses nameplates"), RespawnedComponent->IsEligibleForViewer(Viewer));
    Component->UnbindPlayerState();
    RespawnedComponent->UnbindPlayerState();
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlayerNameplateProjectionTest, "FPSTemplate.Nameplates.ScreenEdgesAndAiming",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPlayerNameplateProjectionTest::RunTest(const FString& Parameters)
{
    const FIntRect Rect(0, 0, 1920, 1080);
    const FMatrix Wide = FReversedZPerspectiveMatrix(PI / 4.0, 1.0, 1.0, 10.0);
    TestTrue(TEXT("In-front, on-screen anchor is visible"), UPlayerNameplateComponent::IsAnchorOnScreen(FVector(0, 0, 100), Wide, Rect));
    TestFalse(TEXT("Behind-camera anchor is hidden"), UPlayerNameplateComponent::IsAnchorOnScreen(FVector(0, 0, -100), Wide, Rect));
    TestFalse(TEXT("Off-screen horizontal anchor is hidden"), UPlayerNameplateComponent::IsAnchorOnScreen(FVector(1000, 0, 100), Wide, Rect));
    TestFalse(TEXT("Off-screen vertical anchor is hidden"), UPlayerNameplateComponent::IsAnchorOnScreen(FVector(0, 1000, 100), Wide, Rect));
    TestTrue(TEXT("Side player fits the normal view"), UPlayerNameplateComponent::IsAnchorOnScreen(FVector(75, 0, 100), Wide, Rect));
    const FMatrix Aiming = FReversedZPerspectiveMatrix(FMath::DegreesToRadians(32.5), 1.0, 1.0, 10.0);
    TestFalse(TEXT("Aiming uses the narrower camera projection"), UPlayerNameplateComponent::IsAnchorOnScreen(FVector(75, 0, 100), Aiming, Rect));
    TestTrue(TEXT("Constrained/letterboxed viewport is supported"), UPlayerNameplateComponent::IsAnchorOnScreen(FVector(0, 0, 100), Wide, FIntRect(200, 100, 1720, 980)));
    return true;
}

#endif

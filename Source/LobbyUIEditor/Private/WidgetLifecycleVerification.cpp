#include "Misc/AutomationTest.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "Components/Button.h"
#include "Components/EditableTextBox.h"
#include "Components/Image.h"
#include "Components/TextBlock.h"
#include "Components/WidgetSwitcher.h"
#include "Character/ShooterCharacter.h"
#include "Combat/CombatComponent.h"
#include "Player/MatchPlayerState.h"
#include "Player/ShooterPlayerController.h"
#include "UI/Elims/ScoreWidget.h"
#include "UI/ShooterAmmoCounter.h"
#include "UI/ShooterReticle.h"
#include "UI/Portal/Dropdown/Dropdown.h"
#include "UI/Portal/SignIn/ConfirmSignUpPage.h"
#include "UI/Portal/SignIn/SignInOverlay.h"
#include "UI/Portal/SignIn/SignInPage.h"
#include "UI/Portal/SignIn/SignUpPage.h"
#include "UI/Portal/PortalManager.h"
#include "UObject/StrongObjectPtr.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWidgetLifecycleVerification, "DedicatedServers.UI.WidgetLifecycle",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FWidgetLifecycleVerification::RunTest(const FString& Parameters)
{
    struct FFixture
    {
        UGameInstance* Instance = NewObject<UGameInstance>(GEngine);
        UWorld* World = nullptr;
        FFixture()
        {
            Instance->InitializeStandalone();
            World = Instance->GetWorld();
            auto* Viewport = NewObject<UGameViewportClient>(GEngine);
            Instance->GetWorldContext()->GameViewport = Viewport;
            Viewport->Init(*Instance->GetWorldContext(), Instance, false);
        }
        ~FFixture()
        {
            Instance->Shutdown();
            World->DestroyWorld(false);
            GEngine->DestroyWorldContext(World);
        }
    } Fixture;
    FString Error;
    auto* Player = Fixture.Instance->CreateLocalPlayer(0, Error, false);
    auto* Controller = Fixture.World->SpawnActor<AShooterPlayerController>();
    if (!TestNotNull(TEXT("Local player"), Player) || !TestNotNull(TEXT("Local controller"), Controller)) return false;
    Controller->Player = Player;
    Player->PlayerController = Controller;
    Fixture.World->AddController(Controller);
    auto* State = Fixture.World->SpawnActor<AMatchPlayerState>();
    Controller->SetPlayerState(State);
    auto* Pawn = Fixture.World->SpawnActor<AShooterCharacter>();
    if (!TestNotNull(TEXT("Pawn fixture"), Pawn)) return false;
    Controller->SetPawn(Pawn);
    auto* Combat = UCombatComponent::FindCombatComponent(Pawn);
    if (!TestNotNull(TEXT("Combat event source"), Combat)) return false;

    auto* DropdownClass = LoadClass<UDropdown>(nullptr, TEXT("/Game/DedicatedServers/Portal/Design/WBP_MenuAccount.WBP_MenuAccount_C"));
    auto* ConfirmClass = LoadClass<UConfirmSignUpPage>(nullptr, TEXT("/Game/DedicatedServers/Portal/SignInPage/WBP_ConfirmSignUpPage.WBP_ConfirmSignUpPage_C"));
    auto* SignInClass = LoadClass<USignInOverlay>(nullptr, TEXT("/Game/DedicatedServers/Portal/SignInPage/WBP_SignInOverlay.WBP_SignInOverlay_C"));
    auto* AmmoClass = LoadClass<UShooterAmmoCounter>(nullptr, TEXT("/Game/Blueprints/UI/W_ShooterAmmoCounter.W_ShooterAmmoCounter_C"));
    auto* ReticleClass = LoadClass<UShooterReticle>(nullptr, TEXT("/Game/Blueprints/UI/W_ShooterReticle.W_ShooterReticle_C"));
    auto* ScoreClass = LoadClass<UScoreWidget>(nullptr, TEXT("/Game/Blueprints/UI/Elims/W_Score.W_Score_C"));
    if (!DropdownClass || !ConfirmClass || !SignInClass || !AmmoClass || !ReticleClass || !ScoreClass)
    {
        AddError(TEXT("An installed widget class could not be loaded"));
        return false;
    }
    TStrongObjectPtr<UDropdown> Dropdown(CreateWidget<UDropdown>(Controller, DropdownClass));
    TStrongObjectPtr<UConfirmSignUpPage> Confirm(CreateWidget<UConfirmSignUpPage>(Controller, ConfirmClass));
    TStrongObjectPtr<USignInOverlay> SignIn(CreateWidget<USignInOverlay>(Controller, SignInClass));
    TStrongObjectPtr<UShooterAmmoCounter> Ammo(CreateWidget<UShooterAmmoCounter>(Controller, AmmoClass));
    TStrongObjectPtr<UShooterReticle> Reticle(CreateWidget<UShooterReticle>(Controller, ReticleClass));
    TStrongObjectPtr<UScoreWidget> Score(CreateWidget<UScoreWidget>(Controller, ScoreClass));
    auto DropdownSlate = Dropdown->TakeWidget();
    auto ConfirmSlate = Confirm->TakeWidget();
    auto SignInSlate = SignIn->TakeWidget();
    auto AmmoSlate = Ammo->TakeWidget();
    auto ReticleSlate = Reticle->TakeWidget();
    auto ScoreSlate = Score->TakeWidget();
    Reticle->CurrentReticleParams.ScaleFactor_RoundFired = .5f;

    Dropdown->Button_Expander->OnClicked.Broadcast();
    TestTrue(TEXT("One click expands dropdown"), Dropdown->WidgetSwitcher->GetActiveWidget() == Dropdown->ExpandedWidget);
    Dropdown->NativeDestruct();
    TestFalse(TEXT("Removed dropdown disconnects clicks"), Dropdown->Button_Expander->OnClicked.IsBound());
    TestFalse(TEXT("Removed dropdown disconnects hover"), Dropdown->Button_Expander->OnHovered.IsBound());
    Confirm->NativeDestruct();
    TestFalse(TEXT("Removed confirmation page disconnects text changes"), Confirm->TextBox_ConfirmationCode->OnTextChanged.IsBound());

    auto* Portal = SignIn->PortalManager.Get();
    SignIn->NativeDestruct();
    TestFalse(TEXT("Removed sign-in page disconnects submit"), SignIn->SignInPage->Button_SignIn->OnClicked.IsBound());
    const FText DetachedText = FText::FromString(TEXT("Detached"));
    SignIn->SignInPage->TextBlock_StatusMessage->SetText(DetachedText);
    Portal->SignInStatusMessageDelegate.Broadcast(TEXT("Late response"), true);
    TestEqual(TEXT("Removed sign-in page ignores manager status"), SignIn->SignInPage->TextBlock_StatusMessage->GetText().ToString(), DetachedText.ToString());

    Ammo->NativeDestruct();
    Reticle->NativeDestruct();
    Score->NativeDestruct();
    TestFalse(TEXT("Removed ammo widget disconnects possession"), Controller->OnPossessedPawnChanged.IsAlreadyBound(Ammo.Get(), &UShooterAmmoCounter::OnPossessedPawnChanged));
    TestFalse(TEXT("Removed reticle disconnects possession"), Controller->OnPossessedPawnChanged.IsAlreadyBound(Reticle.Get(), &UShooterReticle::OnPossessedPawnChanged));
    TestFalse(TEXT("Removed ammo widget disconnects weapon readiness"), Pawn->OnWeaponFirstReplicated.IsAlreadyBound(Ammo.Get(), &UShooterAmmoCounter::OnWeaponFirstReplicated));
    TestFalse(TEXT("Removed reticle disconnects weapon readiness"), Pawn->OnWeaponFirstReplicated.IsAlreadyBound(Reticle.Get(), &UShooterReticle::OnWeaponFirstReplicated));
    const FString DetachedAmmo = Ammo->Text_Ammo->GetText().ToString();
    const FString DetachedScore = Score->ScoreText->GetText().ToString();
    const float DetachedPulse = Reticle->_BaseCornerScaleFactor_RoundFired;
    Combat->OnRoundFired.Broadcast(5, 30, 40);
    State->OnScoreChanged.Broadcast(17);
    TestEqual(TEXT("Removed ammo ignores combat events"), Ammo->Text_Ammo->GetText().ToString(), DetachedAmmo);
    TestEqual(TEXT("Removed score ignores score events"), Score->ScoreText->GetText().ToString(), DetachedScore);
    TestEqual(TEXT("Removed reticle ignores firing pulse"), Reticle->_BaseCornerScaleFactor_RoundFired, DetachedPulse);

    const FSlateBrush OriginalDropdownBrush = Dropdown->Button_Expander->GetStyle().Normal;
    for (int32 Cycle = 0; Cycle < 4; ++Cycle)
    {
        Dropdown->NativePreConstruct();
        Dropdown->NativeConstruct();
        Confirm->NativeConstruct();
        SignIn->NativeConstruct();
        Ammo->NativeConstruct();
        Reticle->NativeConstruct();
        Score->NativeConstruct();
        TestTrue(TEXT("Sign-in reconstruction retains its configured manager"), SignIn->PortalManager == Portal);
        Dropdown->Button_Expander->OnClicked.Broadcast();
        TestTrue(TEXT("Reconstructed dropdown expands exactly once"), Dropdown->WidgetSwitcher->GetActiveWidget() == Dropdown->ExpandedWidget);
        Dropdown->Button_Expander->OnClicked.Broadcast();
        TestTrue(TEXT("Next dropdown click collapses"), Dropdown->WidgetSwitcher->GetActiveWidget() == Dropdown->CollapsedWidget);
        Confirm->TextBox_ConfirmationCode->SetText(FText::FromString(TEXT("123456")));
        // Programmatic SetText need not emit Slate's user-edit event synchronously.
        Confirm->TextBox_ConfirmationCode->OnTextChanged.Broadcast(Confirm->TextBox_ConfirmationCode->GetText());
        TestTrue(TEXT("Confirmation accepts six digits after reconstruction"), Confirm->Button_Confirm->GetIsEnabled());
        SignIn->SignInPage->Button_SignUp->OnClicked.Broadcast();
        TestTrue(TEXT("Reconstructed sign-in navigation works"), SignIn->WidgetSwitcher->GetActiveWidget() == SignIn->SignUpPage);
        SignIn->SignUpPage->Button_Back->OnClicked.Broadcast();
        TestTrue(TEXT("Reconstructed back navigation works"), SignIn->WidgetSwitcher->GetActiveWidget() == SignIn->SignInPage);
        Portal->SignInStatusMessageDelegate.Broadcast(TEXT("Current status"), true);
        TestEqual(TEXT("Reconstructed page receives current status"), SignIn->SignInPage->TextBlock_StatusMessage->GetText().ToString(), FString(TEXT("Current status")));
        const float BeforePulse = Reticle->_BaseCornerScaleFactor_RoundFired;
        Combat->OnRoundFired.Broadcast(5, 30, 40);
        State->OnScoreChanged.Broadcast(12);
        TestEqual(TEXT("Reconstructed ammo keeps existing total calculation"), Ammo->Text_Ammo->GetText().ToString(), FString(TEXT("45")));
        TestEqual(TEXT("Reconstructed score receives current score"), Score->ScoreText->GetText().ToString(), FString(TEXT("12")));
        TestEqual(TEXT("Each shot applies exactly one reticle pulse"), Reticle->_BaseCornerScaleFactor_RoundFired, BeforePulse + .5f);
        Dropdown->NativeDestruct();
        Confirm->NativeDestruct();
        SignIn->NativeDestruct();
        Ammo->NativeDestruct();
        Reticle->NativeDestruct();
        Score->NativeDestruct();
    }
    TestTrue(TEXT("Lifecycle changes preserve dropdown styling"), Dropdown->Button_Expander->GetStyle().Normal == OriginalDropdownBrush);
    Confirm->NativeConstruct();
    TestTrue(TEXT("Recreated confirmation retains valid input state"), Confirm->Button_Confirm->GetIsEnabled());
    Confirm->TextBox_ConfirmationCode->SetText(FText::FromString(TEXT("abc")));
    Confirm->TextBox_ConfirmationCode->OnTextChanged.Broadcast(Confirm->TextBox_ConfirmationCode->GetText());
    TestFalse(TEXT("Invalid confirmation is still rejected"), Confirm->Button_Confirm->GetIsEnabled());
    Confirm->NativeDestruct();

    Ammo->NativeConstruct();
    Reticle->NativeConstruct();
    Score->NativeConstruct();
    auto* NewPawn = Fixture.World->SpawnActor<AShooterCharacter>(FVector(500, 0, 0), FRotator::ZeroRotator);
    if (!TestNotNull(TEXT("Replacement pawn"), NewPawn)) return false;
    Controller->SetPawn(NewPawn);
    Controller->OnPossessedPawnChanged.Broadcast(Pawn, NewPawn);
    auto* NewCombat = UCombatComponent::FindCombatComponent(NewPawn);
    TestFalse(TEXT("Previous pawn no longer owns ammo readiness listener"), Pawn->OnWeaponFirstReplicated.IsAlreadyBound(Ammo.Get(), &UShooterAmmoCounter::OnWeaponFirstReplicated));
    TestFalse(TEXT("Previous pawn no longer owns reticle readiness listener"), Pawn->OnWeaponFirstReplicated.IsAlreadyBound(Reticle.Get(), &UShooterReticle::OnWeaponFirstReplicated));
    TestTrue(TEXT("Replacement pawn owns ammo readiness listener"), NewPawn->OnWeaponFirstReplicated.IsAlreadyBound(Ammo.Get(), &UShooterAmmoCounter::OnWeaponFirstReplicated));
    TestTrue(TEXT("Replacement pawn owns reticle readiness listener"), NewPawn->OnWeaponFirstReplicated.IsAlreadyBound(Reticle.Get(), &UShooterReticle::OnWeaponFirstReplicated));
    NewCombat->OnRoundFired.Broadcast(9, 30, 60);
    const float NewPawnPulse = Reticle->_BaseCornerScaleFactor_RoundFired;
    Combat->OnRoundFired.Broadcast(1, 30, 1);
    TestEqual(TEXT("Previous pawn cannot overwrite new ammo"), Ammo->Text_Ammo->GetText().ToString(), FString(TEXT("69")));
    TestEqual(TEXT("Previous pawn cannot animate the new reticle"), Reticle->_BaseCornerScaleFactor_RoundFired, NewPawnPulse);
    auto* NewState = Fixture.World->SpawnActor<AMatchPlayerState>();
    Controller->SetPlayerState(NewState);
    Controller->OnPlayerStateReplicated.Broadcast();
    NewState->OnScoreChanged.Broadcast(23);
    State->OnScoreChanged.Broadcast(99);
    TestEqual(TEXT("Previous PlayerState cannot overwrite current score"), Score->ScoreText->GetText().ToString(), FString(TEXT("23")));
    Ammo->NativeDestruct();
    Reticle->NativeDestruct();
    Score->NativeDestruct();
    Controller->SetPlayerState(nullptr);
    Score->NativeConstruct();
    Score->NativeDestruct();
    Controller->SetPlayerState(NewState);
    Controller->OnPlayerStateReplicated.Broadcast();
    TestFalse(TEXT("Removed score cannot subscribe after late PlayerState replication"), NewState->OnScoreChanged.IsAlreadyBound(Score.Get(), &UScoreWidget::OnScoreChanged));
    Score->NativeConstruct();
    NewState->OnScoreChanged.Broadcast(24);
    TestEqual(TEXT("Score can attach again after delayed replication"), Score->ScoreText->GetText().ToString(), FString(TEXT("24")));
    Score->NativeDestruct();
    return true;
}

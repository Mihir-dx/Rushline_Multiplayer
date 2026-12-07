#include "Misc/AutomationTest.h"
#include "Character/ShooterCharacter.h"
#include "Character/ShooterHealthComponent.h"
#include "Combat/CombatComponent.h"
#include "Combat/ShooterDamageDirectionComponent.h"
#include "Editor.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Game/ShooterGameModeBase.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerState.h"
#include "Misc/CommandLine.h"
#include "Player/ShooterPlayerController.h"
#include "Settings/LevelEditorPlaySettings.h"
#include "Tests/AutomationCommon.h"
#include "UI/DamageDirection/ShooterDamageDirectionWidget.h"
#include "UI/ShooterHUD.h"
#include "UObject/UnrealType.h"
#include "Weapon/Weapon.h"

namespace DamageDirectionPIE
{
    struct FViewer
    {
        AShooterPlayerController* PC;
        AShooterCharacter* Pawn;
        UShooterDamageDirectionComponent* Feedback;
        UShooterDamageDirectionWidget* Widget;
    };

    class FFlow : public IAutomationLatentCommand
    {
    public:
        FFlow(FAutomationTestBase* InTest, bool bInListen) : Test(InTest), bListen(bInListen), Started(FPlatformTime::Seconds()) {}
        ~FFlow() override
        {
            if (ObservedComponent.IsValid()) ObservedComponent->OnPresentationUpdated.Remove(ObservationHandle);
        }
        bool Update() override
        {
            if (FPlatformTime::Seconds() - Started > 100.)
            {
                Test->AddError(FString::Printf(TEXT("Damage direction PIE timed out at stage %d."), Stage));
                GEditor->RequestEndPlayMap();
                return true;
            }
            UWorld* Server = nullptr;
            TArray<FViewer> Viewers;
            for (const auto& Context : GEngine->GetWorldContexts())
            {
                auto* World = Context.World();
                if (!World || Context.WorldType != EWorldType::PIE) continue;
                if (World->GetNetMode() == (bListen ? NM_ListenServer : NM_DedicatedServer)) Server = World;
                if (World->GetNetMode() != NM_Client && !(bListen && World->GetNetMode() == NM_ListenServer)) continue;
                auto* LP = World->GetGameInstance()->GetFirstGamePlayer();
                auto* PC = LP ? Cast<AShooterPlayerController>(LP->GetPlayerController(World)) : nullptr;
                auto* Pawn = PC ? Cast<AShooterCharacter>(PC->GetPawn()) : nullptr;
                auto* Feedback = UShooterDamageDirectionComponent::Find(Pawn);
                auto* HUD = PC ? PC->GetHUD<AShooterHUD>() : nullptr;
                auto* Property = HUD ? FindFProperty<FObjectPropertyBase>(HUD->GetClass(), TEXT("DamageDirectionWidget")) : nullptr;
                auto* Widget = Property ? Cast<UShooterDamageDirectionWidget>(Property->GetObjectPropertyValue_InContainer(HUD)) : nullptr;
                if (PC && Pawn && Feedback && Widget && Widget->GetBoundComponent() == Feedback) Viewers.Add({PC,Pawn,Feedback,Widget});
            }
            if (!Server || Viewers.Num() != 2) return false;
            auto* Mode = Server->GetAuthGameMode<AShooterGameModeBase>();
            if (!Mode || Mode->MatchStatus != EMatchStatus::Match) return false;
            int32 VictimIndex = 0;
            if (bListen && Viewers[VictimIndex].PC->GetNetMode() != NM_ListenServer) VictimIndex = 1;
            const FViewer& Victim = Viewers[VictimIndex];
            const FViewer& Attacker = Viewers[1 - VictimIndex];
            auto FindServer = [Server](const FViewer& Viewer) -> AShooterCharacter*
            {
                const int32 Id = Viewer.PC->PlayerState->GetPlayerId();
                for (TActorIterator<AShooterCharacter> It(Server); It; ++It)
                    if (It->GetPlayerState() && It->GetPlayerState()->GetPlayerId() == Id) return *It;
                return nullptr;
            };
            auto* VictimServer = FindServer(Victim);
            auto* AttackerServer = FindServer(Attacker);
            if (!VictimServer || !AttackerServer) return false;
            const double Elapsed = Server->GetTimeSeconds() - StageTime;
            if (Stage == 0)
            {
                FDamageDirectionSettings TestSettings;
                TestSettings.HoldSeconds = 3.f;
                for (const auto& Viewer : Viewers) Viewer.Feedback->EnableLocalPresentation(Viewer.PC, TestSettings, Viewer.Widget);
                ObservedComponent = Victim.Feedback;
                ObservationHandle = Victim.Feedback->OnPresentationUpdated.AddLambda([this]()
                {
                    if (!ObservedComponent.IsValid()) return;
                    bSawActiveMarker |= ObservedComponent->GetActiveMarkerCount() > 0;
                    const auto* Health = UShooterHealthComponent::FindHealthComponent(ObservedComponent->GetOwner());
                    if (bSawActiveMarker && Health && Health->IsDeadOrDying() && ObservedComponent->GetActiveMarkerCount() == 0)
                    {
                        bSawDeathClear = true;
                        bDeathTickStopped = !ObservedComponent->IsComponentTickEnabled();
                    }
                });
                VictimServer->GetCharacterMovement()->DisableMovement();
                AttackerServer->GetCharacterMovement()->DisableMovement();
                VictimServer->SetActorLocation(FVector(10400.,0.,10000.));
                AttackerServer->SetActorLocation(FVector(10000.,0.,10000.));
                VictimServer->ForceNetUpdate();
                AttackerServer->ForceNetUpdate();
                Victim.PC->SetControlRotation(FRotator::ZeroRotator);
                OldVictim = Victim.Pawn;
                OldWidget = Victim.Widget;
                OldCueCount = Victim.Feedback->GetReceivedCueCount();
                OldAttackerCueCount = Attacker.Feedback->GetReceivedCueCount();
                IdleUpdateCount = Victim.Feedback->GetPresentationUpdateCount();
                PoolCount = Victim.Widget->GetPooledWidgetCount();
                auto* ServerCombat = UCombatComponent::FindCombatComponent(AttackerServer);
                if (!ServerCombat || !ServerCombat->CurrentWeapon) return false;
                ServerCombat->CurrentWeapon->Damage = 10.f; // Nonlethal, instance-only fixture; no asset defaults change.
                Next(Server, 1);
            }
            else if (Stage == 1 && Elapsed > .4)
            {
                if (FVector::Dist(Victim.Pawn->GetActorLocation(), VictimServer->GetActorLocation()) > 5.) return false;
                Test->TestEqual(TEXT("Idle world frames add no presentation updates"), Victim.Feedback->GetPresentationUpdateCount(), IdleUpdateCount);
                UShooterHealthComponent::FindHealthComponent(VictimServer)->EndSpawnProtection();
                Fire(Attacker, Victim.PC->PlayerState->GetPlayerId());
                Next(Server, 2);
            }
            else if (Stage == 2 && Victim.Feedback->GetReceivedCueCount() > OldCueCount)
            {
                Test->TestEqual(TEXT("One accepted server shot produces one victim cue"), Victim.Feedback->GetReceivedCueCount(), OldCueCount + 1);
                Test->TestEqual(TEXT("Owning attacker receives no victim damage cue"), Attacker.Feedback->GetReceivedCueCount(), OldAttackerCueCount);
                Test->TestEqual(TEXT("Owning victim sees one marker"), Victim.Feedback->GetActiveMarkerCount(), 1);
                Test->TestTrue(TEXT("Active local presentation updates only after a hit"), Victim.Feedback->IsComponentTickEnabled());
                if (!bListen) Test->TestFalse(TEXT("Dedicated victim proxy never runs presentation tick"), UShooterDamageDirectionComponent::Find(VictimServer)->IsComponentTickEnabled());
                Victim.PC->SetControlRotation(FRotator(0.,90.,0.));
                Next(Server, 3);
            }
            else if (Stage == 3 && Elapsed > .2)
            {
                float Expected = 0.f;
                FVector Camera;
                FRotator Rotation;
                Victim.PC->GetPlayerViewPoint(Camera, Rotation);
                const auto& Markers = Victim.Feedback->GetMarkers();
                for (const auto& Marker : Markers)
                    if (Marker.bActive)
                    {
                        FDamageDirectionPool::GetBearing(Marker.Source, Camera, Rotation.Yaw, Expected);
                        Test->TestTrue(TEXT("Camera turn updates bearing toward captured source"), FMath::Abs(FMath::FindDeltaAngleDegrees(Expected,Marker.AngleDegrees)) < 2.f);
                        Snapshot = Marker.Source;
                    }
                AttackerServer->SetActorLocation(FVector(10000.,2000.,10000.));
                AttackerServer->ForceNetUpdate();
                UShooterHealthComponent::FindHealthComponent(VictimServer)->StartSpawnProtection(3.f);
                ProtectedHealth = UShooterHealthComponent::FindHealthComponent(VictimServer)->GetHealth();
                Fire(Attacker, Victim.PC->PlayerState->GetPlayerId());
                Next(Server, 4);
            }
            else if (Stage == 4 && Elapsed > .35)
            {
                Test->TestEqual(TEXT("Protected shot does not damage health"), UShooterHealthComponent::FindHealthComponent(VictimServer)->GetHealth(), ProtectedHealth);
                Test->TestEqual(TEXT("Protected shot produces no new direction notification"), Victim.Feedback->GetReceivedCueCount(), OldCueCount + 1);
                for (const auto& Marker : Victim.Feedback->GetMarkers())
                    if (Marker.bActive) Test->TestTrue(TEXT("Opponent movement does not move the hit source"), Marker.Source == Snapshot);
                auto* Health = UShooterHealthComponent::FindHealthComponent(VictimServer);
                Health->EndSpawnProtection();
                Fire(Attacker, Victim.PC->PlayerState->GetPlayerId());
                Next(Server, 5);
            }
            else if (Stage == 5 && Victim.Feedback->GetReceivedCueCount() == OldCueCount + 2)
            {
                Test->TestEqual(TEXT("Separated network hit directions occupy different slots"), Victim.Feedback->GetActiveMarkerCount(), 2);
                bool bKeptSnapshot = false;
                for (const auto& Marker : Victim.Feedback->GetMarkers()) bKeptSnapshot |= Marker.bActive && Marker.Source == Snapshot;
                Test->TestTrue(TEXT("A new shot does not move the earlier captured origin"), bKeptSnapshot);
                UShooterHealthComponent::FindHealthComponent(VictimServer)->ChangeHealthByAmount(-1000.f, AttackerServer);
                Next(Server, 6);
            }
            else if (Stage == 6 && bSawDeathClear)
            {
                Test->TestTrue(TEXT("Original pawn's death event cleared its active cues"), bSawDeathClear);
                Test->TestTrue(TEXT("Original pawn's death event stopped presentation tick"), bDeathTickStopped);
                Test->TestEqual(TEXT("Hits reuse the original widget pool"), Victim.Widget->GetPooledWidgetCount(), PoolCount);
                Next(Server, 7);
            }
            else if (Stage == 7 && Victim.Pawn != OldVictim.Get())
            {
                Test->TestTrue(TEXT("Respawn retains the HUD widget"), Victim.Widget == OldWidget.Get());
                Test->TestTrue(TEXT("Respawn binds the replacement component"), Victim.Widget->GetBoundComponent() == Victim.Feedback);
                Test->TestEqual(TEXT("Replacement pawn inherits no old hit cues"), Victim.Feedback->GetActiveMarkerCount(), 0);
                Test->TestFalse(TEXT("New idle pawn adds no presentation tick"), Victim.Feedback->IsComponentTickEnabled());
                Victim.Widget->SetPresentationEnabled(false);
                Test->TestNull(TEXT("Travel/final-result disable detaches component"), Victim.Widget->GetBoundComponent());
                GEditor->RequestEndPlayMap();
                return true;
            }
            return false;
        }

    private:
        void Fire(const FViewer& Attacker, int32 VictimId)
        {
            AShooterCharacter* Target = nullptr;
            for (TActorIterator<AShooterCharacter> It(Attacker.Pawn->GetWorld()); It; ++It)
                if (It->GetPlayerState() && It->GetPlayerState()->GetPlayerId() == VictimId) Target = *It;
            auto* Combat = UCombatComponent::FindCombatComponent(Attacker.Pawn);
            if (!Target || !Combat || !Combat->CurrentWeapon) { Test->AddError(TEXT("Network shot fixture requires target and equipped gun.")); return; }
            FHitResult Hit(Target, Target->GetMesh(), Target->GetActorLocation(), FVector::UpVector);
            Hit.bBlockingHit = true;
            // Exercise the real owning-client server-fire RPC and its health/feedback bridge.
            Combat->Server_FireWeapon(Attacker.Pawn->GetActorLocation(), Hit, true, false);
        }
        void Next(UWorld* World, int32 NewStage) { Stage = NewStage; StageTime = World->GetTimeSeconds(); }
        FAutomationTestBase* Test;
        bool bListen;
        double Started, StageTime = 0.;
        int32 Stage = 0, PoolCount = 0;
        uint32 OldCueCount = 0, OldAttackerCueCount = 0, IdleUpdateCount = 0;
        bool bSawActiveMarker = false, bSawDeathClear = false, bDeathTickStopped = false;
        TWeakObjectPtr<UShooterDamageDirectionComponent> ObservedComponent;
        FDelegateHandle ObservationHandle;
        float ProtectedHealth = 0.f;
        FVector Snapshot = FVector::ZeroVector;
        TWeakObjectPtr<AShooterCharacter> OldVictim;
        TWeakObjectPtr<UShooterDamageDirectionWidget> OldWidget;
    };

    bool Run(FAutomationTestBase* Test, bool bListen)
    {
        FString Map;
        if (!FParse::Value(FCommandLine::Get(), TEXT("DamageDirectionMap="), Map))
        {
            Test->AddError(TEXT("Supply DamageDirectionMap to run actual multiplayer PIE verification."));
            return false;
        }
        FRequestPlaySessionParams Params;
        Params.EditorPlaySettings = DuplicateObject<ULevelEditorPlaySettings>(GetMutableDefault<ULevelEditorPlaySettings>(), GetTransientPackage());
        Params.EditorPlaySettings->SetPlayNetMode(bListen ? EPlayNetMode::PIE_ListenServer : EPlayNetMode::PIE_Client);
        Params.EditorPlaySettings->SetPlayNumberOfClients(2);
        Params.EditorPlaySettings->SetRunUnderOneProcess(true);
        Params.EditorPlaySettings->bLaunchSeparateServer = false;
        Params.EditorPlaySettings->NewWindowWidth = 1280;
        Params.EditorPlaySettings->NewWindowHeight = 720;
        Params.GlobalMapOverride = Map;
        Params.bAllowOnlineSubsystem = false;
        GEditor->RequestPlaySession(Params);
        ADD_LATENT_AUTOMATION_COMMAND(FFlow(Test, bListen));
        ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(1.f));
        return true;
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDamageDirectionDedicatedPIE, "FPSTemplate.DamageDirection.DedicatedPIE",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDamageDirectionDedicatedPIE::RunTest(const FString& Parameters) { return DamageDirectionPIE::Run(this, false); }

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDamageDirectionListenPIE, "FPSTemplate.DamageDirection.ListenPIE",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDamageDirectionListenPIE::RunTest(const FString& Parameters) { return DamageDirectionPIE::Run(this, true); }

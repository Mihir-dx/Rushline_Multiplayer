#include "Misc/AutomationTest.h"
#include "Camera/PlayerCameraManager.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Character/PlayerColorComponent.h"
#include "Character/ShooterCharacter.h"
#include "Character/ShooterHealthComponent.h"
#include "Combat/CombatComponent.h"
#include "Combat/WeaponRecoilComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Editor.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Game/ShooterGameModeBase.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerState.h"
#include "HAL/IConsoleManager.h"
#include "ImageUtils.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Player/MatchPlayerState.h"
#include "Player/ShooterPlayerController.h"
#include "Settings/LevelEditorPlaySettings.h"
#include "TimerManager.h"
#include "Tests/AutomationCommon.h"
#include "UnrealClient.h"
#include "Weapon/Weapon.h"

namespace RecoilPIE
{
    struct FViewer
    {
        AShooterPlayerController* PC;
        AShooterCharacter* Pawn;
        UCombatComponent* Combat;
        UWeaponRecoilComponent* Recoil;
    };

    class FFlow : public IAutomationLatentCommand
    {
    public:
        FFlow(FAutomationTestBase* InTest, bool bInListen) : Test(InTest), bListen(bInListen), Started(FPlatformTime::Seconds())
        {
            RecoilToggle = IConsoleManager::Get().FindConsoleVariable(TEXT("shooter.Recoil.Enabled"));
            OriginalToggle = RecoilToggle->GetInt();
            RecoilToggle->Set(1, ECVF_SetByCode);
        }
        ~FFlow() override { RecoilToggle->Set(OriginalToggle, ECVF_SetByCode); }

        bool Update() override
        {
            if (FPlatformTime::Seconds() - Started > 120.)
            {
                Test->AddError(FString::Printf(TEXT("Recoil PIE timed out at stage %d: %s"), Stage, *Waiting));
                GEditor->RequestEndPlayMap();
                return true;
            }
            UWorld* Server = nullptr;
            TArray<FViewer> Viewers;
            for (const FWorldContext& Context : GEngine->GetWorldContexts())
            {
                UWorld* World = Context.World();
                if (!World || Context.WorldType != EWorldType::PIE) continue;
                if (World->GetNetMode() == (bListen ? NM_ListenServer : NM_DedicatedServer)) Server = World;
                if (World->GetNetMode() != NM_Client && !(bListen && World->GetNetMode() == NM_ListenServer)) continue;
                ULocalPlayer* LP = World->GetGameInstance()->GetFirstGamePlayer();
                AShooterPlayerController* PC = LP ? Cast<AShooterPlayerController>(LP->GetPlayerController(World)) : nullptr;
                AShooterCharacter* Pawn = PC ? Cast<AShooterCharacter>(PC->GetPawn()) : nullptr;
                UCombatComponent* Combat = UCombatComponent::FindCombatComponent(Pawn);
                if (PC && Pawn && Combat && (Stage >= 19 || (Combat->CurrentWeapon && Combat->Inventory.Num() == 2)))
                    Viewers.Add({PC, Pawn, Combat, Pawn->GetWeaponRecoil()});
            }
            Waiting = TEXT("two possessed viewers and their inventories");
            if (!Server || Viewers.Num() != 2) return false;
            AShooterGameModeBase* Mode = Server->GetAuthGameMode<AShooterGameModeBase>();
            Waiting = TEXT("match phase and enabled local input");
            if (!Mode || Mode->MatchStatus != EMatchStatus::Match) return false;
            if (Stage == 0)
            {
                for (const FViewer& V : Viewers) if (!V.PC->CanUseWeaponInput()) return false;
                int32 Index = 0;
                for (TActorIterator<AShooterCharacter> It(Server); It; ++It)
                {
                    It->GetCharacterMovement()->DisableMovement();
                    It->SetActorLocation(FVector(2000., 1500. * Index++, 10000.));
                    It->ForceNetUpdate();
                }
                for (const FViewer& V : Viewers) V.PC->SetControlRotation(FRotator::ZeroRotator);
                Next(Server, 1);
            }
            const double Elapsed = Server->GetTimeSeconds() - StageTime;
            if (Stage == 1 && Elapsed > 0.3)
            {
                for (const FViewer& V : Viewers)
                {
                    int32 Width = 0, Height = 0;
                    V.PC->GetViewportSize(Width, Height);
                    if (Width == 0 || Height == 0)
                    {
                        Test->AddError(TEXT("Network firing verification requires a rendered PIE viewport; run without -NullRHI."));
                        GEditor->RequestEndPlayMap();
                        return true;
                    }
                    Test->TestTrue(TEXT("Local combat input is enabled before firing"), V.PC->CanUseWeaponInput());
                    Counts.Add(V.PC, V.Recoil->GetLocalShotCount());
                    Ammo.Add(V.PC, V.Combat->CurrentWeapon->Ammo);
                    V.Combat->Initiate_FireWeapon_Pressed();
                    V.Combat->Initiate_FireWeapon_Pressed(); // Same-frame re-entry must not produce a second shot.
                    V.Combat->Initiate_FireWeapon_Released();
                    Test->TestEqual(TEXT("One predicted pistol recoil"), V.Recoil->GetLocalShotCount(), Counts[V.PC] + 1);
                }
                Next(Server, 2);
            }
            else if (Stage == 2 && Elapsed > 0.065)
            {
                for (const FViewer& V : Viewers)
                {
                    const double Pitch = V.PC->GetControlRotation().GetNormalized().Pitch;
                    Test->TestTrue(TEXT("Pistol has a gentle upward kick"), Pitch > 0.05 && Pitch <= 0.251);
                    int32 Width = 0, Height = 0;
                    V.PC->GetViewportSize(Width, Height);
                    FVector RayStart, RayDirection;
                    Test->TestTrue(TEXT("Visible reticle ray includes the recoil"),
                        UGameplayStatics::DeprojectScreenToWorld(V.PC, FVector2D(Width * 0.5, Height * 0.5), RayStart, RayDirection) && RayDirection.Z > 0.0008);
                    USceneComponent* Pivot = IPlayerInterface::Execute_GetSpecifcPawnMesh(V.Pawn, true)->GetAttachParent();
                    Test->TestEqual(TEXT("Runtime arms attach to recoil pivot"), Pivot->GetFName(), FName(TEXT("RecoilPivot")));
                    Test->TestTrue(TEXT("Gun and hands kick backwards together"), Pivot->GetRelativeLocation().X < -0.05);
                    Test->TestEqual(TEXT("Pistol spends one round"), V.Combat->CurrentWeapon->Ammo, Ammo[V.PC] - 1);
                }
                Capture(Viewers[0], TEXT("PistolKick"));
                Next(Server, 3);
            }
            else if (Stage == 3 && Elapsed > 0.7)
            {
                for (const FViewer& V : Viewers)
                {
                    Test->TestEqual(TEXT("Acknowledgement never replays owner recoil"), V.Recoil->GetLocalShotCount(), Counts[V.PC] + 1);
                    for (TActorIterator<AShooterCharacter> It(Server); It; ++It)
                        if (It->GetPlayerState() && V.Pawn->GetPlayerState() && It->GetPlayerState()->GetPlayerId() == V.Pawn->GetPlayerState()->GetPlayerId())
                            Test->TestEqual(TEXT("Server ammo agrees with local prediction"), UCombatComponent::FindCombatComponent(*It)->CurrentWeapon->Ammo, V.Combat->CurrentWeapon->Ammo);
                    const double Pitch = V.PC->GetControlRotation().GetNormalized().Pitch;
                    Test->TestTrue(TEXT("Pistol aim fully returns after firing"), FMath::Abs(Pitch) < 0.001);
                    int32 Width = 0, Height = 0;
                    V.PC->GetViewportSize(Width, Height);
                    FVector RayStart, RayDirection;
                    Test->TestTrue(TEXT("Reticle ray returns to its pre-shot direction"),
                        UGameplayStatics::DeprojectScreenToWorld(V.PC, FVector2D(Width * 0.5, Height * 0.5), RayStart, RayDirection) && FMath::Abs(RayDirection.Z) < 0.0001);
                    for (TActorIterator<AShooterCharacter> It(V.Pawn->GetWorld()); It; ++It)
                        if (*It != V.Pawn) Test->TestEqual(TEXT("Remote presentation has no camera recoil"), It->GetWeaponRecoil()->GetLocalShotCount(), 0u);
                    OriginalProfiles.Add(V.PC, V.Combat->CurrentWeapon->RecoilSettings);
                    V.Combat->CurrentWeapon->RecoilSettings.SimpleAimKick = 0.1f;
                    V.Combat->CurrentWeapon->RecoilSettings.SimpleGunKick = 0.f;
                    V.Combat->Initiate_FireWeapon_Pressed();
                    V.Combat->Initiate_FireWeapon_Released();
                }
                Next(Server, 31);
            }
            else if (Stage == 31 && Elapsed > 0.035)
            {
                for (const FViewer& V : Viewers)
                {
                    Test->TestTrue(TEXT("Editing the active pistol changes the very next shot without re-equipping"),
                        FMath::IsNearlyEqual(V.PC->GetControlRotation().GetNormalized().Pitch, 0.1, 0.015));
                    USceneComponent* Pivot = IPlayerInterface::Execute_GetSpecifcPawnMesh(V.Pawn, true)->GetAttachParent();
                    Test->TestTrue(TEXT("Zero gun kick takes effect on the active pistol"), Pivot->GetRelativeLocation().IsNearlyZero(0.001));
                }
                Next(Server, 32);
            }
            else if (Stage == 32 && Elapsed > 0.4)
            {
                for (const FViewer& V : Viewers)
                {
                    Test->TestTrue(TEXT("Retuned pistol also returns fully"), FMath::Abs(V.PC->GetControlRotation().GetNormalized().Pitch) < 0.001);
                    V.Combat->CurrentWeapon->RecoilSettings = OriginalProfiles[V.PC];
                    V.Combat->Initiate_CycleWeapon();
                }
                Next(Server, 4);
            }
            else if (Stage == 4)
            {
                Waiting = TEXT("rifle equip montage notify");
                for (const FViewer& V : Viewers)
                    if (V.Combat->CurrentWeapon->FireType != EFireType::Auto || V.Combat->CurrentWeapon->GetWeaponState() != EWeaponState::Idle) return false;
                for (const FViewer& V : Viewers)
                {
                    Counts[V.PC] = V.Recoil->GetLocalShotCount();
                    Ammo[V.PC] = V.Combat->CurrentWeapon->Ammo;
                    V.Combat->Initiate_FireWeapon_Pressed();
                    FTimerHandle Handle;
                    V.Pawn->GetWorldTimerManager().SetTimer(Handle, FTimerDelegate::CreateWeakLambda(V.Combat,
                        [Combat = V.Combat]() { Combat->Initiate_FireWeapon_Released(); }), 0.25f, false);
                }
                Next(Server, 5);
            }
            else if (Stage == 5 && Elapsed > 1.4)
            {
                for (const FViewer& V : Viewers)
                {
                    Test->TestEqual(TEXT("Rifle 250ms burst produces three shots at existing cadence"), V.Recoil->GetLocalShotCount(), Counts[V.PC] + 3);
                    Test->TestEqual(TEXT("Rifle spends three rounds"), V.Combat->CurrentWeapon->Ammo, Ammo[V.PC] - 3);
                    Test->TestTrue(TEXT("Rifle burst returns pitch and yaw"), V.PC->GetControlRotation().GetNormalized().IsNearlyZero(0.001));
                    V.Combat->Initiate_FireWeapon_Pressed();
                    V.Combat->Initiate_ReloadWeapon(); // Held trigger while a previous shot timer exists.
                    Counts[V.PC] = V.Recoil->GetLocalShotCount();
                    Ammo[V.PC] = V.Combat->CurrentWeapon->Ammo;
                }
                Next(Server, 6);
            }
            else if (Stage == 6 && Elapsed > 0.25)
            {
                for (const FViewer& V : Viewers)
                {
                    Test->TestEqual(TEXT("Pending automatic fire cannot kick during reload"), V.Recoil->GetLocalShotCount(), Counts[V.PC]);
                    Test->TestEqual(TEXT("Pending automatic fire cannot consume reload ammo"), V.Combat->CurrentWeapon->Ammo, Ammo[V.PC]);
                    V.Combat->Initiate_FireWeapon_Released();
                }
                Next(Server, 7);
            }
            else if (Stage == 7)
            {
                Waiting = TEXT("reload completion and full magazine");
                for (const FViewer& V : Viewers)
                    if (V.Combat->CurrentWeapon->GetWeaponState() != EWeaponState::Idle || V.Combat->CurrentWeapon->Ammo != 30) return false;
                for (const FViewer& V : Viewers)
                {
                    V.Combat->Initiate_AimPressed();
                    bool Aiming = true;
                    V.Pawn->ProcessEvent(V.Pawn->FindFunctionChecked(TEXT("OnAim")), &Aiming);
                }
                Next(Server, 8);
            }
            else if (Stage == 8 && Elapsed > 0.2)
            {
                for (const FViewer& V : Viewers)
                {
                    Test->TestTrue(TEXT("Recoil reads completed existing ADS timeline"), V.Pawn->GetRecoilADSAlpha() > 0.99f);
                    PitchBefore.Add(V.PC, V.PC->GetControlRotation().GetNormalized().Pitch);
                    V.Combat->Initiate_FireWeapon_Pressed();
                    V.Combat->Initiate_FireWeapon_Released();
                }
                Next(Server, 9);
            }
            else if (Stage == 9 && Elapsed > 0.065)
            {
                for (const FViewer& V : Viewers)
                {
                    const double Delta = FMath::FindDeltaAngleDegrees(PitchBefore[V.PC], V.PC->GetControlRotation().Pitch);
                    Test->TestTrue(TEXT("ADS moderately reduces actual rifle kick"), Delta > 0.18 && Delta < 0.31);
                }
                Capture(Viewers[0], TEXT("RifleADSKick"));
                Next(Server, 10);
            }
            else if (Stage == 10 && Elapsed > 0.15)
            {
                for (const FViewer& V : Viewers)
                {
                    V.Combat->Initiate_FireWeapon_Pressed();
                    Counts[V.PC] = V.Recoil->GetLocalShotCount();
                    V.Combat->Initiate_CycleWeapon();
                }
                Next(Server, 11);
            }
            else if (Stage == 11 && Elapsed > 0.25)
            {
                for (const FViewer& V : Viewers)
                {
                    Test->TestEqual(TEXT("Pending automatic fire cannot kick during equip"), V.Recoil->GetLocalShotCount(), Counts[V.PC]);
                    V.Combat->Initiate_FireWeapon_Released();
                    V.PC->DisableInput(V.PC);
                    Test->TestFalse(TEXT("Input disable clears active recoil"), V.Recoil->IsRecoilActive());
                    V.Combat->Initiate_FireWeapon_Pressed();
                    Test->TestEqual(TEXT("Disabled input cannot produce recoil"), V.Recoil->GetLocalShotCount(), Counts[V.PC]);
                    V.Combat->Initiate_FireWeapon_Released();
                    V.PC->EnableInput(V.PC);
                }
                if (!bListen)
                    for (TActorIterator<AShooterCharacter> It(Server); It; ++It)
                    {
                        Test->TestEqual(TEXT("Dedicated server never predicts recoil"), It->GetWeaponRecoil()->GetLocalShotCount(), 0u);
                        Test->TestFalse(TEXT("Dedicated server never ticks recoil"), It->GetWeaponRecoil()->IsComponentTickEnabled());
                    }
                Next(Server, 12);
            }
            else if (Stage == 12)
            {
                Waiting = TEXT("pistol equip completion");
                for (const FViewer& V : Viewers)
                    if (!V.PC->CanUseWeaponInput() || V.Combat->CurrentWeapon->GetWeaponState() != EWeaponState::Idle) return false;
                for (const FViewer& V : Viewers)
                {
                    Counts[V.PC] = V.Recoil->GetLocalShotCount();
                    V.Combat->Initiate_FireWeapon_Pressed();
                }
                Next(Server, 13);
            }
            else if (Stage == 13 && Elapsed > 0.35)
            {
                for (const FViewer& V : Viewers)
                {
                    Test->TestEqual(TEXT("Holding pistol trigger stays semi-automatic"), V.Recoil->GetLocalShotCount(), Counts[V.PC] + 1);
                    V.Combat->Initiate_FireWeapon_Released();
                    Counts[V.PC] = V.Recoil->GetLocalShotCount();
                    Ammo[V.PC] = V.Combat->CurrentWeapon->Ammo;
                    PitchBefore[V.PC] = V.PC->GetControlRotation().Pitch;
                }
                RecoilToggle->Set(0, ECVF_SetByCode);
                Next(Server, 14);
            }
            else if (Stage == 14 && Elapsed > 0.1)
            {
                for (const FViewer& V : Viewers)
                {
                    Test->TestFalse(TEXT("Master toggle clears pending recoil"), V.Recoil->IsRecoilActive());
                    Test->TestTrue(TEXT("Master toggle never snaps the current aim"), FMath::IsNearlyEqual(PitchBefore[V.PC], V.PC->GetControlRotation().Pitch, 0.001));
                    V.Combat->Initiate_FireWeapon_Pressed();
                    V.Combat->Initiate_FireWeapon_Released();
                }
                Next(Server, 15);
            }
            else if (Stage == 15 && Elapsed > 0.15)
            {
                for (const FViewer& V : Viewers)
                {
                    Test->TestEqual(TEXT("Disabling recoil preserves firing and ammo consumption"), V.Combat->CurrentWeapon->Ammo, Ammo[V.PC] - 1);
                    Test->TestEqual(TEXT("Disabled shots produce no recoil impulse"), V.Recoil->GetLocalShotCount(), Counts[V.PC]);
                    Test->TestTrue(TEXT("Disabled shots leave aim unchanged"), FMath::IsNearlyEqual(PitchBefore[V.PC], V.PC->GetControlRotation().Pitch, 0.001));
                    V.Combat->Initiate_CycleWeapon();
                }
                RecoilToggle->Set(1, ECVF_SetByCode);
                Next(Server, 16);
            }
            else if (Stage == 16)
            {
                Waiting = TEXT("full rifle magazine and equip completion");
                for (const FViewer& V : Viewers)
                    if (V.Combat->CurrentWeapon->FireType != EFireType::Auto || V.Combat->CurrentWeapon->GetWeaponState() != EWeaponState::Idle) return false;
                for (const FViewer& V : Viewers)
                {
                    // Restore ammunition in this test fixture only; normal reload was verified above.
                    V.Combat->CurrentWeapon->Ammo = 30;
                    if (AShooterCharacter* Authority = FindAuthority(Server, V.Pawn))
                        UCombatComponent::FindCombatComponent(Authority)->CurrentWeapon->Ammo = 30;
                    Counts[V.PC] = V.Recoil->GetLocalShotCount();
                    V.Combat->Initiate_FireWeapon_Pressed();
                }
                Next(Server, 17);
            }
            else if (Stage == 17)
            {
                Waiting = TEXT("thirty-round sustained rifle burst");
                bool Complete = true;
                for (const FViewer& V : Viewers)
                {
                    const uint32 Shots = V.Recoil->GetLocalShotCount() - Counts[V.PC];
                    if (Shots >= 30) V.Combat->Initiate_FireWeapon_Released();
                    else Complete = false;
                }
                if (!Complete) return false;
                for (const FViewer& V : Viewers)
                    Test->TestEqual(TEXT("Full rifle magazine has exactly thirty recoil events"), V.Recoil->GetLocalShotCount(), Counts[V.PC] + 30);
                Next(Server, 18);
            }
            else if (Stage == 18)
            {
                Waiting = TEXT("automatic reload after empty rifle");
                for (const FViewer& V : Viewers)
                    if (V.Combat->CurrentWeapon->Ammo != 30 || V.Combat->CurrentWeapon->GetWeaponState() != EWeaponState::Idle) return false;
                const FViewer* Host = bListen ? Viewers.FindByPredicate([](const FViewer& V) { return V.Pawn->HasAuthority(); }) : nullptr;
                const FViewer& Victim = Host ? *Host : Viewers.Last();
                VictimPC = Victim.PC;
                DeadPawn = Victim.Pawn;
                Victim.Combat->Initiate_FireWeapon_Pressed();
                DeathShotCount = Victim.Recoil->GetLocalShotCount();
                AShooterCharacter* AuthorityVictim = FindAuthority(Server, Victim.Pawn);
                AShooterCharacter* AuthorityAttacker = FindAuthority(Server, Viewers[0].Pawn);
                if (!Test->TestNotNull(TEXT("Authoritative death victim"), AuthorityVictim) ||
                    !Test->TestNotNull(TEXT("Authoritative death instigator"), AuthorityAttacker))
                {
                    GEditor->RequestEndPlayMap();
                    return true;
                }
                IPlayerInterface::Execute_DoDamage(AuthorityVictim, 1000.f, AuthorityAttacker);
                Next(Server, 19);
            }
            else if (Stage == 19 && Elapsed > 0.25)
            {
                if (DeadPawn.IsValid())
                {
                    Test->TestFalse(TEXT("Death clears active kick and recovery"), DeadPawn->GetWeaponRecoil()->IsRecoilActive());
                    Test->TestEqual(TEXT("Held fire cannot kick after death"), DeadPawn->GetWeaponRecoil()->GetLocalShotCount(), DeathShotCount);
                }
                Next(Server, 20);
            }
            else if (Stage == 20)
            {
                Waiting = TEXT("normal respawn and re-enabled owning controller");
                AShooterCharacter* Respawned = VictimPC.IsValid() ? Cast<AShooterCharacter>(VictimPC->GetPawn()) : nullptr;
                UCombatComponent* Combat = UCombatComponent::FindCombatComponent(Respawned);
                if (!Respawned || Respawned == DeadPawn.Get() || !Combat || !Combat->CurrentWeapon || !VictimPC->CanUseWeaponInput()) return false;
                AShooterCharacter* Authority = FindAuthority(Server, Respawned);
                UShooterHealthComponent* Health = UShooterHealthComponent::FindHealthComponent(Authority);
                UShooterHealthComponent* OwnerHealth = UShooterHealthComponent::FindHealthComponent(Respawned);
                if (!Health || !OwnerHealth || !OwnerHealth->IsSpawnProtected()) return false;
                if (!ProtectionReplicatedToAll(Viewers, Respawned, true)) return false;
                CheckProtectionMaterials(Viewers, Respawned, true);
                if (!bListen)
                    for (USkeletalMeshComponent* Mesh : {Authority->GetMesh(), Authority->GetSpecifcPawnMesh_Implementation(true)})
                        for (UMaterialInterface* Material : Mesh->GetMaterials())
                        {
                            float Strength = -1.f;
                            Test->TestTrue(TEXT("Dedicated server does not apply glow materials"), Material
                                && Material->GetScalarParameterValue(FMaterialParameterInfo(TEXT("SpawnProtectionGlowStrength")), Strength)
                                && FMath::IsNearlyZero(Strength));
                        }
                if (!bSecondProtectedRespawn) PrepareProtectionCapture(Viewers, Respawned);
                Test->TestFalse(TEXT("Respawn starts with neutral recoil state"), Respawned->GetWeaponRecoil()->IsRecoilActive());
                Test->TestEqual(TEXT("Respawn does not inherit old shot count"), Respawned->GetWeaponRecoil()->GetLocalShotCount(), 0u);
                Test->TestTrue(TEXT("Successful respawn grants three seconds of server immunity"),
                    Health->IsSpawnProtected() && Health->GetSpawnProtectionSecondsRemaining() > 2.5f && Health->GetSpawnProtectionSecondsRemaining() <= 3.f);
                Test->TestFalse(TEXT("Lethal damage through the character interface is blocked during protection"),
                    IPlayerInterface::Execute_DoDamage(Authority, 1000.f, FindAuthority(Server, Viewers[0].Pawn)));
                Test->TestEqual(TEXT("Protected respawn retains full health"), Health->GetHealth(), 100.f);
                if (Respawned->GetLocalRole() != ROLE_Authority)
                {
                    const float RemainingBeforeClientRequest = OwnerHealth->GetSpawnProtectionSecondsRemaining();
                    OwnerHealth->StartSpawnProtection(60.f);
                    // Client presentation uses an estimated server clock; compare before/after
                    // rather than assuming its displayed remainder is capped at exactly 3.0.
                    Test->TestEqual(TEXT("A client cannot extend protection"), OwnerHealth->GetSpawnProtectionSecondsRemaining(), RemainingBeforeClientRequest);
                    OwnerHealth->EndSpawnProtection();
                    Test->TestTrue(TEXT("A client cannot clear authoritative protection directly"), OwnerHealth->IsSpawnProtected());
                }
                // Rejected fire input (e.g. reload/equip) must not cancel protection.
                Combat->CurrentWeapon->SetWeaponState(EWeaponState::Reloading);
                Combat->Initiate_FireWeapon_Pressed();
                Combat->Initiate_FireWeapon_Released();
                Combat->CurrentWeapon->SetWeaponState(EWeaponState::Idle);
                Test->TestEqual(TEXT("Rejected trigger press emits no shot"), Respawned->GetWeaponRecoil()->GetLocalShotCount(), 0u);
                Test->TestTrue(TEXT("Rejected trigger press retains immunity"), Health->IsSpawnProtected());
                Next(Server, bSecondProtectedRespawn ? 22 : 21);
            }
            else if (Stage == 21)
            {
                Waiting = TEXT("three-second spawn protection expiry");
                AShooterCharacter* Respawned = Cast<AShooterCharacter>(VictimPC->GetPawn());
                AShooterCharacter* Authority = FindAuthority(Server, Respawned);
                UShooterHealthComponent* Health = UShooterHealthComponent::FindHealthComponent(Authority);
                if (!Health) return false;
                if (Health->IsSpawnProtected())
                {
                    if (!bCapturedProtection && Elapsed > 0.3)
                    {
                        CaptureProtection(TEXT("Protected"));
                        bCapturedProtection = true;
                    }
                    Health->ChangeHealthByAmount(-1000.f, nullptr);
                    Test->TestEqual(TEXT("Damage stays blocked throughout the protection window"), Health->GetHealth(), 100.f);
                    return false;
                }
                Test->TestTrue(TEXT("Immunity did not end prematurely"), Elapsed > 2.5);
                Health->ChangeHealthByAmount(-10.f, nullptr);
                Test->TestEqual(TEXT("Damage works as soon as three seconds expire"), Health->GetHealth(), 90.f);
                Next(Server, 24);
            }
            else if (Stage == 24 && Elapsed > 0.3)
            {
                Waiting = TEXT("replicated protection expiry and remote glow cleanup");
                AShooterCharacter* Respawned = Cast<AShooterCharacter>(VictimPC->GetPawn());
                if (!ProtectionReplicatedToAll(Viewers, Respawned, false)) return false;
                CheckProtectionMaterials(Viewers, Respawned, false);
                CaptureProtection(TEXT("Expired"));
                AShooterCharacter* Authority = FindAuthority(Server, Respawned);
                // Exercise a second real RequestRespawn, rather than reusing the first pawn's deadline.
                DeadPawn = Respawned;
                bSecondProtectedRespawn = true;
                Mode->RequestRespawn(Authority, Authority->GetController());
                Next(Server, 20);
            }
            else if (Stage == 22 && Elapsed > 0.1)
            {
                AShooterCharacter* Respawned = Cast<AShooterCharacter>(VictimPC->GetPawn());
                UCombatComponent* Combat = UCombatComponent::FindCombatComponent(Respawned);
                Combat->Initiate_FireWeapon_Pressed();
                Combat->Initiate_FireWeapon_Released();
                Test->TestEqual(TEXT("Respawned player can fire with exactly one kick"), Respawned->GetWeaponRecoil()->GetLocalShotCount(), 1u);
                Next(Server, 23);
            }
            else if (Stage == 23 && Elapsed > 0.2)
            {
                AShooterCharacter* Respawned = Cast<AShooterCharacter>(VictimPC->GetPawn());
                Waiting = TEXT("firing cancellation replicated to all viewers");
                if (!ProtectionReplicatedToAll(Viewers, Respawned, false)) return false;
                CheckProtectionMaterials(Viewers, Respawned, false);
                UShooterHealthComponent* Health = UShooterHealthComponent::FindHealthComponent(FindAuthority(Server, Respawned));
                Test->TestFalse(TEXT("Actual firing ends server protection before the three-second deadline"), Health->IsSpawnProtected());
                Test->TestFalse(TEXT("Protection cancellation replicates to the owner"), UShooterHealthComponent::FindHealthComponent(Respawned)->IsSpawnProtected());
                Health->ChangeHealthByAmount(-10.f, nullptr);
                Test->TestEqual(TEXT("Firing makes the respawned player damageable immediately"), Health->GetHealth(), 90.f);
                Test->AddInfo(bListen ? TEXT("Listen host/client recoil flow completed.") : TEXT("Dedicated server/two-client recoil flow completed."));
                GEditor->RequestEndPlayMap();
                return true;
            }
            return false;
        }
    private:
        bool ProtectionReplicatedToAll(const TArray<FViewer>& Viewers, AShooterCharacter* Pawn, bool bExpected) const
        {
            for (const FViewer& Viewer : Viewers)
            {
                AShooterCharacter* Copy = FindAuthority(Viewer.Pawn->GetWorld(), Pawn);
                auto* Health = UShooterHealthComponent::FindHealthComponent(Copy);
                if (!Health || Health->IsSpawnProtected() != bExpected) return false;
            }
            return true;
        }

        void CheckProtectionMaterials(const TArray<FViewer>& Viewers, AShooterCharacter* Pawn, bool bProtected)
        {
            for (const FViewer& Viewer : Viewers)
            {
                AShooterCharacter* Copy = FindAuthority(Viewer.Pawn->GetWorld(), Pawn);
                if (!Test->TestNotNull(TEXT("Protected pawn is relevant to every viewer"), Copy)) continue;
                TArray<UMaterialInterface*> Materials = Copy->GetMesh()->GetMaterials();
                Materials.Append(Copy->GetSpecifcPawnMesh_Implementation(true)->GetMaterials());
                if (bProtected) ProtectedMaterials.Add(Copy, Materials);
                else if (const auto* Previous = ProtectedMaterials.Find(Copy))
                    Test->TestTrue(TEXT("Ending protection reuses existing materials"), Materials == *Previous);
                auto* Colors = Copy->FindComponentByClass<UPlayerColorComponent>();
                auto* State = Copy->GetPlayerState<AMatchPlayerState>();
                FLinearColor ExpectedSurface;
                const bool bHaveColor = Colors && State && Colors->Palette.TryGet(State->GetPlayerColorSlot(), ExpectedSurface);
                for (UMaterialInterface* Material : Materials)
                {
                    float Strength = -1.f;
                    FLinearColor Surface, Death;
                    Test->TestTrue(bProtected ? TEXT("Owner and observers see protection on body and arms") : TEXT("Owner and observers clear expired/cancelled glow"),
                        Material && Material->GetScalarParameterValue(FMaterialParameterInfo(TEXT("SpawnProtectionGlowStrength")), Strength)
                        && (bProtected ? Strength > 0.f : FMath::IsNearlyZero(Strength)));
                    Test->TestTrue(TEXT("Glow preserves each player's assigned colour"), bHaveColor && Material
                        && Material->GetVectorParameterValue(FMaterialParameterInfo(TEXT("PlayerSurfaceColor")), Surface) && Surface.Equals(ExpectedSurface));
                    Test->TestTrue(TEXT("Glow preserves the orange death effect"), Material
                        && Material->GetVectorParameterValue(FMaterialParameterInfo(TEXT("TeamColor")), Death) && Death.Equals(FPlayerColorPalette().Orange));
                }
            }
        }

        void PrepareProtectionCapture(const TArray<FViewer>& Viewers, AShooterCharacter* Pawn)
        {
            if (!FParse::Param(FCommandLine::Get(), TEXT("SpawnProtectionGlowCapture"))) return;
            for (const FViewer& Viewer : Viewers)
            {
                if (Viewer.PC == VictimPC.Get()) continue;
                AShooterCharacter* Subject = FindAuthority(Viewer.Pawn->GetWorld(), Pawn);
                if (!Subject) continue;
                UWorld* World = Subject->GetWorld();
                const FVector Target = Subject->GetActorLocation();
                FVector BestEye = Target;
                float BestDistance = 0.f;
                FCollisionQueryParams Query(SCENE_QUERY_STAT(SpawnProtectionCapture), false, Subject);
                Query.AddIgnoredActor(Viewer.Pawn);
                // Find a clear camera position in the actual map, without moving players or saving scene edits.
                for (float Angle : {30.f, 0.f, -30.f, 60.f, -60.f, 90.f, -90.f, 180.f})
                {
                    const FVector Direction = Subject->GetActorForwardVector().RotateAngleAxis(Angle, FVector::UpVector);
                    const FVector Desired = Target + Direction * 300.f + FVector(0., 0., 30.);
                    FHitResult Hit;
                    const bool bHit = World->LineTraceSingleByChannel(Hit, Target, Desired, ECC_Visibility, Query);
                    const FVector Eye = bHit ? Hit.Location - (Desired - Target).GetSafeNormal() * 15.f : Desired;
                    const float Distance = FVector::DistSquared(Eye, Target);
                    if (Distance > BestDistance) { BestDistance = Distance; BestEye = Eye; }
                    if (!bHit) break;
                }
                ACameraActor* Camera = World->SpawnActor<ACameraActor>(BestEye, (Target - BestEye).Rotation());
                if (!Camera) return;
                Camera->GetCameraComponent()->SetFieldOfView(65.f);
                Viewer.PC->SetViewTarget(Camera);
                CaptureObserver = Viewer.PC;
                return;
            }
        }

        void CaptureProtection(const TCHAR* State)
        {
            if (!CaptureObserver.IsValid()) return;
            FViewport* Viewport = CaptureObserver->GetLocalPlayer()->ViewportClient->Viewport;
            TArray<FColor> Pixels;
            if (Viewport && Viewport->ReadPixels(Pixels))
            {
                const FIntPoint Size = Viewport->GetSizeXY();
                TArray64<uint8> PNG;
                FImageUtils::PNGCompressImageArray(Size.X, Size.Y, Pixels, PNG);
                const FString Folder = FPaths::ProjectSavedDir() / TEXT("SpawnProtectionGlow-20261017");
                IFileManager::Get().MakeDirectory(*Folder, true);
                Test->TestTrue(TEXT("Saved remote-player glow screenshot"), FFileHelper::SaveArrayToFile(PNG,
                    *(Folder / FString::Printf(TEXT("%s-%s.png"), State, bListen ? TEXT("Listen") : TEXT("Dedicated")))));
            }
            else Test->AddError(TEXT("Could not capture the remote player's protection appearance"));
        }

        AShooterCharacter* FindAuthority(UWorld* Server, AShooterCharacter* Pawn) const
        {
            for (TActorIterator<AShooterCharacter> It(Server); It; ++It)
                if (It->GetPlayerState() && Pawn->GetPlayerState() && It->GetPlayerState()->GetPlayerId() == Pawn->GetPlayerState()->GetPlayerId()) return *It;
            return nullptr;
        }
        void Next(UWorld* Server, int32 NextStage)
        {
            Stage = NextStage;
            StageTime = Server->GetTimeSeconds();
            UE_LOG(LogTemp, Display, TEXT("Recoil verification: %s stage %d"), bListen ? TEXT("listen") : TEXT("dedicated"), Stage);
        }
        void Capture(const FViewer& Viewer, const TCHAR* Name)
        {
            if (!FParse::Param(FCommandLine::Get(), TEXT("RecoilCapture"))) return;
            FViewport* Viewport = Viewer.PC->GetLocalPlayer()->ViewportClient->Viewport;
            TArray<FColor> Pixels;
            if (Viewport && Viewport->ReadPixels(Pixels))
            {
                const FIntPoint Size = Viewport->GetSizeXY();
                TArray64<uint8> PNG;
                FImageUtils::PNGCompressImageArray(Size.X, Size.Y, Pixels, PNG);
                FFileHelper::SaveArrayToFile(PNG, *(FPaths::ProjectSavedDir() / TEXT("RecoilTuning-20261017") / (FString(Name) + TEXT(".png"))));
            }
        }
        FAutomationTestBase* Test;
        bool bListen;
        double Started, StageTime = 0.;
        int32 Stage = 0;
        FString Waiting;
        TMap<APlayerController*, uint32> Counts;
        TMap<APlayerController*, int32> Ammo;
        TMap<APlayerController*, double> PitchBefore;
        TMap<APlayerController*, FWeaponRecoilSettings> OriginalProfiles;
        IConsoleVariable* RecoilToggle;
        int32 OriginalToggle;
        TWeakObjectPtr<AShooterPlayerController> VictimPC;
        TWeakObjectPtr<AShooterCharacter> DeadPawn;
        uint32 DeathShotCount = 0;
        bool bSecondProtectedRespawn = false;
        bool bCapturedProtection = false;
        TMap<AShooterCharacter*, TArray<UMaterialInterface*>> ProtectedMaterials;
        TWeakObjectPtr<AShooterPlayerController> CaptureObserver;
    };

    bool Run(FAutomationTestBase* Test, bool bListen)
    {
        if (!FParse::Param(FCommandLine::Get(), TEXT("RecoilNetworkPIE")))
        {
            Test->AddInfo(TEXT("Live network checks require -RecoilNetworkPIE."));
            return true;
        }
        if (FParse::Param(FCommandLine::Get(), TEXT("NullRHI")))
        {
            Test->AddError(TEXT("Recoil network tests need rendered viewports and animation; omit -NullRHI."));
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
        Params.GlobalMapOverride = TEXT("/Game/ThirdPerson/Maps/ThirdPersonMap");
        Params.bAllowOnlineSubsystem = false;
        GEditor->RequestPlaySession(Params);
        ADD_LATENT_AUTOMATION_COMMAND(FFlow(Test, bListen));
        ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(1.f));
        return true;
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWeaponRecoilDedicated, "FPSTemplate.Recoil.DedicatedPIE",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWeaponRecoilDedicated::RunTest(const FString& Parameters) { return RecoilPIE::Run(this, false); }

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWeaponRecoilListen, "FPSTemplate.Recoil.ListenPIE",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWeaponRecoilListen::RunTest(const FString& Parameters) { return RecoilPIE::Run(this, true); }

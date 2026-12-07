#include "Misc/AutomationTest.h"
#include "ActiveSound.h"
#include "Audio.h"
#include "AudioDevice.h"
#include "AudioDeviceManager.h"
#include "AudioThread.h"
#include "Character/ShooterCharacter.h"
#include "Combat/CombatComponent.h"
#include "Components/BoxComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Editor.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Game/ShooterGameModeBase.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerState.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeLock.h"
#include "Player/ShooterPlayerController.h"
#include "Settings/LevelEditorPlaySettings.h"
#include "Sound/SoundSubmix.h"
#include "Sound/SoundWave.h"
#include "Tests/AutomationCommon.h"
#include "TimerManager.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"
#include "Weapon/Weapon.h"

// Opt-in diagnostic: separate world audio devices, real network movement, and
// footstep-only PCM capture. Asset routing is changed in memory and restored.
namespace FootstepPIE
{
    struct FScenario
    {
        const TCHAR* Name;
        FVector Start;
        FVector Direction;
        float Yaw = 0.f;
        bool bRifle = false;
        bool bCrouch = false;
    };

    const FScenario Scenarios[] = {
        {TEXT("Idle"), {500, 500, 0}, FVector::ZeroVector},
        {TEXT("Pistol_Forward_Right"), {-500, 700, 0}, FVector::ForwardVector},
        {TEXT("Pistol_Forward_Left"), {-500, -700, 0}, FVector::ForwardVector},
        {TEXT("Pistol_Backward"), {1500, 700, 0}, -FVector::ForwardVector},
        {TEXT("Pistol_Strafe_Left"), {700, 500, 0}, -FVector::RightVector},
        {TEXT("Pistol_Strafe_Right"), {700, -500, 0}, FVector::RightVector},
        {TEXT("Pistol_Forward_Far"), {-500, 7500, 0}, FVector::ForwardVector},
        {TEXT("Pistol_Forward_Behind"), {-1500, 0, 0}, -FVector::ForwardVector, 180.f},
        {TEXT("Pistol_Crouch"), {-500, 700, 0}, FVector::ForwardVector, 0.f, false, true},
        {TEXT("Rifle_Forward"), {-500, 700, 0}, FVector::ForwardVector, 0.f, true},
        {TEXT("Rifle_Backward"), {1500, 700, 0}, -FVector::ForwardVector, 0.f, true},
        {TEXT("Rifle_Strafe_Left"), {700, 500, 0}, -FVector::RightVector, 0.f, true},
        {TEXT("Rifle_Strafe_Right"), {700, -500, 0}, FVector::RightVector, 0.f, true},
        {TEXT("Rifle_Crouch"), {-500, 700, 0}, FVector::ForwardVector, 0.f, true, true}
    };

    struct FAudioObservations
    {
        FCriticalSection Mutex;
        TSet<uint32> Instances;
        int32 Attenuated = 0;
        int32 WrongWorld = 0;
        double MaxListenerError = 0.;
        FString Events;
    };

    struct FWaveRouting
    {
        TStrongObjectPtr<USoundWave> Wave;
        TStrongObjectPtr<USoundSubmixBase> Original;
        explicit FWaveRouting(USoundWave* InWave) : Wave(InWave), Original(InWave->SoundSubmixObject) {}
    };

    class FFlow : public IAutomationLatentCommand
    {
    public:
        FFlow(FAutomationTestBase* InTest, bool bInListen)
            : Test(InTest), bListen(bInListen), Started(FPlatformTime::Seconds())
        {
            OriginalUnfocusedVolume = FApp::GetUnfocusedVolumeMultiplier();
            FApp::SetUnfocusedVolumeMultiplier(1.f);
            NeverMute = IConsoleManager::Get().FindConsoleVariable(TEXT("au.NeverMuteNonRealtimeAudioDevices"));
            OriginalNeverMute = NeverMute->GetInt();
            NeverMute->Set(1, ECVF_SetByCode);
        }

        ~FFlow() override
        {
            if (bRecording && Device.IsValid())
            {
                float Channels = 0, Rate = 0;
                Device->StopRecording(Submix.Get(), Channels, Rate);
            }
            for (FWaveRouting& Routing : Waves) Routing.Wave->SoundSubmixObject = Routing.Original.Get();
            if (Device.IsValid() && Submix.IsValid()) Device->UnregisterSoundSubmix(Submix.Get(), false);
            FAudioCommandFence Fence;
            Fence.BeginFence();
            Fence.Wait();
            FApp::SetUnfocusedVolumeMultiplier(OriginalUnfocusedVolume);
            NeverMute->Set(OriginalNeverMute, ECVF_SetByCode);
        }

        bool Update() override
        {
            if (FPlatformTime::Seconds() - Started > 240.) return Fail(TEXT("Timed out waiting for multiplayer audio verification"));
            UWorld* Server = nullptr;
            TArray<AShooterPlayerController*> Viewers;
            for (const FWorldContext& Context : GEngine->GetWorldContexts())
            {
                UWorld* World = Context.World();
                if (!World || Context.WorldType != EWorldType::PIE) continue;
                if (World->GetNetMode() == (bListen ? NM_ListenServer : NM_DedicatedServer)) Server = World;
                ULocalPlayer* LP = World->GetGameInstance() ? World->GetGameInstance()->GetFirstGamePlayer() : nullptr;
                auto* PC = LP ? Cast<AShooterPlayerController>(LP->GetPlayerController(World)) : nullptr;
                auto* Pawn = PC ? Cast<AShooterCharacter>(PC->GetPawn()) : nullptr;
                UCombatComponent* Combat = UCombatComponent::FindCombatComponent(Pawn);
                if (Pawn && Combat && Combat->CurrentWeapon && Combat->Inventory.Num() == 2) Viewers.Add(PC);
            }
            if (!Server || Viewers.Num() != 2) return false;
            auto* Mode = Server->GetAuthGameMode<AShooterGameModeBase>();
            if (!Mode || Mode->MatchStatus != EMatchStatus::Match) return false;

            if (Phase == 0)
            {
                // Keep the test map active while collecting all movement cases.
                FCountdownTimerHandle* MatchTimer = FindFProperty<FStructProperty>(Mode->GetClass(), TEXT("MatchTimer"))->ContainerPtrToValuePtr<FCountdownTimerHandle>(Mode);
                Server->GetTimerManager().PauseTimer(MatchTimer->TimerFinishedHandle);
                Server->GetTimerManager().PauseTimer(MatchTimer->TimerUpdateHandle);
                // A client listens in both topologies. On a listen server the host runs.
                if (bListen && Viewers[0]->GetNetMode() != NM_Client) Swap(Viewers[0], Viewers[1]);
                Listener = Viewers[0];
                Runner = Viewers[1];
                // Network client travel replaces the initial PIE audio device.
                // Install the capture device only after arriving in the match.
                FAudioDeviceParams AudioParams;
                AudioParams.AssociatedWorld = Listener->GetWorld();
                AudioParams.Scope = EAudioDeviceScope::Unique;
                AudioParams.bIsNonRealtime = true;
                AudioParams.BufferSizeOverride = 256;
                AudioParams.NumBuffersOverride = 2;
                Device = GEngine->GetAudioDeviceManager()->RequestAudioDevice(AudioParams);
                Listener->GetWorld()->SetAudioDevice(Device);
                Runner->GetWorld()->GetAudioDevice()->SetTransientPrimaryVolume(0.f);
                if (!Device.IsValid() || !Device->IsNonRealtime()) return Fail(TEXT("Missing isolated non-realtime listener audio mixer"));
                Test->TestTrue(TEXT("Listener has a different audio device from the moving player's owner"),
                    Device.GetDeviceID() != Runner->GetWorld()->GetAudioDevice().GetDeviceID());
                Submix.Reset(NewObject<USoundSubmix>(GetTransientPackage()));
                Submix->bAutoDisable = false;
                for (int32 Index = 1; Index <= 11; ++Index)
                {
                    const FString Path = FString::Printf(TEXT("/Game/Audio/SoundWaves/Foley/SFX_Footstep_BaseLayer_%02d"), Index);
                    USoundWave* Wave = LoadObject<USoundWave>(nullptr, *Path);
                    if (!Wave) return Fail(TEXT("A footstep wave could not be loaded"));
                    Waves.Emplace(Wave);
                    Wave->SoundSubmixObject = Submix.Get();
                }
                Device->RegisterSoundSubmix(Submix.Get(), true);
                for (const FWorldContext& Context : GEngine->GetWorldContexts())
                {
                    UWorld* World = Context.World();
                    if (!World || Context.WorldType != EWorldType::PIE) continue;
                    FActorSpawnParameters FloorParams;
                    FloorParams.Name = TEXT("FootstepVerificationFloor");
                    AActor* Floor = World->SpawnActor<AActor>(FloorParams);
                    Floor->SetNetAddressable();
                    UBoxComponent* Box = NewObject<UBoxComponent>(Floor, TEXT("FloorCollision"));
                    Box->SetNetAddressable();
                    Box->SetMobility(EComponentMobility::Static);
                    Floor->SetRootComponent(Box);
                    Box->SetBoxExtent(FVector(20000, 20000, 50));
                    Box->SetCollisionProfileName(TEXT("BlockAll"));
                    Box->SetCanEverAffectNavigation(false);
                    Floor->SetActorLocation(FVector(0, 0, 10000));
                    Box->RegisterComponent();
                }
                Folder = FPaths::ProjectSavedDir() / TEXT("FootstepVerification-20261017") / (bListen ? TEXT("Listen") : TEXT("Dedicated"));
                IFileManager::Get().MakeDirectory(*Folder, true);
                Csv = TEXT("case,seconds,channels,sample_rate,rms,peak,left_rms,right_rms,stereo_difference_rms,sound_instances,attenuated_instances,wrong_world_instances,listener_max_speed,remote_max_speed,min_distance_cm,max_distance_cm,remote_yaw\n");
                StartScenario(Server);
                return false;
            }

            AShooterCharacter* RunnerPawn = Cast<AShooterCharacter>(Runner->GetPawn());
            AShooterCharacter* ListenerPawn = Cast<AShooterCharacter>(Listener->GetPawn());
            AShooterCharacter* RemotePawn = FindPawn(Listener->GetWorld(), RunnerPawn);
            if (!RunnerPawn || !ListenerPawn || !RemotePawn) return Fail(TEXT("A test player disappeared"));
            // The viewport retains its original real-time device. Mirror its
            // normal listener update onto this world's isolated recorder.
            FVector ListenerLocation, ListenerFront, ListenerRight;
            Listener->GetAudioListenerPosition(ListenerLocation, ListenerFront, ListenerRight);
            FTransform ListenerTransform(FRotationMatrix::MakeFromXY(ListenerFront, ListenerRight));
            ListenerTransform.SetTranslation(ListenerLocation);
            Device->SetListener(Listener->GetWorld(), 0, ListenerTransform, Listener->GetWorld()->GetDeltaSeconds());
            const FScenario& Scenario = Scenarios[Case];
            UCombatComponent* Combat = UCombatComponent::FindCombatComponent(RunnerPawn);
            const double Elapsed = Server->GetTimeSeconds() - PhaseTime;
            if (Phase == 1)
            {
                if (Elapsed < 1.2 || Combat->CurrentWeapon->GetWeaponState() != EWeaponState::Idle) return false;
                if ((Combat->CurrentWeapon->FireType == EFireType::Auto) != Scenario.bRifle) return false;
                Phase = 2;
                PhaseTime = Server->GetTimeSeconds();
            }
            else if (Phase == 2 && Elapsed >= 0.4)
            {
                Observations = MakeShared<FAudioObservations, ESPMode::ThreadSafe>();
                ListenerMaxSpeed = RemoteMaxSpeed = 0.;
                MinDistance = TNumericLimits<double>::Max();
                MaxDistance = 0.;
                Device->StartRecording(Submix.Get(), 3.5f);
                bRecording = true;
                Phase = 3;
                PhaseTime = Server->GetTimeSeconds();
            }
            else if (Phase == 3)
            {
                ListenerMaxSpeed = FMath::Max(ListenerMaxSpeed, ListenerPawn->GetVelocity().Size());
                RemoteMaxSpeed = FMath::Max(RemoteMaxSpeed, RemotePawn->GetVelocity().Size2D());
                const double Distance = FVector::Distance(ListenerPawn->GetActorLocation(), RemotePawn->GetActorLocation());
                MinDistance = FMath::Min(MinDistance, Distance);
                MaxDistance = FMath::Max(MaxDistance, Distance);
                ObserveSounds(Listener->GetWorld()->GetUniqueID(), ListenerLocation);
                if (Elapsed >= 3.)
                {
                    SaveRecording(RemotePawn);
                    ++Case;
                    if (Case >= UE_ARRAY_COUNT(Scenarios))
                    {
                        Test->TestTrue(TEXT("Footsteps become quieter at long range"), FarPeak < NearPeak * 0.5);
                        FFileHelper::SaveStringToFile(Csv, *(Folder / TEXT("Measurements.csv")));
                        GEditor->RequestEndPlayMap();
                        return true;
                    }
                    StartScenario(Server);
                    return false;
                }
            }
            if (Phase >= 2) RunnerPawn->AddMovementInput(Scenario.Direction, 1.f, true);
            return false;
        }

    private:
        AShooterCharacter* FindPawn(UWorld* World, AShooterCharacter* Reference) const
        {
            if (!Reference || !Reference->GetPlayerState()) return nullptr;
            for (TActorIterator<AShooterCharacter> It(World); It; ++It)
                if (It->GetPlayerState() && It->GetPlayerState()->GetPlayerId() == Reference->GetPlayerState()->GetPlayerId()) return *It;
            return nullptr;
        }

        void StartScenario(UWorld* Server)
        {
            const FScenario& Scenario = Scenarios[Case];
            AShooterCharacter* RunnerPawn = CastChecked<AShooterCharacter>(Runner->GetPawn());
            AShooterCharacter* ListenerPawn = CastChecked<AShooterCharacter>(Listener->GetPawn());
            Runner->SetControlRotation(FRotator(0, Scenario.Yaw, 0));
            Listener->SetControlRotation(FRotator::ZeroRotator);
            for (const FWorldContext& Context : GEngine->GetWorldContexts())
            {
                UWorld* World = Context.World();
                if (!World || Context.WorldType != EWorldType::PIE) continue;
                for (AShooterCharacter* Reference : {RunnerPawn, ListenerPawn})
                {
                    AShooterCharacter* Pawn = FindPawn(World, Reference);
                    if (!Pawn) continue;
                    Pawn->GetCharacterMovement()->StopMovementImmediately();
                    Pawn->ConsumeMovementInputVector();
                    Pawn->GetCharacterMovement()->SetMovementMode(MOVE_Walking);
                    const bool bRunner = Reference == RunnerPawn;
                    Pawn->SetActorLocation((bRunner ? Scenario.Start : FVector::ZeroVector) + FVector(0, 0, 10150), false, nullptr, ETeleportType::TeleportPhysics);
                    Pawn->SetActorRotation(FRotator(0, bRunner ? Scenario.Yaw : 0.f, 0));
                    Pawn->ForceNetUpdate();
                }
            }
            RunnerPawn->GetCharacterMovement()->bWantsToCrouch = Scenario.bCrouch;
            UCombatComponent* Combat = UCombatComponent::FindCombatComponent(RunnerPawn);
            if ((Combat->CurrentWeapon->FireType == EFireType::Auto) != Scenario.bRifle) Combat->Initiate_CycleWeapon();
            Phase = 1;
            PhaseTime = Server->GetTimeSeconds();
            UE_LOG(LogTemp, Display, TEXT("Footstep verification: %s %s"), bListen ? TEXT("Listen") : TEXT("Dedicated"), Scenario.Name);
        }

        void ObserveSounds(uint32 ExpectedWorld, FVector ExpectedListener)
        {
            TArray<const USoundBase*> Sounds;
            for (const FWaveRouting& Routing : Waves) Sounds.Add(Routing.Wave.Get());
            auto State = Observations;
            FAudioDeviceHandle AudioDevice = Device;
            FAudioThread::RunCommandOnAudioThread([State, AudioDevice, Sounds, ExpectedWorld, ExpectedListener]()
            {
                FScopeLock Lock(&State->Mutex);
                FVector ActualListener;
                State->MaxListenerError = FMath::Max(State->MaxListenerError,
                    AudioDevice->GetListenerPosition(0, ActualListener, false) ? FVector::Distance(ActualListener, ExpectedListener) : 1.e9);
                for (const FActiveSound* Sound : AudioDevice->GetActiveSounds())
                {
                    if (!Sounds.Contains(Sound->GetSound()) || State->Instances.Contains(Sound->GetInstanceID())) continue;
                    State->Instances.Add(Sound->GetInstanceID());
                    State->Attenuated += Sound->bHasAttenuationSettings ? 1 : 0;
                    State->WrongWorld += Sound->GetWorldID() != ExpectedWorld ? 1 : 0;
                    State->Events += FString::Printf(TEXT("%u,%s,%u,%d,%s\n"), Sound->GetInstanceID(), *Sound->GetSound()->GetName(),
                        Sound->GetWorldID(), int32(Sound->bHasAttenuationSettings), *Sound->Transform.GetLocation().ToString());
                }
            });
        }

        void SaveRecording(AShooterCharacter* RemotePawn)
        {
            FAudioCommandFence Fence;
            Fence.BeginFence();
            Fence.Wait();
            float Channels = 0, Rate = 0;
            const Audio::FAlignedFloatBuffer& Buffer = Device->StopRecording(Submix.Get(), Channels, Rate);
            bRecording = false;
            const FScenario& Scenario = Scenarios[Case];
            double Sum = 0., Peak = 0., Left = 0., Right = 0., Diff = 0.;
            TArray<int16> PCM;
            PCM.Reserve(Buffer.Num());
            for (int32 Index = 0; Index < Buffer.Num(); ++Index)
            {
                const double Value = Buffer[Index];
                Sum += Value * Value;
                Peak = FMath::Max(Peak, FMath::Abs(Value));
                PCM.Add(int16(FMath::RoundToInt(FMath::Clamp(Value, -1., 1.) * 32767.)));
                if (Channels == 2 && Index % 2 == 0 && Index + 1 < Buffer.Num())
                {
                    Left += Value * Value;
                    Right += double(Buffer[Index + 1]) * Buffer[Index + 1];
                    Diff += FMath::Square(Value - Buffer[Index + 1]);
                }
            }
            const double RMS = FMath::Sqrt(Sum / FMath::Max(1, Buffer.Num()));
            const double Frames = FMath::Max(1., double(Buffer.Num()) / FMath::Max(1.f, Channels));
            Left = FMath::Sqrt(Left / Frames);
            Right = FMath::Sqrt(Right / Frames);
            Diff = FMath::Sqrt(Diff / Frames);
            FScopeLock Lock(&Observations->Mutex);
            Csv += FString::Printf(TEXT("%s,%.4f,%.0f,%.0f,%.9f,%.9f,%.9f,%.9f,%.9f,%d,%d,%d,%.3f,%.3f,%.1f,%.1f,%.1f\n"),
                Scenario.Name, Frames / FMath::Max(1.f, Rate), Channels, Rate, RMS, Peak, Left, Right, Diff,
                Observations->Instances.Num(), Observations->Attenuated, Observations->WrongWorld, ListenerMaxSpeed, RemoteMaxSpeed,
                MinDistance, MaxDistance, RemotePawn->GetActorRotation().Yaw);
            UE_LOG(LogTemp, Display, TEXT("Footstep result: %s rms=%.6f peak=%.6f L=%.6f R=%.6f events=%d attenuation=%d remoteSpeed=%.1f"),
                Scenario.Name, RMS, Peak, Left, Right, Observations->Instances.Num(), Observations->Attenuated, RemoteMaxSpeed);
            Test->TestTrue(FString(Scenario.Name) + TEXT(": valid stereo PCM capture"), Channels == 2 && Rate > 0 && Frames > Rate * 2.8);
            Test->TestTrue(FString(Scenario.Name) + TEXT(": listener stayed stationary"), ListenerMaxSpeed < 1.);
            Test->TestEqual(FString(Scenario.Name) + TEXT(": audio originates only in the listener world"), Observations->WrongWorld, 0);
            Test->TestTrue(FString(Scenario.Name) + TEXT(": recording listener matches the player camera"), Observations->MaxListenerError < 1.);
            if (Scenario.Direction.IsZero()) Test->TestTrue(TEXT("Stationary baseline has no footsteps"), Peak < 0.00001 && Observations->Instances.IsEmpty());
            else
            {
                Test->TestTrue(FString(Scenario.Name) + TEXT(": replicated remote pawn really moved"), RemoteMaxSpeed > 50.);
                if (!Scenario.bCrouch) Test->TestTrue(FString(Scenario.Name) + TEXT(": other player produces audible footsteps"), Peak > 0.0001 && !Observations->Instances.IsEmpty());
            }
            if (Case == 1)
            {
                NearPeak = Peak;
                Test->TestTrue(TEXT("Footsteps on the listener's right have directional stereo output"), Right > Left * 1.05);
                Test->TestTrue(TEXT("Active footstep sounds have attenuation settings"), Observations->Attenuated > 0);
            }
            if (Case == 2) Test->TestTrue(TEXT("Footsteps on the listener's left have directional stereo output"), Left > Right * 1.05);
            if (Case == 6) FarPeak = Peak;
            if (Channels > 0 && Rate > 0 && !PCM.IsEmpty())
            {
                TArray<uint8> Wav;
                SerializeWaveFile(Wav, reinterpret_cast<const uint8*>(PCM.GetData()), PCM.Num() * sizeof(int16), int32(Channels), int32(Rate));
                Test->TestTrue(TEXT("Saved listener audio WAV"), FFileHelper::SaveArrayToFile(Wav, *(Folder / (FString(Scenario.Name) + TEXT(".wav")))));
            }
            FFileHelper::SaveStringToFile(Observations->Events, *(Folder / (FString(Scenario.Name) + TEXT("-sources.csv"))));
            FFileHelper::SaveStringToFile(Csv, *(Folder / TEXT("Measurements.csv")));
        }

        bool Fail(const TCHAR* Message)
        {
            Test->AddError(Message);
            GEditor->RequestEndPlayMap();
            return true;
        }

        FAutomationTestBase* Test;
        IConsoleVariable* NeverMute = nullptr;
        int32 OriginalNeverMute = 0;
        float OriginalUnfocusedVolume = 0.f;
        bool bListen;
        double Started;
        int32 Phase = 0, Case = 0;
        double PhaseTime = 0., ListenerMaxSpeed = 0., RemoteMaxSpeed = 0., MinDistance = 0., MaxDistance = 0.;
        double NearPeak = 0., FarPeak = 0.;
        bool bRecording = false;
        TWeakObjectPtr<AShooterPlayerController> Listener, Runner;
        FAudioDeviceHandle Device;
        TStrongObjectPtr<USoundSubmix> Submix;
        TArray<FWaveRouting> Waves;
        TSharedPtr<FAudioObservations, ESPMode::ThreadSafe> Observations;
        FString Folder, Csv;
    };

    bool Run(FAutomationTestBase* Test, bool bListen)
    {
        if (!FParse::Param(FCommandLine::Get(), TEXT("FootstepNetworkPIE")))
        {
            Test->AddInfo(TEXT("Footstep audio capture requires -FootstepNetworkPIE; omit -nosound and -NullRHI."));
            return true;
        }
        if (FParse::Param(FCommandLine::Get(), TEXT("nosound")) || FParse::Param(FCommandLine::Get(), TEXT("NullRHI")))
        {
            Test->AddError(TEXT("Footstep verification needs rendering, animation, and enabled audio."));
            return false;
        }
        FRequestPlaySessionParams Params;
        Params.EditorPlaySettings = DuplicateObject<ULevelEditorPlaySettings>(GetMutableDefault<ULevelEditorPlaySettings>(), GetTransientPackage());
        Params.EditorPlaySettings->SetPlayNetMode(bListen ? EPlayNetMode::PIE_ListenServer : EPlayNetMode::PIE_Client);
        Params.EditorPlaySettings->SetPlayNumberOfClients(2);
        Params.EditorPlaySettings->SetRunUnderOneProcess(true);
        Params.EditorPlaySettings->bLaunchSeparateServer = false;
        FindFProperty<FBoolProperty>(ULevelEditorPlaySettings::StaticClass(), TEXT("CreateAudioDeviceForEveryPlayer"))->SetPropertyValue_InContainer(Params.EditorPlaySettings, true);
        Params.EditorPlaySettings->SoloAudioInFirstPIEClient = false;
        Params.EditorPlaySettings->bUseNonRealtimeAudioDevice = false;
        Params.EditorPlaySettings->EnableGameSound = true;
        Params.EditorPlaySettings->NewWindowWidth = 640;
        Params.EditorPlaySettings->NewWindowHeight = 360;
        Params.GlobalMapOverride = TEXT("/Game/ThirdPerson/Maps/ThirdPersonMap");
        Params.bAllowOnlineSubsystem = false;
        GEditor->RequestPlaySession(Params);
        ADD_LATENT_AUTOMATION_COMMAND(FFlow(Test, bListen));
        ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(1.f));
        return true;
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFootstepDedicated, "FPSTemplate.Footsteps.DedicatedPIE", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FFootstepDedicated::RunTest(const FString& Parameters) { return FootstepPIE::Run(this, false); }
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFootstepListen, "FPSTemplate.Footsteps.ListenPIE", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FFootstepListen::RunTest(const FString& Parameters) { return FootstepPIE::Run(this, true); }

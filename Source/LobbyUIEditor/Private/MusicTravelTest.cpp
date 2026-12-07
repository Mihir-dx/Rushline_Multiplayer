#include "Misc/AutomationTest.h"
#include "Components/AudioComponent.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Misc/ScopeExit.h"
#include "Settings/RushlineMusicSubsystem.h"
#include "Sound/SoundWaveProcedural.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRushlineMusicTravelTest, "Rushline.Audio.MusicTravel",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRushlineMusicTravelTest::RunTest(const FString& Parameters)
{
    auto* Instance = NewObject<UGameInstance>(GEngine);
    Instance->InitializeStandalone();
    UWorld* Match = Instance->GetWorld();
    ON_SCOPE_EXIT { Instance->Shutdown(); Match->DestroyWorld(false); GEngine->DestroyWorldContext(Match); };
    auto* Music = Instance->GetSubsystem<URushlineMusicSubsystem>();
    if (!TestNotNull(TEXT("Music subsystem"), Music) || !TestNotNull(TEXT("Installed library"), Music->Library.Get())) return false;
    auto* Settings = DuplicateObject(Music->Library.Get(), Music);
    Music->Library = Settings;
    auto* Menu = LoadObject<UWorld>(nullptr, TEXT("/Game/Maps/StartupMap.StartupMap"));
    auto* Lobby = LoadObject<UWorld>(nullptr, TEXT("/Game/ThirdPerson/Maps/Lobby.Lobby"));
    auto* Transition = Settings->TransitionMap.LoadSynchronous();
    if (!TestNotNull(TEXT("Menu"), Menu) || !TestNotNull(TEXT("Lobby"), Lobby) || !TestNotNull(TEXT("Transition"), Transition)) return false;
    Music->EnterWorld(*Menu);
    TestTrue(TEXT("Menu requests its loop"), Music->bWantsPlayback && !Music->bMatchWorld);
    auto MakeTone = [Music]()
    {
        auto* Tone = NewObject<USoundWaveProcedural>(Music);
        Tone->SetSampleRate(48000);
        Tone->NumChannels = 1;
        Tone->Duration = INDEFINITELY_LOOPING_DURATION;
        TArray<int16> Samples;
        Samples.SetNumUninitialized(48000);
        for (int32 Index = 0; Index < Samples.Num(); ++Index)
            Samples[Index] = int16(300.f * FMath::Sin(Index * 2.f * PI * 220.f / 48000.f));
        Tone->QueueAudio(reinterpret_cast<uint8*>(Samples.GetData()), Samples.Num() * sizeof(int16));
        return Tone;
    };
    Settings->MenuMusic = MakeTone();
    Settings->GameplayMusic = MakeTone();
    Music->EnterWorld(*Lobby);
    auto* MenuPlayer = Music->Player.Get();
    if (!TestNotNull(TEXT("Menu loop starts in lobby"), MenuPlayer)) return false;
    Music->EnterWorld(*Transition);
    Music->EnterWorld(*Menu);
    TestTrue(TEXT("Menu and lobby share one voice through travel"), Music->Player == MenuPlayer && !Music->bFadingOut);
    Music->EnterWorld(*Match);
    TestTrue(TEXT("Waiting phase fades outgoing loop"), Music->bFadingOut && !Music->bWantsPlayback);
    // Deliver fade completion deterministically through the component's delegate.
    MenuPlayer->Stop();
    MenuPlayer->OnAudioFinishedNative.Broadcast(MenuPlayer);
    TestNull(TEXT("Countdown is silent"), Music->Player.Get());
    Music->SetMatchPlayable(*Match, true);
    auto* MatchPlayer = Music->Player.Get();
    if (!TestNotNull(TEXT("Input enable starts gameplay audio"), MatchPlayer)) return false;
    TestTrue(TEXT("Gameplay track routed to Music class"), MatchPlayer->Sound == Settings->GameplayMusic.Get() && MatchPlayer->SoundClassOverride == Music->MusicClass);
    Music->SetMatchPlayable(*Match, true);
    TestTrue(TEXT("Repeated enable preserves playback"), Music->Player == MatchPlayer);
    Music->SetMatchPlayable(*Match, false);
    TestTrue(TEXT("Match end fades gameplay"), Music->bFadingOut);
    return true;
}

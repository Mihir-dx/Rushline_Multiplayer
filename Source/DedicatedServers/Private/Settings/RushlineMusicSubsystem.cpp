#include "Settings/RushlineMusicSubsystem.h"
#include "Components/AudioComponent.h"
#include "Engine/AssetManager.h"
#include "Engine/StreamableManager.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundClass.h"
#include "Sound/SoundBase.h"
#include "UObject/ConstructorHelpers.h"

URushlineMusicSubsystem::URushlineMusicSubsystem()
{
#if !UE_SERVER
    if (!IsRunningDedicatedServer())
    {
        static ConstructorHelpers::FObjectFinderOptional<URushlineMusicLibrary> Settings(TEXT("/Game/Audio/Music/DA_RushlineMusic"));
        static ConstructorHelpers::FObjectFinder<USoundClass> Class(TEXT("/Game/Audio/Classes/Music"));
        Library = Settings.Get();
        MusicClass = Class.Object;
    }
#endif
}

bool URushlineMusicSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
    return !IsRunningDedicatedServer() && Super::ShouldCreateSubsystem(Outer);
}

void URushlineMusicSubsystem::EnterWorld(UWorld& World)
{
    if (!Library || World.IsNetMode(NM_DedicatedServer) || Destination.Get() == &World) return;
    const FString Map = UWorld::RemovePIEPrefix(World.GetOutermost()->GetName());
    if (Map == Library->TransitionMap.ToSoftObjectPath().GetLongPackageName()) return;
    Destination = &World;
    bMatchWorld = !Library->MenuAndLobbyMaps.ContainsByPredicate([&Map](const TSoftObjectPtr<UWorld>& Entry)
    {
        return Entry.ToSoftObjectPath().GetLongPackageName() == Map;
    });
    bWantsPlayback = !bMatchWorld;
    const auto NextTrack = bMatchWorld ? Library->GameplayMusic : Library->MenuMusic;
    if (Track != NextTrack)
    {
        if (Load) Load->CancelHandle();
        Load.Reset();
        Track = NextTrack;
    }
    if (!Track.IsNull() && !Track.IsValid() && !Load)
    {
        Load = UAssetManager::GetStreamableManager().RequestAsyncLoad(Track.ToSoftObjectPath(),
            FStreamableDelegate::CreateUObject(this, &ThisClass::Reconcile));
    }
    Reconcile();
}

void URushlineMusicSubsystem::SetMatchPlayable(UWorld& World, bool bPlayable)
{
    EnterWorld(World);
    if (Destination.Get() != &World || !bMatchWorld || bWantsPlayback == bPlayable) return;
    bWantsPlayback = bPlayable;
    Reconcile();
}

void URushlineMusicSubsystem::Reconcile()
{
    USoundBase* Wanted = bWantsPlayback ? Track.Get() : nullptr;
    if (Player)
    {
        if (!bFadingOut && Player->Sound != Wanted)
        {
            bFadingOut = true;
            Player->FadeOut(Library->FadeSeconds, 0.f);
        }
        return;
    }
    UWorld* World = Destination.Get();
    if (!Wanted || !World || World->bIsTearingDown || !MusicClass) return;
    Player = UGameplayStatics::CreateSound2D(World, Wanted, 1.f, 1.f, 0.f, nullptr, true, true);
    if (!Player) return;
    Player->SoundClassOverride = MusicClass;
    Player->OnAudioFinishedNative.AddUObject(this, &ThisClass::PlaybackFinished);
    Player->FadeIn(Library->FadeSeconds);
}

void URushlineMusicSubsystem::PlaybackFinished(UAudioComponent* Finished)
{
    if (Player != Finished) return;
    Player = nullptr;
    const bool bSwitching = bFadingOut;
    bFadingOut = false;
    if (bSwitching) Reconcile();
}

void URushlineMusicSubsystem::Deinitialize()
{
    if (Load) Load->CancelHandle();
    Load.Reset();
    if (Player)
    {
        Player->OnAudioFinishedNative.RemoveAll(this);
        Player->Stop();
        Player = nullptr;
    }
    Super::Deinitialize();
}

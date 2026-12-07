#include "Settings/RushlineAudioSubsystem.h"
#include "Settings/RushlineMusicSubsystem.h"
#include "Engine/GameInstance.h"
#include "Settings/RushlineUserSettings.h"
#include "AudioModulationStatics.h"
#include "Engine/World.h"
#include "SoundControlBus.h"
#include "SoundControlBusMix.h"
#include "UObject/ConstructorHelpers.h"

URushlineAudioSubsystem::URushlineAudioSubsystem()
{
#if !UE_SERVER
    // Hard references also retain the bus/parameter dependencies when cooking.
    static ConstructorHelpers::FObjectFinder<USoundControlBus> Master(TEXT("/Game/Audio/Modulation/ControlBuses/CB_Main"));
    static ConstructorHelpers::FObjectFinder<USoundControlBus> Music(TEXT("/Game/Audio/Modulation/ControlBuses/CB_Music"));
    static ConstructorHelpers::FObjectFinder<USoundControlBus> SFX(TEXT("/Game/Audio/Modulation/ControlBuses/CB_SFX"));
    static ConstructorHelpers::FObjectFinder<USoundControlBus> UI(TEXT("/Game/Audio/Modulation/ControlBuses/CB_UI"));
    MasterBus = Master.Object;
    MusicBus = Music.Object;
    SFXBus = SFX.Object;
    UIBus = UI.Object;
#endif
}

bool URushlineAudioSubsystem::DoesSupportWorldType(EWorldType::Type Type) const
{
    return !IsRunningDedicatedServer() && (Type == EWorldType::Game || Type == EWorldType::PIE);
}

void URushlineAudioSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
    Super::OnWorldBeginPlay(InWorld);
    if (InWorld.IsNetMode(NM_DedicatedServer)) return;
    Settings = URushlineUserSettings::GetRushlineUserSettings();
    if (Settings) Settings->OnAudioPreferencesChanged.AddUniqueDynamic(this, &ThisClass::ApplyAudioPreferences);
    ApplyAudioPreferences();
    if (auto* GI = InWorld.GetGameInstance())
        if (auto* Music = GI->GetSubsystem<URushlineMusicSubsystem>()) Music->EnterWorld(InWorld);
}

void URushlineAudioSubsystem::ApplyAudioPreferences()
{
    if (!Settings || GetWorld()->IsNetMode(NM_DedicatedServer) || !GetWorld()->GetAudioDevice().IsValid()) return;
    if (!ensure(MasterBus && MusicBus && SFXBus && UIBus)) return;
    const FRushlinePreferences Values = Settings->GetAudioPreferences();
    TArray<FSoundControlBusMixStage> Stages;
    Stages.Emplace(MasterBus, Values.MasterVolume);
    Stages.Emplace(MusicBus, Values.MusicVolume);
    Stages.Emplace(SFXBus, Values.SFXVolume);
    Stages.Emplace(UIBus, Values.UIVolume);
    for (auto& Stage : Stages)
    {
        Stage.Value.AttackTime = .02f;
        Stage.Value.ReleaseTime = 0.f;
    }
    if (!UserMix) UserMix = NewObject<USoundControlBusMix>(this, TEXT("RushlineUserMix"));
    // This transient mix adds UI without changing the existing content mixes.
    // Use bus identities: UI and SFX currently share an address in saved assets.
    UserMix->MixStages = Stages;
    if (!IsMixActive()) UAudioModulationStatics::ActivateBusMix(this, UserMix);
    else UAudioModulationStatics::UpdateMix(this, UserMix, Stages, .02f);
}

bool URushlineAudioSubsystem::IsMixActive() const
{
    return UserMix && UAudioModulationStatics::IsControlBusMixActive(this, UserMix);
}

void URushlineAudioSubsystem::Deinitialize()
{
    if (Settings) Settings->OnAudioPreferencesChanged.RemoveDynamic(this, &ThisClass::ApplyAudioPreferences);
    if (UserMix) UAudioModulationStatics::DeactivateBusMix(this, UserMix);
    UserMix = nullptr;
    Settings = nullptr;
    Super::Deinitialize();
}

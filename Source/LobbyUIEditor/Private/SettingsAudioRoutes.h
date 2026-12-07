#pragma once
#include "CoreMinimal.h"

namespace SettingsAudio
{
    struct FRoute { FString Path; const TCHAR* Category; };
    inline TArray<FRoute> Routes()
    {
        TArray<FRoute> Result = {
            {TEXT("/Game/Audio/MetaSounds/sfx_PlayerDeath"), TEXT("SFX")},
            {TEXT("/Game/Audio/MetaSounds/sfx_AmmoPickup"), TEXT("SFX")},
            {TEXT("/Game/Audio/Sounds/SFX/Lyra_KillingSpree_02"), TEXT("SFX")},
            {TEXT("/Game/Audio/Sounds/SFX/Lyra_Plyr_Spawn_01"), TEXT("SFX")},
            {TEXT("/Game/Audio/Sounds/Impacts/Launchpad"), TEXT("SFX")},
            {TEXT("/Game/DedicatedServers/SoundsSFX/Gentle_click__soothing_and_calm"), TEXT("UI")},
            {TEXT("/Game/DedicatedServers/SoundsSFX/Mobile_button_tap__quick_and_responsive"), TEXT("UI")},
            {TEXT("/Game/Audio/Sounds/Weapons/Pistol/MSS_Weapons_Pistol_Fire"), TEXT("SFX")},
            {TEXT("/Game/Audio/Sounds/Weapons/Rifle/MSS_Weapons_Rifle_Fire"), TEXT("SFX")},
            {TEXT("/Game/Weapons/Shotgun/Sounds/MSS_Weapons_Shotgun_Fire"), TEXT("SFX")},
            {TEXT("/Game/Audio/Sounds/Weapons/Pistol/Weapons_Pistol_ClipIn_01"), TEXT("SFX")},
            {TEXT("/Game/Audio/Sounds/Weapons/Rifle/Weapons_Rifle_ClipIn_01"), TEXT("SFX")}
        };
        for (int32 Index = 1; Index <= 11; ++Index)
            Result.Add({FString::Printf(TEXT("/Game/Audio/SoundWaves/Foley/SFX_Footstep_BaseLayer_%02d"), Index), TEXT("SFX")});
        return Result;
    }
}

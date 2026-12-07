#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "RushlineAudioSubsystem.generated.h"

class USoundControlBus;
class USoundControlBusMix;
class URushlineUserSettings;

/** Each game world applies local preferences to its own audio device. */
UCLASS()
class DEDICATEDSERVERS_API URushlineAudioSubsystem : public UWorldSubsystem
{
    GENERATED_BODY()
public:
    URushlineAudioSubsystem();
    virtual void OnWorldBeginPlay(UWorld& InWorld) override;
    virtual void Deinitialize() override;
    /** Also usable after explicitly replacing a world's audio device. */
    UFUNCTION() void ApplyAudioPreferences();
    bool IsMixActive() const;
protected:
    virtual bool DoesSupportWorldType(EWorldType::Type Type) const override;
private:
    UPROPERTY() TObjectPtr<USoundControlBus> MasterBus;
    UPROPERTY() TObjectPtr<USoundControlBus> MusicBus;
    UPROPERTY() TObjectPtr<USoundControlBus> SFXBus;
    UPROPERTY() TObjectPtr<USoundControlBus> UIBus;
    UPROPERTY(Transient) TObjectPtr<USoundControlBusMix> UserMix;
    UPROPERTY(Transient) TObjectPtr<URushlineUserSettings> Settings;
};

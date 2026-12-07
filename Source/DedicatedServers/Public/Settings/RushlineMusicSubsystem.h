#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "RushlineMusicSubsystem.generated.h"

class USoundBase;
class USoundClass;
class UAudioComponent;
struct FStreamableHandle;

UCLASS(BlueprintType)
class DEDICATEDSERVERS_API URushlineMusicLibrary : public UDataAsset
{
    GENERATED_BODY()
public:
    /** Use a looping Sound Wave or a Sound Cue with a looping Wave Player. */
    UPROPERTY(EditAnywhere, Category="Music") TSoftObjectPtr<USoundBase> MenuMusic;
    UPROPERTY(EditAnywhere, Category="Music") TSoftObjectPtr<USoundBase> GameplayMusic;
    UPROPERTY(EditAnywhere, Category="Music") TArray<TSoftObjectPtr<UWorld>> MenuAndLobbyMaps;
    UPROPERTY(EditAnywhere, Category="Music") TSoftObjectPtr<UWorld> TransitionMap;
    UPROPERTY(EditAnywhere, Category="Music", meta=(ClampMin="0")) float FadeSeconds = 0.25f;
};

UCLASS()
class DEDICATEDSERVERS_API URushlineMusicSubsystem : public UGameInstanceSubsystem
{
    GENERATED_BODY()
public:
    URushlineMusicSubsystem();
    virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
    virtual void Deinitialize() override;
    void EnterWorld(UWorld& World);
    void SetMatchPlayable(UWorld& World, bool bPlayable);
private:
    friend class FRushlineMusicTravelTest;
    void Reconcile();
    void PlaybackFinished(UAudioComponent* Finished);
    UPROPERTY() TObjectPtr<URushlineMusicLibrary> Library;
    UPROPERTY() TObjectPtr<USoundClass> MusicClass;
    UPROPERTY(Transient) TObjectPtr<UAudioComponent> Player;
    TSharedPtr<FStreamableHandle> Load;
    TSoftObjectPtr<USoundBase> Track;
    TWeakObjectPtr<UWorld> Destination;
    bool bMatchWorld = false;
    bool bWantsPlayback = false;
    bool bFadingOut = false;
};

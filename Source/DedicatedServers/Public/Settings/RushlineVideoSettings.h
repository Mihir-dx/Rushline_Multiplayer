#pragma once
#include "CoreMinimal.h"
#include "Settings/RushlineUpscaling.h"
#include "RushlineVideoSettings.generated.h"

/** Confirmed display/quality state, mirrored to the engine's startup settings on save. */
USTRUCT(BlueprintType)
struct DEDICATEDSERVERS_API FRushlineVideoSettings
{
    GENERATED_BODY()
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FIntPoint Resolution = FIntPoint(1920, 1080);
    /** Matches EWindowMode: fullscreen, borderless, windowed. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 WindowMode = 1;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bVSync = false;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float GameplayFPS = 0.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float MenuFPS = 60.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float BackgroundFPS = 30.f;
    /** View distance, AA, shadows, GI, reflections, post processing, textures, effects, foliage, shading. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite) TArray<int32> Quality = {2,2,2,2,2,2,2,2,2,2};
    UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bMotionBlur = false;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FRushlineUpscalingSettings Upscaling;

    void Validate();
    void SetPreset(int32 Level);
    int32 GetPreset() const;
    float ResolveFrameRateLimit(bool bGameplay, bool bFocused) const;
    bool SameVideoMode(const FRushlineVideoSettings& Other) const;
    bool operator==(const FRushlineVideoSettings& Other) const;
};

#pragma once

#include "CoreMinimal.h"
#include "RushlineUpscaling.generated.h"

/** Stable on-disk values: Native TAA, TSR, FSR, DLSS. */
USTRUCT(BlueprintType)
struct DEDICATEDSERVERS_API FRushlineUpscalingSettings
{
    GENERATED_BODY()
    UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 Method = 2;
    /** Quality, Balanced, Performance, Ultra Performance, Native AA / DLAA. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 FSRQuality = 0;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 DLSSQuality = 0;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float TSRPercentage = 100.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float Sharpness = 0.f;
    void Validate();
    bool operator==(const FRushlineUpscalingSettings& Other) const;
};

struct DEDICATEDSERVERS_API FRushlineUpscalingCapabilities
{
    bool bFSR = false;
    bool bDLSS = false;
    FString FSRReason;
    FString DLSSReason;
    TArray<float> FSRPercentages;
    TArray<float> DLSSPercentages;
};

struct DEDICATEDSERVERS_API FRushlineUpscalingState
{
    int32 Method = 1;
    int32 Quality = 0;
    float Percentage = 100.f;
    FString Reason;
};

namespace RushlineUpscaling
{
    DEDICATEDSERVERS_API FRushlineUpscalingCapabilities Query(FIntPoint OutputSize);
    DEDICATEDSERVERS_API FRushlineUpscalingState Resolve(const FRushlineUpscalingSettings& Settings, const FRushlineUpscalingCapabilities& Capabilities);
    /** Game thread, after PostEngineInit. Never invoked for editor viewports or servers. */
    DEDICATEDSERVERS_API FRushlineUpscalingState Apply(const FRushlineUpscalingSettings& Settings, FIntPoint OutputSize);
    DEDICATEDSERVERS_API FText MethodName(int32 Method);
    DEDICATEDSERVERS_API FText QualityName(int32 Quality, int32 Method);
}

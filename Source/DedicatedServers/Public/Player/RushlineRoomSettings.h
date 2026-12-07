#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "RushlineRoomSettings.generated.h"

UCLASS(Config=Game, DefaultConfig, meta=(DisplayName="Rushline Room Service"))
class DEDICATEDSERVERS_API URushlineRoomSettings : public UDeveloperSettings
{
    GENERATED_BODY()
public:
    UPROPERTY(Config, EditAnywhere, Category="Service") FString Endpoint;
};

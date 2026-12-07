#pragma once
#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "RushlineSettingsUIConfig.generated.h"

class URushlineSettingsLauncher;
class URushlineTelemetry;

/** Asset selection is configurable in Project Settings, independently of local player preferences. */
UCLASS(Config=Game, DefaultConfig, meta=(DisplayName="Rushline Settings UI"))
class DEDICATEDSERVERS_API URushlineSettingsUIConfig : public UDeveloperSettings
{
    GENERATED_BODY()
public:
    UPROPERTY(Config, EditAnywhere, Category="Widgets") TSoftClassPtr<URushlineSettingsLauncher> LauncherClass;
    UPROPERTY(Config, EditAnywhere, Category="Widgets") TSoftClassPtr<URushlineSettingsLauncher> MatchLauncherClass;
    UPROPERTY(Config, EditAnywhere, Category="Widgets") TSoftClassPtr<URushlineTelemetry> TelemetryClass;
    virtual FName GetCategoryName() const override { return TEXT("Game"); }
};

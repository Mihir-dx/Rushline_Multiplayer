#pragma once
#include "CoreMinimal.h"
#include "InputModifiers.h"
#include "RushlineMouseSettingsModifier.generated.h"

/** Appended only to mouse look mappings, after the asset's axis modifiers. */
UCLASS()
class FPSTEMPLATE_API URushlineMouseSettingsModifier : public UInputModifier
{
    GENERATED_BODY()
public:
    virtual FInputActionValue ModifyRaw_Implementation(const UEnhancedPlayerInput* PlayerInput, FInputActionValue CurrentValue, float DeltaTime) override;
};

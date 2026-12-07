#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "ShooterTypes/DamageDirectionTypes.h"
#include "ShooterDamageDirectionStyle.generated.h"

class UShooterDamageDirectionMarkerWidget;

UCLASS(BlueprintType)
class FPSTEMPLATE_API UShooterDamageDirectionStyle : public UDataAsset
{
    GENERATED_BODY()
public:
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Damage Direction")
    TSubclassOf<UShooterDamageDirectionMarkerWidget> MarkerWidgetClass;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Damage Direction")
    FLinearColor MarkerTint = FLinearColor::White;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Damage Direction")
    FDamageDirectionSettings Presentation;
};

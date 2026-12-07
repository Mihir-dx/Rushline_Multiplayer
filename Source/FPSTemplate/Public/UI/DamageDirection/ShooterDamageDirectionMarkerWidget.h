#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "ShooterDamageDirectionMarkerWidget.generated.h"

class UImage;

/** The Blueprint owns the image hierarchy, brush, dimensions and center pivot. */
UCLASS(Abstract, meta=(DisableNativeTick))
class FPSTEMPLATE_API UShooterDamageDirectionMarkerWidget : public UUserWidget
{
    GENERATED_BODY()
public:
    void Present(float Angle, float Opacity, const FLinearColor& Tint);
protected:
    UPROPERTY(BlueprintReadOnly, meta=(BindWidget), Category="Damage Direction")
    TObjectPtr<UImage> Image_Marker;
};

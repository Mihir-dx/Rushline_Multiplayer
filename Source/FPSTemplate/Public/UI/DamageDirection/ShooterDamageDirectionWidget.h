#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "ShooterDamageDirectionWidget.generated.h"

class UShooterDamageDirectionStyle;
class UShooterDamageDirectionComponent;
class UShooterDamageDirectionMarkerWidget;
class UOverlay;
class APlayerController;

UCLASS(Abstract, meta=(DisableNativeTick))
class FPSTEMPLATE_API UShooterDamageDirectionWidget : public UUserWidget
{
    GENERATED_BODY()
public:
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Damage Direction")
    TObjectPtr<UShooterDamageDirectionStyle> Style;

    /** Scales the complete ring, including chevron thickness. Also editable in Designer. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Damage Direction|Layout", meta=(ClampMin="0.01", UIMin="0.25", UIMax="3.0"))
    float MarkerScale = 1.f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Damage Direction|Designer Preview")
    bool bPreviewMarker = true;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Damage Direction|Designer Preview", meta=(Units="deg"))
    float PreviewAngleDegrees = 0.f;

    UFUNCTION(BlueprintCallable, Category="Damage Direction")
    void SetMarkerScale(float Scale);

    UFUNCTION(BlueprintCallable, Category="Damage Direction")
    void SetPresentationEnabled(bool bEnabled);

    int32 GetPooledWidgetCount() const { return MarkerWidgets.Num(); }
    UShooterDamageDirectionComponent* GetBoundComponent() const { return BoundComponent.Get(); }

protected:
    virtual void NativePreConstruct() override;
    virtual void NativeConstruct() override;
    virtual void NativeDestruct() override;

    UPROPERTY(BlueprintReadOnly, meta=(BindWidget), Category="Damage Direction")
    TObjectPtr<UOverlay> Overlay_Markers;

private:
    bool BuildPool(int32 Count);
    void ClearBindings();
    void UnbindComponent();
    void UpdatePresentation();
    UFUNCTION()
    void OnPossessedPawnChanged(APawn* OldPawn, APawn* NewPawn);
    UPROPERTY(Transient)
    TArray<TObjectPtr<UShooterDamageDirectionMarkerWidget>> MarkerWidgets;
    UPROPERTY(Transient)
    TSubclassOf<UShooterDamageDirectionMarkerWidget> PooledClass;
    TWeakObjectPtr<APlayerController> BoundController;
    TWeakObjectPtr<UShooterDamageDirectionComponent> BoundComponent;
    FDelegateHandle PresentationHandle;
    bool bPresentationEnabled = true;
    bool bConfigurationValid = false;
    bool bWarnedConfiguration = false;
};

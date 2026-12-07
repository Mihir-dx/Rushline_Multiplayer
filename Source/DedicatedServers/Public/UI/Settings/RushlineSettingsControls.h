#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Components/ComboBoxString.h"
#include "RushlineSettingsControls.generated.h"

class UButton;
class UCheckBox;
class USpinBox;
class UTextBlock;

/** Stable UI identifiers; widget order, labels and styling belong to the assets. */
UENUM(BlueprintType)
enum class ERushlineSetting : uint8
{
    MouseSensitivity, ADSSensitivity, InvertVertical, ToggleAim, ToggleCrouch,
    WindowMode, Resolution, VSync, GameplayFPS, MenuFPS, BackgroundFPS,
    QualityPreset, ViewDistance, AntiAliasing, Shadows, GlobalIllumination,
    Reflections, PostProcessing, Textures, Effects, Foliage, Shading, MotionBlur,
    MasterVolume, MusicVolume, SFXVolume, UIVolume, BaseFOV,
    UpscalingMethod, UpscalingQuality, RenderScale, Sharpness, Binding, ShowFPS, ShowPing, ShowAdvancedStats
};

UENUM(BlueprintType)
enum class ERushlineSettingsAction : uint8
{
    Controls, Display, Graphics, Audio, Gameplay, Upscaling, Bindings, ControlsReference,
    Back, Apply, Discard, Defaults, ApplyAndLeave, DiscardAndLeave, ContinueEditing,
    KeepVideo, RevertVideo, SwapBinding, ReplaceBinding, CancelBinding,
    TestEffects, TestInterface, InterfacePage, Credits
};

DECLARE_DELEGATE_OneParam(FRushlineSettingsValueInput, float);
DECLARE_DELEGATE_OneParam(FRushlineSettingsActionInput, ERushlineSettingsAction);

/** Reusable Designer control. Never creates or rearranges its visual children. */
UCLASS(Abstract, Blueprintable, meta=(DisableNativeTick))
class DEDICATEDSERVERS_API URushlineSettingsControl : public UUserWidget
{
    GENERATED_BODY()
public:
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Settings") ERushlineSetting Setting = ERushlineSetting::MouseSensitivity;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Settings") FText Label;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Settings") TArray<FText> ChoiceLabels;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Settings|Number") float Minimum = 0.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Settings|Number") float Maximum = 100.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Settings|Number", meta=(ClampMin="0.001")) float Step = 1.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Settings", meta=(EditCondition="Setting == ERushlineSetting::Binding")) FName BindingId;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Settings") bool bReadOnlyBinding = false;
    FRushlineSettingsValueInput OnInput;
    FSimpleDelegate OnOpening;
    void SetNumber(float Value);
    void SetToggle(bool bValue);
    void SetChoices(const TArray<FText>& Labels, const TArray<int32>& Values, int32 SelectedValue);
    void SetBindingText(const FText& Text);
    void SetInputEnabled(bool bEnabled);
protected:
    virtual void NativeConstruct() override;
    virtual void NativePreConstruct() override;
    UPROPERTY(meta=(BindWidgetOptional)) TObjectPtr<UTextBlock> LabelText;
    UPROPERTY(meta=(BindWidgetOptional)) TObjectPtr<USpinBox> NumberInput;
    UPROPERTY(meta=(BindWidgetOptional)) TObjectPtr<UCheckBox> ToggleInput;
    UPROPERTY(meta=(BindWidgetOptional)) TObjectPtr<UComboBoxString> ChoiceInput;
    UPROPERTY(meta=(BindWidgetOptional)) TObjectPtr<UButton> BindingButton;
    UPROPERTY(meta=(BindWidgetOptional)) TObjectPtr<UTextBlock> BindingText;
private:
    bool bSynchronizing = false;
    TArray<int32> ChoiceValues;
    UFUNCTION() void NumberChanged(float Value);
    UFUNCTION() void ToggleChanged(bool bChecked);
    UFUNCTION() void ChoiceChanged(FString Selected, ESelectInfo::Type Type);
    UFUNCTION() void ChoiceOpening();
    UFUNCTION() void BindingClicked();
};

/** One reusable button asset for tabs, navigation and confirmation actions. */
UCLASS(Abstract, Blueprintable, meta=(DisableNativeTick))
class DEDICATEDSERVERS_API URushlineSettingsActionWidget : public UUserWidget
{
    GENERATED_BODY()
public:
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Settings") ERushlineSettingsAction Action = ERushlineSettingsAction::Back;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Settings") FText Label;
    FRushlineSettingsActionInput OnAction;
    void SetSelected(bool bSelected);
protected:
    virtual void NativeConstruct() override;
    virtual void NativePreConstruct() override;
    UPROPERTY(meta=(BindWidget)) TObjectPtr<UButton> ActionButton;
    UPROPERTY(meta=(BindWidget)) TObjectPtr<UTextBlock> LabelText;
    UPROPERTY(meta=(BindWidgetOptional)) TObjectPtr<UWidget> SelectionMarker;
private:
    UFUNCTION() void Clicked();
};

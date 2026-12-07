#pragma once
#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Settings/RushlineUserSettings.h"
#include "UI/Settings/RushlineSettingsControls.h"
#include "RushlineSettingsScreen.generated.h"

class UWidgetSwitcher;
class UTextBlock;
class USoundBase;
namespace SettingsRuntime { class FFlow; }

/** Transaction controller for a persistent, Designer-authored widget tree. */
UCLASS(Blueprintable, meta=(DisableNativeTick))
class DEDICATEDSERVERS_API URushlineSettingsScreen : public UUserWidget
{
    GENERATED_BODY()
    friend class SettingsRuntime::FFlow;
public:
    TFunction<void()> OnBack;
    void SetControlsReference(UUserWidget* Reference);
    void RequestLeave(TFunction<void()> OnLeave);
    UFUNCTION(BlueprintCallable, Category="Settings") void SetEditingActive(bool bActive);
    UFUNCTION(BlueprintCallable, Category="Settings") void ShowCategory(int32 Index);
    UFUNCTION(BlueprintCallable, Category="Settings") void ShowUpscaling();
    UFUNCTION(BlueprintCallable, Category="Settings") void ShowBindings(bool bReference);
    UFUNCTION(BlueprintCallable, Category="Settings") bool Apply();
    UFUNCTION(BlueprintCallable, Category="Settings") void RestoreCategoryDefaults();
    virtual void ReleaseSlateResources(bool bReleaseChildren) override;
    UPROPERTY(EditDefaultsOnly, Category="Settings|Audio") TObjectPtr<USoundBase> InterfaceTestSound;
    UPROPERTY(EditDefaultsOnly, Category="Settings|Audio") TObjectPtr<USoundBase> EffectsTestSound;
    UPROPERTY(EditDefaultsOnly, Category="Settings|Messages") FText SavedMessage = NSLOCTEXT("RushlineSettings", "Saved", "Preferences saved on this PC");
    UPROPERTY(EditDefaultsOnly, Category="Settings|Messages") FText UnsavedMessage = NSLOCTEXT("RushlineSettings", "Dirty", "Unsaved changes");
    UPROPERTY(EditDefaultsOnly, Category="Settings|Messages") FText CaptureFormat = NSLOCTEXT("RushlineSettings", "Capture", "Press a key or mouse button for {0}. Escape cancels.");
    UPROPERTY(EditDefaultsOnly, Category="Settings|Messages") FText ConflictFormat = NSLOCTEXT("RushlineSettings", "Conflict", "{0} is assigned to {1}. Swap their keys, or Replace to leave {1} unbound.");
    UPROPERTY(EditDefaultsOnly, Category="Settings|Messages") FText VideoFormat = NSLOCTEXT("RushlineSettings", "ConfirmMode", "Keep this display mode? Reverting in {0} seconds.");
protected:
    virtual void NativeConstruct() override;
    virtual void NativeDestruct() override;
    virtual FReply NativeOnKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override;
    virtual FReply NativeOnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override;
    virtual FReply NativeOnPreviewMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event) override;
    virtual FReply NativeOnMouseWheel(const FGeometry& Geometry, const FPointerEvent& Event) override;
    virtual void NativeOnFocusLost(const FFocusEvent& Event) override;
    UPROPERTY(meta=(BindWidgetOptional)) TObjectPtr<UUserWidget> EmbeddedCredits;
    UPROPERTY(meta=(BindWidget)) TObjectPtr<UWidgetSwitcher> Pages;
    UPROPERTY(meta=(BindWidget)) TObjectPtr<UWidgetSwitcher> PromptSwitcher;
    UPROPERTY(meta=(BindWidget)) TObjectPtr<UTextBlock> StatusText;
    UPROPERTY(meta=(BindWidget)) TObjectPtr<UTextBlock> CaptureText;
    UPROPERTY(meta=(BindWidget)) TObjectPtr<UTextBlock> ConflictText;
    UPROPERTY(meta=(BindWidget)) TObjectPtr<UTextBlock> VideoText;
    UPROPERTY(meta=(BindWidget)) TObjectPtr<UTextBlock> UpscalingStatusText;
    UPROPERTY(meta=(BindWidgetOptional)) TObjectPtr<UWidget> EditorDisplayNote;
private:
    friend class FSettingsScreenVerification;
    friend class FMainMenuCandidateTest;
    friend class FSettingsBlueprintVerification;
    UPROPERTY() TObjectPtr<UUserWidget> ControlsReference;
    UPROPERTY(Transient) TObjectPtr<URushlineUserSettings> PreviewSettings;
    UPROPERTY(Transient) TArray<TObjectPtr<URushlineSettingsControl>> Controls;
    UPROPERTY(Transient) TArray<TObjectPtr<URushlineSettingsActionWidget>> Actions;
    TFunction<void()> PendingLeave;
    int32 Category = 0;
    FText Status;
    FName BindingToChange;
    FKey CandidateBindingKey;
    bool bCapturingBinding = false;
    bool bLeaveAfterVideoConfirmation = false;
    bool bShowingUpscaling = false;
    bool bRefreshing = false;
    FRushlineUpscalingCapabilities Capabilities;
    FIntPoint CapabilityResolution = FIntPoint::ZeroValue;
    int32 ResolutionWindowMode = INDEX_NONE;
    TArray<FIntPoint> Resolutions;
    FTSTicker::FDelegateHandle CountdownTicker;
    void Refresh(bool bQueryCapabilities = false);
    void RefreshCapabilities();
    UFUNCTION() void PendingChanged();
    UFUNCTION() void HandleVideoPreviewChanged();
    bool TickVideoCountdown(float DeltaTime);
    void SetPrompt(int32 Index);
    void HandleAction(ERushlineSettingsAction Action);
    void HandleControl(float Value, URushlineSettingsControl* Control);
    void BeginBindingCapture(FName Id);
    void CaptureBindingKey(FKey Key);
    void CommitBinding(bool bSwap);
    void CancelBindingCapture();
    void FinishLeave(bool bApply);
};

#pragma once
#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "RushlineSettingsLauncher.generated.h"

class URushlineSettingsScreen;
class UBorder;
class UButton;
namespace SettingsRuntime { class FFlow; }

/** Designer-authored lobby/Escape entry; native code owns only input and lifetime. */
UCLASS(Blueprintable, meta=(DisableNativeTick))
class DEDICATEDSERVERS_API URushlineSettingsLauncher : public UUserWidget
{
    GENERATED_BODY()
    friend class SettingsRuntime::FFlow;
public:
    UFUNCTION(BlueprintCallable, Category="Settings") void OpenSettings();
    UFUNCTION(BlueprintPure, Category="Settings") bool IsEditing() const { return bEditing; }
    UFUNCTION(BlueprintCallable, Category="Settings") void CloseSettings();
    virtual void ReleaseSlateResources(bool bReleaseChildren) override;
protected:
    virtual void NativeConstruct() override;
    virtual void NativeDestruct() override;
    virtual FReply NativeOnKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override;
    UPROPERTY(meta=(BindWidget)) TObjectPtr<UButton> Button_Settings;
    UPROPERTY(meta=(BindWidget)) TObjectPtr<UBorder> Content;
private:
    UPROPERTY(meta=(BindWidget)) TObjectPtr<URushlineSettingsScreen> Screen;
    UPROPERTY(meta=(BindWidgetOptional)) TObjectPtr<UBorder> MenuDimmer;
    UPROPERTY(EditDefaultsOnly, Category="Menu Fade", meta=(ClampMin="0")) float FadeInSeconds = 0.16f;
    FTSTicker::FDelegateHandle FadeTicker;
    bool bEditing = false;
};

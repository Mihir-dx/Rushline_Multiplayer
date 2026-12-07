#include "UI/Settings/RushlineSettingsLauncher.h"
#include "UI/Settings/RushlineSettingsScreen.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"

void URushlineSettingsLauncher::NativeConstruct()
{
    Super::NativeConstruct();
    FTSTicker::RemoveTicker(FadeTicker);
    if (MenuDimmer && FadeInSeconds > 0.f)
    {
        MenuDimmer->SetRenderOpacity(0.f);
        FadeTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(this, [this, Elapsed = 0.f](float Delta) mutable
        {
            Elapsed += Delta;
            MenuDimmer->SetRenderOpacity(FMath::Clamp(Elapsed / FadeInSeconds, 0.f, 1.f));
            return Elapsed < FadeInSeconds;
        }));
    }
    if (Button_Settings) Button_Settings->OnClicked.AddUniqueDynamic(this, &ThisClass::OpenSettings);
    if (Screen) Screen->OnBack = [this] { CloseSettings(); };
    if (Content && !bEditing) Content->SetVisibility(ESlateVisibility::Collapsed);
}

void URushlineSettingsLauncher::OpenSettings()
{
    if (bEditing || !GetOwningPlayer()) return;
    const TSharedRef<SWidget> LauncherWidget = TakeWidget();
    if (!Content || !Screen) return;
    bEditing = true;
    Content->SetVisibility(ESlateVisibility::Visible);
    Screen->SetEditingActive(true);
    FInputModeUIOnly Mode;
    Mode.SetWidgetToFocus(Screen->TakeWidget());
    GetOwningPlayer()->SetInputMode(Mode);
    GetOwningPlayer()->SetShowMouseCursor(true);
}

void URushlineSettingsLauncher::CloseSettings()
{
    if (!bEditing || !Screen) return;
    Screen->RequestLeave([this]
    {
        bEditing = false;
        if (Content) Content->SetVisibility(ESlateVisibility::Collapsed);
        FInputModeGameAndUI Mode;
        Mode.SetHideCursorDuringCapture(false);
        Mode.SetWidgetToFocus(TakeWidget());
        if (GetOwningPlayer()) GetOwningPlayer()->SetInputMode(Mode);
    });
}

FReply URushlineSettingsLauncher::NativeOnKeyDown(const FGeometry& Geometry, const FKeyEvent& Event)
{
    if (bEditing && Event.GetKey() == EKeys::Escape) { CloseSettings(); return FReply::Handled(); }
    return Super::NativeOnKeyDown(Geometry, Event);
}
void URushlineSettingsLauncher::ReleaseSlateResources(bool bReleaseChildren)
{
    if (Screen) Screen->SetEditingActive(false);
    Super::ReleaseSlateResources(bReleaseChildren);
    bEditing = false;
}
void URushlineSettingsLauncher::NativeDestruct()
{
    if (Screen) { Screen->SetEditingActive(false); Screen->OnBack = nullptr; }
    if (Button_Settings) Button_Settings->OnClicked.RemoveDynamic(this, &ThisClass::OpenSettings);
    FTSTicker::RemoveTicker(FadeTicker);
    Super::NativeDestruct();
}

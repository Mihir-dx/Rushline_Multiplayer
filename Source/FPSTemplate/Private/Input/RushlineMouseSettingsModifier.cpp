#include "Input/RushlineMouseSettingsModifier.h"
#include "EnhancedPlayerInput.h"
#include "GameFramework/PlayerController.h"
#include "Combat/CombatComponent.h"
#include "Settings/RushlineUserSettings.h"

FInputActionValue URushlineMouseSettingsModifier::ModifyRaw_Implementation(const UEnhancedPlayerInput* PlayerInput, FInputActionValue CurrentValue, float DeltaTime)
{
    const auto* Settings = URushlineUserSettings::GetRushlineUserSettings();
    if (!Settings || CurrentValue.GetValueType() != EInputActionValueType::Axis2D) return CurrentValue;
    const FRushlinePreferences Preferences = Settings->GetAppliedPreferences();
    const auto* Controller = PlayerInput ? Cast<APlayerController>(PlayerInput->GetOuter()) : nullptr;
    const auto* Combat = Controller ? UCombatComponent::FindCombatComponent(Controller->GetPawn()) : nullptr;
    const float Multiplier = Preferences.MouseSensitivity * (Combat && Combat->bAiming ? Preferences.ADSSensitivity : 1.f);
    FVector2D Value = CurrentValue.Get<FVector2D>() * Multiplier;
    if (Preferences.bInvertVertical) Value.Y = -Value.Y;
    return FInputActionValue(Value);
}

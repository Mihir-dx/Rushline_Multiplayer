#include "Settings/RushlineBindings.h"

#define LOCTEXT_NAMESPACE "RushlineBindings"

const TArray<FRushlineBindingDefinition>& RushlineBindings::Catalog()
{
    static const TArray<FRushlineBindingDefinition> Definitions = {
        {TEXT("MoveForward"), TEXT("IA_Move"), EKeys::W, LOCTEXT("Forward", "Move forward")},
        {TEXT("MoveBackward"), TEXT("IA_Move"), EKeys::S, LOCTEXT("Backward", "Move backward")},
        {TEXT("MoveLeft"), TEXT("IA_Move"), EKeys::A, LOCTEXT("Left", "Move left")},
        {TEXT("MoveRight"), TEXT("IA_Move"), EKeys::D, LOCTEXT("Right", "Move right")},
        {TEXT("Jump"), TEXT("IA_Jump"), EKeys::SpaceBar, LOCTEXT("Jump", "Jump")},
        {TEXT("Crouch"), TEXT("IA_Crouch"), EKeys::LeftShift, LOCTEXT("Crouch", "Crouch")},
        {TEXT("Fire"), TEXT("IA_FireWeapon"), EKeys::LeftMouseButton, LOCTEXT("Fire", "Fire")},
        {TEXT("Aim"), TEXT("IA_Aim"), EKeys::RightMouseButton, LOCTEXT("Aim", "Aim down sights")},
        {TEXT("Melee"), TEXT("IA_Melee"), EKeys::E, LOCTEXT("Melee", "Melee")},
        {TEXT("Reload"), TEXT("IA_Reload"), EKeys::R, LOCTEXT("Reload", "Reload")},
        {TEXT("SelectPistol"), TEXT("IA_SelectPistol"), EKeys::One, LOCTEXT("SelectPistol", "Select pistol")},
        {TEXT("SelectRifle"), TEXT("IA_SelectRifle"), EKeys::Two, LOCTEXT("SelectRifle", "Select rifle")},
        {TEXT("SelectShotgun"), TEXT("IA_SelectShotgun"), EKeys::Three, LOCTEXT("SelectShotgun", "Select shotgun")},
        {TEXT("Scorecard"), TEXT("IA_Scorecard"), EKeys::Tab, LOCTEXT("Scorecard", "Scoreboard")},
        {TEXT("Menu"), TEXT("IA_Quit"), EKeys::Q, LOCTEXT("Menu", "Menu (alternate key)")}
    };
    return Definitions;
}

const FRushlineBindingDefinition* RushlineBindings::Find(FName Id)
{
    return Catalog().FindByPredicate([Id](const auto& Definition) { return Definition.Id == Id; });
}

FKey RushlineBindings::GetKey(const TMap<FName, FKey>& Overrides, FName Id)
{
    if (const FKey* Key = Overrides.Find(Id)) return *Key;
    if (const auto* Definition = Find(Id)) return Definition->DefaultKey;
    return EKeys::Invalid;
}

bool RushlineBindings::IsAllowed(FKey Key)
{
    // Escape, wheel cycling, console and platform fullscreen shortcuts retain fixed ownership.
    if (Key == EKeys::Escape || Key == EKeys::MouseScrollUp || Key == EKeys::MouseScrollDown ||
        Key == EKeys::Tilde || Key == EKeys::Caret || Key == EKeys::F11 || Key == EKeys::PageUp || Key == EKeys::PageDown ||
        Key == EKeys::LeftCommand || Key == EKeys::RightCommand) return false;
    return Key.IsValid() && Key.IsDigital() && !Key.IsGamepadKey() && !Key.IsTouch() && !Key.IsDeprecated() &&
        (Key.IsMouseButton() || Key.GetMenuCategory() == EKeys::NAME_KeyboardCategory);
}

FName RushlineBindings::FindConflict(const TMap<FName, FKey>& Overrides, FName Id, FKey Key)
{
    if (!Key.IsValid()) return NAME_None;
    for (const auto& Definition : Catalog())
        if (Definition.Id != Id && GetKey(Overrides, Definition.Id) == Key) return Definition.Id;
    return NAME_None;
}

bool RushlineBindings::Assign(TMap<FName, FKey>& Overrides, FName Id, FKey Key, bool bSwap)
{
    if (!Find(Id) || (Key != EKeys::Invalid && !IsAllowed(Key))) return false;
    const FKey Previous = GetKey(Overrides, Id);
    const FName Conflict = FindConflict(Overrides, Id, Key);
    if (!Conflict.IsNone()) Overrides.Add(Conflict, bSwap ? Previous : EKeys::Invalid);
    Overrides.Add(Id, Key);
    Validate(Overrides);
    return true;
}

void RushlineBindings::Validate(TMap<FName, FKey>& Overrides)
{
    for (auto It = Overrides.CreateIterator(); It; ++It)
    {
        const auto* Definition = Find(It.Key());
        if (!Definition || (It.Value() != EKeys::Invalid && !IsAllowed(It.Value())) ||
            It.Value() == Definition->DefaultKey) It.RemoveCurrent();
    }
    // Corrupt or incompatible saved assignments fall back as a set, so defaults cannot
    // steal another restored key. Legitimate swaps are preserved by the pass above.
    for (const auto& Definition : Catalog())
    {
        if (!FindConflict(Overrides, Definition.Id, GetKey(Overrides, Definition.Id)).IsNone())
        {
            Overrides.Reset();
            return;
        }
    }
}

FText RushlineBindings::KeyText(FKey Key)
{
    return Key.IsValid() ? Key.GetDisplayName() : LOCTEXT("Unbound", "Unbound");
}

#undef LOCTEXT_NAMESPACE

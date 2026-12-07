#include "UI/Settings/RushlineSettingsControls.h"
#include "Components/Button.h"
#include "Components/CheckBox.h"
#include "Components/SpinBox.h"
#include "Components/TextBlock.h"

void URushlineSettingsControl::NativeConstruct()
{
    Super::NativeConstruct();
    if (NumberInput) NumberInput->OnValueChanged.AddUniqueDynamic(this, &ThisClass::NumberChanged);
    if (ToggleInput) ToggleInput->OnCheckStateChanged.AddUniqueDynamic(this, &ThisClass::ToggleChanged);
    if (ChoiceInput)
    {
        ChoiceInput->OnSelectionChanged.AddUniqueDynamic(this, &ThisClass::ChoiceChanged);
        ChoiceInput->OnOpening.AddUniqueDynamic(this, &ThisClass::ChoiceOpening);
    }
    if (BindingButton) BindingButton->OnClicked.AddUniqueDynamic(this, &ThisClass::BindingClicked);
}

void URushlineSettingsControl::NativePreConstruct()
{
    Super::NativePreConstruct();
    if (LabelText) LabelText->SetText(Label);
    if (NumberInput)
    {
        TGuardValue<bool> Guard(bSynchronizing, true);
        NumberInput->SetMinValue(Minimum);
        NumberInput->SetMaxValue(Maximum);
        NumberInput->SetMinSliderValue(Minimum);
        NumberInput->SetMaxSliderValue(Maximum);
        NumberInput->SetDelta(Step);
    }
}

void URushlineSettingsControl::SetNumber(float Value)
{
    TGuardValue<bool> Guard(bSynchronizing, true);
    if (NumberInput && !FMath::IsNearlyEqual(NumberInput->GetValue(), Value)) NumberInput->SetValue(Value);
}

void URushlineSettingsControl::SetToggle(bool bValue)
{
    TGuardValue<bool> Guard(bSynchronizing, true);
    if (ToggleInput && ToggleInput->IsChecked() != bValue) ToggleInput->SetIsChecked(bValue);
}

void URushlineSettingsControl::SetChoices(const TArray<FText>& Labels, const TArray<int32>& Values, int32 SelectedValue)
{
    if (!ChoiceInput || Labels.Num() != Values.Num()) return;
    TGuardValue<bool> Guard(bSynchronizing, true);
    bool bChanged = ChoiceInput->GetOptionCount() != Labels.Num();
    for (int32 I = 0; !bChanged && I < Labels.Num(); ++I) bChanged = ChoiceInput->GetOptionAtIndex(I) != Labels[I].ToString();
    if (bChanged)
    {
        ChoiceInput->ClearOptions();
        for (const FText& Text : Labels) ChoiceInput->AddOption(Text.ToString());
    }
    ChoiceValues = Values;
    const int32 Index = Values.IndexOfByKey(SelectedValue);
    if (Index != INDEX_NONE && ChoiceInput->GetSelectedIndex() != Index) ChoiceInput->SetSelectedIndex(Index);
}

void URushlineSettingsControl::SetBindingText(const FText& Text)
{
    if (BindingText && !BindingText->GetText().EqualTo(Text)) BindingText->SetText(Text);
}

void URushlineSettingsControl::SetInputEnabled(bool bEnabled)
{
    if (NumberInput) NumberInput->SetIsEnabled(bEnabled);
    if (ChoiceInput) ChoiceInput->SetIsEnabled(bEnabled);
    if (ToggleInput) ToggleInput->SetIsEnabled(bEnabled);
    if (BindingButton) BindingButton->SetIsEnabled(bEnabled && !bReadOnlyBinding);
}

void URushlineSettingsControl::NumberChanged(float Value) { if (!bSynchronizing) OnInput.ExecuteIfBound(Value); }
void URushlineSettingsControl::ToggleChanged(bool bChecked) { if (!bSynchronizing) OnInput.ExecuteIfBound(bChecked ? 1.f : 0.f); }
void URushlineSettingsControl::ChoiceChanged(FString Selected, ESelectInfo::Type Type)
{
    const int32 Index = ChoiceInput ? ChoiceInput->GetSelectedIndex() : INDEX_NONE;
    if (!bSynchronizing && ChoiceValues.IsValidIndex(Index)) OnInput.ExecuteIfBound(float(ChoiceValues[Index]));
}
void URushlineSettingsControl::ChoiceOpening() { OnOpening.ExecuteIfBound(); }
void URushlineSettingsControl::BindingClicked() { OnInput.ExecuteIfBound(0.f); }

void URushlineSettingsActionWidget::NativeConstruct()
{
    Super::NativeConstruct();
    if (ActionButton) ActionButton->OnClicked.AddUniqueDynamic(this, &ThisClass::Clicked);
}
void URushlineSettingsActionWidget::NativePreConstruct()
{
    Super::NativePreConstruct();
    if (LabelText) LabelText->SetText(Label);
}
void URushlineSettingsActionWidget::SetSelected(bool bSelected)
{
    if (SelectionMarker) SelectionMarker->SetVisibility(bSelected ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
}
void URushlineSettingsActionWidget::Clicked() { OnAction.ExecuteIfBound(Action); }

#include "UI/Settings/RushlineSettingsScreen.h"
#include "Settings/RushlineBindings.h"
#include "Blueprint/WidgetTree.h"
#include "Components/WidgetSwitcher.h"
#include "Components/TextBlock.h"
#include "Framework/Application/SlateApplication.h"
#include "Kismet/GameplayStatics.h"
#include "Engine/Engine.h"
#include "Sound/SoundBase.h"

#define LOCTEXT_NAMESPACE "RushlineSettings"

namespace
{
    using E = ERushlineSetting;
    float ReadValue(const FRushlinePreferences& P, E Id)
    {
        switch (Id)
        {
        case E::ShowFPS: return P.bShowFPS;
        case E::ShowPing: return P.bShowPing;
        case E::ShowAdvancedStats: return P.bShowAdvancedStats;
        case E::MouseSensitivity: return P.MouseSensitivity;
        case E::ADSSensitivity: return P.ADSSensitivity;
        case E::InvertVertical: return P.bInvertVertical;
        case E::ToggleAim: return P.bToggleAim;
        case E::ToggleCrouch: return P.bToggleCrouch;
        case E::WindowMode: return P.Video.WindowMode;
        case E::VSync: return P.Video.bVSync;
        case E::GameplayFPS: return P.Video.GameplayFPS;
        case E::MenuFPS: return P.Video.MenuFPS;
        case E::BackgroundFPS: return P.Video.BackgroundFPS;
        case E::QualityPreset: return P.Video.GetPreset() < 0 ? 4 : P.Video.GetPreset();
        case E::MotionBlur: return P.Video.bMotionBlur;
        case E::MasterVolume: return P.MasterVolume * 100.f;
        case E::MusicVolume: return P.MusicVolume * 100.f;
        case E::SFXVolume: return P.SFXVolume * 100.f;
        case E::UIVolume: return P.UIVolume * 100.f;
        case E::BaseFOV: return P.BaseFOV;
        case E::UpscalingMethod: return P.Video.Upscaling.Method;
        case E::RenderScale: return P.Video.Upscaling.TSRPercentage;
        case E::Sharpness: return P.Video.Upscaling.Sharpness * 100.f;
        default:
            if (Id >= E::ViewDistance && Id <= E::Shading)
                return P.Video.Quality[int32(Id) - int32(E::ViewDistance)];
            return 0.f;
        }
    }
    void WriteValue(FRushlinePreferences& P, E Id, float V)
    {
        switch (Id)
        {
        case E::ShowFPS: P.bShowFPS = V != 0.f; break;
        case E::ShowPing: P.bShowPing = V != 0.f; break;
        case E::ShowAdvancedStats: P.bShowAdvancedStats = V != 0.f; break;
        case E::MouseSensitivity: P.MouseSensitivity = V; break;
        case E::ADSSensitivity: P.ADSSensitivity = V; break;
        case E::InvertVertical: P.bInvertVertical = V != 0.f; break;
        case E::ToggleAim: P.bToggleAim = V != 0.f; break;
        case E::ToggleCrouch: P.bToggleCrouch = V != 0.f; break;
        case E::VSync: P.Video.bVSync = V != 0.f; break;
        case E::GameplayFPS: P.Video.GameplayFPS = V; break;
        case E::MenuFPS: P.Video.MenuFPS = V; break;
        case E::BackgroundFPS: P.Video.BackgroundFPS = V; break;
        case E::MotionBlur: P.Video.bMotionBlur = V != 0.f; break;
        case E::MasterVolume: P.MasterVolume = V / 100.f; break;
        case E::MusicVolume: P.MusicVolume = V / 100.f; break;
        case E::SFXVolume: P.SFXVolume = V / 100.f; break;
        case E::UIVolume: P.UIVolume = V / 100.f; break;
        case E::BaseFOV: P.BaseFOV = V; break;
        case E::UpscalingMethod: P.Video.Upscaling.Method = int32(V); break;
        case E::RenderScale: P.Video.Upscaling.TSRPercentage = V; break;
        case E::Sharpness: P.Video.Upscaling.Sharpness = V / 100.f; break;
        default:
            if (Id >= E::ViewDistance && Id <= E::Shading)
                P.Video.Quality[int32(Id) - int32(E::ViewDistance)] = int32(V);
            break;
        }
    }
}

void URushlineSettingsScreen::NativeConstruct()
{
    Super::NativeConstruct();
    Controls.Reset(); Actions.Reset();
    TArray<UWidget*> Widgets;
    if (WidgetTree) WidgetTree->GetAllWidgets(Widgets);
    for (UWidget* Widget : Widgets)
    {
        if (auto* Control = Cast<URushlineSettingsControl>(Widget))
        {
            Controls.Add(Control);
            Control->OnInput.BindUObject(this, &ThisClass::HandleControl, Control);
            Control->OnOpening.BindUObject(this, &ThisClass::RefreshCapabilities);
        }
        if (auto* Action = Cast<URushlineSettingsActionWidget>(Widget))
        {
            Actions.Add(Action);
            Action->OnAction.BindUObject(this, &ThisClass::HandleAction);
        }
    }
    if (EmbeddedCredits)
    {
        if (auto* Back = EmbeddedCredits->GetWidgetFromName(TEXT("BackButton"))) Back->SetVisibility(ESlateVisibility::Collapsed);
        if (auto* Music = Cast<UTextBlock>(EmbeddedCredits->GetWidgetFromName(TEXT("MusicValue"))))
            if (auto* Row = EmbeddedCredits->GetWidgetFromName(TEXT("MusicRow")))
                Row->SetVisibility(Music->GetText().IsEmptyOrWhitespace() ? ESlateVisibility::Collapsed : ESlateVisibility::SelfHitTestInvisible);
    }
    if (EditorDisplayNote) EditorDisplayNote->SetVisibility(GIsEditor ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
    Refresh(true);
}

void URushlineSettingsScreen::SetControlsReference(UUserWidget* Reference) { ControlsReference = Reference; }
void URushlineSettingsScreen::PendingChanged() { Status = FText::GetEmpty(); Refresh(); }
void URushlineSettingsScreen::RefreshCapabilities() { Refresh(true); }

void URushlineSettingsScreen::Refresh(bool bQueryCapabilities)
{
    if (bRefreshing || !Pages) return;
    auto* Settings = URushlineUserSettings::GetRushlineUserSettings();
    if (!Settings) return;
    TGuardValue<bool> Guard(bRefreshing, true);
    const auto P = Settings->GetPendingPreferences();
    if (bQueryCapabilities || CapabilityResolution != P.Video.Resolution)
    {
        CapabilityResolution = P.Video.Resolution;
        Capabilities = RushlineUpscaling::Query(CapabilityResolution);
    }
    if (bQueryCapabilities || ResolutionWindowMode != P.Video.WindowMode)
    {
        ResolutionWindowMode = P.Video.WindowMode;
        Resolutions = Settings->GetAvailableResolutions(P.Video.WindowMode);
    }
    if (P.Video.WindowMode != 1) Resolutions.AddUnique(P.Video.Resolution);
    const auto Effective = RushlineUpscaling::Resolve(P.Video.Upscaling, Capabilities);
    const bool bVideo = Settings->IsVideoPreviewActive();
    Pages->SetIsEnabled(!bVideo);
    for (URushlineSettingsControl* C : Controls)
    {
        C->SetInputEnabled(!bVideo && (C->Setting != E::RenderScale || P.Video.Upscaling.Method == 1));
        if (C->Setting == E::Binding)
        {
            const FKey Key = RushlineBindings::GetKey(C->bReadOnlyBinding ? Settings->GetAppliedPreferences().KeyBindings : P.KeyBindings, C->BindingId);
            FText Text = RushlineBindings::KeyText(Key);
            if (!C->bReadOnlyBinding)
            {
                if (bCapturingBinding && BindingToChange == C->BindingId) Text = LOCTEXT("PressKey", "Press a key...");
                else if (Key != RushlineBindings::GetKey(Settings->GetAppliedPreferences().KeyBindings, C->BindingId))
                    Text = FText::Format(LOCTEXT("ChangedBinding", "{0} *"), Text);
            }
            C->SetBindingText(Text);
            continue;
        }
        float Value = ReadValue(P, C->Setting);
        TArray<FText> Labels = C->ChoiceLabels;
        TArray<int32> Values;
        for (int32 I = 0; I < Labels.Num(); ++I) Values.Add(I);
        if (C->Setting == E::QualityPreset || C->Setting == E::GlobalIllumination)
        {
            Labels = {LOCTEXT("HighQuality", "High"), LOCTEXT("EpicQuality", "Epic")};
            Values = {2, 3};
            if (C->Setting == E::QualityPreset && Value == 4)
            {
                Labels.Add(LOCTEXT("CustomQuality", "Custom"));
                Values.Add(4);
            }
        }
        else if (C->Setting == E::Resolution)
        {
            Labels.Reset(); Values.Reset();
            for (int32 I = 0; I < Resolutions.Num(); ++I)
            {
                Labels.Add(FText::FromString(FString::Printf(TEXT("%d x %d"), Resolutions[I].X, Resolutions[I].Y)));
                Values.Add(I);
            }
            Value = P.Video.WindowMode == 1 ? 0 : Resolutions.IndexOfByKey(P.Video.Resolution);
        }
        else if (C->Setting == E::UpscalingMethod)
        {
            for (int32 I = 0; I < Labels.Num(); ++I)
                if ((I == 2 && !Capabilities.bFSR) || (I == 3 && !Capabilities.bDLSS))
                    Labels[I] = FText::Format(LOCTEXT("UnavailableMethod", "{0} (unavailable)"), Labels[I]);
        }
        else if (C->Setting == E::UpscalingQuality)
        {
            const int32 Method = P.Video.Upscaling.Method;
            C->SetVisibility(Method >= 2 ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
            Labels.Reset(); Values.Reset();
            const auto& Percentages = Method == 2 ? Capabilities.FSRPercentages : Capabilities.DLSSPercentages;
            for (int32 I = 0; I < Percentages.Num(); ++I)
                if (Percentages[I] >= 25.f && Percentages[I] <= 100.f)
                { Values.Add(I); Labels.Add(RushlineUpscaling::QualityName(I, Method)); }
            Value = Method == 2 ? P.Video.Upscaling.FSRQuality : P.Video.Upscaling.DLSSQuality;
            if (!Values.Contains(int32(Value)))
            {
                Values.Add(int32(Value));
                Labels.Add(FText::Format(LOCTEXT("UnavailableQuality", "{0} (unavailable)"), RushlineUpscaling::QualityName(int32(Value), Method)));
            }
        }
        else if (C->Setting == E::RenderScale) Value = Effective.Percentage;
        C->SetChoices(Labels, Values, int32(Value));
        C->SetNumber(Value);
        C->SetToggle(Value != 0.f);
    }
    for (URushlineSettingsActionWidget* A : Actions)
    {
        const auto Id = A->Action;
        const bool bCredits = EmbeddedCredits && Pages && Pages->GetActiveWidget() == EmbeddedCredits;
        A->SetSelected(Id == ERushlineSettingsAction::Credits ? bCredits : Id == ERushlineSettingsAction::InterfacePage ? Category == 8 : int32(Id) <= 4 && int32(Id) == Category);
        bool bEnabled = true;
        if (Id == ERushlineSettingsAction::Apply || Id == ERushlineSettingsAction::Discard)
            bEnabled = !bVideo && BindingToChange.IsNone() && Settings->HasPendingChanges();
        else if (Id == ERushlineSettingsAction::Defaults && bCredits) bEnabled = false;
        else if (Id == ERushlineSettingsAction::Credits || Id == ERushlineSettingsAction::InterfacePage || int32(Id) <= 7 || Id == ERushlineSettingsAction::Defaults)
            bEnabled = !bVideo && BindingToChange.IsNone();
        A->SetIsEnabled(bEnabled);
    }
    if (StatusText) StatusText->SetText(!Status.IsEmpty() ? Status : Settings->HasPendingChanges() ? UnsavedMessage : SavedMessage);
    if (UpscalingStatusText)
    {
        FString Text = Effective.Reason;
        if (GIsEditor) Text += TEXT(" Rendering changes require a standalone game.");
        else
        {
            const auto Active = Settings->GetEffectiveUpscaling();
            Text += FString::Printf(TEXT("\nActive: %s at %.1f%%."), *RushlineUpscaling::MethodName(Active.Method).ToString(), Active.Percentage);
            if (!Active.Reason.IsEmpty()) Text += TEXT(" ") + Active.Reason;
        }
        UpscalingStatusText->SetText(FText::FromString(Text));
    }
}

void URushlineSettingsScreen::HandleControl(float Value, URushlineSettingsControl* Control)
{
    if (!Control || bRefreshing) return;
    auto* Settings = URushlineUserSettings::GetRushlineUserSettings();
    if (!Settings || Settings->IsVideoPreviewActive()) return;
    auto P = Settings->GetPendingPreferences();
    switch (Control->Setting)
    {
    case E::Binding: if (!Control->bReadOnlyBinding) BeginBindingCapture(Control->BindingId); return;
    case E::WindowMode:
    {
        P.Video.WindowMode = FMath::Clamp(int32(Value), 0, 2);
        const auto Modes = Settings->GetAvailableResolutions(P.Video.WindowMode);
        if (!Modes.IsEmpty() && (P.Video.WindowMode == 1 || !Modes.Contains(P.Video.Resolution))) P.Video.Resolution = Modes.Last();
        break;
    }
    case E::Resolution: if (Resolutions.IsValidIndex(int32(Value))) P.Video.Resolution = Resolutions[int32(Value)]; break;
    case E::QualityPreset: if (Value >= 0 && Value < 4) P.Video.SetPreset(int32(Value)); break;
    case E::UpscalingQuality:
        (P.Video.Upscaling.Method == 2 ? P.Video.Upscaling.FSRQuality : P.Video.Upscaling.DLSSQuality) = int32(Value); break;
    default: WriteValue(P, Control->Setting, Value); break;
    }
    Status = FText::GetEmpty();
    Settings->SetPendingPreferences(P);
    Refresh();
}

void URushlineSettingsScreen::ShowCategory(int32 Index)
{
    CancelBindingCapture(); Category = Index == 8 ? 8 : FMath::Clamp(Index, 0, 4); bShowingUpscaling = false;
    if (Pages) Pages->SetActiveWidgetIndex(Category);
    Refresh();
}
void URushlineSettingsScreen::ShowUpscaling()
{
    CancelBindingCapture(); Category = 2; bShowingUpscaling = true;
    if (Pages) Pages->SetActiveWidgetIndex(5);
    Refresh(true);
}
void URushlineSettingsScreen::ShowBindings(bool bReference)
{
    CancelBindingCapture(); Category = 0; bShowingUpscaling = false;
    if (Pages) Pages->SetActiveWidgetIndex(bReference ? 7 : 6);
    Refresh();
}
void URushlineSettingsScreen::HandleAction(ERushlineSettingsAction Action)
{
    using A = ERushlineSettingsAction;
    if (int32(Action) <= 4) { ShowCategory(int32(Action)); return; }
    auto* Settings = URushlineUserSettings::GetRushlineUserSettings();
    switch (Action)
    {
    case A::Credits:
        if (Pages && EmbeddedCredits)
        {
            CancelBindingCapture();
            Category = INDEX_NONE;
            bShowingUpscaling = false;
            Pages->SetActiveWidget(EmbeddedCredits);
        }
        break;
    case A::InterfacePage: ShowCategory(8); break;
    case A::Upscaling: ShowUpscaling(); break;
    case A::Bindings: ShowBindings(false); break;
    case A::ControlsReference: ShowBindings(true); break;
    case A::Back: if (OnBack) OnBack(); break;
    case A::Apply: Apply(); break;
    case A::Discard: if (Settings) Settings->DiscardPendingPreferences(); break;
    case A::Defaults: RestoreCategoryDefaults(); break;
    case A::ApplyAndLeave: FinishLeave(true); break;
    case A::DiscardAndLeave: FinishLeave(false); break;
    case A::ContinueEditing: PendingLeave = nullptr; SetPrompt(0); if (GetOwningPlayer()) SetUserFocus(GetOwningPlayer()); break;
    case A::KeepVideo: if (Settings) Settings->ConfirmVideoPreview(); break;
    case A::RevertVideo: if (Settings) Settings->RevertVideoPreview(); break;
    case A::SwapBinding: CommitBinding(true); break;
    case A::ReplaceBinding: CommitBinding(false); break;
    case A::CancelBinding: CancelBindingCapture(); break;
    case A::TestEffects: UGameplayStatics::PlaySound2D(this, EffectsTestSound); break;
    case A::TestInterface: UGameplayStatics::PlaySound2D(this, InterfaceTestSound); break;
    default: break;
    }
    Refresh();
}

void URushlineSettingsScreen::SetPrompt(int32 Index)
{
    if (!PromptSwitcher) return;
    PromptSwitcher->SetActiveWidgetIndex(Index);
    PromptSwitcher->SetVisibility(Index == 0 ? ESlateVisibility::Collapsed : ESlateVisibility::SelfHitTestInvisible);
}
void URushlineSettingsScreen::RestoreCategoryDefaults()
{
    auto* Settings = URushlineUserSettings::GetRushlineUserSettings();
    auto Preferences = Settings->GetPendingPreferences();
    const FRushlinePreferences Defaults;
    if (Category == 0)
    {
        Preferences.MouseSensitivity = Defaults.MouseSensitivity;
        Preferences.ADSSensitivity = Defaults.ADSSensitivity;
        Preferences.bInvertVertical = Defaults.bInvertVertical;
        Preferences.bToggleAim = Defaults.bToggleAim;
        Preferences.bToggleCrouch = Defaults.bToggleCrouch;
        Preferences.KeyBindings.Reset();
    }
    else if (Category == 3)
    {
        Preferences.MasterVolume = Defaults.MasterVolume;
        Preferences.MusicVolume = Defaults.MusicVolume;
        Preferences.SFXVolume = Defaults.SFXVolume;
        Preferences.UIVolume = Defaults.UIVolume;
    }
    else if (Category == 1)
    {
        Preferences.Video.Resolution = Settings->GetDesktopResolution();
        Preferences.Video.WindowMode = 1;
        Preferences.Video.bVSync = false;
        Preferences.Video.GameplayFPS = 0.f;
        Preferences.Video.MenuFPS = 60.f;
        Preferences.Video.BackgroundFPS = 30.f;
    }
    else if (Category == 2)
    {
        Preferences.Video.Quality = Defaults.Video.Quality;
        Preferences.Video.bMotionBlur = false;
        Preferences.Video.Upscaling = Defaults.Video.Upscaling;
    }
    else if (Category == 8)
    {
        Preferences.bShowFPS = Defaults.bShowFPS;
        Preferences.bShowPing = Defaults.bShowPing;
        Preferences.bShowAdvancedStats = Defaults.bShowAdvancedStats;
    }
    else if (Category == 4) Preferences.BaseFOV = Defaults.BaseFOV;
    Settings->SetPendingPreferences(Preferences);
    Status = FText::GetEmpty();
    Refresh();
}

bool URushlineSettingsScreen::Apply()
{
    auto* Settings = URushlineUserSettings::GetRushlineUserSettings();
    if (Settings->NeedsVideoConfirmation())
    {
        Settings->OnVideoPreviewChanged.AddUniqueDynamic(this, &ThisClass::HandleVideoPreviewChanged);
        if (!Settings->BeginVideoPreview(this)) Status = LOCTEXT("ModeUnavailable", "That display mode is unavailable. Select another resolution.");
        Refresh();
        return false;
    }
    const bool bSaved = Settings->ApplyPendingPreferences();
    Status = bSaved ? LOCTEXT("SaveOK", "Preferences saved on this PC") : LOCTEXT("SaveFailed", "Could not save preferences. Your changes are retained. Try Apply again.");
    Refresh();
    return bSaved;
}


void URushlineSettingsScreen::RequestLeave(TFunction<void()> OnLeave)
{
    auto* Settings = URushlineUserSettings::GetRushlineUserSettings();
    if (!Settings) return;
    if (Settings->IsVideoPreviewActive()) { Settings->RevertVideoPreview(); return; }
    CancelBindingCapture();
    if (!Settings->HasPendingChanges())
    {
        PendingLeave = nullptr; SetPrompt(0); SetEditingActive(false); OnLeave(); return;
    }
    PendingLeave = MoveTemp(OnLeave); SetPrompt(1);
}

void URushlineSettingsScreen::FinishLeave(bool bApply)
{
    bLeaveAfterVideoConfirmation = bApply;
    if (bApply && !Apply()) return;
    if (!bApply) URushlineUserSettings::GetRushlineUserSettings()->DiscardPendingPreferences();
    auto Callback = MoveTemp(PendingLeave);
    bLeaveAfterVideoConfirmation = false;
    SetPrompt(0); SetEditingActive(false);
    if (Callback) Callback();
}

void URushlineSettingsScreen::SetEditingActive(bool bActive)
{
    if (bActive)
    {
        if (!PreviewSettings)
        {
            PreviewSettings = URushlineUserSettings::GetRushlineUserSettings();
            if (PreviewSettings)
            {
                PreviewSettings->OnPendingPreferencesChanged.AddUniqueDynamic(this, &ThisClass::PendingChanged);
                PreviewSettings->OnPreferencesChanged.AddUniqueDynamic(this, &ThisClass::PendingChanged);
                PreviewSettings->OnVideoPreviewChanged.AddUniqueDynamic(this, &ThisClass::HandleVideoPreviewChanged);
                PreviewSettings->BeginAudioPreview(this);
            }
        }
        Refresh(true);
    }
    else
    {
        // Unused widgets also tear down during cook. Do not invoke the lazy getter.
        auto* Settings = PreviewSettings ? PreviewSettings.Get() : (GEngine ? Cast<URushlineUserSettings>(GEngine->GameUserSettings) : nullptr);
        if (IsValid(Settings))
        {
            Settings->OnPendingPreferencesChanged.RemoveDynamic(this, &ThisClass::PendingChanged);
            Settings->OnPreferencesChanged.RemoveDynamic(this, &ThisClass::PendingChanged);
            Settings->OnVideoPreviewChanged.RemoveDynamic(this, &ThisClass::HandleVideoPreviewChanged);
            if (Settings->OwnsVideoPreview(this)) Settings->RevertVideoPreview();
            Settings->EndAudioPreview(this);
        }
        FTSTicker::GetCoreTicker().RemoveTicker(CountdownTicker); CountdownTicker.Reset();
        bLeaveAfterVideoConfirmation = false; PendingLeave = nullptr; PreviewSettings = nullptr;
        BindingToChange = NAME_None; bCapturingBinding = false; SetPrompt(0);
    }
}

bool URushlineSettingsScreen::TickVideoCountdown(float DeltaTime)
{
    if (!PreviewSettings || !PreviewSettings->IsVideoPreviewActive()) return false;
    if (VideoText) VideoText->SetText(FText::Format(VideoFormat, PreviewSettings->GetVideoPreviewSecondsRemaining()));
    return true;
}

void URushlineSettingsScreen::HandleVideoPreviewChanged()
{
    auto* Settings = URushlineUserSettings::GetRushlineUserSettings();
    if (!Settings) return;
    FTSTicker::GetCoreTicker().RemoveTicker(CountdownTicker); CountdownTicker.Reset();
    if (Settings->IsVideoPreviewActive())
    {
        SetPrompt(2);
        if (VideoText) VideoText->SetText(FText::Format(VideoFormat, Settings->GetVideoPreviewSecondsRemaining()));
        CountdownTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &ThisClass::TickVideoCountdown), .25f);
        Refresh(); return;
    }
    SetPrompt(0);
    const auto Result = Settings->GetVideoResult();
    Status = Result == URushlineUserSettings::EVideoResult::Kept ? LOCTEXT("ModeSaved", "Display mode and preferences saved") :
        Result == URushlineUserSettings::EVideoResult::SaveFailed ? LOCTEXT("ModeSaveFailed", "Could not save. Display restored; your edits are retained.") : LOCTEXT("ModeReverted", "Previous display mode restored");
    if (Result == URushlineUserSettings::EVideoResult::Kept && bLeaveAfterVideoConfirmation)
    {
        auto Callback = MoveTemp(PendingLeave); SetEditingActive(false); if (Callback) Callback();
    }
    bLeaveAfterVideoConfirmation = false; Refresh();
}

void URushlineSettingsScreen::BeginBindingCapture(FName Id)
{
    CancelBindingCapture();
    const auto* Definition = RushlineBindings::Find(Id);
    if (!Definition) return;
    BindingToChange = Id; bCapturingBinding = true; Status = FText::GetEmpty();
    if (CaptureText) CaptureText->SetText(FText::Format(CaptureFormat, Definition->Label));
    SetPrompt(3); Refresh();
    if (GetOwningPlayer()) SetUserFocus(GetOwningPlayer());
    else FSlateApplication::Get().SetKeyboardFocus(TakeWidget());
}

void URushlineSettingsScreen::CaptureBindingKey(FKey Key)
{
    if (!bCapturingBinding) return;
    if (Key == EKeys::Escape) { CancelBindingCapture(); return; }
    if (!RushlineBindings::IsAllowed(Key))
    {
        Status = LOCTEXT("ReservedKey", "That key is reserved or unsupported. Choose another keyboard key or mouse button; Escape cancels.");
        Refresh(); return;
    }
    CandidateBindingKey = Key; bCapturingBinding = false;
    auto* Settings = URushlineUserSettings::GetRushlineUserSettings();
    const FName Conflict = RushlineBindings::FindConflict(Settings->GetPendingPreferences().KeyBindings, BindingToChange, Key);
    if (Conflict.IsNone()) { CommitBinding(false); return; }
    Status = FText::GetEmpty();
    if (ConflictText) ConflictText->SetText(FText::Format(ConflictFormat, RushlineBindings::KeyText(Key), RushlineBindings::Find(Conflict)->Label));
    SetPrompt(4); Refresh();
}

void URushlineSettingsScreen::CommitBinding(bool bSwap)
{
    auto* Settings = URushlineUserSettings::GetRushlineUserSettings();
    auto Preferences = Settings->GetPendingPreferences();
    if (RushlineBindings::Assign(Preferences.KeyBindings, BindingToChange, CandidateBindingKey, bSwap)) Settings->SetPendingPreferences(Preferences);
    CancelBindingCapture();
    if (GetOwningPlayer()) SetUserFocus(GetOwningPlayer());
}

void URushlineSettingsScreen::CancelBindingCapture()
{
    if (BindingToChange.IsNone()) return;
    BindingToChange = NAME_None; bCapturingBinding = false; CandidateBindingKey = EKeys::Invalid;
    Status = FText::GetEmpty(); SetPrompt(0); Refresh();
}

void URushlineSettingsScreen::NativeDestruct() { SetEditingActive(false); Super::NativeDestruct(); }
void URushlineSettingsScreen::ReleaseSlateResources(bool bReleaseChildren)
{
    SetEditingActive(false);
    Super::ReleaseSlateResources(bReleaseChildren);
}
FReply URushlineSettingsScreen::NativeOnKeyDown(const FGeometry& Geometry, const FKeyEvent& Event)
{
    if (Event.GetKey() == EKeys::Escape && OnBack)
    {
        OnBack();
        Refresh();
        return FReply::Handled();
    }
    return Super::NativeOnKeyDown(Geometry, Event);
}

FReply URushlineSettingsScreen::NativeOnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& Event)
{
    if (!BindingToChange.IsNone() && Event.GetKey() == EKeys::Escape)
    {
        CancelBindingCapture();
        Refresh();
        return FReply::Handled();
    }
    if (bCapturingBinding)
    {
        if (!Event.IsRepeat())
        {
            if (!Event.GetKey().IsModifierKey() && (Event.IsControlDown() || Event.IsAltDown() || Event.IsShiftDown() || Event.IsCommandDown()))
                Status = LOCTEXT("NoChords", "Use one key or mouse button without a modifier combination.");
            else CaptureBindingKey(Event.GetKey());
        }
        Refresh();
        return FReply::Handled();
    }
    return Super::NativeOnPreviewKeyDown(Geometry, Event);
}

FReply URushlineSettingsScreen::NativeOnPreviewMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event)
{
    if (bCapturingBinding)
    {
        CaptureBindingKey(Event.GetEffectingButton());
        Refresh();
        return FReply::Handled();
    }
    return Super::NativeOnPreviewMouseButtonDown(Geometry, Event);
}

FReply URushlineSettingsScreen::NativeOnMouseWheel(const FGeometry& Geometry, const FPointerEvent& Event)
{
    if (bCapturingBinding)
    {
        Status = LOCTEXT("WheelReserved", "The mouse wheel stays assigned to weapon cycling. Choose a key or mouse button; Escape cancels.");
        Refresh();
        return FReply::Handled();
    }
    return Super::NativeOnMouseWheel(Geometry, Event);
}

void URushlineSettingsScreen::NativeOnFocusLost(const FFocusEvent& Event)
{
    if (bCapturingBinding) CancelBindingCapture();
    Super::NativeOnFocusLost(Event);
}


#undef LOCTEXT_NAMESPACE

#include "Settings/RushlineUserSettings.h"
#include "Settings/RushlineBindings.h"
#include "Engine/Engine.h"
#include "Scalability.h"
#include "Misc/ConfigCacheIni.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "Kismet/KismetSystemLibrary.h"
#include "HAL/IConsoleManager.h"
#include "Player/DSPlayerController.h"
#include "UnrealClient.h"

namespace
{
    float ValidValue(float Value, float Default, float Minimum, float Maximum)
    {
        return FMath::IsFinite(Value) ? FMath::Clamp(Value, Minimum, Maximum) : Default;
    }
}

void FRushlinePreferences::Validate()
{
    // Mouse storage safety bounds and the confirmed first-release FOV range.
    MouseSensitivity = ValidValue(MouseSensitivity, 1.f, .01f, 100.f);
    ADSSensitivity = ValidValue(ADSSensitivity, 1.f, .01f, 100.f);
    BaseFOV = ValidValue(BaseFOV, 90.f, 80.f, 110.f);
    MasterVolume = ValidValue(MasterVolume, 1.f, 0.f, 1.f);
    MusicVolume = ValidValue(MusicVolume, 1.f, 0.f, 1.f);
    SFXVolume = ValidValue(SFXVolume, 1.f, 0.f, 1.f);
    UIVolume = ValidValue(UIVolume, 1.f, 0.f, 1.f);
    RushlineBindings::Validate(KeyBindings);
    Video.Validate();
}

bool FRushlinePreferences::operator==(const FRushlinePreferences& Other) const
{
    return bShowFPS == Other.bShowFPS && bShowPing == Other.bShowPing && bShowAdvancedStats == Other.bShowAdvancedStats &&
        MouseSensitivity == Other.MouseSensitivity && ADSSensitivity == Other.ADSSensitivity &&
        bInvertVertical == Other.bInvertVertical && bToggleAim == Other.bToggleAim &&
        bToggleCrouch == Other.bToggleCrouch && BaseFOV == Other.BaseFOV &&
        MasterVolume == Other.MasterVolume && MusicVolume == Other.MusicVolume &&
        SFXVolume == Other.SFXVolume && UIVolume == Other.UIVolume && KeyBindings.OrderIndependentCompareEqual(Other.KeyBindings) && Video == Other.Video;
}

URushlineUserSettings* URushlineUserSettings::GetRushlineUserSettings()
{
    return GEngine ? Cast<URushlineUserSettings>(GEngine->GetGameUserSettings()) : nullptr;
}

void URushlineUserSettings::SetPendingPreferences(FRushlinePreferences Value)
{
    if (bVideoPreview) return;
    Value.Validate();
    PendingPreferences = Value;
    OnAudioPreferencesChanged.Broadcast();
    OnPendingPreferencesChanged.Broadcast();
}

void URushlineUserSettings::DiscardPendingPreferences()
{
    RevertVideoPreview();
    PendingPreferences = Preferences;
    OnAudioPreferencesChanged.Broadcast();
    OnPendingPreferencesChanged.Broadcast();
}

void URushlineUserSettings::ResetPendingPreferences()
{
    RevertVideoPreview();
    PendingPreferences = FRushlinePreferences();
    PendingPreferences.Video.Resolution = GetDesktopResolution();
    PendingPreferences.Video.Validate();
    OnAudioPreferencesChanged.Broadcast();
    OnPendingPreferencesChanged.Broadcast();
}

FRushlinePreferences URushlineUserSettings::GetAudioPreferences() const
{
    for (const auto& Owner : AudioPreviewOwners)
        if (Owner.IsValid()) return PendingPreferences;
    return Preferences;
}

void URushlineUserSettings::BeginAudioPreview(UObject* Owner)
{
    if (!IsValid(Owner)) return;
    AudioPreviewOwners.Add(Owner);
    OnAudioPreferencesChanged.Broadcast();
}

void URushlineUserSettings::EndAudioPreview(UObject* Owner)
{
    AudioPreviewOwners.Remove(Owner);
    OnAudioPreferencesChanged.Broadcast();
}

bool URushlineUserSettings::ApplyPendingPreferences()
{
    if ((bVideoPreview || NeedsVideoConfirmation()) && !bConfirmingVideo) return false;
    PendingPreferences.Validate();
    const bool bChanged = HasPendingChanges();
    const FRushlinePreferences Previous = Preferences;
    auto* Branch = GConfig->FindBranch(FName(*GGameUserSettingsIni), GGameUserSettingsIni);
    if (!Branch || Branch->IniPath.IsEmpty()) return false;
    const FConfigFile CacheBefore = Branch->InMemoryFile;
    const FConfigCommandStream SavedLayerBefore = Branch->SavedLayer;
    const FString Section = GetClass()->GetPathName();
    Preferences = PendingPreferences;
    PreferencesVersion = CurrentPreferencesVersion;
    SaveSettings();
    FConfigFile SavedFile;
    SavedFile.Read(Branch->IniPath);
    FString Expected, Actual;
    const bool bSaved = GConfig->GetString(*Section, TEXT("Preferences"), Expected, GGameUserSettingsIni) &&
        SavedFile.GetString(*Section, TEXT("Preferences"), Actual) && Expected == Actual;
    if (!bSaved)
    {
        Preferences = Previous;
        SyncNativeVideo();
        Branch->InMemoryFile = CacheBefore;
        Branch->SavedLayer = SavedLayerBefore;
        return false;
    }
    if (!(Previous.Video == Preferences.Video)) ApplyNonResolutionSettings();
    if (bChanged) OnPreferencesChanged.Broadcast();
    OnAudioPreferencesChanged.Broadcast();
    return true;
}

FString URushlineUserSettings::GetSettingsFilePath()
{
    const auto* Branch = GConfig ? GConfig->FindBranch(FName(*GGameUserSettingsIni), GGameUserSettingsIni) : nullptr;
    return Branch ? Branch->IniPath : FString();
}

void URushlineUserSettings::LoadSettings(bool bForceReload)
{
    if (bForceReload) LoadConfigIni(true);
    const FString Section = GetClass()->GetPathName();
    if (!GConfig->DoesSectionExist(*Section, GGameUserSettingsIni))
    {
        TArray<FString> LegacyValues;
        GConfig->GetSection(TEXT("/Script/Engine.GameUserSettings"), LegacyValues, GGameUserSettingsIni);
        for (const FString& Entry : LegacyValues)
        {
            FString Key, Value;
            if (Entry.Split(TEXT("="), &Key, &Value))
                GConfig->SetString(*Section, *Key, *Value, GGameUserSettingsIni);
        }
    }
    Preferences = FRushlinePreferences();
    PreferencesVersion = 0;
    Super::LoadSettings(false);
    if (PreferencesVersion < 3)
    {
        Preferences.Video.Resolution = GetScreenResolution();
        Preferences.Video.WindowMode = int32(GetFullscreenMode());
        Preferences.Video.bVSync = IsVSyncEnabled();
        Preferences.Video.GameplayFPS = GetFrameRateLimit();
        if (GConfig->DoesSectionExist(TEXT("ScalabilityGroups"), GGameUserSettingsIni))
            Preferences.Video.Quality = {GetViewDistanceQuality(), GetAntiAliasingQuality(), GetShadowQuality(),
            GetGlobalIlluminationQuality(), GetReflectionQuality(), GetPostProcessingQuality(), GetTextureQuality(),
            GetVisualEffectQuality(), GetFoliageQuality(), GetShadingQuality()};
    }
    if (PreferencesVersion < 5)
    {
        Preferences.KeyBindings.Remove(TEXT("CycleWeapon"));
        // A player may already use a number for a different action. Keep that explicit assignment.
        for (FName Slot : { FName(TEXT("SelectPistol")), FName(TEXT("SelectRifle")), FName(TEXT("SelectShotgun")) })
        {
            const FKey Number = RushlineBindings::Find(Slot)->DefaultKey;
            if (!Preferences.KeyBindings.Contains(Slot) && Preferences.KeyBindings.FindKey(Number))
                Preferences.KeyBindings.Add(Slot, EKeys::Invalid);
        }
    }
    if (PreferencesVersion < 6)
    {
        const FName MeleeId(TEXT("Melee"));
        const FKey Default = RushlineBindings::Find(MeleeId)->DefaultKey;
        if (!Preferences.KeyBindings.Contains(MeleeId) && Preferences.KeyBindings.FindKey(Default))
            Preferences.KeyBindings.Add(MeleeId, EKeys::Invalid);
    }
    const auto LoadedVideo = Preferences.Video;
    Preferences.Validate();
    // A saved monitor mode may no longer be usable after changing displays.
    // Validate against the current output before the game creates its window.
    // Editor sessions retain their saved game preferences without resizing PIE.
    if (!GIsEditor && !IsRunningDedicatedServer() && FSlateApplication::IsInitialized())
    {
        FDisplayMetrics Metrics;
        FDisplayMetrics::RebuildDisplayMetrics(Metrics);
        const FIntPoint Desktop(Metrics.PrimaryDisplayWidth, Metrics.PrimaryDisplayHeight);
        if (Desktop.X > 0 && Desktop.Y > 0)
        {
            auto& V = Preferences.Video;
            bool bUnavailable = LoadedVideo.WindowMode < 0 || LoadedVideo.WindowMode > 2 ||
                LoadedVideo.Resolution.X < 640 || LoadedVideo.Resolution.Y < 480 ||
                LoadedVideo.Resolution.X > 16384 || LoadedVideo.Resolution.Y > 16384;
            if (V.WindowMode == 0)
            {
                TArray<FIntPoint> Supported;
                // A failed enumeration is unknown support, not an unsupported mode.
                if (UKismetSystemLibrary::GetSupportedFullscreenResolutions(Supported) && !Supported.IsEmpty())
                    bUnavailable |= !Supported.Contains(V.Resolution);
            }
            else if (V.WindowMode == 2)
                bUnavailable |= V.Resolution.X > Desktop.X || V.Resolution.Y > Desktop.Y;
            if (bUnavailable) V.WindowMode = 1;
            if (V.WindowMode == 1) V.Resolution = Desktop;
        }
    }
    PreferencesVersion = CurrentPreferencesVersion;
    // Loading also interrupts any in-flight preview, before replacing its state.
    RevertVideoPreview();
    SyncNativeVideo();
    DiscardPendingPreferences();
    if (!(LoadedVideo == Preferences.Video) && !GIsEditor && !IsRunningDedicatedServer() && GetRushlineUserSettings() == this)
    {
        const auto& V = Preferences.Video;
        RequestResolutionChange(V.Resolution.X, V.Resolution.Y, EWindowMode::Type(V.WindowMode), true);
    }
    if (GetRushlineUserSettings() == this) EnsureSettingsTicker();
}

void URushlineUserSettings::ValidateSettings()
{
    Super::ValidateSettings();
    Preferences.Validate();
    PendingPreferences.Validate();
}

void URushlineUserSettings::SetToDefaults()
{
    Super::SetToDefaults();
    Preferences = FRushlinePreferences();
    PreferencesVersion = CurrentPreferencesVersion;
    DiscardPendingPreferences();
}

void URushlineUserSettings::SyncNativeVideo()
{
    const auto& V = Preferences.Video;
    const float ResolutionScale = ScalabilityQuality.ResolutionQuality;
    SetScreenResolution(V.Resolution);
    SetFullscreenMode(EWindowMode::Type(V.WindowMode));
    SetVSyncEnabled(V.bVSync);
    SetFrameRateLimit(V.GameplayFPS);
    if (V.Quality.Num() == 10)
    {
        SetViewDistanceQuality(V.Quality[0]); SetAntiAliasingQuality(V.Quality[1]); SetShadowQuality(V.Quality[2]);
        SetGlobalIlluminationQuality(V.Quality[3]); SetReflectionQuality(V.Quality[4]); SetPostProcessingQuality(V.Quality[5]);
        SetTextureQuality(V.Quality[6]); SetVisualEffectQuality(V.Quality[7]); SetFoliageQuality(V.Quality[8]); SetShadingQuality(V.Quality[9]);
    }
    ConfirmVideoMode();
    ScalabilityQuality.ResolutionQuality = ResolutionScale;
    SetDynamicResolutionEnabled(false);
}

void URushlineUserSettings::SaveSettings()
{
    // Provisional resolution requests never enter the engine's startup keys.
    SyncNativeVideo();
    Super::SaveSettings();
}

void URushlineUserSettings::ApplyNonResolutionSettings()
{
    if (GIsEditor || IsRunningDedicatedServer()) return;
    Super::ApplyNonResolutionSettings();
    // Engine startup loaded the old scalability section before we migrated the preferences.
    // The base implementation only applies the corrected groups after initialization.
    if (GEngine && !GEngine->IsInitialized())
        Scalability::SetQualityLevels(ScalabilityQuality);
    IConsoleManager::Get().FindConsoleVariable(TEXT("r.DefaultFeature.MotionBlur"))->Set(Preferences.Video.bMotionBlur ? 1 : 0, ECVF_SetByCode);
    IConsoleManager::Get().FindConsoleVariable(TEXT("r.MotionBlurQuality"))->Set(Preferences.Video.bMotionBlur ? 4 : 0, ECVF_SetByGameSetting);
    if (bUpscalingInitialized) ApplyUpscaling();
}

void URushlineUserSettings::ApplyUpscaling()
{
    if (GIsEditor || IsRunningDedicatedServer() || GetRushlineUserSettings() != this ||
        !GEngine->GameViewport || !GEngine->GameViewport->Viewport) return;
    UpscalingOutputSize = GEngine->GameViewport->Viewport->GetSizeXY();
    if (UpscalingOutputSize.X <= 0 || UpscalingOutputSize.Y <= 0) return;
    EffectiveUpscaling = RushlineUpscaling::Apply(Preferences.Video.Upscaling, UpscalingOutputSize);
    bUpscalingInitialized = true;
}

TArray<FIntPoint> URushlineUserSettings::GetAvailableResolutions(int32 WindowMode)
{
    TArray<FIntPoint> Result;
    if (WindowMode == 0) UKismetSystemLibrary::GetSupportedFullscreenResolutions(Result);
    else if (WindowMode == 2) UKismetSystemLibrary::GetConvenientWindowedResolutions(Result);
    FDisplayMetrics Metrics; FDisplayMetrics::RebuildDisplayMetrics(Metrics);
    const FIntPoint Desktop(Metrics.PrimaryDisplayWidth, Metrics.PrimaryDisplayHeight);
    if (WindowMode == 1) Result.Reset();
    if (Desktop.X > 0 && Desktop.Y > 0) Result.AddUnique(Desktop);
    if (Result.IsEmpty()) Result.Add(FIntPoint(1280, 720));
    Result.Sort([](const FIntPoint& A, const FIntPoint& B) { return A.X == B.X ? A.Y < B.Y : A.X < B.X; });
    return Result;
}

void URushlineUserSettings::RequestVideoOutput(const FRushlineVideoSettings& Video)
{
    if (GIsEditor || IsRunningDedicatedServer()) return;
    const FIntPoint Size = Video.WindowMode == 1 ? GetDesktopResolution() : Video.Resolution;
    RequestResolutionChange(Size.X, Size.Y, EWindowMode::Type(Video.WindowMode), false);
}

bool URushlineUserSettings::BeginVideoPreview(UObject* Owner)
{
    if (!IsValid(Owner) || bVideoPreview || !NeedsVideoConfirmation()) return false;
    const auto& V = PendingPreferences.Video;
    if (V.WindowMode == 0 && !GetAvailableResolutions(0).Contains(V.Resolution)) return false;
    bVideoPreview = true;
    VideoPreviewOwner = Owner;
    VideoDeadline = FPlatformTime::Seconds() + 15.;
    VideoResult = EVideoResult::None;
    EnsureSettingsTicker();
    RequestVideoOutput(V);
    OnVideoPreviewChanged.Broadcast();
    return true;
}

bool URushlineUserSettings::ConfirmVideoPreview()
{
    if (!bVideoPreview) return false;
    if (FPlatformTime::Seconds() >= VideoDeadline) { RevertVideoPreview(); return false; }
    TGuardValue<bool> ConfirmGuard(bConfirmingVideo, true);
    const bool bSaved = ApplyPendingPreferences();
    bVideoPreview = false;
    VideoPreviewOwner.Reset();
    if (!bSaved) RequestVideoOutput(Preferences.Video);
    VideoResult = bSaved ? EVideoResult::Kept : EVideoResult::SaveFailed;
    OnVideoPreviewChanged.Broadcast();
    return bSaved;
}

void URushlineUserSettings::RevertVideoPreview(bool bResetPendingMode)
{
    if (!bVideoPreview) return;
    bVideoPreview = false;
    VideoPreviewOwner.Reset();
    RequestVideoOutput(Preferences.Video);
    if (bResetPendingMode)
    {
        PendingPreferences.Video.Resolution = Preferences.Video.Resolution;
        PendingPreferences.Video.WindowMode = Preferences.Video.WindowMode;
    }
    VideoResult = EVideoResult::Reverted;
    OnVideoPreviewChanged.Broadcast();
}

int32 URushlineUserSettings::GetVideoPreviewSecondsRemaining() const
{
    return bVideoPreview ? FMath::Max(0, FMath::CeilToInt(VideoDeadline - FPlatformTime::Seconds())) : 0;
}

float URushlineUserSettings::GetEffectiveFrameRateLimit()
{
    UWorld* World = GEngine && GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
    auto* Controller = World ? Cast<ADSPlayerController>(World->GetFirstPlayerController()) : nullptr;
    const bool bGameplay = Controller && Controller->UsesGameplayFrameRateLimit();
    const bool bFocused = !FSlateApplication::IsInitialized() || FSlateApplication::Get().IsActive();
    return Preferences.Video.ResolveFrameRateLimit(bGameplay, bFocused);
}

void URushlineUserSettings::EnsureSettingsTicker()
{
    if (!SettingsTicker.IsValid()) SettingsTicker = FTSTicker::GetCoreTicker().AddTicker(
        FTickerDelegate::CreateUObject(this, &ThisClass::TickSettings), .1f);
}

bool URushlineUserSettings::TickSettings(float DeltaTime)
{
    if (bVideoPreview && (!VideoPreviewOwner.IsValid() || FPlatformTime::Seconds() >= VideoDeadline ||
        (!GIsEditor && FSlateApplication::IsInitialized() && !FSlateApplication::Get().IsActive()))) RevertVideoPreview();
    if (!GIsEditor && !IsRunningDedicatedServer() && GetRushlineUserSettings() == this)
    {
        if (GEngine->GameViewport && GEngine->GameViewport->Viewport &&
            (!bUpscalingInitialized || UpscalingOutputSize != GEngine->GameViewport->Viewport->GetSizeXY())) ApplyUpscaling();
        const float Limit = GetEffectiveFrameRateLimit();
        if (LastFrameRateLimit != Limit) { LastFrameRateLimit = Limit; SetFrameRateLimitCVar(Limit); }
    }
    return true;
}

void URushlineUserSettings::BeginDestroy()
{
    FTSTicker::GetCoreTicker().RemoveTicker(SettingsTicker);
    SettingsTicker.Reset();
    Super::BeginDestroy();
}

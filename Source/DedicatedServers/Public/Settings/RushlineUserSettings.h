#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameUserSettings.h"
#include "InputCoreTypes.h"
#include "Settings/RushlineVideoSettings.h"
#include "Containers/Ticker.h"
#include "RushlineUserSettings.generated.h"

USTRUCT(BlueprintType)
struct DEDICATEDSERVERS_API FRushlinePreferences
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadWrite) float MouseSensitivity = 1.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float ADSSensitivity = 1.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bInvertVertical = false;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bToggleAim = false;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bToggleCrouch = true;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float BaseFOV = 90.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float MasterVolume = 1.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float MusicVolume = 1.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float SFXVolume = 1.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float UIVolume = 1.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bShowFPS = false;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bShowPing = false;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bShowAdvancedStats = false;
    /** Only customized bindings are stored. Missing IDs use the current catalog defaults. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite) TMap<FName, FKey> KeyBindings;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FRushlineVideoSettings Video;

    void Validate();
    bool operator==(const FRushlinePreferences& Other) const;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FRushlinePreferencesChanged);

/** Engine-owned local preferences survive account changes and world travel. */
UCLASS(Config=GameUserSettings)
class DEDICATEDSERVERS_API URushlineUserSettings : public UGameUserSettings
{
    GENERATED_BODY()

public:
    UFUNCTION(BlueprintPure, Category="Settings") static URushlineUserSettings* GetRushlineUserSettings();
    UFUNCTION(BlueprintPure, Category="Settings") FRushlinePreferences GetAppliedPreferences() const { return Preferences; }
    UFUNCTION(BlueprintPure, Category="Settings") FRushlinePreferences GetPendingPreferences() const { return PendingPreferences; }
    UFUNCTION(BlueprintCallable, Category="Settings") void SetPendingPreferences(FRushlinePreferences Value);
    UFUNCTION(BlueprintCallable, Category="Settings") void DiscardPendingPreferences();
    UFUNCTION(BlueprintCallable, Category="Settings") void ResetPendingPreferences();
    /** Commits custom preferences without applying provisional video modes. */
    UFUNCTION(BlueprintCallable, Category="Settings") bool ApplyPendingPreferences();
    UFUNCTION(BlueprintPure, Category="Settings") bool HasPendingChanges() const { return !(Preferences == PendingPreferences); }

    UPROPERTY(BlueprintAssignable, Category="Settings") FRushlinePreferencesChanged OnPreferencesChanged;
    /** Event-driven views refresh pending values without polling every frame. */
    UPROPERTY(BlueprintAssignable, Category="Settings") FRushlinePreferencesChanged OnPendingPreferencesChanged;

    /** Audio previews never publish pending gameplay/input preferences. */
    FRushlinePreferences GetAudioPreferences() const;
    void BeginAudioPreview(UObject* Owner);
    void EndAudioPreview(UObject* Owner);
    FRushlinePreferencesChanged OnAudioPreferencesChanged;
    FRushlinePreferencesChanged OnVideoPreviewChanged;

    bool NeedsVideoConfirmation() const { return !Preferences.Video.SameVideoMode(PendingPreferences.Video); }
    bool BeginVideoPreview(UObject* Owner);
    bool ConfirmVideoPreview();
    void RevertVideoPreview(bool bResetPendingMode = true);
    bool IsVideoPreviewActive() const { return bVideoPreview; }
    bool OwnsVideoPreview(const UObject* Owner) const { return bVideoPreview && VideoPreviewOwner.Get() == Owner; }
    int32 GetVideoPreviewSecondsRemaining() const;
    enum class EVideoResult { None, Kept, Reverted, SaveFailed };
    EVideoResult GetVideoResult() const { return VideoResult; }
    static TArray<FIntPoint> GetAvailableResolutions(int32 WindowMode);
    /** Physical path behind the engine's config alias, including command-line overrides. */
    static FString GetSettingsFilePath();
    FRushlineUpscalingState GetEffectiveUpscaling() const { return EffectiveUpscaling; }
    virtual float GetEffectiveFrameRateLimit() override;
    virtual void ApplyNonResolutionSettings() override;
    virtual void SaveSettings() override;
    virtual void BeginDestroy() override;

    virtual void LoadSettings(bool bForceReload = false) override;
    virtual void ValidateSettings() override;
    virtual void SetToDefaults() override;

private:
    void ApplyUpscaling();
    FRushlineUpscalingState EffectiveUpscaling;
    FIntPoint UpscalingOutputSize = FIntPoint::ZeroValue;
    bool bUpscalingInitialized = false;
    void SyncNativeVideo();
    void RequestVideoOutput(const FRushlineVideoSettings& Video);
    void EnsureSettingsTicker();
    bool TickSettings(float DeltaTime);
    bool bVideoPreview = false;
    bool bConfirmingVideo = false;
    double VideoDeadline = 0.;
    float LastFrameRateLimit = -1.f;
    EVideoResult VideoResult = EVideoResult::None;
    TWeakObjectPtr<UObject> VideoPreviewOwner;
    FTSTicker::FDelegateHandle SettingsTicker;
    TSet<TWeakObjectPtr<UObject>> AudioPreviewOwners;
    static constexpr int32 CurrentPreferencesVersion = 6;
    UPROPERTY(Config) int32 PreferencesVersion = 0;
    UPROPERTY(Config) FRushlinePreferences Preferences;
    UPROPERTY(Transient) FRushlinePreferences PendingPreferences;
};

#include "Settings/RushlineVideoSettings.h"

void FRushlineVideoSettings::Validate()
{
    Upscaling.Validate();
    if (WindowMode < 0 || WindowMode > 2) WindowMode = 1;
    if (Resolution.X < 640 || Resolution.Y < 480 || Resolution.X > 16384 || Resolution.Y > 16384)
        Resolution = FIntPoint(1920, 1080);
    auto Cap = [](float Value, float Default)
    {
        if (!FMath::IsFinite(Value)) return Default;
        return Value <= 0.f ? 0.f : FMath::Clamp(Value, 15.f, 1000.f);
    };
    GameplayFPS = Cap(GameplayFPS, 0.f);
    MenuFPS = Cap(MenuFPS, 60.f);
    BackgroundFPS = Cap(BackgroundFPS, 30.f);
    if (Quality.Num() != 10) SetPreset(2);
    for (int32& Level : Quality) Level = FMath::Clamp(Level, 0, 3);
    const int32 Preset = GetPreset();
    if (Preset == 0 || Preset == 1) SetPreset(2);
    // Custom settings can reduce other costs while retaining the arena's Lumen lighting.
    Quality[3] = FMath::Max(Quality[3], 2);
}

void FRushlineVideoSettings::SetPreset(int32 Level) { Quality.Init(FMath::Clamp(Level, 2, 3), 10); }
int32 FRushlineVideoSettings::GetPreset() const
{
    if (Quality.Num() != 10) return -1;
    for (int32 Level : Quality) if (Level != Quality[0]) return -1;
    return Quality[0];
}
float FRushlineVideoSettings::ResolveFrameRateLimit(bool bGameplay, bool bFocused) const
{
    float Limit = bGameplay ? GameplayFPS : MenuFPS;
    if (!bFocused && BackgroundFPS > 0.f) Limit = Limit > 0.f ? FMath::Min(Limit, BackgroundFPS) : BackgroundFPS;
    return Limit;
}
bool FRushlineVideoSettings::SameVideoMode(const FRushlineVideoSettings& Other) const
{
    return WindowMode == Other.WindowMode && (WindowMode == 1 || Resolution == Other.Resolution);
}
bool FRushlineVideoSettings::operator==(const FRushlineVideoSettings& Other) const
{
    return Resolution == Other.Resolution && WindowMode == Other.WindowMode && bVSync == Other.bVSync &&
        GameplayFPS == Other.GameplayFPS && MenuFPS == Other.MenuFPS && BackgroundFPS == Other.BackgroundFPS &&
        Quality == Other.Quality && bMotionBlur == Other.bMotionBlur && Upscaling == Other.Upscaling;
}

#include "Settings/RushlineUpscaling.h"
#include "HAL/IConsoleManager.h"
#include "Modules/ModuleManager.h"
#if RUSHLINE_WITH_UPSCALING
#include "DLSSLibrary.h"
#include "FFXFSR3TemporalUpscaling.h"
#include "DynamicRHI.h"
#include "RHI.h"
#include "RenderingThread.h"
#endif

void FRushlineUpscalingSettings::Validate()
{
    if (Method < 0 || Method > 3) Method = 1;
    FSRQuality = FMath::Clamp(FSRQuality, 0, 4);
    DLSSQuality = FMath::Clamp(DLSSQuality, 0, 4);
    TSRPercentage = FMath::IsFinite(TSRPercentage) ? FMath::Clamp(TSRPercentage, 50.f, 100.f) : 100.f;
    Sharpness = FMath::IsFinite(Sharpness) ? FMath::Clamp(Sharpness, 0.f, 1.f) : 0.f;
}

bool FRushlineUpscalingSettings::operator==(const FRushlineUpscalingSettings& O) const
{
    return Method == O.Method && FSRQuality == O.FSRQuality && DLSSQuality == O.DLSSQuality &&
        TSRPercentage == O.TSRPercentage && Sharpness == O.Sharpness;
}

FText RushlineUpscaling::MethodName(int32 Method)
{
    static const TCHAR* Names[] = {TEXT("Native (TAA)"), TEXT("Unreal TSR"), TEXT("AMD FSR"), TEXT("NVIDIA DLSS")};
    return FText::FromString(Names[FMath::Clamp(Method, 0, 3)]);
}
FText RushlineUpscaling::QualityName(int32 Quality, int32 Method)
{
    static const TCHAR* Names[] = {TEXT("Quality"), TEXT("Balanced"), TEXT("Performance"), TEXT("Ultra Performance"), TEXT("Native AA")};
    return FText::FromString(Quality == 4 && Method == 3 ? TEXT("DLAA") : Names[FMath::Clamp(Quality, 0, 4)]);
}

FRushlineUpscalingCapabilities RushlineUpscaling::Query(FIntPoint OutputSize)
{
    FRushlineUpscalingCapabilities C;
    C.FSRReason = TEXT("FSR is unavailable on this rendering platform.");
    C.DLSSReason = TEXT("DLSS is unavailable in this build.");
#if RUSHLINE_WITH_UPSCALING
    if (IsRunningDedicatedServer() || !GDynamicRHI) return C;
    auto* FSR = FModuleManager::GetModulePtr<IFFXFSR3TemporalUpscalingModule>(TEXT("FFXFSR3TemporalUpscaling"));
    // Match the installed plugin's view-extension gate, not GPU brand alone.
    C.bFSR = FSR && FSR->GetTemporalUpscaler() && FSR->IsPlatformSupported(GMaxRHIShaderPlatform) &&
        (GMaxRHIFeatureLevel > ERHIFeatureLevel::SM5 ||
        (GMaxRHIFeatureLevel == ERHIFeatureLevel::SM5 && FString(GDynamicRHI->GetName()) == TEXT("D3D12")));
    if (C.bFSR)
    {
        C.FSRReason.Empty();
        for (uint32 Mode : {1u, 2u, 3u, 4u, 0u}) C.FSRPercentages.Add(100.f * FSR->GetResolutionFraction(Mode));
    }
    if (!FModuleManager::Get().IsModuleLoaded(TEXT("DLSS"))) return C;
    const UDLSSSupport Support = UDLSSLibrary::QueryDLSSSupport();
    C.bDLSS = Support == UDLSSSupport::Supported;
    if (C.bDLSS)
    {
        C.DLSSReason.Empty();
        for (UDLSSMode Mode : {UDLSSMode::Quality, UDLSSMode::Balanced, UDLSSMode::Performance, UDLSSMode::UltraPerformance, UDLSSMode::DLAA})
        {
            bool Supported = false, Fixed = false;
            float Optimal = 0, Min = 0, Max = 0, Sharp = 0;
            UDLSSLibrary::GetDLSSModeInformation(Mode, FVector2D(OutputSize.X, OutputSize.Y), Supported, Optimal, Fixed, Min, Max, Sharp);
            C.DLSSPercentages.Add(Supported && Optimal >= Min && Optimal <= Max ? Optimal : 0.f);
        }
    }
    else if (Support == UDLSSSupport::NotSupportedIncompatibleHardware) C.DLSSReason = TEXT("DLSS requires a supported NVIDIA RTX GPU.");
    else if (Support == UDLSSSupport::NotSupportedDriverOutOfDate)
    {
        int32 Major = 0, Minor = 0; UDLSSLibrary::GetDLSSMinimumDriverVersion(Major, Minor);
        C.DLSSReason = FString::Printf(TEXT("DLSS requires NVIDIA driver %d.%d or newer."), Major, Minor);
    }
    else if (Support == UDLSSSupport::NotSupportedOperatingSystemOutOfDate) C.DLSSReason = TEXT("DLSS requires a newer Windows version.");
    else if (Support == UDLSSSupport::NotSupportedIncompatibleAPICaptureToolActive) C.DLSSReason = TEXT("DLSS is unavailable while this graphics capture tool is active.");
    else C.DLSSReason = TEXT("DLSS is unavailable with the current GPU, driver or graphics API.");
#endif
    return C;
}

FRushlineUpscalingState RushlineUpscaling::Resolve(const FRushlineUpscalingSettings& Settings, const FRushlineUpscalingCapabilities& C)
{
    auto S = Settings; S.Validate();
    FRushlineUpscalingState R; R.Method = S.Method;
    R.Percentage = S.Method == 1 ? S.TSRPercentage : 100.f;
    if (S.Method >= 2)
    {
        R.Quality = S.Method == 2 ? S.FSRQuality : S.DLSSQuality;
        const bool Available = S.Method == 2 ? C.bFSR : C.bDLSS;
        const auto& Percentages = S.Method == 2 ? C.FSRPercentages : C.DLSSPercentages;
        if (!Available) R.Reason = S.Method == 2 ? C.FSRReason : C.DLSSReason;
        else if (!Percentages.IsValidIndex(R.Quality) || !FMath::IsFinite(Percentages[R.Quality]) || Percentages[R.Quality] < 25.f || Percentages[R.Quality] > 100.f)
            R.Reason = TEXT("The saved quality mode is unavailable at this output resolution.");
        else R.Percentage = Percentages[R.Quality];
        if (!R.Reason.IsEmpty() || !Available)
        {
            R.Method = 1; R.Percentage = S.TSRPercentage;
            R.Reason += TEXT(" Using Unreal TSR; your requested choice is retained.");
        }
    }
    return R;
}

FRushlineUpscalingState RushlineUpscaling::Apply(const FRushlineUpscalingSettings& Settings, FIntPoint OutputSize)
{
    const auto Capabilities = Query(OutputSize);
    FRushlineUpscalingState R = Resolve(Settings, Capabilities);
#if RUSHLINE_WITH_UPSCALING
    if (IsRunningDedicatedServer() || !GDynamicRHI) return R;
    check(IsInGameThread());
    FlushRenderingCommands();
    auto Set = [](const TCHAR* Name, float Value)
    {
        if (auto* CVar = IConsoleManager::Get().FindConsoleVariable(Name))
            if (!FMath::IsNearlyEqual(CVar->GetFloat(), Value)) CVar->Set(Value, ECVF_SetByCode);
    };
    // Disable previous owners before choosing AA/scale. FSR's disable callback restores its saved scale.
    Set(TEXT("r.FidelityFX.FSR3.Enabled"), 0);
    if (FModuleManager::Get().IsModuleLoaded(TEXT("DLSS"))) UDLSSLibrary::EnableDLSS(false);
    // EnableDLSS returns early on unsupported hardware; clear a stale saved CVar too.
    if (!Capabilities.bDLSS)
        if (auto* Enable = IConsoleManager::Get().FindConsoleVariable(TEXT("r.NGX.DLSS.Enable"))) Enable->Set(0, ECVF_SetByCommandline);
    Set(TEXT("r.NIS.Enable"), 0); Set(TEXT("r.NIS.Upscaling"), 0); Set(TEXT("r.NIS.Sharpness"), 0);
    Set(TEXT("r.NGX.DLSS.Sharpness"), 0);
    Set(TEXT("r.FidelityFX.FSR3.Sharpness"), 0);
    Set(TEXT("r.Tonemapper.Sharpen"), 0);
    Set(TEXT("r.FidelityFX.FI.Enabled"), 0);
    Set(TEXT("r.DynamicRes.OperationMode"), 0);
    Set(TEXT("r.AntiAliasingMethod"), R.Method == 1 ? 4 : 2);
    // The DLSS library uses Commandline priority for this switch.
    if (auto* CVar = IConsoleManager::Get().FindConsoleVariable(TEXT("r.TemporalAA.Upscaler"))) CVar->Set(1, ECVF_SetByCommandline);
    Set(TEXT("r.TemporalAA.Upsampling"), 1);
    if (R.Method == 2)
    {
        Set(TEXT("r.FidelityFX.FSR3.QualityMode"), R.Quality == 4 ? 0 : R.Quality + 1);
        Set(TEXT("r.FidelityFX.FSR3.Enabled"), 1);
    }
    else if (R.Method == 3) UDLSSLibrary::EnableDLSS(true);
    // Set scale last: FSR enable/disable and quality callbacks also write this CVar.
    Set(TEXT("r.ScreenPercentage"), R.Percentage);
    const float Sharpness = FMath::Clamp(Settings.Sharpness, 0.f, 1.f);
    Set(R.Method == 2 ? TEXT("r.FidelityFX.FSR3.Sharpness") : TEXT("r.Tonemapper.Sharpen"), Sharpness);
    FlushRenderingCommands();
    auto Read = [](const TCHAR* Name) { auto* V = IConsoleManager::Get().FindConsoleVariable(Name); return V ? V->GetFloat() : 0.f; };
    const bool FSRActive = Read(TEXT("r.FidelityFX.FSR3.Enabled")) != 0;
    const bool DLSSActive = Capabilities.bDLSS && Read(TEXT("r.NGX.DLSS.Enable")) != 0;
    const int32 AppliedMethod = FSRActive ? 2 : DLSSActive ? 3 : Read(TEXT("r.AntiAliasingMethod")) == 4 ? 1 : 0;
    const float AppliedPercentage = Read(TEXT("r.ScreenPercentage"));
    if ((FSRActive && DLSSActive) || AppliedMethod != R.Method || !FMath::IsNearlyEqual(AppliedPercentage, R.Percentage, .05f))
        R.Reason = TEXT("Rendering is overridden by console or launch settings. The saved choice will be retried on the next launch.");
    R.Method = AppliedMethod; R.Percentage = AppliedPercentage;
#endif
    return R;
}

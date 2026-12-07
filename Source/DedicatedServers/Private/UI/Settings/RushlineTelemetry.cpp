#include "UI/Settings/RushlineTelemetry.h"
#include "Settings/RushlineUserSettings.h"
#include "Components/TextBlock.h"
#include "Engine/NetDriver.h"
#include "Engine/NetConnection.h"
#include "Engine/World.h"
#include "GameFramework/PlayerState.h"
#include "TimerManager.h"
#if PLATFORM_WINDOWS && !UE_SERVER
#include "DynamicRHI.h"
#include "RenderTimer.h"
#include "Windows/AllowWindowsPlatformTypes.h"
THIRD_PARTY_INCLUDES_START
#include <d3d12.h>
#include <dxgi1_4.h>
#include <winternl.h>
#include <d3dkmthk.h>
THIRD_PARTY_INCLUDES_END
#include "Windows/HideWindowsPlatformTypes.h"
#endif

void URushlineTelemetry::NativeConstruct()
{
    Super::NativeConstruct();
    if (auto* Settings = URushlineUserSettings::GetRushlineUserSettings())
        Settings->OnPreferencesChanged.AddUniqueDynamic(this, &ThisClass::ApplyGroups);
    ApplyGroups();
}

void URushlineTelemetry::NativeDestruct()
{
    if (auto* Settings = URushlineUserSettings::GetRushlineUserSettings())
        Settings->OnPreferencesChanged.RemoveDynamic(this, &ThisClass::ApplyGroups);
    if (GetWorld()) GetWorld()->GetTimerManager().ClearTimer(RefreshTimer);
    Super::NativeDestruct();
}

void URushlineTelemetry::ApplyGroups()
{
    const auto* Settings = URushlineUserSettings::GetRushlineUserSettings();
    if (!Settings || !GetWorld()) return;
    const auto P = Settings->GetAppliedPreferences();
    bFPS = P.bShowFPS;
    bNetwork = P.bShowPing;
    bAdvanced = P.bShowAdvancedStats;
    const auto ShowCell = [this](const TCHAR* Id, bool bShown)
    {
        if (auto* Cell = GetWidgetFromName(FName(FString(Id) + TEXT("Cell"))))
            Cell->SetVisibility(bShown ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
    };
    ShowCell(TEXT("FPS"), bFPS);
    ShowCell(TEXT("Ping"), bNetwork);
    ShowCell(TEXT("Loss"), bNetwork);
    for (const TCHAR* Id : {TEXT("Frame"), TEXT("Game"), TEXT("Render"), TEXT("GPUTime"), TEXT("Temp"), TEXT("VRAM"), TEXT("CPU"), TEXT("GPU")})
        ShowCell(Id, bAdvanced);
    GetWorld()->GetTimerManager().ClearTimer(RefreshTimer);
    LastFrame = GFrameCounter;
    LastRefresh = FPlatformTime::Seconds();
    LastHardware = 0;
    PreviousNodeTimes.Reset();
    if (bFPS || bAdvanced || bNetwork)
    {
        Refresh();
        GetWorld()->GetTimerManager().SetTimer(RefreshTimer, this, &ThisClass::Refresh, 0.25f, true);
    }
}

void URushlineTelemetry::SetReading(FName Name, const FString& Reading)
{
    if (auto* Text = Cast<UTextBlock>(GetWidgetFromName(Name)))
        Text->SetText(FText::FromString(Reading));
}

void URushlineTelemetry::Value(FName Name, double Number, int32 Precision)
{
    SetReading(Name, Number >= 0 && FMath::IsFinite(Number)
        ? FString::Printf(TEXT("%.*f"), Precision, Number) : TEXT("\u2014"));
}

void URushlineTelemetry::Refresh()
{
    const double Now = FPlatformTime::Seconds();
    const uint64 Frames = GFrameCounter - LastFrame;
    const double Elapsed = Now - LastRefresh;
    if (bFPS) Value(TEXT("FPS"), Frames && Elapsed > 0 ? Frames / Elapsed : -1);
    if (bAdvanced)
    {
        Value(TEXT("Frame"), Frames ? 1000.0 * Elapsed / Frames : -1, 1);
#if PLATFORM_WINDOWS && !UE_SERVER
        auto Milliseconds = [](uint32 Cycles) { return Cycles ? FPlatformTime::ToMilliseconds(Cycles) : -1.; };
        Value(TEXT("Game"), Milliseconds(GGameThreadTime), 1);
        Value(TEXT("Render"), Milliseconds(GRenderThreadTime), 1);
        Value(TEXT("GPUTime"), Milliseconds(GDynamicRHI ? RHIGetGPUFrameCycles() : 0), 1);
        if (Now - LastHardware >= 1.0) { ReadHardware(Now); LastHardware = Now; }
#endif
    }
    LastFrame = GFrameCounter;
    LastRefresh = Now;
    if (bNetwork)
    {
        auto* World = GetWorld();
        auto* Driver = World->GetNetDriver();
        auto* Connection = Driver ? Driver->ServerConnection.Get() : nullptr;
        const auto* State = GetOwningPlayerState<APlayerState>();
        if (World->GetNetMode() == NM_ListenServer) SetReading(TEXT("Ping"), TEXT("Host"));
        else Value(TEXT("Ping"), Connection && State && State->GetPingInMilliseconds() > 0 ? State->GetPingInMilliseconds() : -1);
        Value(TEXT("Loss"), Connection && Connection->InPacketsPerSecond > 0 ? 100. * Connection->GetInLossPercentage().GetLossPercentage() : -1, 1);
    }
}

void URushlineTelemetry::ReadHardware(double Now)
{
#if PLATFORM_WINDOWS && !UE_SERVER
    Value(TEXT("CPU"), FPlatformTime::GetCPUTime().CPUTimePct);
    double Usage = -1, Temperature = -1, Memory = -1;
    if (GDynamicRHI && GDynamicRHI->GetInterfaceType() == ERHIInterfaceType::D3D12)
    {
        auto* Device = static_cast<ID3D12Device*>(GDynamicRHI->RHIGetNativeDevice());
        if (Device)
        {
            const LUID AdapterId = Device->GetAdapterLuid();
            TRefCountPtr<IDXGIFactory4> Factory;
            TRefCountPtr<IDXGIAdapter3> Adapter;
            DXGI_QUERY_VIDEO_MEMORY_INFO Info{};
            if (SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(Factory.GetInitReference()))) &&
                SUCCEEDED(Factory->EnumAdapterByLuid(AdapterId, IID_PPV_ARGS(Adapter.GetInitReference()))) &&
                SUCCEEDED(Adapter->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &Info)) && Info.Budget)
                Memory = 100. * Info.CurrentUsage / Info.Budget;

            D3DKMT_OPENADAPTERFROMLUID Open{};
            Open.AdapterLuid = AdapterId;
            if (D3DKMTOpenAdapterFromLuid(&Open) >= 0)
            {
                D3DKMT_ADAPTER_PERFDATA Perf{};
                D3DKMT_QUERYADAPTERINFO Query{};
                Query.hAdapter = Open.hAdapter;
                Query.Type = KMTQAITYPE_ADAPTERPERFDATA;
                Query.pPrivateDriverData = &Perf;
                Query.PrivateDriverDataSize = sizeof(Perf);
                if (D3DKMTQueryAdapterInfo(&Query) >= 0 && Perf.Temperature > 0) Temperature = Perf.Temperature / 10.;
                D3DKMT_CLOSEADAPTER Close{Open.hAdapter};
                D3DKMTCloseAdapter(&Close);
            }
            D3DKMT_QUERYSTATISTICS Stats{};
            Stats.AdapterLuid = AdapterId;
            Stats.Type = D3DKMT_QUERYSTATISTICS_ADAPTER;
            if (D3DKMTQueryStatistics(&Stats) >= 0)
            {
                const int32 Count = Stats.QueryResult.AdapterInformation.NodeCount;
                const bool bBaseline = LastHardware > 0 && PreviousNodeTimes.Num() == Count;
                PreviousNodeTimes.SetNumZeroed(Count);
                Stats.Type = D3DKMT_QUERYSTATISTICS_NODE;
                for (int32 Index = 0; Index < Count; ++Index)
                {
                    Stats.QueryNode.NodeId = Index;
                    const int64 Current = D3DKMTQueryStatistics(&Stats) >= 0
                        ? Stats.QueryResult.NodeInformation.GlobalInformation.RunningTime.QuadPart : -1;
                    const int64 Previous = PreviousNodeTimes[Index];
                    if (bBaseline && Previous >= 0 && Current >= Previous)
                        Usage = FMath::Max(Usage, FMath::Clamp((Current - Previous) / ((Now - LastHardware) * 100000.), 0., 100.));
                    PreviousNodeTimes[Index] = Current;
                }
            }
            else PreviousNodeTimes.Reset();
        }
    }
    Value(TEXT("Temp"), Temperature);
    Value(TEXT("VRAM"), Memory);
    Value(TEXT("GPU"), Usage);
#endif
}

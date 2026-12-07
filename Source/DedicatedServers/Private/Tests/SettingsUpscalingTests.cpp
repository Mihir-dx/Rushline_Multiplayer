#include "Settings/RushlineUserSettings.h"
#include "Misc/AutomationTest.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/CommandLine.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformFileManager.h"
#include "HAL/IConsoleManager.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "UnrealClient.h"
#if WITH_DEV_AUTOMATION_TESTS && RUSHLINE_WITH_UPSCALING
#include "SceneViewExtension.h"
#include "TemporalUpscaler.h"
#include "DynamicResolutionState.h"
#include "Misc/ScopeLock.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSettingsUpscalingModelTest, "Rushline.Settings.UpscalingModel",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FSettingsUpscalingModelTest::RunTest(const FString& Parameters)
{
    FRushlineUpscalingSettings U;
    FRushlineUpscalingCapabilities C;
    C.DLSSReason = TEXT("Unsupported GPU."); C.FSRReason = TEXT("Unsupported API.");
    U.Method = 3; U.TSRPercentage = 77; U.DLSSQuality = 1;
    auto R = RushlineUpscaling::Resolve(U, C);
    TestEqual(TEXT("Unavailable DLSS falls back to TSR"), R.Method, 1);
    TestEqual(TEXT("Fallback uses remembered TSR scale"), R.Percentage, 77.f);
    TestEqual(TEXT("Requested provider is retained"), U.Method, 3);
    TestTrue(TEXT("Fallback explains reason"), R.Reason.Contains(TEXT("Unsupported GPU")));
    C.bDLSS = true; C.DLSSPercentages = {66.6667f, 58.f, 50.f, 33.3333f, 100.f};
    R = RushlineUpscaling::Resolve(U, C);
    TestEqual(TEXT("DLSS recovers when available"), R.Method, 3);
    TestEqual(TEXT("DLSS uses queried quality percentage"), R.Percentage, 58.f);
    C.DLSSPercentages[1] = 0;
    TestEqual(TEXT("Unsupported mode falls back"), RushlineUpscaling::Resolve(U, C).Method, 1);
    U.Method = 0; TestEqual(TEXT("Native is always full resolution"), RushlineUpscaling::Resolve(U, C).Percentage, 100.f);
    U.Method = 99; U.Sharpness = 9; U.TSRPercentage = 5; U.Validate();
    TestEqual(TEXT("Invalid method recovers to TSR"), U.Method, 1);
    TestEqual(TEXT("Render scale clamps"), U.TSRPercentage, 50.f);
    TestEqual(TEXT("Sharpening clamps"), U.Sharpness, 1.f);
    FRushlineVideoSettings Video; Video.Upscaling = U; Video.SetPreset(0);
    TestTrue(TEXT("Preset preserves upscaling"), Video.Upscaling == U);

    const FString File = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Automation") / (FGuid::NewGuid().ToString() + TEXT(".ini")));
    IFileManager::Get().MakeDirectory(*FPaths::GetPath(File), true);
    TGuardValue<FString> ConfigGuard(GGameUserSettingsIni, File);
    FFileHelper::SaveStringToFile(TEXT("[/Script/DedicatedServers.RushlineUserSettings]\nVersion=5\nPreferencesVersion=3\nPreferences=(MouseSensitivity=1.75,BaseFOV=103,Video=(GameplayFPS=123,MenuFPS=77,BackgroundFPS=33))\n"), *File);
    GConfig->LoadFile(File);
    auto* S = NewObject<URushlineUserSettings>(); S->LoadSettings();
    TestEqual(TEXT("Migration retains gameplay preference"), S->GetAppliedPreferences().BaseFOV, 103.f);
    TestEqual(TEXT("Migration retains frame cap"), S->GetAppliedPreferences().Video.MenuFPS, 77.f);
    TestEqual(TEXT("Migration preserves FSR Quality baseline"), S->GetAppliedPreferences().Video.Upscaling.Method, 2);
    auto P = S->GetAppliedPreferences(); P.Video.Upscaling = U;
    P.Video.Upscaling.FSRQuality = 2; P.Video.Upscaling.DLSSQuality = 4;
    S->SetPendingPreferences(P); TestTrue(TEXT("Upscaling edits mark dirty"), S->HasPendingChanges());
    S->DiscardPendingPreferences(); TestEqual(TEXT("Discard restores method"), S->GetPendingPreferences().Video.Upscaling.Method, 2);
    S->SetPendingPreferences(P); TestTrue(TEXT("Apply saves"), S->ApplyPendingPreferences());
    auto* Reloaded = NewObject<URushlineUserSettings>(); Reloaded->LoadSettings();
    TestTrue(TEXT("All provider choices round-trip"), Reloaded->GetAppliedPreferences() == P);
    GConfig->UnloadFile(File); IFileManager::Get().Delete(*File);
    return true;
}

namespace RushlineUpscalingTest
{
    // Runs after vendor view extensions and observes their actual interface selection.
    class FObserver : public FSceneViewExtensionBase
    {
    public:
        FObserver(const FAutoRegister& A) : FSceneViewExtensionBase(A) {}
        void SetupViewFamily(FSceneViewFamily&) override {}
        void SetupView(FSceneViewFamily&, FSceneView&) override {}
        int32 GetPriority() const override { return -10000; }
        void BeginRenderViewFamily(FSceneViewFamily&) override {}
        struct FSnapshot { FString Name; int32 AA = -1, Frames = 0; float Percentage = 0; };
        FSnapshot Snapshot() const { FScopeLock Lock(&Mutex); return State; }
        void PreRenderViewFamily_RenderThread(FRDGBuilder&, FSceneViewFamily& Family) override
        {
            if (Family.Views.IsEmpty() || !Family.Views[0]->bIsGameView) return;
            FScopeLock Lock(&Mutex);
            const auto* Upscaler = Family.GetTemporalUpscalerInterface();
            State.Name = Upscaler ? Upscaler->GetDebugName() : TEXT("Engine");
            State.AA = int32(Family.Views[0]->AntiAliasingMethod);
            State.Percentage = Family.GetScreenPercentageInterface()->GetResolutionFractionsUpperBound()[GDynamicPrimaryResolutionFraction] * 100.f;
            ++State.Frames;
        }
    private:
        mutable FCriticalSection Mutex;
        FSnapshot State;
    };
    class FFlow : public IAutomationLatentCommand
    {
    public:
        FFlow(FAutomationTestBase* T) : Test(T), Started(FPlatformTime::Seconds()) {}
        bool Update() override
        {
            const double Now = FPlatformTime::Seconds();
            auto* S = URushlineUserSettings::GetRushlineUserSettings();
            if (Now - Started > 180.) { Test->AddError(TEXT("Upscaling rendering timed out")); return true; }
            if (!S || !GEngine->GameViewport || !GEngine->GameViewport->Viewport) return false;
            if (!Observer)
            {
                Path = S->GetSettingsFilePath();
                if (GIsEditor || !Path.Contains(TEXT("SettingsVerification"))) { Test->AddError(TEXT("Requires standalone game and isolated SettingsVerification config")); return true; }
                Observer = FSceneViewExtensions::NewExtension<FObserver>();
                Original = S->GetAppliedPreferences();
                if (FParse::Param(FCommandLine::Get(), TEXT("UpscalingReload")))
                {
                    if (FParse::Param(FCommandLine::Get(), TEXT("ExpectNoDLSS")))
                    {
                        Test->TestFalse(TEXT("Unavailable-provider fixture actually disables DLSS"), RushlineUpscaling::Query(GEngine->GameViewport->Viewport->GetSizeXY()).bDLSS);
                        Test->TestEqual(TEXT("Unavailable saved DLSS renders through TSR"), S->GetEffectiveUpscaling().Method, 1);
                    }
                    Test->TestEqual(TEXT("Fresh process restores requested DLSS"), Original.Video.Upscaling.Method, 3);
                    Test->TestEqual(TEXT("Fresh process retains separate FSR quality"), Original.Video.Upscaling.FSRQuality, 1);
                    Test->TestEqual(TEXT("Fresh process retains separate TSR scale"), Original.Video.Upscaling.TSRPercentage, 75.f);
                    Stage = 3; At = Now; return false;
                }
                Caps = RushlineUpscaling::Query(GEngine->GameViewport->Viewport->GetSizeXY());
                Test->AddInfo(FString::Printf(TEXT("Capabilities FSR=%d DLSS=%d; %s %s"), Caps.bFSR, Caps.bDLSS, *Caps.FSRReason, *Caps.DLSSReason));
                Cases = {{0,0},{1,0},{2,0},{3,0},{2,1},{3,1},{0,0},{3,4},{2,4},{1,0},{2,2},{3,2},{2,3},{3,3}};
                At = Now; return false;
            }
            if (Now - At < 2.) return false;
            if (Stage == 0)
            {
                auto P = S->GetAppliedPreferences();
                P.Video.Upscaling.Method = Cases[Case].X;
                if (P.Video.Upscaling.Method == 2) P.Video.Upscaling.FSRQuality = Cases[Case].Y;
                if (P.Video.Upscaling.Method == 3) P.Video.Upscaling.DLSSQuality = Cases[Case].Y;
                P.Video.Upscaling.TSRPercentage = 75.f; P.Video.Upscaling.Sharpness = .4f;
                Expected = RushlineUpscaling::Resolve(P.Video.Upscaling, Caps);
                S->SetPendingPreferences(P);
                Test->TestTrue(TEXT("Provider change saves without display confirmation"), S->ApplyPendingPreferences());
                FramesAt = Observer->Snapshot().Frames; Stage = 1; At = Now; return false;
            }
            if (Stage == 1 || Stage == 3)
            {
                if (Stage == 3) Expected = RushlineUpscaling::Resolve(Original.Video.Upscaling, RushlineUpscaling::Query(GEngine->GameViewport->Viewport->GetSizeXY()));
                const auto Frame = Observer->Snapshot();
                Test->TestTrue(TEXT("Rendered frames after switching"), Frame.Frames > FramesAt);
                Test->AddInfo(FString::Printf(TEXT("Case %d: effective=%d quality=%d renderer=%s AA=%d renderScale=%.3f"), Case, Expected.Method, Expected.Quality, *Frame.Name, Frame.AA, Frame.Percentage));
                Test->TestTrue(TEXT("Actual temporal interface matches selection"), Expected.Method < 2 ? Frame.Name == TEXT("Engine") :
                    Frame.Name.Contains(Expected.Method == 2 ? TEXT("FSR") : TEXT("DLSS")));
                Test->TestEqual(TEXT("Actual AA matches method"), Frame.AA, Expected.Method == 1 ? 4 : 2);
                Test->TestTrue(TEXT("Rendered scale matches quality"), FMath::IsNearlyEqual(Frame.Percentage, Expected.Percentage, .1f));
                auto CVar = [](const TCHAR* Name) { auto* V = IConsoleManager::Get().FindConsoleVariable(Name); return V ? V->GetFloat() : 0.f; };
                Test->TestTrue(TEXT("Scale matches requested quality"), FMath::IsNearlyEqual(CVar(TEXT("r.ScreenPercentage")), Expected.Percentage, .05f));
                Test->TestEqual(TEXT("Only FSR owns its switch"), int32(CVar(TEXT("r.FidelityFX.FSR3.Enabled"))), Expected.Method == 2 ? 1 : 0);
                Test->TestEqual(TEXT("Only DLSS owns its switch"), int32(CVar(TEXT("r.NGX.DLSS.Enable"))), Expected.Method == 3 ? 1 : 0);
                Test->TestEqual(TEXT("NIS cannot double-sharpen"), CVar(TEXT("r.NIS.Enable")), 0.f);
                const float Sharpness = S->GetAppliedPreferences().Video.Upscaling.Sharpness;
                Test->TestEqual(TEXT("FSR sharpening belongs only to FSR"), CVar(TEXT("r.FidelityFX.FSR3.Sharpness")), Expected.Method == 2 ? Sharpness : 0.f);
                Test->TestEqual(TEXT("Engine sharpening belongs only to other methods"), CVar(TEXT("r.Tonemapper.Sharpen")), Expected.Method == 2 ? 0.f : Sharpness);
                Test->TestEqual(TEXT("Frame generation remains disabled"), CVar(TEXT("r.FidelityFX.FI.Enabled")), 0.f);
                if (Stage == 3) return true;
                const FString Shot = FPaths::ProjectSavedDir() / TEXT("SettingsVerification/Upscaling") / FString::Printf(TEXT("Method-%d-Quality-%d.png"), Cases[Case].X, Cases[Case].Y);
                FScreenshotRequest::RequestScreenshot(Shot, false, false);
                if (++Case < Cases.Num()) { Stage = 0; At = Now; return false; }
                // Failed disk writes must leave the renderer and confirmed preference unchanged.
                const auto Before = S->GetAppliedPreferences();
                auto P = Before; P.Video.Upscaling.Method = Before.Video.Upscaling.Method == 0 ? 1 : 0;
                S->SetPendingPreferences(P);
                { TUniquePtr<IFileHandle> Lock(FPlatformFileManager::Get().GetPlatformFile().OpenRead(*Path, false));
                  Test->TestNotNull(TEXT("Lock persistence fixture"), Lock.Get());
                  Test->TestFalse(TEXT("Failed save rejects provider change"), S->ApplyPendingPreferences()); }
                Test->TestTrue(TEXT("Failed save retains confirmed upscaling"), S->GetAppliedPreferences().Video.Upscaling == Before.Video.Upscaling);
                S->DiscardPendingPreferences();
                P = Original; P.Video.Upscaling.Method = 3; P.Video.Upscaling.FSRQuality = 1; P.Video.Upscaling.DLSSQuality = 0;
                P.Video.Upscaling.TSRPercentage = 75.f; S->SetPendingPreferences(P); S->ApplyPendingPreferences();
                Stage = 2; At = Now; return false;
            }
            return Stage == 2;
        }
    private:
        FAutomationTestBase* Test;
        double Started, At = 0;
        int32 Stage = 0, Case = 0, FramesAt = 0;
        FString Path;
        FRushlinePreferences Original;
        FRushlineUpscalingCapabilities Caps;
        FRushlineUpscalingState Expected;
        TArray<FIntPoint> Cases;
        TSharedPtr<FObserver, ESPMode::ThreadSafe> Observer;
    };
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSettingsUpscalingRuntimeTest, "Rushline.Settings.UpscalingRuntime",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FSettingsUpscalingRuntimeTest::RunTest(const FString& Parameters)
{
    if (!FParse::Param(FCommandLine::Get(), TEXT("SettingsUpscaling"))) { AddInfo(TEXT("Requires -game -SettingsUpscaling and isolated config")); return true; }
    ADD_LATENT_AUTOMATION_COMMAND(RushlineUpscalingTest::FFlow(this));
    return true;
}
#endif

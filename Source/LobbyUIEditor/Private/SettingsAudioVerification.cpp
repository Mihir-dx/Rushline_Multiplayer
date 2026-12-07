#include "SettingsAudioRoutes.h"
#include "Misc/AutomationTest.h"
#include "Audio.h"
#include "AudioDevice.h"
#include "AudioDeviceManager.h"
#include "AudioThread.h"
#include "Components/AudioComponent.h"
#include "Editor.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Settings/LevelEditorPlaySettings.h"
#include "Settings/RushlineAudioSubsystem.h"
#include "Settings/RushlineUserSettings.h"
#include "Sound/SoundClass.h"
#include "Sound/SoundSubmix.h"
#include "Sound/SoundWaveProcedural.h"
#include "Tests/AutomationCommon.h"
#include "UObject/StrongObjectPtr.h"

namespace SettingsAudio
{
    struct FCase
    {
        FString Name, Path, Category;
        FRushlinePreferences Values;
        // Expected amplitude relative to the category's tone baseline, or -1 for a real sound.
        float Gain = 1.f;
        enum EOperation { Preview, Discard, Close, Apply, Reload, NoEdit } Operation = Preview;
        bool bContinueSound = false;
    };

    class FPCMFlow : public IAutomationLatentCommand
    {
    public:
        FPCMFlow(FAutomationTestBase* InTest, bool bInReload) : Test(InTest), bReload(bInReload)
        {
            Started = FPlatformTime::Seconds();
            Folder = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("SettingsVerification/Audio"));
            IFileManager::Get().MakeDirectory(*Folder, true);
            Config = Folder / TEXT("TestPreferences.ini");
            OriginalSettings.Reset(GEngine->GameUserSettings);
            OriginalConfig = GGameUserSettingsIni;
            if (!bReload) FFileHelper::SaveStringToFile(TEXT("[/Script/DedicatedServers.RushlineUserSettings]\nVersion=5\n"), *Config);
            GConfig->LoadFile(Config);
            GGameUserSettingsIni = Config;
            Settings.Reset(NewObject<URushlineUserSettings>());
            GEngine->GameUserSettings = Settings.Get();
            Settings->LoadSettings();
            Owner.Reset(Settings.Get());
            OriginalUnfocused = FApp::GetUnfocusedVolumeMultiplier();
            FApp::SetUnfocusedVolumeMultiplier(1.f);
            NeverMute = IConsoleManager::Get().FindConsoleVariable(TEXT("au.NeverMuteNonRealtimeAudioDevices"));
            OriginalNeverMute = NeverMute->GetInt();
            NeverMute->Set(1, ECVF_SetByCode);
            Csv = TEXT("case,category,samples,sample_rate,channels,peak,rms,expected_gain\n");
            MakeCases();
            if (bReload)
            {
                TArray<FString> Lines;
                FFileHelper::LoadFileToStringArray(Lines, *(Folder / TEXT("ToneCalibration.txt")));
                for (const FString& Line : Lines)
                {
                    FString Category, Value;
                    if (Line.Split(TEXT("="), &Category, &Value)) Baselines.Add(Category, FCString::Atod(*Value));
                }
            }
        }

        ~FPCMFlow() override
        {
            StopSound();
            if (bRecording && Device.IsValid())
            {
                float Channels, Rate;
                Device->StopRecording(Submix.Get(), Channels, Rate);
            }
            Settings->EndAudioPreview(Owner.Get());
            if (Device.IsValid() && Submix.IsValid()) Device->UnregisterSoundSubmix(Submix.Get(), false);
            FAudioCommandFence Fence;
            Fence.BeginFence(); Fence.Wait();
            FApp::SetUnfocusedVolumeMultiplier(OriginalUnfocused);
            NeverMute->Set(OriginalNeverMute, ECVF_SetByCode);
            GEngine->GameUserSettings = OriginalSettings.Get();
            GGameUserSettingsIni = OriginalConfig;
            GConfig->UnloadFile(Config);
        }

        bool Update() override
        {
            const double Now = FPlatformTime::Seconds();
            if (Now - Started > 240.) return Fail(TEXT("Audio PCM verification timed out"));
            UWorld* World = nullptr;
            for (const auto& Context : GEngine->GetWorldContexts())
                if (Context.WorldType == EWorldType::PIE && Context.World() && Context.World()->HasBegunPlay()) World = Context.World();
            if (!World) return false;
            if (Phase == 0)
            {
                auto* Audio = World->GetSubsystem<URushlineAudioSubsystem>();
                if (!Test->TestNotNull(TEXT("World owns audio settings subsystem"), Audio)) return Fail(TEXT("No audio subsystem"));
                Test->TestTrue(TEXT("User mix automatically activates on world startup"), Audio->IsMixActive());
                // The offline platform captures delta time at creation. Avoid capturing
                // a long map-load frame and rendering seconds of silence every tick.
                const double PreviousDelta = FApp::GetDeltaTime();
                FApp::SetDeltaTime(1. / 60.);
                FAudioDeviceParams Params;
                Params.AssociatedWorld = World;
                Params.Scope = EAudioDeviceScope::Unique;
                Params.bIsNonRealtime = true;
                Params.BufferSizeOverride = 256;
                Params.NumBuffersOverride = 2;
                Device = GEngine->GetAudioDeviceManager()->RequestAudioDevice(Params);
                FApp::SetDeltaTime(PreviousDelta);
                if (!Device.IsValid() || !Device->IsNonRealtime()) return Fail(TEXT("PCM test requires its own offline audio device"));
                World->SetAudioDevice(Device);
                Audio->ApplyAudioPreferences();
                Submix.Reset(NewObject<USoundSubmix>());
                Submix->bAutoDisable = false;
                Device->RegisterSoundSubmix(Submix.Get(), true);
                Phase = 1;
                StageTime = Now;
                return false;
            }
            if (Phase == 1)
            {
                if (Now - StageTime < .4) return false;
                BeginCase();
                StageTime = Now;
                Phase = 2;
            }
            else if (Phase == 2 && Now - StageTime >= .3)
            {
                const FCase& C = Cases[Case];
                if (C.bContinueSound)
                {
                    Test->TestTrue(TEXT("Live preview changes an already playing voice"), Component.IsValid() && Component->IsPlaying());
                    Device->StartRecording(Submix.Get(), 1.5f);
                    bRecording = true;
                    StageTime = Now;
                    Phase = 3;
                    return false;
                }
                if (C.Path.IsEmpty())
                {
                    auto* Tone = NewObject<USoundWaveProcedural>();
                    Tone->SetSampleRate(48000);
                    Tone->NumChannels = 1;
                    Tone->Duration = INDEFINITELY_LOOPING_DURATION;
                    Tone->SoundClassObject = LoadObject<USoundClass>(nullptr, *(TEXT("/Game/Audio/Classes/") + C.Category));
                    TArray<int16> Data;
                    Data.SetNumUninitialized(48000 * 60);
                    for (int32 I = 0; I < Data.Num(); ++I) Data[I] = int16(5000. * FMath::Sin(2. * PI * 440. * I / 48000.));
                    Tone->QueueAudio(reinterpret_cast<uint8*>(Data.GetData()), Data.Num() * sizeof(int16));
                    Sound.Reset(Tone);
                }
                else Sound.Reset(LoadObject<USoundBase>(nullptr, *C.Path));
                if (!Test->TestNotNull(*C.Name, Sound.Get())) return Fail(TEXT("Missing verification sound"));
                OriginalSubmix.Reset(Sound->SoundSubmixObject);
                Sound->SoundSubmixObject = Submix.Get();
                Device->StartRecording(Submix.Get(), 1.5f);
                bRecording = true;
                Component.Reset(NewObject<UAudioComponent>(World));
                Component->bAutoActivate = false;
                Component->bAutoDestroy = false;
                Component->bAllowSpatialization = false;
                Component->bIsUISound = true;
                Component->RegisterComponentWithWorld(World);
                Component->SetSound(Sound.Get());
                Component->Play();
                StageTime = Now;
                Phase = 3;
            }
            else if (Phase == 3 && Now - StageTime >= 1.1)
            {
                SaveRecording();
                if (Case + 1 >= Cases.Num() || !Cases[Case + 1].bContinueSound) StopSound();
                if (++Case == Cases.Num())
                {
                    if (!bReload)
                    {
                        auto Values = Settings->GetAppliedPreferences();
                        Values.MasterVolume = .25f;
                        Values.UIVolume = .8f;
                        Settings->SetPendingPreferences(Values);
                        Test->TestTrue(TEXT("Saved audio preferences for separate-process reload"), Settings->ApplyPendingPreferences());
                        FString Calibration;
                        for (const auto& Pair : Baselines) Calibration += FString::Printf(TEXT("%s=%.9f\n"), *Pair.Key, Pair.Value);
                        FFileHelper::SaveStringToFile(Calibration, *(Folder / TEXT("ToneCalibration.txt")));
                    }
                    Settings->EndAudioPreview(Owner.Get());
                    GEditor->RequestEndPlayMap();
                    return true;
                }
                Phase = 1;
                StageTime = Now;
            }
            return false;
        }

    private:
        void MakeCases()
        {
            if (bReload)
            {
                Test->TestEqual(TEXT("Fresh process loads saved master"), Settings->GetAppliedPreferences().MasterVolume, .25f);
                Test->TestEqual(TEXT("Fresh process loads saved UI"), Settings->GetAppliedPreferences().UIVolume, .8f);
                Cases.Add({TEXT("Reload_UI"), TEXT(""), TEXT("UI"), {}, .2f, FCase::NoEdit});
                Cases.Add({TEXT("Reload_SFX"), TEXT(""), TEXT("SFX"), {}, .25f, FCase::NoEdit});
                return;
            }
            for (const TCHAR* Category : {TEXT("SFX"), TEXT("UI"), TEXT("Music")})
            {
                const FString Prefix = FString(Category) + TEXT("_");
                Cases.Add({Prefix + TEXT("Baseline"), TEXT(""), Category});
                auto LiveMuted = FRushlinePreferences(); LiveMuted.MasterVolume = 0.f;
                Cases.Add({Prefix + TEXT("LiveMute"), TEXT(""), Category, LiveMuted, 0.f, FCase::Preview, true});
                Cases.Add({Prefix + TEXT("LiveDiscard"), TEXT(""), Category, {}, 1.f, FCase::Discard, true});
                auto Half = FRushlinePreferences();
                Half.MasterVolume = .5f;
                Cases.Add({Prefix + TEXT("MasterHalf"), TEXT(""), Category, Half, .5f});
                auto Muted = FRushlinePreferences();
                if (FString(Category) == TEXT("SFX")) Muted.SFXVolume = 0.f;
                if (FString(Category) == TEXT("UI")) Muted.UIVolume = 0.f;
                if (FString(Category) == TEXT("Music")) Muted.MusicVolume = 0.f;
                Cases.Add({Prefix + TEXT("CategoryMute"), TEXT(""), Category, Muted, 0.f});
                Cases.Add({Prefix + TEXT("Discard"), TEXT(""), Category, {}, 1.f, FCase::Discard});
                auto Isolated = Muted;
                Isolated.SFXVolume = 0.f; Isolated.UIVolume = 0.f; Isolated.MusicVolume = 0.f;
                if (FString(Category) == TEXT("SFX")) Isolated.SFXVolume = 1.f;
                if (FString(Category) == TEXT("UI")) Isolated.UIVolume = 1.f;
                if (FString(Category) == TEXT("Music")) Isolated.MusicVolume = 1.f;
                Cases.Add({Prefix + TEXT("OtherCategoriesMuted"), TEXT(""), Category, Isolated});
            }
            auto Muted = FRushlinePreferences(); Muted.MasterVolume = 0.f;
            Cases.Add({TEXT("UI_PreviewMute"), TEXT(""), TEXT("UI"), Muted, 0.f});
            Cases.Add({TEXT("UI_ForcedClose"), TEXT(""), TEXT("UI"), {}, 1.f, FCase::Close});
            auto Half = FRushlinePreferences(); Half.MasterVolume = .5f;
            Cases.Add({TEXT("UI_Apply"), TEXT(""), TEXT("UI"), Half, .5f, FCase::Apply});
            Cases.Add({TEXT("UI_Reload"), TEXT(""), TEXT("UI"), {}, .5f, FCase::Reload});
            for (const FRoute& Route : Routes())
            {
                if (Route.Path.Contains(TEXT("Footstep")) && !Route.Path.EndsWith(TEXT("08")) && !Route.Path.EndsWith(TEXT("10"))) continue;
                const FString Name = FPaths::GetBaseFilename(Route.Path);
                Cases.Add({Name + TEXT("_Baseline"), Route.Path, Route.Category, {}, -1.f});
                auto CategoryMuted = FRushlinePreferences();
                if (FString(Route.Category) == TEXT("UI")) CategoryMuted.UIVolume = 0.f;
                else CategoryMuted.SFXVolume = 0.f;
                Cases.Add({Name + TEXT("_CategoryMute"), Route.Path, Route.Category, CategoryMuted, 0.f});
                Cases.Add({Name + TEXT("_MasterMute"), Route.Path, Route.Category, Muted, 0.f});
            }
        }

        void BeginCase()
        {
            const auto& C = Cases[Case];
            auto AudioEdit = Settings->GetAppliedPreferences();
            AudioEdit.MasterVolume = C.Values.MasterVolume;
            AudioEdit.MusicVolume = C.Values.MusicVolume;
            AudioEdit.SFXVolume = C.Values.SFXVolume;
            AudioEdit.UIVolume = C.Values.UIVolume;
            switch (C.Operation)
            {
            case FCase::Preview:
                Settings->BeginAudioPreview(Owner.Get());
                Settings->SetPendingPreferences(AudioEdit);
                break;
            case FCase::Discard: Settings->DiscardPendingPreferences(); break;
            case FCase::Close:
                Settings->EndAudioPreview(Owner.Get());
                Test->TestTrue(TEXT("Forced closure retains pending volume edits"), Settings->HasPendingChanges());
                break;
            case FCase::Apply:
                Settings->BeginAudioPreview(Owner.Get());
                Settings->SetPendingPreferences(AudioEdit);
                Test->TestTrue(TEXT("Applied audio preferences saved"), Settings->ApplyPendingPreferences());
                Settings->EndAudioPreview(Owner.Get());
                break;
            case FCase::Reload:
                GConfig->UnloadFile(Config); GConfig->LoadFile(Config);
                Settings->LoadSettings();
                break;
            default: break;
            }
            Test->AddInfo(TEXT("Recording audio: ") + C.Name);
        }

        void StopSound()
        {
            if (Component.IsValid()) { Component->Stop(); Component->DestroyComponent(); Component.Reset(); }
            if (Sound.IsValid()) Sound->SoundSubmixObject = OriginalSubmix.Get();
            Sound.Reset(); OriginalSubmix.Reset();
        }

        void SaveRecording()
        {
            FAudioCommandFence Fence; Fence.BeginFence(); Fence.Wait();
            float Channels = 0, Rate = 0;
            const auto& Buffer = Device->StopRecording(Submix.Get(), Channels, Rate);
            bRecording = false;
            double Peak = 0., Sum = 0.;
            TArray<int16> PCM;
            for (float Sample : Buffer)
            {
                Peak = FMath::Max(Peak, double(FMath::Abs(Sample)));
                Sum += double(Sample) * Sample;
                PCM.Add(int16(FMath::RoundToInt(FMath::Clamp(Sample, -1.f, 1.f) * 32767.f)));
            }
            const auto& C = Cases[Case];
            const double RMS = FMath::Sqrt(Sum / FMath::Max(1, Buffer.Num()));
            Test->TestTrue(C.Name + TEXT(": valid PCM"), Rate > 0 && Channels >= 1 && Buffer.Num() > Rate * Channels * .5f);
            if (C.Gain == 0.f) Test->TestTrue(C.Name + TEXT(": silent"), Peak < .00001);
            else if (C.Gain < 0.f) Test->TestTrue(C.Name + TEXT(": audible source"), Peak > .0001);
            else
            {
                if (C.Name.EndsWith(TEXT("Baseline"))) Baselines.Add(C.Category, Peak);
                const double Baseline = Baselines.FindRef(C.Category);
                Test->TestTrue(C.Name + TEXT(": audible calibration"), Baseline > .0001);
                Test->TestTrue(C.Name + TEXT(": correct gain"), FMath::Abs(Peak / FMath::Max(.000001, Baseline) - C.Gain) < .06);
            }
            Csv += FString::Printf(TEXT("%s,%s,%d,%.0f,%.0f,%.9f,%.9f,%.3f\n"), *C.Name, *C.Category, Buffer.Num(), Rate, Channels, Peak, RMS, C.Gain);
            TArray<uint8> Wav;
            if (Channels > 0 && Rate > 0 && !PCM.IsEmpty())
            {
                SerializeWaveFile(Wav, reinterpret_cast<uint8*>(PCM.GetData()), PCM.Num() * sizeof(int16), int32(Channels), int32(Rate));
                FFileHelper::SaveArrayToFile(Wav, *(Folder / (C.Name + TEXT(".wav"))));
            }
            FFileHelper::SaveStringToFile(Csv, *(Folder / (bReload ? TEXT("ReloadMeasurements.csv") : TEXT("Measurements.csv"))));
        }

        bool Fail(const TCHAR* Message) { Test->AddError(Message); GEditor->RequestEndPlayMap(); return true; }
        FAutomationTestBase* Test;
        bool bReload, bRecording = false;
        double Started, StageTime = 0.;
        int32 Phase = 0, Case = 0, OriginalNeverMute = 0;
        float OriginalUnfocused = 0.f;
        IConsoleVariable* NeverMute = nullptr;
        FString Folder, Config, OriginalConfig, Csv;
        TArray<FCase> Cases;
        TMap<FString, double> Baselines;
        TStrongObjectPtr<UGameUserSettings> OriginalSettings;
        TStrongObjectPtr<URushlineUserSettings> Settings;
        TStrongObjectPtr<UObject> Owner;
        TStrongObjectPtr<USoundSubmix> Submix;
        TStrongObjectPtr<USoundSubmixBase> OriginalSubmix;
        TStrongObjectPtr<USoundBase> Sound;
        TStrongObjectPtr<UAudioComponent> Component;
        FAudioDeviceHandle Device;
    };
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSettingsAudioPCM, "Rushline.Settings.AudioPCM",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSettingsAudioPCM::RunTest(const FString& Parameters)
{
    if (!FParse::Param(FCommandLine::Get(), TEXT("SettingsAudio")))
    {
        AddInfo(TEXT("Audio PCM verification requires -SettingsAudio and enabled rendering/audio."));
        return true;
    }
    if (FParse::Param(FCommandLine::Get(), TEXT("NoSound")) || FParse::Param(FCommandLine::Get(), TEXT("NullRHI")))
    {
        AddError(TEXT("Audio PCM verification cannot run with NoSound or NullRHI."));
        return false;
    }
    const bool bReload = FParse::Param(FCommandLine::Get(), TEXT("SettingsAudioReload"));
    // Construct the isolated preferences before the PIE world's startup consumers.
    TSharedRef<SettingsAudio::FPCMFlow> Flow = MakeShared<SettingsAudio::FPCMFlow>(this, bReload);
    FRequestPlaySessionParams Params;
    Params.EditorPlaySettings = DuplicateObject<ULevelEditorPlaySettings>(GetMutableDefault<ULevelEditorPlaySettings>(), GetTransientPackage());
    Params.EditorPlaySettings->SetPlayNetMode(EPlayNetMode::PIE_Standalone);
    Params.EditorPlaySettings->SetPlayNumberOfClients(1);
    Params.EditorPlaySettings->SetRunUnderOneProcess(true);
    Params.EditorPlaySettings->bUseNonRealtimeAudioDevice = false;
    Params.EditorPlaySettings->EnableGameSound = true;
    Params.EditorPlaySettings->SoloAudioInFirstPIEClient = false;
    Params.EditorPlaySettings->NewWindowWidth = 640;
    Params.EditorPlaySettings->NewWindowHeight = 360;
    Params.GlobalMapOverride = TEXT("/Game/Maps/StartupMap");
    Params.bAllowOnlineSubsystem = false;
    GEditor->RequestPlaySession(Params);
    FAutomationTestFramework::Get().EnqueueLatentCommand(Flow);
    ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(1.f));
    return true;
}

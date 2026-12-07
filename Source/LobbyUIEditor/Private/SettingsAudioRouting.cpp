#include "SettingsAudioRoutes.h"
#include "Misc/AutomationTest.h"
#include "HAL/FileManager.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Sound/SoundBase.h"
#include "Sound/SoundClass.h"
#include "SoundModulationPatch.h"
#include "UObject/SavePackage.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSettingsAudioRouting, "Rushline.Settings.AudioRouting",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSettingsAudioRouting::RunTest(const FString& Parameters)
{
    const bool bInstall = FParse::Param(FCommandLine::Get(), TEXT("InstallSettingsAudio"));
    const FString Folder = FPaths::ProjectSavedDir() / TEXT("SettingsVerification/Audio");
    const FString Backup = Folder / TEXT("BeforeRouting") / FDateTime::Now().ToString(TEXT("%Y%m%d-%H%M%S"));
    IFileManager::Get().MakeDirectory(*Folder, true);
    FString Report;
    auto Save = [this, &Report, &Backup](UObject* Object)
    {
        UPackage* Package = Object->GetOutermost();
        const FString File = FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension());
        const FString Copy = Backup / Package->GetName().Mid(6) + TEXT(".uasset");
        IFileManager::Get().MakeDirectory(*FPaths::GetPath(Copy), true);
        if (!TestEqual(TEXT("Backed up original sound asset"), IFileManager::Get().Copy(*Copy, *File), COPY_OK)) return false;
        Object->MarkPackageDirty();
        FSavePackageArgs Args;
        Args.TopLevelFlags = RF_Public | RF_Standalone;
        Args.SaveFlags = SAVE_NoError;
        const bool bSaved = UPackage::SavePackage(Package, Object, *File, Args);
        Report += FString::Printf(TEXT("SAVED %s backup=%s success=%d\n"), *File, *Copy, bSaved);
        return TestTrue(TEXT("Saved sound routing"), bSaved);
    };
    for (const auto& Route : SettingsAudio::Routes())
    {
        auto* Sound = LoadObject<USoundBase>(nullptr, *Route.Path);
        auto* Class = LoadObject<USoundClass>(nullptr, *(FString(TEXT("/Game/Audio/Classes/")) + Route.Category));
        if (!TestNotNull(*Route.Path, Sound) || !TestNotNull(Route.Category, Class)) continue;
        Report += FString::Printf(TEXT("%s before=%s expected=%s\n"), *Route.Path, *GetPathNameSafe(Sound->SoundClassObject), *Class->GetPathName());
        if (bInstall && Sound->SoundClassObject != Class)
        {
            Sound->SoundClassObject = Class;
            Save(Sound);
        }
        TestTrue(*Route.Path, Sound->SoundClassObject == Class);
    }
    for (const TCHAR* Category : {TEXT("Overall"), TEXT("Music"), TEXT("SFX"), TEXT("UI"), TEXT("Cinematics"), TEXT("Dialogue"), TEXT("VoiceChat")})
    {
        const FString Path = FString(TEXT("/Game/Audio/Modulation/ParameterPatches/PP_Default")) + Category;
        auto* Patch = LoadObject<USoundModulationPatch>(nullptr, *Path);
        if (!TestNotNull(*Path, Patch)) continue;
        Report += FString::Printf(TEXT("%s bypass=%d inputs=%d\n"), *Path, Patch->PatchSettings.bBypass, Patch->PatchSettings.Inputs.Num());
        if (bInstall && Patch->PatchSettings.bBypass)
        {
            Patch->PatchSettings.bBypass = false;
            Save(Patch);
        }
        TestFalse(*Path, Patch->PatchSettings.bBypass);
    }
    FFileHelper::SaveStringToFile(Report, *(Folder / (bInstall ? TEXT("RoutingInstall.txt") : TEXT("RoutingVerification.txt"))));
    return !HasAnyErrors();
}

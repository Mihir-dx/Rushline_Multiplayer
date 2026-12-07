#include "Misc/AutomationTest.h"
#include "Character/ShooterCharacter.h"
#include "Combat/WeaponRecoilComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/Blueprint.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Misc/CommandLine.h"
#include "Misc/PackageName.h"
#include "UObject/SavePackage.h"
#include "Weapon/Weapon.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWeaponRecoilInstall, "Recoil.Tools.Install",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FWeaponRecoilInstall::RunTest(const FString& Parameters)
{
    const bool bTuningUpgrade = FParse::Param(FCommandLine::Get(), TEXT("InstallWeaponRecoilTuning"));
    if (!bTuningUpgrade && !FParse::Param(FCommandLine::Get(), TEXT("InstallWeaponRecoil")))
    {
        AddInfo(TEXT("Profile installation is opt-in with -InstallWeaponRecoil. Ordinary test runs do not change assets."));
        return true;
    }
    for (bool bPistol : {true, false})
    {
        const TCHAR* Path = bPistol ? TEXT("/Game/Blueprints/Weapons/BP_Pistol") : TEXT("/Game/Blueprints/Weapons/BP_Rifle");
        UBlueprint* Blueprint = LoadObject<UBlueprint>(nullptr, Path);
        if (!TestNotNull(Path, Blueprint)) return false;
        AWeapon* Weapon = Cast<AWeapon>(Blueprint->GeneratedClass->GetDefaultObject());
        if (!TestNotNull(TEXT("Weapon default"), Weapon)) return false;
        FWeaponRecoilSettings Profile = bTuningUpgrade ? Weapon->RecoilSettings : FWeaponRecoilSettings();
        Profile.bEnabled = true;
        Profile.bReturnToAim = true;
        if (bPistol)
        {
            Profile.bUseSimpleSettings = true;
            Profile.SimpleAimKick = 0.25f;
            Profile.SimpleGunKick = 0.35f;
            Profile.SimpleReturnTime = 0.25f;
        }
        else if (!bTuningUpgrade)
        {
            Profile.OpeningPattern = {FVector2D(0.32, 0.), FVector2D(0.3, 0.01), FVector2D(0.28, 0.02),
                FVector2D(0.28, 0.035), FVector2D(0.28, 0.04), FVector2D(0.28, 0.03),
                FVector2D(0.28, 0.01), FVector2D(0.28, -0.02), FVector2D(0.28, -0.03), FVector2D(0.28, -0.015)};
        }
        if (!TestTrue(TEXT("Valid profile"), Profile.IsValid())) return false;
        Weapon->Modify();
        Weapon->RecoilSettings = Profile;
        FBlueprintEditorUtils::MarkBlueprintAsModified(Blueprint);
        FKismetEditorUtilities::CompileBlueprint(Blueprint);
        if (!TestTrue(TEXT("Weapon Blueprint compiles"), Blueprint->Status != BS_Error)) return false;
        FSavePackageArgs Args;
        Args.TopLevelFlags = RF_Public | RF_Standalone;
        Args.SaveFlags = SAVE_NoError;
        const FString Filename = FPackageName::LongPackageNameToFilename(Blueprint->GetOutermost()->GetName(), FPackageName::GetAssetPackageExtension());
        if (!TestTrue(TEXT("Saved recoil profile"), UPackage::SavePackage(Blueprint->GetOutermost(), Blueprint, *Filename, Args))) return false;
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWeaponRecoilAssets, "FPSTemplate.Recoil.Assets",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWeaponRecoilAssets::RunTest(const FString& Parameters)
{
    for (const TCHAR* Path : {TEXT("/Game/Blueprints/Weapons/BP_Pistol.BP_Pistol_C"), TEXT("/Game/Blueprints/Weapons/BP_Rifle.BP_Rifle_C")})
    {
        UClass* Class = LoadClass<AWeapon>(nullptr, Path);
        if (!TestNotNull(Path, Class)) return false;
        const AWeapon* Weapon = Class->GetDefaultObject<AWeapon>();
        TestTrue(TEXT("Profile is installed and valid"), Weapon->RecoilSettings.bEnabled && Weapon->RecoilSettings.IsValid());
        TestTrue(TEXT("Both weapon profiles return aim after firing"), Weapon->RecoilSettings.bReturnToAim);
        if (Weapon->FireType == EFireType::SemiAuto)
            TestTrue(TEXT("Pistol exposes simple tuning"), Weapon->RecoilSettings.bUseSimpleSettings);
        TestEqual(TEXT("Original firing interval is preserved"), Weapon->FireTime, 0.1f);
    }
    UClass* Class = LoadClass<AShooterCharacter>(nullptr, TEXT("/Game/Blueprints/Character/BP_ShooterCharacter.BP_ShooterCharacter_C"));
    if (!TestNotNull(TEXT("Character class"), Class)) return false;
    AShooterCharacter* Default = Class->GetDefaultObject<AShooterCharacter>();
    TestNotNull(TEXT("Character owns recoil component"), Default->GetWeaponRecoil());
    USkeletalMeshComponent* Arms = IPlayerInterface::Execute_GetSpecifcPawnMesh(Default, true);
    if (!TestNotNull(TEXT("Arms"), Arms)) return false;
    TestEqual(TEXT("Preserved first-person arms translation"), Arms->GetRelativeLocation(), FVector(30., 0., -151.));
    TestTrue(TEXT("Preserved first-person arms yaw"), FMath::IsNearlyEqual(Arms->GetRelativeRotation().Yaw, -90., 0.001));
    TestEqual(TEXT("New identity parent composes recoil"), GetNameSafe(Arms->GetAttachParent()), FString(TEXT("RecoilPivot")));
    TestFalse(TEXT("Recoil never replicates"), Default->GetWeaponRecoil()->GetIsReplicated());
    TestFalse(TEXT("No per-frame component tick"), Default->GetWeaponRecoil()->PrimaryComponentTick.bCanEverTick);
    return true;
}

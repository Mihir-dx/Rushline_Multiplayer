#include "Misc/AutomationTest.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Character/PlayerColorComponent.h"
#include "Character/ShooterCharacter.h"
#include "Engine/Blueprint.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#include "Materials/MaterialInstanceConstant.h"
#include "Misc/CommandLine.h"
#include "Misc/PackageName.h"
#include "UObject/SavePackage.h"

namespace PlayerColorInstall
{
    bool DependsOn(UMaterialExpression* Root, UMaterialExpression* Target, TSet<UMaterialExpression*>& Seen)
    {
        if (!Root) return false;
        if (Root == Target) return true;
        if (Seen.Contains(Root)) return false;
        Seen.Add(Root);
        for (FExpressionInputIterator Input{Root}; Input; ++Input)
            if (DependsOn(Input->Expression, Target, Seen)) return true;
        return false;
    }
    bool DependsOn(UMaterialExpression* Root, UMaterialExpression* Target)
    {
        TSet<UMaterialExpression*> Seen;
        return DependsOn(Root, Target, Seen);
    }
    bool Save(UObject* Asset)
    {
        FSavePackageArgs Args;
        Args.TopLevelFlags = RF_Public | RF_Standalone;
        Args.SaveFlags = SAVE_NoError;
        Asset->MarkPackageDirty();
        const FString Filename = FPackageName::LongPackageNameToFilename(Asset->GetOutermost()->GetName(), FPackageName::GetAssetPackageExtension());
        return UPackage::SavePackage(Asset->GetOutermost(), Asset, *Filename, Args);
    }
    template<class T> T* Copy(T* Source, const TCHAR* Name)
    {
        const FString Path = FString(TEXT("/Game/Characters/PlayerColors/")) + Name;
        if (T* Existing = LoadObject<T>(nullptr, *Path, nullptr, LOAD_NoWarn)) return Existing;
        if (!Source) return nullptr;
        UPackage* Package = CreatePackage(*Path);
        T* Result = DuplicateObject<T>(Source, Package, Name);
        Result->SetFlags(RF_Public | RF_Standalone);
        FAssetRegistryModule::AssetCreated(Result);
        return Result;
    }
    bool CompareParameters(FAutomationTestBase* Test, UMaterialInterface* A, UMaterialInterface* B)
    {
        bool bMatch = true;
        TArray<FMaterialParameterInfo> Info;
        TArray<FGuid> Ids;
        A->GetAllScalarParameterInfo(Info, Ids);
        for (const auto& P : Info)
        {
            float X = 0.f, Y = 0.f;
            bMatch &= Test->TestTrue(*FString::Printf(TEXT("Unchanged scalar %s"), *P.Name.ToString()),
                A->GetScalarParameterValue(P, X) && B->GetScalarParameterValue(P, Y) && FMath::IsNearlyEqual(X, Y));
        }
        A->GetAllVectorParameterInfo(Info, Ids);
        for (const auto& P : Info)
        {
            FLinearColor X, Y;
            bMatch &= Test->TestTrue(*FString::Printf(TEXT("Unchanged existing vector %s"), *P.Name.ToString()),
                A->GetVectorParameterValue(P, X) && B->GetVectorParameterValue(P, Y) && X.Equals(Y));
        }
        A->GetAllTextureParameterInfo(Info, Ids);
        for (const auto& P : Info)
        {
            UTexture* X = nullptr;
            UTexture* Y = nullptr;
            bMatch &= Test->TestTrue(*FString::Printf(TEXT("Unchanged texture %s"), *P.Name.ToString()),
                A->GetTextureParameterValue(P, X) && B->GetTextureParameterValue(P, Y) && X == Y);
        }
        bMatch &= Test->TestTrue(TEXT("Physical material unchanged"), A->GetPhysicalMaterial() == B->GetPhysicalMaterial());
        return bMatch;
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlayerColorInstallTest, "FPSTemplate.PlayerColors.InstallAndAssets",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPlayerColorInstallTest::RunTest(const FString& Parameters)
{
    using namespace PlayerColorInstall;
    const bool bInstall = FParse::Param(FCommandLine::Get(), TEXT("InstallPlayerColors"));
    auto* Original = LoadObject<UMaterial>(nullptr, TEXT("/Game/Characters/ThirdPerson/Materials/M_Mannequin"));
    if (!TestNotNull(TEXT("Original material"), Original)) return false;
    UMaterial* Material = bInstall ? Copy(Original, TEXT("M_PlayerColorMannequin"))
        : LoadObject<UMaterial>(nullptr, TEXT("/Game/Characters/PlayerColors/M_PlayerColorMannequin"));
    if (!TestNotNull(TEXT("Dedicated player surface material"), Material)) return false;
    UMaterialExpressionVectorParameter* Surface = nullptr;
    for (UMaterialExpression* E : Material->GetExpressionCollection().Expressions)
    {
        auto* P = Cast<UMaterialExpressionVectorParameter>(E);
        if (!P || (P->ParameterName != TEXT("TeamColor") && P->ParameterName != TEXT("PlayerSurfaceColor"))) continue;
        if (!DependsOn(Material->GetEditorOnlyData()->BaseColor.Expression, P)) continue;
        if (!TestFalse(TEXT("Surface tint cannot reach emissive/death glow"), DependsOn(Material->GetEditorOnlyData()->EmissiveColor.Expression, P))
            || !TestFalse(TEXT("Surface tint cannot reach dissolve opacity"), DependsOn(Material->GetEditorOnlyData()->OpacityMask.Expression, P))) return false;
        if (!TestNull(TEXT("Exactly one surface color expression"), Surface)) return false;
        Surface = P;
    }
    if (!TestNotNull(TEXT("Isolated BaseColor parameter found"), Surface)) return false;
    if (bInstall && Surface->ParameterName != TEXT("PlayerSurfaceColor"))
    {
        Surface->ParameterName = TEXT("PlayerSurfaceColor");
        Surface->ExpressionGUID = FGuid::NewGuid();
        Surface->Group = TEXT("Player Colors");
        Material->PostEditChange();
        if (!TestTrue(TEXT("Saved surface-only material copy"), Save(Material))) return false;
    }
    if (!TestEqual(TEXT("Surface parameter name"), Surface->ParameterName, FName(TEXT("PlayerSurfaceColor")))) return false;
    auto* Blue = LoadObject<UMaterialInstanceConstant>(nullptr, TEXT("/Game/Characters/ThirdPerson/Materials/Instances/Manny/MI_Manny_01_Blue"));
    auto* Head = LoadObject<UMaterialInstanceConstant>(nullptr, TEXT("/Game/Characters/ThirdPerson/Materials/Instances/Manny/MI_Manny_01_Orange"));
    auto* Torso = LoadObject<UMaterialInstanceConstant>(nullptr, TEXT("/Game/Characters/ThirdPerson/Materials/Instances/Manny/MI_Manny_02_Orange"));
    if (!Blue || !Head || !Torso) { AddError(TEXT("Expected Manny material chain missing")); return false; }
    UMaterialInstanceConstant* BlueCopy = bInstall ? Copy(Blue, TEXT("MI_PlayerColor_BlueParent")) : LoadObject<UMaterialInstanceConstant>(nullptr, TEXT("/Game/Characters/PlayerColors/MI_PlayerColor_BlueParent"));
    UMaterialInstanceConstant* HeadCopy = bInstall ? Copy(Head, TEXT("MI_PlayerColor_HeadLegs")) : LoadObject<UMaterialInstanceConstant>(nullptr, TEXT("/Game/Characters/PlayerColors/MI_PlayerColor_HeadLegs"));
    UMaterialInstanceConstant* TorsoCopy = bInstall ? Copy(Torso, TEXT("MI_PlayerColor_Torso")) : LoadObject<UMaterialInstanceConstant>(nullptr, TEXT("/Game/Characters/PlayerColors/MI_PlayerColor_Torso"));
    if (!BlueCopy || !HeadCopy || !TorsoCopy) { AddError(TEXT("Player material copies missing")); return false; }
    const TArray<UMaterialInstanceConstant*> Sources = {Blue, Head, Torso};
    const TArray<UMaterialInstanceConstant*> Copies = {BlueCopy, HeadCopy, TorsoCopy};
    for (int32 I = 0; I < Copies.Num(); ++I)
    {
        FLinearColor OriginalColor;
        Sources[I]->GetVectorParameterValue(FMaterialParameterInfo(TEXT("TeamColor")), OriginalColor);
        if (bInstall)
        {
            Copies[I]->SetParentEditorOnly(I == 2 ? static_cast<UMaterialInterface*>(BlueCopy) : Material);
            Copies[I]->SetVectorParameterValueEditorOnly(FMaterialParameterInfo(TEXT("TeamColor")), OriginalColor);
            Copies[I]->SetVectorParameterValueEditorOnly(FMaterialParameterInfo(TEXT("PlayerSurfaceColor")), OriginalColor);
            Copies[I]->PostEditChange();
            if (!TestTrue(TEXT("Saved compatible material instance"), Save(Copies[I]))) return false;
        }
        if (!CompareParameters(this, Sources[I], Copies[I])) return false;
        FLinearColor SurfaceValue;
        if (!TestTrue(TEXT("Original appearance before assignment"), Copies[I]->GetVectorParameterValue(FMaterialParameterInfo(TEXT("PlayerSurfaceColor")), SurfaceValue)
            && SurfaceValue.Equals(OriginalColor))) return false;
    }
    UBlueprint* CharacterBP = LoadObject<UBlueprint>(nullptr, TEXT("/Game/Blueprints/Character/BP_ShooterCharacter"));
    auto* Character = CharacterBP && CharacterBP->GeneratedClass ? CharacterBP->GeneratedClass->GetDefaultObject<AShooterCharacter>() : nullptr;
    auto* Component = Character ? Character->FindComponentByClass<UPlayerColorComponent>() : nullptr;
    if (!TestNotNull(TEXT("Inherited color component"), Component)) return false;
    if (bInstall)
    {
        Component->Modify();
        Component->ExpectedMaterials = {Torso, Head};
        Component->SurfaceMaterials = {TorsoCopy, HeadCopy};
        FBlueprintEditorUtils::MarkBlueprintAsModified(CharacterBP);
        FKismetEditorUtilities::CompileBlueprint(CharacterBP);
        if (!TestTrue(TEXT("Saved component references on character"), Save(CharacterBP))) return false;
        Character = CharacterBP->GeneratedClass->GetDefaultObject<AShooterCharacter>();
        Component = Character->FindComponentByClass<UPlayerColorComponent>();
    }
    TestTrue(TEXT("Valid six-color palette"), Component->Palette.IsValid());
    TestTrue(TEXT("Component references match the compatible copies"), Component->SurfaceMaterials.Num() == 2
        && Component->SurfaceMaterials[0] == TorsoCopy && Component->SurfaceMaterials[1] == HeadCopy);
    TestTrue(TEXT("Component guards original slots"), Component->ExpectedMaterials.Num() == 2
        && Component->ExpectedMaterials[0] == Torso && Component->ExpectedMaterials[1] == Head);
    return true;
}

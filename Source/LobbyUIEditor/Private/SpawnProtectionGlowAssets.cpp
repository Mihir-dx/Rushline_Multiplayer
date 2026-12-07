#include "Misc/AutomationTest.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionAdd.h"
#include "Materials/MaterialExpressionFresnel.h"
#include "Materials/MaterialExpressionMultiply.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#include "Misc/CommandLine.h"
#include "Misc/PackageName.h"
#include "UObject/SavePackage.h"

namespace SpawnProtectionGlowAssets
{
    const FName StrengthName(TEXT("SpawnProtectionGlowStrength"));
    const FName ColorName(TEXT("SpawnProtectionGlowColor"));

    bool Save(UMaterial* Material)
    {
        FSavePackageArgs Args;
        Args.TopLevelFlags = RF_Public | RF_Standalone;
        Args.SaveFlags = SAVE_NoError;
        Material->MarkPackageDirty();
        const FString Filename = FPackageName::LongPackageNameToFilename(Material->GetOutermost()->GetName(), FPackageName::GetAssetPackageExtension());
        return UPackage::SavePackage(Material->GetOutermost(), Material, *Filename, Args);
    }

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

    template<class T> T* Expression(UMaterial* Material, int32 X, int32 Y)
    {
        auto* Node = NewObject<T>(Material, NAME_None, RF_Transactional);
        Node->Material = Material;
        Node->UpdateMaterialExpressionGuid(true, false);
        Node->MaterialExpressionEditorX = X;
        Node->MaterialExpressionEditorY = Y;
        Material->GetExpressionCollection().AddExpression(Node);
        return Node;
    }

    bool InstallAndCheck(FAutomationTestBase* Test, const TCHAR* Path, bool bInstall)
    {
        auto* Material = LoadObject<UMaterial>(nullptr, Path);
        if (!Test->TestNotNull(Path, Material)) return false;
        auto* Data = Material->GetEditorOnlyData();
        if (!Test->TestNotNull(TEXT("Existing emissive/death branch"), Data->EmissiveColor.Expression)
            || !Test->TestFalse(TEXT("Expected material uses individual outputs"), Material->bUseMaterialAttributes != 0)) return false;

        UMaterialExpressionScalarParameter* Strength = nullptr;
        UMaterialExpressionVectorParameter* Color = nullptr;
        int32 Bottom = 0;
        for (UMaterialExpression* Node : Material->GetExpressionCollection().Expressions)
        {
            if (!Node) continue;
            Bottom = FMath::Max(Bottom, Node->MaterialExpressionEditorY);
            if (auto* Scalar = Cast<UMaterialExpressionScalarParameter>(Node); Scalar && Scalar->ParameterName == StrengthName)
            {
                if (!Test->TestNull(TEXT("Only one protection strength parameter"), Strength)) return false;
                Strength = Scalar;
            }
            if (auto* Vector = Cast<UMaterialExpressionVectorParameter>(Node); Vector && Vector->ParameterName == ColorName)
            {
                if (!Test->TestNull(TEXT("Only one protection tint parameter"), Color)) return false;
                Color = Vector;
            }
        }
        if (bInstall && !Strength && !Color)
        {
            Material->Modify();
            Material->PreEditChange(nullptr);
            const FExpressionInput OriginalEmissive = Data->EmissiveColor;
            const FExpressionInput OriginalBase = Data->BaseColor;
            const FExpressionInput OriginalOpacity = Data->OpacityMask;
            Bottom += 320;
            Strength = Expression<UMaterialExpressionScalarParameter>(Material, -1400, Bottom + 180);
            Strength->ParameterName = StrengthName;
            Strength->DefaultValue = 0.f;
            Strength->Group = TEXT("Spawn Protection");
            Strength->ExpressionGUID = FGuid::NewGuid();
            Color = Expression<UMaterialExpressionVectorParameter>(Material, -1400, Bottom);
            Color->ParameterName = ColorName;
            Color->DefaultValue = FLinearColor(0.35f, 0.75f, 1.f);
            Color->Group = TEXT("Spawn Protection");
            Color->ExpressionGUID = FGuid::NewGuid();
            auto* Tint = Expression<UMaterialExpressionMultiply>(Material, -1080, Bottom);
            Tint->A.Connect(0, Color);
            Tint->B.Connect(0, Strength);
            auto* Fresnel = Expression<UMaterialExpressionFresnel>(Material, -1080, Bottom + 240);
            Fresnel->Exponent = 5.f;
            Fresnel->BaseReflectFraction = 0.0025f;
            auto* Rim = Expression<UMaterialExpressionMultiply>(Material, -800, Bottom);
            Rim->A.Connect(0, Tint);
            Rim->B.Connect(0, Fresnel);
            auto* Sum = Expression<UMaterialExpressionAdd>(Material, -500, Bottom);
            Sum->Desc = TEXT("Spawn protection: original emissive + soft rim");
            Sum->A = OriginalEmissive;
            Sum->B.Connect(0, Rim);
            Data->EmissiveColor.Connect(0, Sum);
            Material->PostEditChange();
            Test->TestTrue(TEXT("Original emissive input and channel retained"), Sum->A.Expression == OriginalEmissive.Expression
                && Sum->A.OutputIndex == OriginalEmissive.OutputIndex && Sum->A.Mask == OriginalEmissive.Mask);
            Test->TestTrue(TEXT("Original surface and dissolve outputs untouched"),
                Data->BaseColor.Expression == OriginalBase.Expression && Data->OpacityMask.Expression == OriginalOpacity.Expression);
            if (!Test->TestTrue(TEXT("Saved protection material branch"), Save(Material))) return false;
        }
        if (!Test->TestNotNull(TEXT("Protection strength installed (use -InstallSpawnProtectionGlow once)"), Strength)
            || !Test->TestNotNull(TEXT("Independent protection tint"), Color)) return false;
        auto* Sum = Cast<UMaterialExpressionAdd>(Data->EmissiveColor.Expression);
        if (!Test->TestNotNull(TEXT("Protection adds to existing emissive"), Sum)) return false;
        auto* Rim = Cast<UMaterialExpressionMultiply>(Sum->B.Expression);
        auto* Fresnel = Rim ? Cast<UMaterialExpressionFresnel>(Rim->B.Expression) : nullptr;
        if (!Test->TestNotNull(TEXT("Protection has a soft Fresnel rim"), Fresnel)) return false;
        // Explicit installation refreshes the standard rim shape; verification never changes assets.
        if (bInstall && (!FMath::IsNearlyEqual(Fresnel->Exponent, 5.f) || !FMath::IsNearlyEqual(Fresnel->BaseReflectFraction, 0.0025f)))
        {
            Material->Modify();
            Material->PreEditChange(nullptr);
            Fresnel->Exponent = 5.f;
            Fresnel->BaseReflectFraction = 0.0025f;
            Material->PostEditChange();
            if (!Test->TestTrue(TEXT("Saved tuned protection rim"), Save(Material))) return false;
        }
        Test->TestEqual(TEXT("Default material appearance has no protection glow"), Strength->DefaultValue, 0.f);
        Test->TestTrue(TEXT("Protection has its own emissive branch"), DependsOn(Sum->B.Expression, Strength) && DependsOn(Sum->B.Expression, Color));
        for (UMaterialExpression* Parameter : {static_cast<UMaterialExpression*>(Strength), static_cast<UMaterialExpression*>(Color)})
        {
            Test->TestFalse(TEXT("Protection leaves original death emissive independent"), DependsOn(Sum->A.Expression, Parameter));
            Test->TestFalse(TEXT("Protection cannot change surface colour"), DependsOn(Data->BaseColor.Expression, Parameter));
            Test->TestFalse(TEXT("Protection cannot change dissolve opacity"), DependsOn(Data->OpacityMask.Expression, Parameter));
        }
        for (UMaterialExpression* Node : Material->GetExpressionCollection().Expressions)
            if (auto* Surface = Cast<UMaterialExpressionVectorParameter>(Node); Surface && Surface->ParameterName == TEXT("PlayerSurfaceColor"))
                Test->TestFalse(TEXT("Player colour still cannot tint any emissive effect"), DependsOn(Data->EmissiveColor.Expression, Surface));
        return true;
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSpawnProtectionGlowAssets, "FPSTemplate.SpawnProtection.GlowMaterialAssets",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpawnProtectionGlowAssets::RunTest(const FString& Parameters)
{
    const bool bInstall = FParse::Param(FCommandLine::Get(), TEXT("InstallSpawnProtectionGlow"));
    // Both masters support protection, including characters with player-colour assignment disabled or delayed.
    bool bValid = SpawnProtectionGlowAssets::InstallAndCheck(this, TEXT("/Game/Characters/ThirdPerson/Materials/M_Mannequin"), bInstall);
    bValid &= SpawnProtectionGlowAssets::InstallAndCheck(this, TEXT("/Game/Characters/PlayerColors/M_PlayerColorMannequin"), bInstall);
    return bValid;
}

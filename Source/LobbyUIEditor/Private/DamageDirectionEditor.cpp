// One-time editor asset authoring and verification. No installer path is used at runtime.
#include "Misc/AutomationTest.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetCompilingManager.h"
#include "Blueprint/WidgetTree.h"
#include "Blueprint/WidgetBlueprintGeneratedClass.h"
#include "Character/ShooterCharacter.h"
#include "Combat/ShooterDamageDirectionComponent.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/Image.h"
#include "Components/Overlay.h"
#include "Components/ScaleBox.h"
#include "Components/SizeBox.h"
#include "Data/ShooterDamageDirectionStyle.h"
#include "Editor.h"
#include "Engine/Texture2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/UserInterfaceSettings.h"
#include "Factories/TextureFactory.h"
#include "HAL/FileManager.h"
#include "ImageUtils.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "RenderingThread.h"
#include "Slate/WidgetRenderer.h"
#include "UI/DamageDirection/ShooterDamageDirectionMarkerWidget.h"
#include "UI/DamageDirection/ShooterDamageDirectionWidget.h"
#include "UI/ShooterHUD.h"
#include "UObject/SavePackage.h"
#include "UObject/UnrealType.h"
#include "WidgetBlueprint.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace DamageDirectionEditor
{
    struct FPathsConfig
    {
        FString Folder, HUD, Character, TextureSource, Report;
        bool Read()
        {
            const TCHAR* Command = FCommandLine::Get();
            FParse::Value(Command, TEXT("DamageDirectionFolder="), Folder);
            FParse::Value(Command, TEXT("DamageDirectionHUD="), HUD);
            FParse::Value(Command, TEXT("DamageDirectionCharacter="), Character);
            FParse::Value(Command, TEXT("DamageDirectionTextureSource="), TextureSource);
            FParse::Value(Command, TEXT("DamageDirectionReportDir="), Report);
            Folder.RemoveFromEnd(TEXT("/"));
            return Folder.StartsWith(TEXT("/Game/")) && !HUD.IsEmpty() && !Character.IsEmpty();
        }
        FString Asset(const TCHAR* Name) const { return Folder / Name; }
    };

    bool Save(UObject* Asset)
    {
        Asset->MarkPackageDirty();
        FSavePackageArgs Args;
        Args.TopLevelFlags = RF_Public | RF_Standalone;
        Args.SaveFlags = SAVE_NoError;
        return UPackage::SavePackage(Asset->GetOutermost(), Asset,
            *FPackageName::LongPackageNameToFilename(Asset->GetOutermost()->GetName(), FPackageName::GetAssetPackageExtension()), Args);
    }

    void NeverTick(UWidgetBlueprint* BP)
    {
        UUserWidget* Defaults = BP->GeneratedClass->GetDefaultObject<UUserWidget>();
        Defaults->SetIsFocusable(false);
        Defaults->DesignSizeMode = EDesignPreviewSizeMode::Custom;
        Defaults->DesignTimeSize = FVector2D(512.f, 512.f);
        if (auto* Tick = FindFProperty<FEnumProperty>(Defaults->GetClass(), TEXT("TickFrequency")))
            Tick->GetUnderlyingProperty()->SetIntPropertyValue(Tick->ContainerPtrToValuePtr<void>(Defaults), uint64(EWidgetTickFrequency::Never));
    }

    UWidgetBlueprint* NewWidget(const FString& Path, UClass* Parent)
    {
        auto* BP = Cast<UWidgetBlueprint>(FKismetEditorUtilities::CreateBlueprint(Parent, CreatePackage(*Path),
            FName(*FPackageName::GetShortName(Path)), BPTYPE_Normal, UWidgetBlueprint::StaticClass(), UWidgetBlueprintGeneratedClass::StaticClass()));
        if (BP) FAssetRegistryModule::AssetCreated(BP);
        return BP;
    }

    UTexture2D* Texture(const FPathsConfig& Paths)
    {
        const FString Path = Paths.Asset(TEXT("T_DamageDirection_Chevron"));
        if (FPackageName::DoesPackageExist(Path)) return LoadObject<UTexture2D>(nullptr, *Path);
        if (!FPaths::FileExists(Paths.TextureSource)) return nullptr;
        bool bCancelled = false;
        auto* Factory = NewObject<UTextureFactory>();
        auto* Result = Cast<UTexture2D>(Factory->FactoryCreateFile(UTexture2D::StaticClass(), CreatePackage(*Path),
            TEXT("T_DamageDirection_Chevron"), RF_Public | RF_Standalone, Paths.TextureSource, nullptr, GWarn, bCancelled));
        if (!Result || bCancelled) return nullptr;
        Result->CompressionSettings = TC_EditorIcon;
        Result->LODGroup = TEXTUREGROUP_UI;
        Result->MipGenSettings = TMGS_NoMipmaps;
        Result->NeverStream = true;
        Result->SRGB = true;
        Result->Filter = TF_Bilinear;
        Result->PostEditChange();
        FAssetRegistryModule::AssetCreated(Result);
        return Save(Result) ? Result : nullptr;
    }

    UWidgetBlueprint* Marker(const FPathsConfig& Paths, UTexture2D* TextureAsset)
    {
        const FString Path = Paths.Asset(TEXT("WBP_DamageDirectionMarker"));
        if (FPackageName::DoesPackageExist(Path))
        {
            auto* Existing = LoadObject<UWidgetBlueprint>(nullptr, *Path);
            return Existing && Existing->ParentClass == UShooterDamageDirectionMarkerWidget::StaticClass() ? Existing : nullptr;
        }
        FString MetadataText;
        TSharedPtr<FJsonObject> Metadata;
        if (!FFileHelper::LoadFileToString(MetadataText, *FPaths::ChangeExtension(Paths.TextureSource, TEXT("json")))
            || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(MetadataText), Metadata) || !Metadata.IsValid()) return nullptr;
        const auto& SourceSize = Metadata->GetArrayField(TEXT("source_size"));
        const auto& CropCenter = Metadata->GetArrayField(TEXT("crop_center"));
        const auto& CropSize = Metadata->GetArrayField(TEXT("crop_size"));
        const float ReferenceSize = float(Metadata->GetNumberField(TEXT("reference_widget_size")));
        if (SourceSize.Num() != 2 || CropCenter.Num() != 2 || CropSize.Num() != 2 || ReferenceSize <= 0.f) return nullptr;
        const FVector2D Original(SourceSize[0]->AsNumber(), SourceSize[1]->AsNumber());
        if (Original.X <= 0. || Original.Y <= 0.) return nullptr;
        const FVector2D ImageSize(CropSize[0]->AsNumber() / Original.X * ReferenceSize, CropSize[1]->AsNumber() / Original.Y * ReferenceSize);
        const FVector2D ImagePosition((CropCenter[0]->AsNumber() / Original.X - .5) * ReferenceSize,
            (CropCenter[1]->AsNumber() / Original.Y - .5) * ReferenceSize);
        auto* BP = NewWidget(Path, UShooterDamageDirectionMarkerWidget::StaticClass());
        if (!BP) return nullptr;
        auto* Fit = BP->WidgetTree->ConstructWidget<UScaleBox>(UScaleBox::StaticClass(), TEXT("ScaleBox_ReferenceFit"));
        auto* Reference = BP->WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("SizeBox_ArtworkReference"));
        auto* Canvas = BP->WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("Canvas_Marker"));
        auto* Image = BP->WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("Image_Marker"));
        Image->bIsVariable = true;
        Image->SetBrushFromTexture(TextureAsset);
        Image->SetRenderTransformPivot(FVector2D(.5f, .5f));
        Image->SetVisibility(ESlateVisibility::HitTestInvisible);
        auto* ImageSlot = Canvas->AddChildToCanvas(Image);
        ImageSlot->SetAnchors(FAnchors(.5f,.5f));
        ImageSlot->SetAlignment(FVector2D(.5f,.5f));
        ImageSlot->SetPosition(ImagePosition);
        ImageSlot->SetSize(ImageSize);
        Reference->SetWidthOverride(ReferenceSize);
        Reference->SetHeightOverride(ReferenceSize);
        Reference->AddChild(Canvas);
        Fit->SetStretch(EStretch::ScaleToFit);
        Fit->AddChild(Reference);
        BP->WidgetTree->RootWidget = Fit;
        FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(BP);
        FKismetEditorUtilities::CompileBlueprint(BP);
        if (BP->Status == BS_Error || !BP->GeneratedClass) return nullptr;
        NeverTick(BP);
        BP->GeneratedClass->GetDefaultObject<UUserWidget>()->SetRenderTransformPivot(FVector2D(.5f,.5f));
        return Save(BP) ? BP : nullptr;
    }

    UShooterDamageDirectionStyle* Style(const FPathsConfig& Paths, UWidgetBlueprint* MarkerBP)
    {
        const FString Path = Paths.Asset(TEXT("DA_DamageDirectionStyle"));
        if (FPackageName::DoesPackageExist(Path)) return LoadObject<UShooterDamageDirectionStyle>(nullptr, *Path);
        auto* Result = NewObject<UShooterDamageDirectionStyle>(CreatePackage(*Path), TEXT("DA_DamageDirectionStyle"), RF_Public | RF_Standalone);
        Result->MarkerWidgetClass = MarkerBP->GeneratedClass;
        Result->MarkerTint = FLinearColor::FromSRGBColor(FColor::FromHex(TEXT("EE2F3BFF")));
        FAssetRegistryModule::AssetCreated(Result);
        return Save(Result) ? Result : nullptr;
    }

    UWidgetBlueprint* Screen(const FPathsConfig& Paths, UShooterDamageDirectionStyle* StyleAsset)
    {
        const FString Path = Paths.Asset(TEXT("WBP_DamageDirection"));
        if (FPackageName::DoesPackageExist(Path))
        {
            auto* Existing = LoadObject<UWidgetBlueprint>(nullptr, *Path);
            return Existing && Existing->ParentClass == UShooterDamageDirectionWidget::StaticClass() ? Existing : nullptr;
        }
        auto* BP = NewWidget(Path, UShooterDamageDirectionWidget::StaticClass());
        if (!BP) return nullptr;
        auto* Canvas = BP->WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("Canvas_DamageDirection"));
        auto* Size = BP->WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("SizeBox_MarkerArea"));
        auto* Host = BP->WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass(), TEXT("Overlay_Markers"));
        Size->bIsVariable = Host->bIsVariable = true;
        Size->SetWidthOverride(512.f);
        Size->SetHeightOverride(512.f);
        Host->SetRenderTransformPivot(FVector2D(.5f, .5f));
        Size->AddChild(Host);
        auto* Slot = Canvas->AddChildToCanvas(Size);
        Slot->SetAnchors(FAnchors(.5f, .5f));
        Slot->SetAlignment(FVector2D(.5f, .5f));
        Slot->SetPosition(FVector2D::ZeroVector);
        Slot->SetAutoSize(true);
        BP->WidgetTree->RootWidget = Canvas;
        FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(BP);
        FKismetEditorUtilities::CompileBlueprint(BP);
        if (BP->Status == BS_Error || !BP->GeneratedClass) return nullptr;
        NeverTick(BP);
        auto* Defaults = BP->GeneratedClass->GetDefaultObject<UShooterDamageDirectionWidget>();
        Defaults->Style = StyleAsset;
        Defaults->MarkerScale = 1.35f;
        Defaults->DesignTimeSize = FVector2D(1920.f, 1080.f);
        return Save(BP) ? BP : nullptr;
    }

    bool Install(FAutomationTestBase* Test, const FPathsConfig& Paths)
    {
        auto* HUD = LoadObject<UBlueprint>(nullptr, *Paths.HUD);
        auto* Character = LoadObject<UBlueprint>(nullptr, *Paths.Character);
        if (!Test->TestNotNull(TEXT("Configured active HUD Blueprint"), HUD)
            || !Test->TestNotNull(TEXT("Configured character Blueprint"), Character)) return false;
        FKismetEditorUtilities::CompileBlueprint(Character);
        if (Character->Status == BS_Error || !Character->GeneratedClass) return false;
        auto* CharacterDefaults = Cast<AShooterCharacter>(Character->GeneratedClass->GetDefaultObject());
        if (!Test->TestNotNull(TEXT("Installed character inherits the separate feedback component"), UShooterDamageDirectionComponent::Find(CharacterDefaults))) return false;
        UFunction* DamageFunction = CharacterDefaults->FindFunction(TEXT("DoDamage"));
        Test->AddInfo(FString::Printf(TEXT("Active DoDamage owner: %s"), *GetNameSafe(DamageFunction ? DamageFunction->GetOuterUClass() : nullptr)));
        if (!Save(Character)) return false;
        auto* TextureAsset = Texture(Paths);
        if (!TextureAsset) return false;
        auto* MarkerBP = Marker(Paths, TextureAsset);
        if (!MarkerBP) return false;
        auto* StyleAsset = Style(Paths, MarkerBP);
        if (!StyleAsset) return false;
        auto* ScreenBP = Screen(Paths, StyleAsset);
        if (!ScreenBP) return false;
        FKismetEditorUtilities::CompileBlueprint(HUD);
        if (HUD->Status == BS_Error || !HUD->GeneratedClass) return false;
        auto* Defaults = Cast<AShooterHUD>(HUD->GeneratedClass->GetDefaultObject());
        auto* Property = Defaults ? FindFProperty<FClassProperty>(Defaults->GetClass(), TEXT("DamageDirectionWidgetClass")) : nullptr;
        if (!Property) return false;
        Property->SetObjectPropertyValue_InContainer(Defaults, ScreenBP->GeneratedClass);
        FBlueprintEditorUtils::MarkBlueprintAsModified(HUD);
        return Save(HUD);
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDamageDirectionEditorAssets, "FPSTemplate.DamageDirection.EditorAssets",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDamageDirectionEditorAssets::RunTest(const FString& Parameters)
{
    using namespace DamageDirectionEditor;
    FPathsConfig Paths;
    if (!Paths.Read()) { AddError(TEXT("Supply DamageDirectionFolder, DamageDirectionHUD and DamageDirectionCharacter asset paths.")); return false; }
    if (FParse::Param(FCommandLine::Get(), TEXT("InstallDamageDirection")) && !Install(this, Paths)) return false;
    auto* ScreenBP = LoadObject<UWidgetBlueprint>(nullptr, *Paths.Asset(TEXT("WBP_DamageDirection")));
    auto* MarkerBP = LoadObject<UWidgetBlueprint>(nullptr, *Paths.Asset(TEXT("WBP_DamageDirectionMarker")));
    if (!TestNotNull(TEXT("Editable screen exists"), ScreenBP) || !TestNotNull(TEXT("Editable marker exists"), MarkerBP)) return false;
    for (auto* BP : {ScreenBP, MarkerBP})
    {
        FKismetEditorUtilities::CompileBlueprint(BP);
        TestTrue(TEXT("Installed widget compiles"), BP->Status != BS_Error);
    }
    auto* Size = Cast<USizeBox>(ScreenBP->WidgetTree->FindWidget(TEXT("SizeBox_MarkerArea")));
    TestNotNull(TEXT("Designer size box remains editable"), Size);
    TestNotNull(TEXT("Designer owns the marker host"), ScreenBP->WidgetTree->FindWidget(TEXT("Overlay_Markers")));
    auto* Defaults = ScreenBP->GeneratedClass->GetDefaultObject<UShooterDamageDirectionWidget>();
    TestTrue(TEXT("Designer scale remains positive and finite"), FMath::IsFinite(Defaults->MarkerScale) && Defaults->MarkerScale > 0.f);
    auto* ScaleProperty = FindFProperty<FFloatProperty>(Defaults->GetClass(), TEXT("MarkerScale"));
    TestTrue(TEXT("Marker scale stays editable in Blueprint defaults"), ScaleProperty && ScaleProperty->HasAnyPropertyFlags(CPF_Edit));
    AddInfo(FString::Printf(TEXT("Saved marker scale: %.2f"), Defaults->MarkerScale));
    TestNotNull(TEXT("Style is assigned through Blueprint defaults"), Defaults->Style.Get());
    TestFalse(TEXT("Damage layer takes no focus"), Defaults->IsFocusable());
    if (auto* Tick = FindFProperty<FEnumProperty>(Defaults->GetClass(), TEXT("TickFrequency")))
        TestEqual(TEXT("UMG has no polling tick"), Tick->GetUnderlyingProperty()->GetSignedIntPropertyValue(Tick->ContainerPtrToValuePtr<void>(Defaults)), int64(EWidgetTickFrequency::Never));
    auto* HUD = LoadObject<UBlueprint>(nullptr, *Paths.HUD);
    if (HUD && HUD->GeneratedClass)
    {
        auto* Property = FindFProperty<FClassProperty>(HUD->GeneratedClass, TEXT("DamageDirectionWidgetClass"));
        TestTrue(TEXT("Active HUD references the installed widget"), Property && Property->GetObjectPropertyValue_InContainer(HUD->GeneratedClass->GetDefaultObject()) == ScreenBP->GeneratedClass);
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDamageDirectionEditorRender, "FPSTemplate.DamageDirection.EditorRender",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDamageDirectionEditorRender::RunTest(const FString& Parameters)
{
    using namespace DamageDirectionEditor;
    FPathsConfig Paths;
    if (!Paths.Read() || Paths.Report.IsEmpty()) { AddError(TEXT("Supply asset paths and DamageDirectionReportDir for actual UMG renders.")); return false; }
    if (FParse::Param(FCommandLine::Get(), TEXT("NullRHI"))) { AddError(TEXT("UMG render requires a renderer; omit NullRHI.")); return false; }
    auto* BP = LoadObject<UWidgetBlueprint>(nullptr, *Paths.Asset(TEXT("WBP_DamageDirection")));
    if (!TestNotNull(TEXT("Installed widget Blueprint"), BP)) return false;
    IFileManager::Get().MakeDirectory(*Paths.Report, true);
    const FIntPoint Sizes[] = {FIntPoint(1280, 720), FIntPoint(1920, 1080), FIntPoint(2560, 1440), FIntPoint(3440, 1440)};
    for (const auto Size : Sizes)
    {
        for (const float MarkerScale : {1.35f, 2.f})
        {
            auto* Widget = NewObject<UShooterDamageDirectionWidget>(GEditor->GetEditorWorldContext().World(), BP->GeneratedClass);
            Widget->AddToRoot();
            Widget->Initialize();
            Widget->SetDesignerFlags(EWidgetDesignFlags::Designing | EWidgetDesignFlags::ExecutePreConstruct);
            Widget->MarkerScale = MarkerScale;
            Widget->bPreviewMarker = true;
            Widget->PreviewAngleDegrees = -48.f;
            auto SlateWidget = Widget->TakeWidget();
            FAssetCompilingManager::Get().FinishAllCompilation();
            FlushRenderingCommands();
            const float DPIScale = GetDefault<UUserInterfaceSettings>()->GetDPIScaleBasedOnSize(Size);
            auto* Renderer = new FWidgetRenderer(true);
            auto* Target = FWidgetRenderer::CreateTargetFor(FVector2D(Size), TF_Bilinear, true);
            Target->AddToRoot();
            Target->InitCustomFormat(Size.X, Size.Y, PF_B8G8R8A8, true);
            Target->ClearColor = FLinearColor(.05f, .07f, .09f, 1.f);
            Target->UpdateResourceImmediate(true);
            for (int32 Pass = 0; Pass < 3; ++Pass)
            {
                Renderer->DrawWidget(Target, SlateWidget, DPIScale, FVector2D(Size), 0.f);
                FlushRenderingCommands();
            }
            TestEqual(TEXT("Changing scale does not recreate the preview marker"), Widget->GetPooledWidgetCount(), 1);
            TArray<FColor> Pixels;
            FReadSurfaceDataFlags Flags;
            Flags.SetLinearToGamma(false);
            if (TestTrue(TEXT("Read installed widget pixels"), Target->GameThread_GetRenderTargetResource()->ReadPixels(Pixels, Flags)))
            {
                int32 RedPixels = 0;
                for (const FColor& Pixel : Pixels) RedPixels += Pixel.R > 110 && Pixel.R > Pixel.G * 2 && Pixel.R > Pixel.B * 2 ? 1 : 0;
                TestTrue(TEXT("Actual UMG contains the red chevron"), RedPixels > 100);
                TArray64<uint8> PNG;
                FImageUtils::PNGCompressImageArray(Size.X, Size.Y, Pixels, PNG);
                const FString File = FString::Printf(TEXT("Chevron-%dx%d-Scale%.2f.png"), Size.X, Size.Y, MarkerScale);
                TestTrue(TEXT("Save actual UMG size preview"), FFileHelper::SaveArrayToFile(PNG, *(Paths.Report / File)));
            }
            Target->RemoveFromRoot();
            BeginCleanup(Renderer);
            FlushRenderingCommands();
            Widget->RemoveFromRoot();
        }
    }
    return true;
}

#include "Misc/AutomationTest.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Blueprint/WidgetTree.h"
#include "Blueprint/WidgetBlueprintGeneratedClass.h"
#include "Brushes/SlateColorBrush.h"
#include "Character/ShooterCharacter.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Editor.h"
#include "Engine/TextureRenderTarget2D.h"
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
#include "Styling/CoreStyle.h"
#include "UI/Nameplates/PlayerNameplateComponent.h"
#include "UI/Nameplates/PlayerNameplateWidget.h"
#include "UObject/SavePackage.h"
#include "UObject/UnrealType.h"
#include "WidgetBlueprint.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

namespace PlayerNameplateEditor
{
    const TCHAR* WidgetPath = TEXT("/Game/Blueprints/UI/Nameplates/WBP_PlayerNameplate");
    const TCHAR* CharacterPath = TEXT("/Game/Blueprints/Character/BP_ShooterCharacter.BP_ShooterCharacter");

    bool Save(UBlueprint* Blueprint)
    {
        Blueprint->MarkPackageDirty();
        FSavePackageArgs Args;
        Args.TopLevelFlags = RF_Public | RF_Standalone;
        Args.SaveFlags = SAVE_NoError;
        return UPackage::SavePackage(Blueprint->GetOutermost(), Blueprint,
            *FPackageName::LongPackageNameToFilename(Blueprint->GetOutermost()->GetName(), FPackageName::GetAssetPackageExtension()), Args);
    }

    UWidgetBlueprint* Install()
    {
        UWidgetBlueprint* Blueprint = nullptr;
        if (FPackageName::DoesPackageExist(WidgetPath))
        {
            Blueprint = LoadObject<UWidgetBlueprint>(nullptr, WidgetPath);
            // Never replace a user's existing hierarchy or styles on a repeat install.
            if (!Blueprint || Blueprint->ParentClass != UPlayerNameplateWidget::StaticClass()) return nullptr;
        }
        else
        {
            UPackage* Package = CreatePackage(WidgetPath);
            Blueprint = Cast<UWidgetBlueprint>(FKismetEditorUtilities::CreateBlueprint(UPlayerNameplateWidget::StaticClass(),
                Package, TEXT("WBP_PlayerNameplate"), BPTYPE_Normal, UWidgetBlueprint::StaticClass(), UWidgetBlueprintGeneratedClass::StaticClass()));
            if (!Blueprint) return nullptr;
            FAssetRegistryModule::AssetCreated(Blueprint);
            USizeBox* Bounds = Blueprint->WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("SizeBox_Nameplate"));
            UTextBlock* Name = Blueprint->WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("TextBlock_PlayerName"));
            Bounds->bIsVariable = Name->bIsVariable = true;
            Bounds->AddChild(Name);
            Blueprint->WidgetTree->RootWidget = Bounds;
            FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Blueprint);
            FKismetEditorUtilities::CompileBlueprint(Blueprint);
            if (Blueprint->Status == BS_Error) return nullptr;
            UPlayerNameplateWidget* Defaults = CastChecked<UPlayerNameplateWidget>(Blueprint->GeneratedClass->GetDefaultObject());
            Defaults->DesignSizeMode = EDesignPreviewSizeMode::Custom;
            Defaults->DesignTimeSize = FVector2D(220.f, 26.f);
            Defaults->SetIsFocusable(false);
            FEnumProperty* Tick = FindFProperty<FEnumProperty>(Defaults->GetClass(), TEXT("TickFrequency"));
            if (Tick) Tick->GetUnderlyingProperty()->SetIntPropertyValue(Tick->ContainerPtrToValuePtr<void>(Defaults), static_cast<int64>(EWidgetTickFrequency::Never));
            if (!Save(Blueprint)) return nullptr;
        }

        UBlueprint* CharacterBlueprint = LoadObject<UBlueprint>(nullptr, CharacterPath);
        if (!CharacterBlueprint || !CharacterBlueprint->GeneratedClass) return nullptr;
        AShooterCharacter* Character = Cast<AShooterCharacter>(CharacterBlueprint->GeneratedClass->GetDefaultObject());
        UPlayerNameplateComponent* Component = Character ? Character->FindComponentByClass<UPlayerNameplateComponent>() : nullptr;
        if (!Component) return nullptr;
        if (Component->GetWidgetClass() != Blueprint->GeneratedClass)
        {
            Component->Modify();
            Component->SetWidgetClass(Blueprint->GeneratedClass.Get());
            FBlueprintEditorUtils::MarkBlueprintAsModified(CharacterBlueprint);
            if (!Save(CharacterBlueprint)) return nullptr;
        }
        return Blueprint;
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlayerNameplateAssetTest, "FPSTemplate.Nameplates.EditorAssetAndPreview",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPlayerNameplateAssetTest::RunTest(const FString& Parameters)
{
    UWidgetBlueprint* Blueprint = FParse::Param(FCommandLine::Get(), TEXT("InstallPlayerNameplates"))
        ? PlayerNameplateEditor::Install()
        : LoadObject<UWidgetBlueprint>(nullptr, PlayerNameplateEditor::WidgetPath);
    if (!TestNotNull(TEXT("Editable nameplate Blueprint exists"), Blueprint)) return false;
    TestTrue(TEXT("Widget uses the native nameplate parent"), Blueprint->ParentClass == UPlayerNameplateWidget::StaticClass());
    TestNotNull(TEXT("Designer has the real size box"), Cast<USizeBox>(Blueprint->WidgetTree->FindWidget(TEXT("SizeBox_Nameplate"))));
    TestNotNull(TEXT("Designer has the real name text"), Cast<UTextBlock>(Blueprint->WidgetTree->FindWidget(TEXT("TextBlock_PlayerName"))));
    UClass* CharacterClass = LoadClass<AShooterCharacter>(nullptr, TEXT("/Game/Blueprints/Character/BP_ShooterCharacter.BP_ShooterCharacter_C"));
    AShooterCharacter* Character = CharacterClass ? CharacterClass->GetDefaultObject<AShooterCharacter>() : nullptr;
    UPlayerNameplateComponent* Component = Character ? Character->FindComponentByClass<UPlayerNameplateComponent>() : nullptr;
    if (!TestNotNull(TEXT("Existing Manny Blueprint inherits the component"), Component)) return false;
    TestTrue(TEXT("Character is assigned the editable widget"), Component->GetWidgetClass() == Blueprint->GeneratedClass);
    TestTrue(TEXT("Screen-space rendering stays sharp"), Component->GetWidgetSpace() == EWidgetSpace::Screen);
    TestTrue(TEXT("Nameplates do not affect collision"), Component->GetCollisionEnabled() == ECollisionEnabled::NoCollision);
    TestEqual(TEXT("Native default range is twenty metres"), GetDefault<UPlayerNameplateComponent>()->MaximumDisplayDistance, 2000.f);
    TestTrue(TEXT("Blueprint range is valid for tuning"), FMath::IsFinite(Component->MaximumDisplayDistance) && Component->MaximumDisplayDistance >= 0.f);
    TestFalse(TEXT("Server component ticking is disabled"), Component->PrimaryComponentTick.bAllowTickOnDedicatedServer);

    if (!FParse::Param(FCommandLine::Get(), TEXT("RenderPlayerNameplates"))) return true;
    if (GUsingNullRHI)
    {
        AddError(TEXT("Rendering the nameplate preview requires a rendering RHI."));
        return false;
    }

    TArray<UPlayerNameplateWidget*> Samples;
    auto Sample = [&](const TCHAR* Name, float Opacity = 1.f) -> TSharedRef<SWidget>
    {
        UPlayerNameplateWidget* Widget = NewObject<UPlayerNameplateWidget>(GEditor->GetEditorWorldContext().World(), Blueprint->GeneratedClass);
        Widget->AddToRoot();
        Widget->Initialize();
        Widget->SetPlayerName(Name);
        Widget->SetRenderOpacity(Opacity);
        Samples.Add(Widget);
        return Widget->TakeWidget();
    };
    static FSlateColorBrush WhiteBrush(FLinearColor::White);
    auto Caption = [](const TCHAR* Text) -> TSharedRef<SWidget>
    {
        return SNew(STextBlock).Text(FText::FromString(Text)).Font(FCoreStyle::GetDefaultFontStyle("Regular", 11))
            .ColorAndOpacity(FLinearColor(FColor(168, 177, 181)));
    };
    auto Panel = [&](FColor Background) -> TSharedRef<SWidget>
    {
        return SNew(SBorder).BorderImage(&WhiteBrush).BorderBackgroundColor(FLinearColor(Background)).Padding(FMargin(24.f, 22.f))
            [SNew(SVerticalBox)
                + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)[Sample(TEXT("Ghost_07"))]
                + SVerticalBox::Slot().AutoHeight().Padding(0.f, 20.f, 0.f, 0.f).HAlign(HAlign_Center)
                    [Sample(TEXT("Alexandra_Anderson_With_A_Long_Username"))]];
    };
    TSharedRef<SHorizontalBox> FadeRow = SNew(SHorizontalBox);
    const TCHAR* Distances[] = {TEXT("5 m"), TEXT("16 m"), TEXT("18 m"), TEXT("20 m")};
    const float Opacities[] = {1.f, 1.f, .5f, 0.f};
    for (int32 Index = 0; Index < 4; ++Index)
    {
        FadeRow->AddSlot().FillWidth(1.f)
            [SNew(SVerticalBox)
                + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)[Sample(TEXT("PlayerOne"), Opacities[Index])]
                + SVerticalBox::Slot().AutoHeight().Padding(0.f, 12.f).HAlign(HAlign_Center)[Caption(Distances[Index])]];
    }
    TSharedRef<SWidget> Screen = SNew(SBorder).BorderImage(&WhiteBrush).BorderBackgroundColor(FLinearColor(FColor(17, 21, 24)))
        .Padding(FMargin(40.f, 28.f))
        [SNew(SVerticalBox)
            + SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).Text(INVTEXT("PLAYER NAMEPLATES"))
                .Font(FCoreStyle::GetDefaultFontStyle("Bold", 17)).ColorAndOpacity(FLinearColor(FColor(242, 242, 242)))]
            + SVerticalBox::Slot().AutoHeight().Padding(0.f, 8.f, 0.f, 24.f)[Caption(TEXT("Actual UMG widget render at 1080p UI scale. Names remain compact on dark and bright backgrounds."))]
            + SVerticalBox::Slot().AutoHeight()[SNew(SHorizontalBox)
                + SHorizontalBox::Slot().FillWidth(1.f).Padding(0.f, 0.f, 12.f, 0.f)[Panel(FColor(34, 40, 43))]
                + SHorizontalBox::Slot().FillWidth(1.f).Padding(0.f, 0.f, 12.f, 0.f)[Panel(FColor(137, 143, 137))]
                + SHorizontalBox::Slot().FillWidth(1.f)[Panel(FColor(233, 235, 230))]]
            + SVerticalBox::Slot().AutoHeight().Padding(0.f, 24.f, 0.f, 18.f)[Caption(TEXT("DISTANCE  /  Full opacity to 16 metres; fade to hidden at 20 metres"))]
            + SVerticalBox::Slot().AutoHeight()[FadeRow]];

    const FIntPoint Resolution(1200, 420);
    FWidgetRenderer* Renderer = new FWidgetRenderer(true);
    UTextureRenderTarget2D* Target = FWidgetRenderer::CreateTargetFor(FVector2D(Resolution), TF_Bilinear, true);
    Target->AddToRoot();
    Target->InitCustomFormat(Resolution.X, Resolution.Y, PF_B8G8R8A8, true);
    Target->UpdateResourceImmediate(true);
    for (int32 Pass = 0; Pass < 3; ++Pass)
    {
        Renderer->DrawWidget(Target, Screen, FVector2D(Resolution), 0.f);
        FlushRenderingCommands();
    }
    for (UPlayerNameplateWidget* Widget : Samples)
    {
        TestTrue(TEXT("Rendered label stays within its width cap"), Widget->GetCachedGeometry().GetLocalSize().X <= Widget->MaximumNameWidth + .1f);
        TestTrue(TEXT("Rendered label remains a single compact line"), Widget->GetCachedGeometry().GetLocalSize().Y <= 26.1f);
        const UTextBlock* NameText = Cast<UTextBlock>(Widget->GetWidgetFromName(TEXT("TextBlock_PlayerName")));
        TestTrue(TEXT("Actual text layout respects the width cap for ellipsis"), NameText && NameText->GetCachedGeometry().GetLocalSize().X <= Widget->MaximumNameWidth + .1f);
    }
    TArray<FColor> Pixels;
    FReadSurfaceDataFlags Flags;
    Flags.SetLinearToGamma(false);
    const bool bRead = Target->GameThread_GetRenderTargetResource()->ReadPixels(Pixels, Flags);
    TestTrue(TEXT("Read actual nameplate pixels"), bRead);
    if (bRead)
    {
        TArray64<uint8> PNG;
        FImageUtils::PNGCompressImageArray(Resolution.X, Resolution.Y, Pixels, PNG);
        const FString Out = FPaths::ProjectDir() / TEXT("Source/PlayerNameplateAssets");
        IFileManager::Get().MakeDirectory(*Out, true);
        TestTrue(TEXT("Saved the actual UMG preview"), FFileHelper::SaveArrayToFile(PNG, *(Out / TEXT("Nameplate_Preview_1080p.png"))));
    }
    Target->RemoveFromRoot();
    BeginCleanup(Renderer);
    FlushRenderingCommands();
    for (UPlayerNameplateWidget* Widget : Samples) Widget->RemoveFromRoot();
    return true;
}

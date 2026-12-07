#include "UI/Nameplates/PlayerNameplateWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Components/SizeBox.h"
#include "Components/SizeBoxSlot.h"
#include "Components/TextBlock.h"
#include "Engine/Font.h"
#include "Styling/CoreStyle.h"
#include "UObject/ConstructorHelpers.h"

UPlayerNameplateWidget::UPlayerNameplateWidget(const FObjectInitializer& ObjectInitializer)
    : Super(ObjectInitializer)
{
    SetIsFocusable(false);
    SetVisibility(ESlateVisibility::HitTestInvisible);
    // At the project's 72-DPI font setting, 13 points is approximately 17 screen pixels at 1080p.
    NameFont = FCoreStyle::GetDefaultFontStyle("Regular", 13);
    if (!IsRunningDedicatedServer())
    {
        static ConstructorHelpers::FObjectFinder<UFont> Roboto(TEXT("/Engine/EngineFonts/Roboto.Roboto"));
        if (Roboto.Succeeded()) NameFont = FSlateFontInfo(Roboto.Object, 13, TEXT("Regular"));
    }
    NameFont.OutlineSettings.OutlineSize = 1;
    NameFont.OutlineSettings.OutlineColor = FLinearColor(0.f, 0.f, 0.f, .9f);
}

TSharedRef<SWidget> UPlayerNameplateWidget::RebuildWidget()
{
    if (!WidgetTree) WidgetTree = NewObject<UWidgetTree>(this, TEXT("WidgetTree"));
    if (!WidgetTree->RootWidget)
    {
        SizeBox_Nameplate = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("SizeBox_Nameplate"));
        TextBlock_PlayerName = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("TextBlock_PlayerName"));
        SizeBox_Nameplate->AddChild(TextBlock_PlayerName);
        WidgetTree->RootWidget = SizeBox_Nameplate;
    }
    else
    {
        // Supports both generated BindWidget fields and the native-only fallback.
        SizeBox_Nameplate = Cast<USizeBox>(WidgetTree->FindWidget(TEXT("SizeBox_Nameplate")));
        TextBlock_PlayerName = Cast<UTextBlock>(WidgetTree->FindWidget(TEXT("TextBlock_PlayerName")));
    }
    ApplyAppearance();
    return Super::RebuildWidget();
}

void UPlayerNameplateWidget::SetPlayerName(const FString& InPlayerName)
{
    FString SingleLine = InPlayerName;
    SingleLine.ReplaceInline(TEXT("\r"), TEXT(" "));
    SingleLine.ReplaceInline(TEXT("\n"), TEXT(" "));
    SingleLine.ReplaceInline(TEXT("\t"), TEXT(" "));
    SingleLine.TrimStartAndEndInline();
    if (CurrentPlayerName == SingleLine) return;
    CurrentPlayerName = MoveTemp(SingleLine);
    if (TextBlock_PlayerName) TextBlock_PlayerName->SetText(FText::FromString(CurrentPlayerName));
}

void UPlayerNameplateWidget::ApplyAppearance()
{
    if (SizeBox_Nameplate)
    {
        SizeBox_Nameplate->SetMaxDesiredWidth(FMath::Clamp(MaximumNameWidth, 80.f, 400.f));
        SizeBox_Nameplate->SetHeightOverride(26.f);
        SizeBox_Nameplate->SetClipping(EWidgetClipping::ClipToBounds);
    }
    if (TextBlock_PlayerName)
    {
        TextBlock_PlayerName->SetFont(NameFont);
        TextBlock_PlayerName->SetColorAndOpacity(NameColor);
        // The tightly sized component is centred by its pivot. UE 5.5 disables single-line
        // ellipsis for centred text, so keep the text's leading edge inside that container.
        TextBlock_PlayerName->SetJustification(ETextJustify::Left);
        TextBlock_PlayerName->SetAutoWrapText(false);
        TextBlock_PlayerName->SetTextOverflowPolicy(ETextOverflowPolicy::Ellipsis);
        TextBlock_PlayerName->SetShadowOffset(FVector2D::ZeroVector);
        TextBlock_PlayerName->SetText(IsDesignTime() ? PreviewUsername : FText::FromString(CurrentPlayerName));
        if (USizeBoxSlot* NameSlot = Cast<USizeBoxSlot>(TextBlock_PlayerName->Slot))
        {
            NameSlot->SetHorizontalAlignment(HAlign_Fill);
            NameSlot->SetVerticalAlignment(VAlign_Center);
            NameSlot->SetPadding(FMargin(2.f));
        }
    }
}

void UPlayerNameplateWidget::NativePreConstruct()
{
    Super::NativePreConstruct();
    ApplyAppearance();
}

void UPlayerNameplateWidget::SynchronizeProperties()
{
    Super::SynchronizeProperties();
    ApplyAppearance();
}

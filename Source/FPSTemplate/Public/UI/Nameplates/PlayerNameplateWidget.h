#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "PlayerNameplateWidget.generated.h"

class USizeBox;
class UTextBlock;

/** A non-interactive, single-line player name. Also works without a Widget Blueprint. */
UCLASS(Blueprintable, meta=(DisableNativeTick))
class FPSTEMPLATE_API UPlayerNameplateWidget : public UUserWidget
{
    GENERATED_BODY()

public:
    UPlayerNameplateWidget(const FObjectInitializer& ObjectInitializer);
    void SetPlayerName(const FString& InPlayerName);
    virtual void SynchronizeProperties() override;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Nameplate|Appearance")
    FSlateFontInfo NameFont;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Nameplate|Appearance")
    FLinearColor NameColor = FLinearColor(FColor(242, 242, 242));

    /** Logical UI pixels. Long names use an ellipsis instead of growing or wrapping. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Nameplate|Appearance", meta=(ClampMin="80", ClampMax="400"))
    float MaximumNameWidth = 220.f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Nameplate|Preview")
    FText PreviewUsername = INVTEXT("PlayerOne");

protected:
    virtual TSharedRef<SWidget> RebuildWidget() override;
    virtual void NativePreConstruct() override;

private:
    friend class FPlayerNameplateWidgetTest;
    void ApplyAppearance();

    UPROPERTY(meta=(BindWidget))
    TObjectPtr<USizeBox> SizeBox_Nameplate;

    UPROPERTY(meta=(BindWidget))
    TObjectPtr<UTextBlock> TextBlock_PlayerName;

    FString CurrentPlayerName;
};

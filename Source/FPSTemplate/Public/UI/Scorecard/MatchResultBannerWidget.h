#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "ShooterTypes/ScorecardTypes.h"
#include "MatchResultBannerWidget.generated.h"

class UBorder;
class UTextBlock;

struct FPSTEMPLATE_API FMatchResultPresentation
{
    bool bVisible = false;
    EScorecardOutcome Outcome = EScorecardOutcome::Unfinalized;
    FText Title;
    FText Detail;
};

namespace MatchResult
{
    // Reads the published outcomes; never decides the winner from live scores/order.
    FPSTEMPLATE_API FMatchResultPresentation Resolve(const FPostMatchResults& Results, int32 LocalPlayerId);
}

UCLASS(Abstract, meta=(DisableNativeTick))
class FPSTEMPLATE_API UMatchResultBannerWidget : public UUserWidget
{
    GENERATED_BODY()

public:
    void ShowResults(const FPostMatchResults& Results, int32 LocalPlayerId);
    void HideResult();
    EScorecardOutcome GetPresentedOutcome() const { return Presentation.Outcome; }
    FLinearColor GetAccentColor() const;

    UFUNCTION(BlueprintCallable, Category="Match Result|Style")
    void SetAccentColors(FLinearColor VictoryColor, FLinearColor GameOverColor);

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Match Result|Style")
    FLinearColor VictoryAccentColor = FLinearColor::FromSRGBColor(FColor(214, 223, 85));

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Match Result|Style")
    FLinearColor GameOverAccentColor = FLinearColor::FromSRGBColor(FColor(205, 133, 128));

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Match Result|Style")
    FLinearColor NeutralAccentColor = FLinearColor::FromSRGBColor(FColor(104, 112, 104));

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Match Result|Style")
    FLinearColor TitleColor = FLinearColor::FromSRGBColor(FColor(240, 242, 241));

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Match Result|Style")
    FLinearColor DetailColor = FLinearColor::FromSRGBColor(FColor(179, 188, 191));

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Match Result|Side Markings")
    bool bShowSideMarkings = true;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Match Result|Side Markings", meta=(ClampMin="0.02", ClampMax="0.25"))
    float SideInsetFraction = 0.08f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Match Result|Side Markings", meta=(ClampMin="1", ClampMax="32"))
    float MarkingWidth = 12.f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Match Result|Side Markings", meta=(ClampMin="2", ClampMax="64"))
    float MarkingHeight = 32.f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Match Result|Side Markings", meta=(ClampMin="0.5", ClampMax="4"))
    float MarkingThickness = 1.5f;

    UPROPERTY(EditAnywhere, Category="Match Result|Preview")
    EScorecardOutcome PreviewOutcome = EScorecardOutcome::Win;

    virtual void SynchronizeProperties() override;

protected:
    virtual void NativePreConstruct() override;
    virtual void NativeDestruct() override;
    virtual int32 NativePaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& CullingRect,
        FSlateWindowElementList& Elements, int32 LayerId, const FWidgetStyle& Style, bool bParentEnabled) const override;

    UPROPERTY(meta=(BindWidget)) TObjectPtr<UTextBlock> TextBlock_ResultTitle;
    UPROPERTY(meta=(BindWidget)) TObjectPtr<UTextBlock> TextBlock_ResultDetail;
    UPROPERTY(meta=(BindWidget)) TObjectPtr<UBorder> Border_ResultRule;

private:
    void RefreshPresentation();
    FMatchResultPresentation Presentation;
};

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Blueprint/IUserObjectListEntry.h"
#include "ScorecardRowWidget.generated.h"

class UBorder;
class UTextBlock;
class UScorecardEntryObject;

UCLASS(Abstract, meta=(DisableNativeTick))
class FPSTEMPLATE_API UScorecardRowWidget : public UUserWidget, public IUserObjectListEntry
{
    GENERATED_BODY()
protected:
    virtual void NativeOnListItemObjectSet(UObject* ListItemObject) override;
    virtual void NativeOnEntryReleased() override;
    virtual void NativeDestruct() override;

    UPROPERTY(meta=(BindWidget)) TObjectPtr<UBorder> Border_RowBackground;
    UPROPERTY(meta=(BindWidget)) TObjectPtr<UTextBlock> TextBlock_Username;
    UPROPERTY(meta=(BindWidget)) TObjectPtr<UTextBlock> TextBlock_Kills;
    UPROPERTY(meta=(BindWidget)) TObjectPtr<UTextBlock> TextBlock_Deaths;
    // Legacy binding name retained for existing Widget Blueprints; displays Best Streak.
    UPROPERTY(meta=(BindWidget)) TObjectPtr<UTextBlock> TextBlock_SequentialElims;
    UPROPERTY(meta=(BindWidget)) TObjectPtr<UTextBlock> TextBlock_DethroneElims;

private:
    void RefreshRow();
    void ReleaseEntry();
    TWeakObjectPtr<UScorecardEntryObject> Entry;
};

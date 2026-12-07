#include "UI/Scorecard/ScorecardRowWidget.h"

#include "Components/Border.h"
#include "Components/TextBlock.h"
#include "UI/Scorecard/ScorecardEntryObject.h"

void UScorecardRowWidget::NativeOnListItemObjectSet(UObject* ListItemObject)
{
    ReleaseEntry();
    Entry = Cast<UScorecardEntryObject>(ListItemObject);
    if (Entry.IsValid()) Entry->OnChanged.AddUObject(this, &ThisClass::RefreshRow);
    RefreshRow();
    IUserObjectListEntry::NativeOnListItemObjectSet(ListItemObject);
    // ListView wraps pooled entries in a new Slate table row. Synchronize its tick state
    // after that wrapper exists, including the first paint of a Never-ticking Blueprint.
    UpdateCanTick();
}

void UScorecardRowWidget::RefreshRow()
{
    const UScorecardEntryObject* Item = Entry.Get();
    if (!Item || !Border_RowBackground || !TextBlock_Username || !TextBlock_Kills
        || !TextBlock_Deaths || !TextBlock_SequentialElims || !TextBlock_DethroneElims) return;

    FLinearColor Background = FLinearColor::FromSRGBColor(Item->bLocalPlayer
        ? FColor(242, 242, 242) : (Item->bAlternateStripe ? FColor(65, 69, 70) : FColor(41, 44, 45)));
    Background.A = Item->bLocalPlayer ? 0.96f : 0.60f;
    const FSlateColor Foreground(FLinearColor::FromSRGBColor(
        Item->bLocalPlayer ? FColor(34, 34, 34) : FColor(242, 242, 242)));
    Border_RowBackground->SetBrushColor(Background);
    for (UTextBlock* Text : {TextBlock_Username.Get(), TextBlock_Kills.Get(), TextBlock_Deaths.Get(),
        TextBlock_SequentialElims.Get(), TextBlock_DethroneElims.Get()})
    {
        Text->SetColorAndOpacity(Foreground);
    }
    TextBlock_Username->SetText(FText::FromString(Item->Row.Username));
    TextBlock_Kills->SetText(FText::AsNumber(Item->Row.Stats.Kills));
    TextBlock_Deaths->SetText(FText::AsNumber(Item->Row.Stats.Deaths));
    TextBlock_SequentialElims->SetText(FText::AsNumber(Item->Row.Stats.BestStreak));
    TextBlock_DethroneElims->SetText(FText::AsNumber(Item->Row.Stats.Dethrones));
}

void UScorecardRowWidget::ReleaseEntry()
{
    if (Entry.IsValid()) Entry->OnChanged.RemoveAll(this);
    Entry.Reset();
}

void UScorecardRowWidget::NativeOnEntryReleased()
{
    ReleaseEntry();
    IUserObjectListEntry::NativeOnEntryReleased();
}

void UScorecardRowWidget::NativeDestruct()
{
    ReleaseEntry();
    Super::NativeDestruct();
}

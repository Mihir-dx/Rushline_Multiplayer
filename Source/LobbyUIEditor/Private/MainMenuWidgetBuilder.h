#pragma once

#include "Blueprint/WidgetTree.h"
#include "Components/TextBlock.h"
#include "WidgetBlueprint.h"

class UBorder;
class UCanvasPanel;
class UCanvasPanelSlot;
class UFont;

// Shared editor-only construction helpers for the menu's editable UMG pages.
namespace MainMenuInstall
{
    extern UFont* HeadingFont;
    extern UFont* BodyFont;
    FLinearColor Color(const TCHAR* Hex);
    template<class T> T* Widget(UWidgetBlueprint* BP, const TCHAR* Name)
    {
        T* W = BP->WidgetTree->ConstructWidget<T>(T::StaticClass(), Name);
        W->bIsVariable = true;
        W->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
        return W;
    }
    UWidgetBlueprint* Blueprint(const TCHAR* Name, const TCHAR* Source);
    void Compile(UWidgetBlueprint* BP, FVector2D Size);
    bool Save(UBlueprint* BP);
    UCanvasPanelSlot* Place(UCanvasPanel* Canvas, UWidget* Child, FVector2D Position, FVector2D Size,
        FVector2D Anchor, FVector2D Alignment);
    void Fill(UCanvasPanel* Canvas, UWidget* Child);
    UTextBlock* Text(UWidgetBlueprint* BP, const TCHAR* Name, const FString& Value, float Pixels,
        const TCHAR* Hex, bool Bold, bool Body, ETextJustify::Type Justification);
    UBorder* Border(UWidgetBlueprint* BP, const TCHAR* Name, const TCHAR* Hex, FMargin Padding);
    UUserWidget* Child(UWidgetBlueprint* BP, UClass* Class, const TCHAR* Name);
}

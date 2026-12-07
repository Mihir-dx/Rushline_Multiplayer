#pragma once
#include "Styling/CoreStyle.h"
#include "Brushes/SlateColorBrush.h"

namespace RushlineSettingsStyle
{
    inline FLinearColor Color(const TCHAR* Hex)
    {
        return FLinearColor::FromSRGBColor(FColor::FromHex(Hex));
    }

    inline FButtonStyle MakeButton(bool bPrimary)
    {
        return FButtonStyle()
            .SetNormal(FSlateColorBrush(Color(bPrimary ? TEXT("D6DF55FF") : TEXT("272C2DFF"))))
            .SetHovered(FSlateColorBrush(Color(bPrimary ? TEXT("E7EF78FF") : TEXT("394143FF"))))
            .SetPressed(FSlateColorBrush(Color(bPrimary ? TEXT("B6BE46FF") : TEXT("202627FF"))))
            .SetDisabled(FSlateColorBrush(Color(TEXT("303638FF"))))
            .SetNormalForeground(Color(bPrimary ? TEXT("171C1BFF") : TEXT("F0F2F1FF")))
            .SetHoveredForeground(Color(bPrimary ? TEXT("171C1BFF") : TEXT("F0F2F1FF")))
            .SetPressedForeground(Color(bPrimary ? TEXT("171C1BFF") : TEXT("F0F2F1FF")))
            .SetDisabledForeground(Color(TEXT("899596FF")))
            .SetNormalPadding(FMargin(0)).SetPressedPadding(FMargin(0));
    }

    inline const FButtonStyle& Button()
    {
        static const FButtonStyle Style = MakeButton(false);
        return Style;
    }

    inline const FButtonStyle& PrimaryButton()
    {
        static const FButtonStyle Style = MakeButton(true);
        return Style;
    }

    inline const FCheckBoxStyle& CheckBox()
    {
        static const FCheckBoxStyle Style = []
        {
            FSlateColorBrush Off(Color(TEXT("899596FF")));
            FSlateColorBrush On(Color(TEXT("D6DF55FF")));
            FSlateColorBrush Hover(Color(TEXT("E7EF78FF")));
            Off.ImageSize = On.ImageSize = Hover.ImageSize = FVector2D(24, 24);
            return FCheckBoxStyle(FCoreStyle::Get().GetWidgetStyle<FCheckBoxStyle>("Checkbox"))
                .SetUncheckedImage(Off).SetUncheckedHoveredImage(Hover).SetUncheckedPressedImage(Off)
                .SetCheckedImage(On).SetCheckedHoveredImage(Hover).SetCheckedPressedImage(On)
                .SetForegroundColor(FLinearColor::White).SetHoveredForegroundColor(FLinearColor::White)
                .SetPressedForegroundColor(FLinearColor::White).SetCheckedForegroundColor(FLinearColor::White)
                .SetCheckedHoveredForegroundColor(FLinearColor::White).SetCheckedPressedForegroundColor(FLinearColor::White);
        }();
        return Style;
    }

    inline const FSpinBoxStyle& SpinBox()
    {
        static const FSpinBoxStyle Style = FSpinBoxStyle(FCoreStyle::Get().GetWidgetStyle<FSpinBoxStyle>("SpinBox"))
            .SetBackgroundBrush(FSlateColorBrush(Color(TEXT("141819FF"))))
            .SetHoveredBackgroundBrush(FSlateColorBrush(Color(TEXT("394143FF"))))
            .SetActiveBackgroundBrush(FSlateColorBrush(Color(TEXT("394143FF"))))
            .SetActiveFillBrush(FSlateColorBrush(Color(TEXT("394143FF"))))
            .SetHoveredFillBrush(FSlateColorBrush(Color(TEXT("394143FF"))))
            .SetInactiveFillBrush(FSlateColorBrush(FLinearColor::Transparent))
            .SetForegroundColor(Color(TEXT("F0F2F1FF"))).SetTextPadding(FMargin(12, 8));
        return Style;
    }
}

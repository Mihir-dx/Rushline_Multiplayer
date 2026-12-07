#pragma once

#include "CoreMinimal.h"
#include "PlayerColorTypes.generated.h"

namespace PlayerColors
{
    inline constexpr uint8 Count = 6;
    inline constexpr uint8 Unassigned = 255;
    inline bool IsValidSlot(uint8 Slot) { return Slot < Count; }
    inline uint8 FirstFreeSlot(uint8 UsedMask)
    {
        for (uint8 Slot = 0; Slot < Count; ++Slot)
            if (!(UsedMask & (1 << Slot))) return Slot;
        return Unassigned;
    }
}

/** One palette shared by the body and arms; reference colors retain their source linear values. */
USTRUCT(BlueprintType)
struct FPSTEMPLATE_API FPlayerColorPalette
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Palette")
    FLinearColor Green = FLinearColor(0.109462f, 0.964687f, 0.f, 1.f);
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Palette")
    FLinearColor Blue = FLinearColor(0.055233f, 0.359822f, 0.969f, 1.f);
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Palette")
    FLinearColor Red = FLinearColor(1.f, 0.f, 0.107023f, 1.f);
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Palette")
    FLinearColor Orange = FLinearColor(0.969f, 0.174747f, 0.f, 1.f);
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Palette")
    FLinearColor Yellow = FLinearColor::FromSRGBColor(FColor(255, 224, 102));
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Palette")
    FLinearColor Violet = FLinearColor::FromSRGBColor(FColor(189, 131, 255));

    bool TryGet(uint8 Slot, FLinearColor& OutColor) const
    {
        switch (Slot)
        {
        case 0: OutColor = Green; break;
        case 1: OutColor = Blue; break;
        case 2: OutColor = Red; break;
        case 3: OutColor = Orange; break;
        case 4: OutColor = Yellow; break;
        case 5: OutColor = Violet; break;
        default: return false;
        }
        return FMath::IsFinite(OutColor.R) && FMath::IsFinite(OutColor.G) && FMath::IsFinite(OutColor.B)
            && FMath::IsFinite(OutColor.A) && OutColor.R >= 0.f && OutColor.R <= 1.f
            && OutColor.G >= 0.f && OutColor.G <= 1.f && OutColor.B >= 0.f && OutColor.B <= 1.f
            && FMath::IsNearlyEqual(OutColor.A, 1.f);
    }

    bool IsValid() const
    {
        for (uint8 A = 0; A < PlayerColors::Count; ++A)
        {
            FLinearColor Color;
            if (!TryGet(A, Color)) return false;
            for (uint8 B = 0; B < A; ++B)
            {
                FLinearColor Previous;
                if (!TryGet(B, Previous) || Color.Equals(Previous)) return false;
            }
        }
        return true;
    }
};

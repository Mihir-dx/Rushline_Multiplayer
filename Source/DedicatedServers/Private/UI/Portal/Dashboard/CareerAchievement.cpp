#include "UI/Portal/Dashboard/CareerAchievement.h"

#include "Components/Image.h"
#include "Components/TextBlock.h"
#include "Components/Border.h"
#include "Materials/MaterialInstanceDynamic.h"

void UCareerAchievement::SetAchievementText(const FString& AchievementName, int32 AchievementValue) const
{
	TextBlock_AchievementName->SetText(FText::FromString(AchievementName));
	TextBlock_AchievementValue->SetText(FText::AsNumber(AchievementValue));
}

void UCareerAchievement::SetAchievementIcon(UTexture2D* Icon) const
{
	if (IconMaterial && Icon)
	{
		auto* Material = UMaterialInstanceDynamic::Create(IconMaterial, Image_AchievementIcon);
		Material->SetTextureParameterValue(TEXT("IconTexture"), Icon);
		Image_AchievementIcon->SetBrushFromMaterial(Material);
		return;
	}
	Image_AchievementIcon->SetBrushFromTexture(Icon);
}

void UCareerAchievement::SetRowIndex(int32 Index) const
{
	if (Border_Row) Border_Row->SetBrushColor(Index % 2 == 0 ? RowColor : AlternateRowColor);
}

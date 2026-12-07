#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "CareerAchievement.generated.h"

class UImage;
class UTextBlock;
class UBorder;
class UMaterialInterface;

UCLASS()
class DEDICATEDSERVERS_API UCareerAchievement : public UUserWidget
{
	GENERATED_BODY()
	
public:
	void SetAchievementText(const FString& AchievementName, int32 AchievementValue) const;
	void SetAchievementIcon(UTexture2D* Icon) const;
	void SetRowIndex(int32 Index) const;

	// Optional presentation additions keep the original achievement widget compatible.
	UPROPERTY(meta=(BindWidgetOptional))
	TObjectPtr<UBorder> Border_Row;
	UPROPERTY(EditDefaultsOnly, Category="Career|Appearance")
	TObjectPtr<UMaterialInterface> IconMaterial;
	UPROPERTY(EditDefaultsOnly, Category="Career|Appearance")
	FLinearColor RowColor = FLinearColor::FromSRGBColor(FColor::FromHex(TEXT("272C2DFF")));
	UPROPERTY(EditDefaultsOnly, Category="Career|Appearance")
	FLinearColor AlternateRowColor = FLinearColor::FromSRGBColor(FColor::FromHex(TEXT("222728FF")));
	
	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UTextBlock> TextBlock_AchievementName;
	
	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UTextBlock> TextBlock_AchievementValue;
	
	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UImage> Image_AchievementIcon;
};

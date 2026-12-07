#pragma once

#include "CoreMinimal.h"
#include "UI/Portal/Dashboard/CareerPage.h"
#include "ShooterCareerPage.generated.h"

class USpecialElimData;
struct FDSRetrieveMatchStatsResponse;

UCLASS()
class FPSTEMPLATE_API UShooterCareerPage : public UCareerPage
{
	GENERATED_BODY()
	
public:
	virtual void OnRetrieveMatchStats(const FDSRetrieveMatchStatsResponse& RetrieveMatchStatsResponse) override;
	virtual void SetStatusMessage(const FString& StatusMessage, bool bShouldResetWidgets) override;
	
	UPROPERTY(EditDefaultsOnly)
	TObjectPtr<USpecialElimData> SpecialElimDataClass;
	
	UPROPERTY(EditDefaultsOnly)
	TSubclassOf<UCareerAchievement> CareerAchievementClass;

	// Present only in the grouped menu design. Legacy Career widgets keep their list.
	UPROPERTY(meta=(BindWidgetOptional))
	TObjectPtr<UTextBlock> TextBlock_Hits;
	UPROPERTY(meta=(BindWidgetOptional))
	TObjectPtr<UTextBlock> TextBlock_Misses;
	UPROPERTY(meta=(BindWidgetOptional))
	TObjectPtr<UTextBlock> TextBlock_Defeats;
	UPROPERTY(meta=(BindWidgetOptional))
	TObjectPtr<UTextBlock> TextBlock_ScoredElims;
	UPROPERTY(meta=(BindWidgetOptional))
	TObjectPtr<UTextBlock> TextBlock_AchievementsEmpty;
	UPROPERTY(meta=(BindWidgetOptional))
	TObjectPtr<UTextBlock> TextBlock_ScrollHint;

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

private:
	bool UsesGroupedLayout() const;
	UFUNCTION()
	void UpdateScrollHint(float CurrentOffset);
};

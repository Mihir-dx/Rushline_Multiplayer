#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "LeaderboardPage.generated.h"

struct FDSLeaderboardItem;
class ULeaderboardCard;
class UTextBlock;
class UScrollBox;

UCLASS()
class DEDICATEDSERVERS_API ULeaderboardPage : public UUserWidget
{
	GENERATED_BODY()
	
public:
	 
	UFUNCTION()
	void PopulateLeaderboard(TArray<FDSLeaderboardItem>& Leaderboard);
	
	UFUNCTION()
	void SetStatusMessage(const FString& StatusMessage, bool bShouldResetWidgets);
	
	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UScrollBox> ScrollBox_Leaderboard;
	
	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UTextBlock> TextBlock_StatusMessage;
	
	UPROPERTY(EditDefaultsOnly)
	TSubclassOf<ULeaderboardCard> LeaderboardCardClass;

	UPROPERTY(meta=(BindWidgetOptional))
	TObjectPtr<UTextBlock> TextBlock_LeaderboardEmpty;
	UPROPERTY(meta=(BindWidgetOptional))
	TObjectPtr<UTextBlock> TextBlock_ScrollHint;
	UPROPERTY(EditDefaultsOnly, Category="Leaderboard|Appearance", meta=(ClampMin="0.1"))
	float PulsePeriod = 4.f;
	UPROPERTY(EditDefaultsOnly, Category="Leaderboard|Appearance", meta=(ClampMin="0", ClampMax="1"))
	float PulseMinimumOpacity = .9f;
	UPROPERTY(EditDefaultsOnly, Category="Leaderboard|Appearance")
	bool bEnablePulse = true;
	void UpdatePulse(double CurrentTime) const;

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	
private:
	
	void CalculateLeaderboardPlaces(TArray<FDSLeaderboardItem>& OutLeaderboard);
	UFUNCTION()
	void UpdateScrollHint(float Offset);
};

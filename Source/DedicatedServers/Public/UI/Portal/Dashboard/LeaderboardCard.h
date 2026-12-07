#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "LeaderboardCard.generated.h"


class UTextBlock;
class UBorder;
class UImage;

UCLASS()
class DEDICATEDSERVERS_API ULeaderboardCard : public UUserWidget
{
	GENERATED_BODY()
	
public:
	
	void SetPlayerInfo(const FString& Username, int32 Wins, int32 Place) const;
	void SetPresentation(int32 RowIndex, int32 Place, bool bJointLead, bool bLocalPlayer);
	void SetGlowOpacity(float Opacity) const;
	bool IsLeader() const { return bLeader; }

	UPROPERTY(EditDefaultsOnly, Category="Leaderboard|Appearance")
	FLinearColor RowColor = FLinearColor::FromSRGBColor(FColor::FromHex(TEXT("272C2DFF")));
	UPROPERTY(EditDefaultsOnly, Category="Leaderboard|Appearance")
	FLinearColor AlternateRowColor = FLinearColor::FromSRGBColor(FColor::FromHex(TEXT("222728FF")));
	UPROPERTY(EditDefaultsOnly, Category="Leaderboard|Appearance")
	FLinearColor LeaderColor = FLinearColor::FromSRGBColor(FColor::FromHex(TEXT("D6DF55FF")));
	UPROPERTY(EditDefaultsOnly, Category="Leaderboard|Appearance", meta=(ClampMin="1"))
	float UsernameMaxWidth = 842.f;
	
private:
	void UpdateIdentityLayout() const;
	bool bLeader = false;
	bool bIsLocalPlayer = false;

	UPROPERTY(meta=(BindWidgetOptional))
	TObjectPtr<UBorder> Border_Row;
	UPROPERTY(meta=(BindWidgetOptional))
	TObjectPtr<UImage> Image_LeaderOverlay;
	UPROPERTY(meta=(BindWidgetOptional))
	TObjectPtr<UImage> Image_LeaderGlow;
	UPROPERTY(meta=(BindWidgetOptional))
	TObjectPtr<UBorder> Border_LeaderBadge;
	UPROPERTY(meta=(BindWidgetOptional))
	TObjectPtr<UTextBlock> TextBlock_LeaderBadge;
	UPROPERTY(meta=(BindWidgetOptional))
	TObjectPtr<UBorder> Border_YouBadge;
	
	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UTextBlock> TextBlock_Username;
	
	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UTextBlock> TextBlock_Wins;
	
	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UTextBlock> TextBlock_Place;
};

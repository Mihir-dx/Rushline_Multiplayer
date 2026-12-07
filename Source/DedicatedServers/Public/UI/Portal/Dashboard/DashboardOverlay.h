// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "DashboardOverlay.generated.h"


class UGameStatsManager;
class UCareerPage;
class UGamePage;
class UWidgetSwitcher;
class ULeaderboardPage;
class UButton;
class UBorder;
class URushlineSettingsScreen;

UCLASS()
class DEDICATEDSERVERS_API UDashboardOverlay : public UUserWidget
{
	GENERATED_BODY()
    friend class FMainMenuCandidateTest;
	
public:

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UWidgetSwitcher> WidgetSwitcher;
	
	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UGamePage> GamePage;
	
	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UCareerPage> CareerPage;
	
	UPROPERTY(meta = (BindWidget))
	TObjectPtr<ULeaderboardPage> LeaderboardPage;
	
	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> GameButton;
	
	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> CareerButton;
	
	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> LeaderboardButton;

	// Optional so existing dashboard Blueprints continue to work.
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UButton> ControlsButton;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UUserWidget> ControlsPage;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UBorder> GameSelectionMarker;
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UBorder> CareerSelectionMarker;
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UBorder> LeaderboardSelectionMarker;
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UBorder> ControlsSelectionMarker;
	
	UPROPERTY(EditDefaultsOnly)
	TSubclassOf<UGameStatsManager> GameStatsManagerClass;
	
protected:
	
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	
private:
	friend class FDashboardRequestVerification;
    friend class FSettingsScreenVerification;
    UPROPERTY(meta=(BindWidgetOptional)) TObjectPtr<URushlineSettingsScreen> SettingsScreen;
    UPROPERTY(meta=(BindWidgetOptional)) TObjectPtr<UBorder> SettingsHost;
    UPROPERTY(meta=(BindWidgetOptional)) TObjectPtr<UButton> CreditsButton;
    UPROPERTY(meta=(BindWidgetOptional)) TObjectPtr<UUserWidget> CreditsPage;
    UFUNCTION() void RefreshEOSStatus();
    UPROPERTY(EditDefaultsOnly, Category="EOS Status") FLinearColor OfflineColor = FLinearColor::FromSRGBColor(FColor(145,152,158));
    UPROPERTY(EditDefaultsOnly, Category="EOS Status") FLinearColor ConnectingColor = FLinearColor::FromSRGBColor(FColor(255,163,63));
    UPROPERTY(EditDefaultsOnly, Category="EOS Status") FLinearColor OnlineColor = FLinearColor::FromSRGBColor(FColor(72,216,128));
    UFUNCTION() void OpenCredits();
    UFUNCTION() void CloseCredits();
    virtual FReply NativeOnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override;
    TArray<TWeakObjectPtr<UWidget>> CreditsDisabledSiblings;
    bool bApprovedSettingsLeave = false;
    bool TryLeaveSettings(TFunction<void()> Callback);
	
	UPROPERTY()
	TObjectPtr<UGameStatsManager> GameStatsManager;
	
	UFUNCTION()
	void ShowGamePage();
	
	UFUNCTION()
	void ShowCareerPage();
	
	UFUNCTION()
	void ShowLeaderboardPage();

	UFUNCTION()
	void ShowControlsPage();
	
	void DisableButton(UButton* Button) const;
};

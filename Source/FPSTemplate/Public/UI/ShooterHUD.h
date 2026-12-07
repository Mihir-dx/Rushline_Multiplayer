// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "ShooterHUD.generated.h"

class UUserWidget;
class UScorecardWidget;
class AMatchGameState;
class UMatchPreparationWidget;
class UShooterDamageDirectionWidget;

/**
 * 
 */
UCLASS()
class FPSTEMPLATE_API AShooterHUD : public AHUD
{
	GENERATED_BODY()
public:
	AShooterHUD();
	virtual void Tick(float DeltaSeconds) override;
	UUserWidget* GetShooterOverlay() {return Overlay;}
	UScorecardWidget* ShowLiveScorecard(AMatchGameState* GameState);
	UScorecardWidget* ShowFinalScorecard(AMatchGameState* GameState);
	void HideLiveScorecard();
	void ReleaseScorecard();
	void ScrollScorecard(int32 Direction);
	void PrepareForMatchTravel();
	void RefreshMatchTiming();

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	UPROPERTY(EditDefaultsOnly, Category="Damage Direction")
	TSubclassOf<UShooterDamageDirectionWidget> DamageDirectionWidgetClass;

	/** Below the existing overlay and menus by default; still editable in the HUD Blueprint. */
	UPROPERTY(EditDefaultsOnly, Category="Damage Direction")
	int32 DamageDirectionZOrder = -10;

	UPROPERTY(Transient)
	TObjectPtr<UShooterDamageDirectionWidget> DamageDirectionWidget;

	friend class FMatchTimingWidgetTest;
	void ReleaseMatchPreparation();
	UPROPERTY(EditDefaultsOnly, Category="Match Preparation")
	TSubclassOf<UMatchPreparationWidget> MatchPreparationWidgetClass;
	UPROPERTY(Transient)
	TObjectPtr<UMatchPreparationWidget> MatchPreparationWidget;
	TWeakObjectPtr<UWorld> MatchPresentationWorld;
	bool bMatchPresentationTravelling = false;
	bool bWarnedMissingPreparationClass = false;

	UScorecardWidget* GetOrCreateScorecard();
	UPROPERTY(EditDefaultsOnly, Category="Scorecard")
	TSubclassOf<UScorecardWidget> ScorecardWidgetClass;
	UPROPERTY()
	TObjectPtr<UScorecardWidget> ScorecardWidget;
	bool bWarnedMissingScorecardClass = false;

	UPROPERTY(EditDefaultsOnly, Category = "Overlay")
	TSubclassOf<UUserWidget> ShooterOverlayClass;

	UPROPERTY()
	TObjectPtr<UUserWidget> Overlay;
};

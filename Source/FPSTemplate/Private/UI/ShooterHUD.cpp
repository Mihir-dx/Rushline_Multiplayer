// Fill out your copyright notice in the Description page of Project Settings.


#include "UI/ShooterHUD.h"

#include "Blueprint/UserWidget.h"
#include "Game/MatchGameState.h"
#include "Player/ShooterPlayerController.h"
#include "UI/Scorecard/ScorecardWidget.h"
#include "UI/Match/MatchPreparationWidget.h"
#include "UI/DamageDirection/ShooterDamageDirectionWidget.h"

AShooterHUD::AShooterHUD()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = true;
}

void AShooterHUD::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	RefreshMatchTiming();
}

void AShooterHUD::RefreshMatchTiming()
{
	ADSPlayerController* PC = Cast<ADSPlayerController>(GetOwningPlayerController());
	if (!PC || !PC->IsLocalController()) return;
	if (MatchPresentationWorld.Get() != GetWorld())
	{
		ReleaseMatchPreparation();
		MatchPresentationWorld = GetWorld();
		bMatchPresentationTravelling = false;
	}
	AMatchTimingState* TimingState = PC->GetMatchTimingState();
	const bool bRecoveringTravel = TimingState && TimingState->GetSnapshot().bPreparationFailed
		&& TimingState->GetSnapshot().FailureReason == EMatchPreparationFailure::TravelFailed;
	if (bRecoveringTravel)
	{
		bMatchPresentationTravelling = false;
		// A final scorecard must not cover the recovery countdown after a rejected travel.
		if (ScorecardWidget) ScorecardWidget->SetVisibility(ESlateVisibility::Collapsed);
	}
	if (bMatchPresentationTravelling) return;
	if (TimingState)
	{
		if (!MatchPreparationWidget && MatchPreparationWidgetClass)
		{
			MatchPreparationWidget = CreateWidget<UMatchPreparationWidget>(PC, MatchPreparationWidgetClass);
			if (MatchPreparationWidget) MatchPreparationWidget->AddToPlayerScreen(40);
		}
		else if (!MatchPreparationWidgetClass && !bWarnedMissingPreparationClass)
		{
			UE_LOG(LogTemp, Warning, TEXT("Assign WBP_MatchPreparation to BP_ShooterHUD's Match Preparation Widget Class; players wait until its bindings are ready."));
			bWarnedMissingPreparationClass = true;
		}
		if (MatchPreparationWidget) MatchPreparationWidget->RefreshTiming();
	}
	// Uses real elapsed time on every rendered frame, including the first frame after a stall.
	// Widget Blueprints can keep Tick Frequency = Never; no Blueprint timer is required.
	if (ScorecardWidget && ScorecardWidget->IsShowingFinal()) ScorecardWidget->RefreshCountdown();
}

void AShooterHUD::ReleaseMatchPreparation()
{
	if (MatchPreparationWidget)
	{
		if (ADSPlayerController* PC = Cast<ADSPlayerController>(GetOwningPlayerController()))
			PC->SetMatchPreparationWidget(MatchPreparationWidget, false);
		MatchPreparationWidget->RemoveFromParent();
		MatchPreparationWidget = nullptr;
	}
}

void AShooterHUD::PrepareForMatchTravel()
{
	MatchPresentationWorld = GetWorld();
	bMatchPresentationTravelling = true;
	ReleaseMatchPreparation();
	if (DamageDirectionWidget) DamageDirectionWidget->SetPresentationEnabled(false);
}

void AShooterHUD::BeginPlay()
{
	Super::BeginPlay();

	APlayerController* PlayerController = GetOwningPlayerController();
	if (IsValid(PlayerController) && ShooterOverlayClass)
	{
		Overlay = CreateWidget<UUserWidget>(PlayerController, ShooterOverlayClass);
		Overlay->AddToViewport();
	}
	if (IsValid(PlayerController) && PlayerController->IsLocalController() && DamageDirectionWidgetClass)
	{
		DamageDirectionWidget = CreateWidget<UShooterDamageDirectionWidget>(PlayerController, DamageDirectionWidgetClass);
		if (DamageDirectionWidget) DamageDirectionWidget->AddToPlayerScreen(DamageDirectionZOrder);
	}
	else if (IsValid(PlayerController) && PlayerController->IsLocalController())
	{
		UE_LOG(LogTemp, Warning, TEXT("Assign the Damage Direction Widget Class in the shooter HUD Blueprint to enable incoming gunfire feedback."));
	}
	RefreshMatchTiming();
}

UScorecardWidget* AShooterHUD::GetOrCreateScorecard()
{
	APlayerController* PC = GetOwningPlayerController();
	if (!IsValid(PC) || !PC->IsLocalController()) return nullptr;
	if (!ScorecardWidgetClass)
	{
		if (!bWarnedMissingScorecardClass)
		{
			UE_LOG(LogTemp, Warning, TEXT("Assign WBP_Scorecard to the shooter HUD's Scorecard Widget Class."));
			bWarnedMissingScorecardClass = true;
		}
		return nullptr;
	}
	if (!IsValid(ScorecardWidget))
	{
		ScorecardWidget = CreateWidget<UScorecardWidget>(PC, ScorecardWidgetClass);
		if (ScorecardWidget)
		{
			ScorecardWidget->AddToPlayerScreen(50);
			ScorecardWidget->HideScorecard();
		}
	}
	return ScorecardWidget;
}

UScorecardWidget* AShooterHUD::ShowLiveScorecard(AMatchGameState* GameState)
{
	if (UScorecardWidget* Widget = GetOrCreateScorecard())
	{
		Widget->ShowLive(GameState);
		return Widget;
	}
	return nullptr;
}

UScorecardWidget* AShooterHUD::ShowFinalScorecard(AMatchGameState* GameState)
{
	if (!IsValid(GameState) || !GameState->GetPostMatchResults().bFinalized) return nullptr;
	if (DamageDirectionWidget) DamageDirectionWidget->SetPresentationEnabled(false);
	if (UScorecardWidget* Widget = GetOrCreateScorecard())
	{
		Widget->ShowFinal(GameState);
		if (Overlay) Overlay->SetVisibility(ESlateVisibility::Collapsed);
		return Widget;
	}
	return nullptr;
}

void AShooterHUD::HideLiveScorecard()
{
	if (ScorecardWidget && !ScorecardWidget->IsShowingFinal()) ScorecardWidget->HideScorecard();
}

void AShooterHUD::ReleaseScorecard()
{
	if (ScorecardWidget)
	{
		ScorecardWidget->HideScorecard();
		ScorecardWidget->RemoveFromParent();
		ScorecardWidget = nullptr;
	}
}

void AShooterHUD::ScrollScorecard(int32 Direction)
{
	if (ScorecardWidget) ScorecardWidget->ScrollPage(Direction);
}

void AShooterHUD::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	ReleaseMatchPreparation();
	ReleaseScorecard();
	if (DamageDirectionWidget)
	{
		DamageDirectionWidget->SetPresentationEnabled(false);
		DamageDirectionWidget->RemoveFromParent();
		DamageDirectionWidget = nullptr;
	}
	if (Overlay) { Overlay->RemoveFromParent(); Overlay = nullptr; }
	Super::EndPlay(EndPlayReason);
}

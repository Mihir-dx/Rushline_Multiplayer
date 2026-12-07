// Fill out your copyright notice in the Description page of Project Settings.


#include "UI/Elims/ScoreWidget.h"
#include "Components/TextBlock.h"
#include "Player/MatchPlayerState.h"
#include "Player/ShooterPlayerController.h"

void UScoreWidget::NativeConstruct()
{
	Super::NativeConstruct();
	ClearBindings();
	BoundController = Cast<AShooterPlayerController>(GetOwningPlayer());
	if (BoundController.IsValid())
	{
		BoundController->OnPlayerStateReplicated.AddUniqueDynamic(this, &UScoreWidget::OnPlayerStateInitialized);
	}
	OnPlayerStateInitialized();
}

void UScoreWidget::NativeDestruct()
{
	ClearBindings();
	Super::NativeDestruct();
}

void UScoreWidget::ClearBindings()
{
	if (BoundPlayerState.IsValid()) BoundPlayerState->OnScoreChanged.RemoveDynamic(this, &UScoreWidget::OnScoreChanged);
	if (BoundController.IsValid()) BoundController->OnPlayerStateReplicated.RemoveDynamic(this, &UScoreWidget::OnPlayerStateInitialized);
	BoundPlayerState.Reset();
	BoundController.Reset();
}

void UScoreWidget::OnScoreChanged(int32 NewScore)
{
	if (IsValid(ScoreText))
	{
		ScoreText->SetText(FText::AsNumber(NewScore));
	}
}

void UScoreWidget::OnPlayerStateInitialized()
{
	AMatchPlayerState* PlayerState = GetPlayerState();
	if (BoundPlayerState.IsValid() && BoundPlayerState.Get() != PlayerState)
		BoundPlayerState->OnScoreChanged.RemoveDynamic(this, &UScoreWidget::OnScoreChanged);
	BoundPlayerState = PlayerState;
	if (IsValid(PlayerState))
	{
		PlayerState->OnScoreChanged.AddUniqueDynamic(this, &UScoreWidget::OnScoreChanged);
		OnScoreChanged(PlayerState->GetScoredElims());
	}
}

AMatchPlayerState* UScoreWidget::GetPlayerState() const
{
	APlayerController* PlayerController = GetOwningPlayer();
	if (IsValid(PlayerController))
	{
		return PlayerController->GetPlayerState<AMatchPlayerState>();
	}
	return nullptr;
}

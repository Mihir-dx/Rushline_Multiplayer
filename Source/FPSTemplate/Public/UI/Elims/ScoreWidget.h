// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "ScoreWidget.generated.h"

class UTextBlock;
class AMatchPlayerState;
class AShooterPlayerController;

/**
 * 
 */
UCLASS()
class FPSTEMPLATE_API UScoreWidget : public UUserWidget
{
	GENERATED_BODY()
	friend class FWidgetLifecycleVerification;
public:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	
	UPROPERTY(meta = (BindWidget))
	UTextBlock* ScoreText;

protected:
	TWeakObjectPtr<AMatchPlayerState> BoundPlayerState;
	TWeakObjectPtr<AShooterPlayerController> BoundController;
	void ClearBindings();
	UFUNCTION()
	void OnScoreChanged(int32 NewScore);

	UFUNCTION()
	void OnPlayerStateInitialized();

	AMatchPlayerState* GetPlayerState() const;
};

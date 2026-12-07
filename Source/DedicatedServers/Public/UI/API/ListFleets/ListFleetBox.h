// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "ListFleetBox.generated.h"

class UScrollBox;
class UButton;

UCLASS()
class DEDICATEDSERVERS_API UListFleetBox : public UUserWidget
{
	GENERATED_BODY()

public:
	UPROPERTY(meta = (BindWidget))  //This will bind to a ScrollBox in the widget blueprint with the same name
	TObjectPtr<UScrollBox> ScrollBox_ListFleets;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> Button_ListFleets;
};

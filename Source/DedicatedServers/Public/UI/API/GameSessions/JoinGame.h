#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "JoinGame.generated.h"

class UTextBlock;
class UButton;
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FRushlinePlayPressed);


UCLASS()
class DEDICATEDSERVERS_API UJoinGame : public UUserWidget
{
	GENERATED_BODY()

public:
    UFUNCTION(BlueprintCallable, Category="Play") void PlayPressed() { OnPlayPressed.Broadcast(); }
    UPROPERTY(BlueprintAssignable, Category="Play") FRushlinePlayPressed OnPlayPressed;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UButton> Button_JoinGame;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UTextBlock> TextBlock_StatusMessage;
	
	UFUNCTION()
	void SetStatusMessage(const FString& Message, bool bShouldResetWidgets);
};

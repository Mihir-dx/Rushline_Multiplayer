#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "GamePage.generated.h"


class UGameSessionsManager;
class UJoinGame;
class URushlinePeerRoomMenu;

UCLASS()
class DEDICATEDSERVERS_API UGamePage : public UUserWidget
{
	GENERATED_BODY()
	
public:
	
	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UJoinGame> JoinGameWidget;
	
	UPROPERTY(EditDefaultsOnly)
	TSubclassOf<UGameSessionsManager> GameSessionsManagerClass;
	
    UFUNCTION(BlueprintCallable, Category="Play") void OpenRoomMenu();
    UFUNCTION(BlueprintCallable, Category="Play") void CloseRoomMenu();
    UPROPERTY(BlueprintReadOnly, meta=(BindWidgetOptional)) TObjectPtr<URushlinePeerRoomMenu> RoomMenu;
protected:
	
    virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	
private:
	
	UFUNCTION()
	void JoinGameButtonClicked();
	
	UPROPERTY()
	TObjectPtr<UGameSessionsManager> GameSessionsManager;
};

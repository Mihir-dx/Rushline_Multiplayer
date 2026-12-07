#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Lobby/LobbyState.h"
#include "LobbyPlayerBox.generated.h"


class UPlayerLabel;
class UScrollBox;
class ADS_GameState;
class UTextBlock;
struct FLobbyPlayerInfo;

UCLASS(meta=(DisableNativeTick))
class DEDICATEDSERVERS_API ULobbyPlayerBox : public UUserWidget
{
	GENERATED_BODY()
	
public:
	
	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UScrollBox> ScrollBox_PlayerInfo;
	
	UPROPERTY(EditDefaultsOnly)
	TSubclassOf<UPlayerLabel> PlayerLabelClass;
	UPROPERTY(meta=(BindWidgetOptional)) TObjectPtr<UTextBlock> TextBlock_RosterCount;
	/** Decorative rows only; they never represent connected players or reservations. */
	UPROPERTY(EditDefaultsOnly, Category="Lobby Roster") bool bShowOpenSlots = false;
	UPROPERTY(EditDefaultsOnly, Category="Lobby Roster")
	FText RosterCountFormat = NSLOCTEXT("LobbyUI", "RosterCount", "{Count} / {Max}");
	
protected:
	virtual void NativePreConstruct() override;
	/** Example rows only in the Designer. Never used as a multiplayer roster. */
	UPROPERTY(EditDefaultsOnly, Category="Lobby Roster|Preview") bool bPreviewRoster = true;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	void TryBindLobbyState();
	void UpdatePlayerInfo(ALobbyState* LobbyState);
	
	UFUNCTION()
	void OnLobbyStateInitialized(ALobbyState* LobbyState);
	
	UFUNCTION()
	void CreateAndAddPlayerLabel(const FLobbyPlayerInfo& PlayerInfo);
	
	UFUNCTION()
	void OnPlayerRemoved(const FLobbyPlayerInfo& PlayerInfo);
	
private:
	UFUNCTION() void RefreshPresentation();
	void UpdateOpenSlots(int32 MaxPlayers);
	UPROPERTY(Transient) TArray<TObjectPtr<UPlayerLabel>> OpenSlots;
	friend class FLobbyPresentationTest;
	TWeakObjectPtr<ALobbyState> BoundState;
	TWeakObjectPtr<ADS_GameState> BoundGameState;
	FTimerHandle BindRetryTimer;
	
	UPlayerLabel* FindPlayerLabel(const FString& Username);
};

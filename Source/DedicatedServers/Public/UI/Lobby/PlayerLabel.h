#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Components/TextBlock.h"
#include "PlayerLabel.generated.h"

class UBorder;


UCLASS(meta=(DisableNativeTick))
class DEDICATEDSERVERS_API UPlayerLabel : public UUserWidget
{
	GENERATED_BODY()
	
public:
	void SetUsername(const FString& Username);
	FString GetUsername() const;
	void SetLobbyPresentation(bool bLocalPlayer, bool bLeader);
	void SetEmptySlot();
	bool IsEmptySlot() const { return bEmptySlot; }

protected:
	virtual void NativePreConstruct() override;
	/** Designer-only examples; runtime identity always comes from the lobby. */
	UPROPERTY(EditDefaultsOnly, Category="Lobby Row|Preview") FString PreviewUsername = TEXT("PLAYER NAME");
	UPROPERTY(EditDefaultsOnly, Category="Lobby Row|Preview") bool bPreviewLocalPlayer = true;
	UPROPERTY(EditDefaultsOnly, Category="Lobby Row|Preview") bool bPreviewLeader = true;
	UPROPERTY(EditDefaultsOnly, Category="Lobby Row|Preview") bool bPreviewEmptySlot = false;
	UPROPERTY(meta=(BindWidgetOptional)) TObjectPtr<UBorder> Border_RowBackground;
	UPROPERTY(meta=(BindWidgetOptional)) TObjectPtr<UBorder> Border_LeaderMarker;
	UPROPERTY(meta=(BindWidgetOptional)) TObjectPtr<UTextBlock> TextBlock_LocalPlayer;
	UPROPERTY(meta=(BindWidgetOptional)) TObjectPtr<UTextBlock> TextBlock_Leader;
	UPROPERTY(meta=(BindWidgetOptional)) TObjectPtr<UTextBlock> TextBlock_ConnectionStatus;

	UPROPERTY(EditDefaultsOnly, Category="Lobby Row|Text")
	FText LocalPlayerText = NSLOCTEXT("LobbyUI", "LocalPlayer", "[YOU]");
	UPROPERTY(EditDefaultsOnly, Category="Lobby Row|Text")
	FText LeaderText = NSLOCTEXT("LobbyUI", "LeaderBadge", "LOBBY LEADER");
	UPROPERTY(EditDefaultsOnly, Category="Lobby Row|Text")
	FText ConnectedText = NSLOCTEXT("LobbyUI", "Connected", "CONNECTED");
	UPROPERTY(EditDefaultsOnly, Category="Lobby Row|Text")
	FText EmptySlotText = NSLOCTEXT("LobbyUI", "OpenSlot", "OPEN SLOT");

	UPROPERTY(EditDefaultsOnly, Category="Lobby Row|Colors") bool bApplyStateColors = false;
	UPROPERTY(EditDefaultsOnly, Category="Lobby Row|Colors")
	FLinearColor RowBackgroundColor = FLinearColor::FromSRGBColor(FColor(41, 44, 45, 191));
	UPROPERTY(EditDefaultsOnly, Category="Lobby Row|Colors")
	FLinearColor LocalRowBackgroundColor = FLinearColor::FromSRGBColor(FColor(65, 69, 70, 219));
	UPROPERTY(EditDefaultsOnly, Category="Lobby Row|Colors")
	FLinearColor EmptyRowBackgroundColor = FLinearColor::FromSRGBColor(FColor(41, 44, 45, 128));
	UPROPERTY(EditDefaultsOnly, Category="Lobby Row|Colors")
	FLinearColor PlayerTextColor = FLinearColor::FromSRGBColor(FColor(242, 242, 242));
	UPROPERTY(EditDefaultsOnly, Category="Lobby Row|Colors")
	FLinearColor LocalPlayerTextColor = FLinearColor::FromSRGBColor(FColor(242, 242, 242));
	UPROPERTY(EditDefaultsOnly, Category="Lobby Row|Colors")
	FLinearColor SecondaryTextColor = FLinearColor::FromSRGBColor(FColor(183, 190, 194));
	UPROPERTY(EditDefaultsOnly, Category="Lobby Row|Colors")
	FLinearColor EmptyTextColor = FLinearColor::FromSRGBColor(FColor(135, 143, 148));
	UPROPERTY(EditDefaultsOnly, Category="Lobby Row|Colors")
	FLinearColor LeaderAccentColor = FLinearColor::FromSRGBColor(FColor(214, 221, 89));
	
private:
	void ApplyPresentation();
	FString StoredUsername;
	bool bHasUsername = false;
	bool bIsLocalPlayer = false;
	bool bIsLeader = false;
	bool bEmptySlot = false;
	friend class FLobbyPresentationTest;
	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UTextBlock> TextBlock_Username;
};

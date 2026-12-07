#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "AccountDropdown_Expanded.generated.h"


class UDSLocalPlayerSubsystem;
class UPortalManager;
class UTextBlock;
class UButton;

UCLASS()
class DEDICATEDSERVERS_API UAccountDropdown_Expanded : public UUserWidget
{
	GENERATED_BODY()
	
public:
	
	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UButton> Button_SignOut;
	
	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UTextBlock> TextBlock_ButtonSignOut;
	
	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UTextBlock> TextBlock_Email;
	
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	FSlateColor HoveredTextColor;
	
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	FSlateColor UnHoveredTextColor;

	UPROPERTY(EditDefaultsOnly, Category = "Appearance")
	bool bUseDesignerButtonStyle = false;
	
	UPROPERTY(EditDefaultsOnly)
	TSubclassOf<UPortalManager> PortalManagerClass;
	
protected:
	
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void NativePreConstruct() override;
	
	UFUNCTION()
	void SignOutButton_Hover();
	
	UFUNCTION()
	void SignOutButton_UnHover();
	
	UFUNCTION()
	void SignOutButton_OnClicked();
	
private:
	friend class FSignOutRecoveryVerification;

	UFUNCTION()
	void SetSignOutStatusMessage(const FString& Message, bool bShouldResetWidgets);
	
	UPROPERTY()									// To prevent Garbage Collection
	TObjectPtr<UPortalManager> PortalManager;
	
	void SetSignOutButtonStyleTransparent();
	
	UDSLocalPlayerSubsystem* GetLocalPlayerSubsystem();
};



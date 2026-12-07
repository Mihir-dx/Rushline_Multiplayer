// Fill out your copyright notice in the Description page of Project Settings.


#include "UI/Portal/SignIn/AccountDropdown_Expanded.h"
#include "UI/Portal/PortalManager.h"
#include "Components/Button.h"
#include "Components/TextBlock.h"
#include "Player/DSLocalPlayerSubsystem.h"

void UAccountDropdown_Expanded::NativeConstruct()
{
	Super::NativeConstruct();
	
	if (!PortalManager && PortalManagerClass)
	{
		PortalManager = NewObject<UPortalManager>(this, PortalManagerClass);
	}
	if (PortalManager)
	{
		PortalManager->SignOutStatusMessageDelegate.AddUniqueDynamic(this, &ThisClass::SetSignOutStatusMessage);
	}
	
	Button_SignOut->OnClicked.AddUniqueDynamic(this, &UAccountDropdown_Expanded::SignOutButton_OnClicked);
	Button_SignOut->OnHovered.AddUniqueDynamic(this, &UAccountDropdown_Expanded::SignOutButton_Hover);
	Button_SignOut->OnUnhovered.AddUniqueDynamic(this, &UAccountDropdown_Expanded::SignOutButton_UnHover);
	const bool bPending = PortalManager && PortalManager->IsSignOutInFlight();
	SetSignOutStatusMessage(bPending ? TEXT("Signing out...") : TEXT(""), !bPending);
	
	UDSLocalPlayerSubsystem* LocalPlayerSubsystem = GetLocalPlayerSubsystem();
	if (IsValid(LocalPlayerSubsystem))
	{
		TextBlock_Email->SetText(FText::FromString(LocalPlayerSubsystem->Email));
	}
}

void UAccountDropdown_Expanded::NativeDestruct()
{
	if (PortalManager)
	{
		PortalManager->SignOutStatusMessageDelegate.RemoveDynamic(this, &ThisClass::SetSignOutStatusMessage);
	}
	if (Button_SignOut)
	{
		Button_SignOut->OnClicked.RemoveDynamic(this, &ThisClass::SignOutButton_OnClicked);
		Button_SignOut->OnHovered.RemoveDynamic(this, &ThisClass::SignOutButton_Hover);
		Button_SignOut->OnUnhovered.RemoveDynamic(this, &ThisClass::SignOutButton_UnHover);
	}
	Super::NativeDestruct();
}

void UAccountDropdown_Expanded::SetSignOutStatusMessage(const FString& Message, bool bShouldResetWidgets)
{
	if (!Button_SignOut) return;
	Button_SignOut->SetIsEnabled(bShouldResetWidgets);
	Button_SignOut->SetToolTipText(FText::FromString(Message));
}

void UAccountDropdown_Expanded::NativePreConstruct()
{
	Super::NativePreConstruct();
	
	SignOutButton_UnHover();
	if (!bUseDesignerButtonStyle) SetSignOutButtonStyleTransparent();
}

void UAccountDropdown_Expanded::SignOutButton_Hover()
{
	TextBlock_ButtonSignOut->SetColorAndOpacity(HoveredTextColor);
}

void UAccountDropdown_Expanded::SignOutButton_UnHover()
{
	TextBlock_ButtonSignOut->SetColorAndOpacity(UnHoveredTextColor);
}

void UAccountDropdown_Expanded::SignOutButton_OnClicked()
{
	if (!Button_SignOut || !Button_SignOut->GetIsEnabled()) return;
	Button_SignOut->SetIsEnabled(false);
	
	UDSLocalPlayerSubsystem* LocalPlayerSubsystem = GetLocalPlayerSubsystem();
	if (!IsValid(PortalManager) || !IsValid(LocalPlayerSubsystem))
	{
		SetSignOutStatusMessage(TEXT("Unable to sign out. Please try again."), true);
		return;
	}
	PortalManager->SignOut(LocalPlayerSubsystem->GetAuthResult().AccessToken);
}

void UAccountDropdown_Expanded::SetSignOutButtonStyleTransparent()
{
	FButtonStyle Style;
	FSlateBrush Brush;
	Brush.TintColor = FSlateColor(FLinearColor(0.f,0.f,0.f));  //Button is Transparent
	Style.Disabled = Brush;
	Style.Hovered = Brush;
	Style.Pressed = Brush;
	Style.Normal = Brush;
	Button_SignOut->SetStyle(Style);
}

UDSLocalPlayerSubsystem* UAccountDropdown_Expanded::GetLocalPlayerSubsystem()
{
	APlayerController* PlayerController = GetOwningPlayer();
	if (IsValid(PlayerController) && IsValid(PlayerController->GetLocalPlayer()))
	{
		UDSLocalPlayerSubsystem* LocalPlayerSubsystem = PlayerController->GetLocalPlayer()->GetSubsystem<UDSLocalPlayerSubsystem>();
		if (IsValid(LocalPlayerSubsystem))
		{
			return LocalPlayerSubsystem;
		}
	}
	return nullptr;
}

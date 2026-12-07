#include "UI/Portal/SignIn/SignInOverlay.h"
#include "UI/Portal/PortalManager.h"
#include "UI/API/GameSessions/JoinGame.h"
#include "Components/Button.h"
#include "Components/WidgetSwitcher.h"
#include "UI/Portal/SignIn/ConfirmSignUpPage.h"
#include "UI/Portal/SignIn/SignInPage.h"
#include "UI/Portal/SignIn/SignUpPage.h"
#include "UI/Portal/SignIn/SuccessConfirmedPage.h"
#include "Components/EditableTextBox.h"
#include "Components/TextBlock.h"
#include "Player/DSLocalPlayerSubsystem.h"

void USignInOverlay::NativeConstruct()
{
	Super::NativeConstruct();

	check(PortalManagerClass);
	
	const bool bReusingManager = IsValid(PortalManager);
	if (!PortalManager) PortalManager = NewObject<UPortalManager>(this, PortalManagerClass);
	
	//SignInPage
	SignInPage->Button_SignIn->OnClicked.AddUniqueDynamic(this, &USignInOverlay::SignInButtonClicked);
	PortalManager->SignInStatusMessageDelegate.AddUniqueDynamic(SignInPage, &USignInPage::UpdateStatusMessage);
	
	//SignUpPage
	SignInPage->Button_SignUp->OnClicked.AddUniqueDynamic(this, &USignInOverlay::ShowSignUpPage);
	
	//Quit Game
	SignInPage->Button_Quit->OnClicked.AddUniqueDynamic(PortalManager, &UPortalManager::QuitGame);
	
	//Back Button Functionality
	SignUpPage->Button_Back->OnClicked.AddUniqueDynamic(this, &USignInOverlay::ShowSignInPage);
	
	//SignUp Button Clicked
	SignUpPage->Button_SignUp->OnClicked.AddUniqueDynamic(this, &USignInOverlay::SignUpButtonClicked);
	PortalManager->SignUpStatusMessageDelegate.AddUniqueDynamic(SignUpPage, &USignUpPage::UpdateStatusMessage);
	PortalManager->OnSignUpSucceeded.AddUniqueDynamic(this, &USignInOverlay::OnSignUpSucceeded);
	
	//Confirm SignUp
	ConfirmSignUpPage->Button_Confirm->OnClicked.AddUniqueDynamic(this, &USignInOverlay::ConfirmButtonClicked);
	ConfirmSignUpPage->Button_Back->OnClicked.AddUniqueDynamic(this, &USignInOverlay::ShowSignUpPage);
	PortalManager->OnConfirmSucceeded.AddUniqueDynamic(this, &USignInOverlay::OnConfirmSucceeded);
	PortalManager->ConfirmStatusMessageDelegate.AddUniqueDynamic(ConfirmSignUpPage, &UConfirmSignUpPage::UpdateStatusMessage);
	
	//Success Confirmed Page
	SuccessConfirmedPage->Button_Ok->OnClicked.AddUniqueDynamic(this, &USignInOverlay::ShowSignInPage);
	if (bReusingManager)
	{
		// Destruction cancelled any pending forms. Retained input can be retried.
		SignInPage->UpdateStatusMessage(FString(), true);
		SignUpPage->UpdateStatusMessage(FString(), true);
		ConfirmSignUpPage->UpdateStatusMessage(FString(), false);
		ConfirmSignUpPage->RefreshInputState();
	}
	
	//Automatic Signin
	ShowSignInPage();
	AutoSignIn();
}

void USignInOverlay::NativeDestruct()
{
	if (PortalManager)
	{
		PortalManager->CancelAccountRequests();
		PortalManager->SignInStatusMessageDelegate.RemoveDynamic(SignInPage, &USignInPage::UpdateStatusMessage);
		PortalManager->SignUpStatusMessageDelegate.RemoveDynamic(SignUpPage, &USignUpPage::UpdateStatusMessage);
		PortalManager->OnSignUpSucceeded.RemoveDynamic(this, &USignInOverlay::OnSignUpSucceeded);
		PortalManager->OnConfirmSucceeded.RemoveDynamic(this, &USignInOverlay::OnConfirmSucceeded);
		PortalManager->ConfirmStatusMessageDelegate.RemoveDynamic(ConfirmSignUpPage, &UConfirmSignUpPage::UpdateStatusMessage);
		SignInPage->Button_Quit->OnClicked.RemoveDynamic(PortalManager, &UPortalManager::QuitGame);
	}
	SignInPage->Button_SignIn->OnClicked.RemoveDynamic(this, &USignInOverlay::SignInButtonClicked);
	SignInPage->Button_SignUp->OnClicked.RemoveDynamic(this, &USignInOverlay::ShowSignUpPage);
	SignUpPage->Button_Back->OnClicked.RemoveDynamic(this, &USignInOverlay::ShowSignInPage);
	SignUpPage->Button_SignUp->OnClicked.RemoveDynamic(this, &USignInOverlay::SignUpButtonClicked);
	ConfirmSignUpPage->Button_Confirm->OnClicked.RemoveDynamic(this, &USignInOverlay::ConfirmButtonClicked);
	ConfirmSignUpPage->Button_Back->OnClicked.RemoveDynamic(this, &USignInOverlay::ShowSignUpPage);
	SuccessConfirmedPage->Button_Ok->OnClicked.RemoveDynamic(this, &USignInOverlay::ShowSignInPage);
	Super::NativeDestruct();
}

void USignInOverlay::AutoSignIn()
{
	if (UDSLocalPlayerSubsystem* DSLocalPlayerSubsystem = PortalManager->GetDSLocalPlayerSubsystem(); IsValid(DSLocalPlayerSubsystem))
	{
		const FString& Username = DSLocalPlayerSubsystem->Username;
		const FString& Password = DSLocalPlayerSubsystem->Password;
		if (Username.IsEmpty() || Password.IsEmpty()) return;
		
		SignInPage->Button_SignIn->SetIsEnabled(false);
		PortalManager->SignIn(Username, Password);
	}
}

void USignInOverlay::ShowSignInPage()
{
	SignInPage->Button_SignIn->SetIsEnabled(true);
	WidgetSwitcher->SetActiveWidget(SignInPage);
}

void USignInOverlay::ShowSignUpPage()
{
	WidgetSwitcher->SetActiveWidget(SignUpPage);
}

void USignInOverlay::ShowConfirmSignUpPage()
{
	WidgetSwitcher->SetActiveWidget(ConfirmSignUpPage);
}

void USignInOverlay::ShowSuccessConfirmedPage()
{
	WidgetSwitcher->SetActiveWidget(SuccessConfirmedPage);
}

void USignInOverlay::SignInButtonClicked()
{
	const FString Username = SignInPage->TextBox_UserName->GetText().ToString();
	const FString Password = SignInPage->TextBox_Password->GetText().ToString();
	if (UDSLocalPlayerSubsystem* DSLocalPlayerSubsystem = PortalManager->GetDSLocalPlayerSubsystem(); IsValid(DSLocalPlayerSubsystem))
	{
		DSLocalPlayerSubsystem->Password = Password;		//Checks for is password correct
	}
	PortalManager->SignIn(Username, Password);
}

void USignInOverlay::SignUpButtonClicked()
{
	const FString Username = SignUpPage->TextBox_UserName->GetText().ToString();
	const FString Password = SignUpPage->TextBox_Password->GetText().ToString();
	const FString Email = SignUpPage->TextBox_Email->GetText().ToString();
	PortalManager->SignUp(Username, Password, Email);
}

void USignInOverlay::ConfirmButtonClicked()
{
	const FString ConfirmationCode = ConfirmSignUpPage->TextBox_ConfirmationCode->GetText().ToString();
	ConfirmSignUpPage->Button_Confirm->SetIsEnabled(false);
	PortalManager->Confirm(ConfirmationCode);
}

void USignInOverlay::OnSignUpSucceeded()
{
	SignUpPage->ClearTextBoxes();
	ConfirmSignUpPage->TextBlock_Destination->SetText(FText::FromString(PortalManager->LastSignUpResponse.CodeDeliveryDetails.Destination));
	ShowConfirmSignUpPage();
}

void USignInOverlay::OnConfirmSucceeded()
{
	ConfirmSignUpPage->ClearTextBoxes();
	ShowSuccessConfirmedPage();
}

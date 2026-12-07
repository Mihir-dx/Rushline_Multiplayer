// Fill out your copyright notice in the Description page of Project Settings.


#include "UI/Portal/SignIn/ConfirmSignUpPage.h"
#include "Components/Button.h"
#include "Components/EditableTextBox.h"
#include "Components/TextBlock.h"

void UConfirmSignUpPage::ClearTextBoxes()
{
	TextBox_ConfirmationCode->SetText(FText::GetEmpty());
	TextBlock_Destination->SetText(FText::GetEmpty());
	TextBlock_StatusMessage->SetText(FText::GetEmpty());
}

void UConfirmSignUpPage::UpdateStatusMessage(const FString& Message, bool bShouldResetWidgets)
{
	TextBlock_StatusMessage->SetText(FText::FromString(Message));
	
	if (bShouldResetWidgets)
	{
		Button_Confirm->SetIsEnabled(true);
	}
}

void UConfirmSignUpPage::NativeConstruct()
{
	Super::NativeConstruct();
	
	TextBox_ConfirmationCode->OnTextChanged.AddUniqueDynamic(this, &UConfirmSignUpPage::UpdateConfirmButtonState);
	RefreshInputState();
}

void UConfirmSignUpPage::RefreshInputState()
{
	Button_Confirm->SetIsEnabled(false);
	if (!TextBox_ConfirmationCode->GetText().IsEmpty())
		UpdateConfirmButtonState(TextBox_ConfirmationCode->GetText());
}

void UConfirmSignUpPage::NativeDestruct()
{
	TextBox_ConfirmationCode->OnTextChanged.RemoveDynamic(this, &UConfirmSignUpPage::UpdateConfirmButtonState);
	Super::NativeDestruct();
}

void UConfirmSignUpPage::UpdateConfirmButtonState(const FText& Text)
{
	const FRegexPattern SexDigitsPattern(TEXT(R"(^\d{6}$)"));
	FRegexMatcher Matcher(SexDigitsPattern, Text.ToString());
	
	const bool bValidConfirmationCode = Matcher.FindNext();
	
	Button_Confirm->SetIsEnabled(bValidConfirmationCode);
	if (bValidConfirmationCode)
	{
		TextBlock_StatusMessage->SetText(FText::FromString(""));
	}
	else
	{
		TextBlock_StatusMessage->SetText(FText::FromString("Please Enter Six Digits Code."));
	}
}

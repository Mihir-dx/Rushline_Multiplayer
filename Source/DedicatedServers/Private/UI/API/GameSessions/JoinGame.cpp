// Fill out your copyright notice in the Description page of Project Settings.


#include "UI/API/GameSessions/JoinGame.h"

#include "Components/Button.h"
#include "Components/TextBlock.h"

void UJoinGame::SetStatusMessage(const FString& Message, bool bShouldResetWidgets)
{
	if (TextBlock_StatusMessage) TextBlock_StatusMessage->SetText(FText::FromString(Message));
	if (bShouldResetWidgets && Button_JoinGame)
		Button_JoinGame->SetIsEnabled(true);
}

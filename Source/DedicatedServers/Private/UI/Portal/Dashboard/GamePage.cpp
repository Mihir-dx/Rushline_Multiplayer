#include "UI/Portal/Dashboard/GamePage.h"
#include "UI/Rooms/RushlineRoomWidgets.h"
#include "Components/Button.h"
#include "UI/API/GameSessions/JoinGame.h"
#include "UI/GameSessions/GameSessionsManager.h"

void UGamePage::NativeConstruct()
{
	Super::NativeConstruct();
#if PLATFORM_WINDOWS && !UE_SERVER
    // This Windows dashboard uses peer rooms. The retained GameLift action is
    // still available to dedicated-server workflows, but is not presented here.
    if (JoinGameWidget && JoinGameWidget->Button_JoinGame) { JoinGameWidget->Button_JoinGame->SetIsEnabled(true); JoinGameWidget->OnPlayPressed.AddUniqueDynamic(this, &ThisClass::OpenRoomMenu); }
    if (RoomMenu) { RoomMenu->OnBack.AddUniqueDynamic(this, &ThisClass::CloseRoomMenu); RoomMenu->SetVisibility(ESlateVisibility::Collapsed); }
    return;
#else
	
	if (!JoinGameWidget || !JoinGameWidget->Button_JoinGame || !GameSessionsManagerClass) return;
	if (!GameSessionsManager) GameSessionsManager = NewObject<UGameSessionsManager>(this, GameSessionsManagerClass);
	GameSessionsManager->BroadcastJoinGameSessionMessage.AddUniqueDynamic(JoinGameWidget, &UJoinGame::SetStatusMessage);
	
	JoinGameWidget->Button_JoinGame->OnClicked.AddUniqueDynamic(this, &UGamePage::JoinGameButtonClicked);
	JoinGameWidget->Button_JoinGame->SetIsEnabled(true);
#endif
}

void UGamePage::NativeDestruct()
{
    if (JoinGameWidget) JoinGameWidget->OnPlayPressed.RemoveDynamic(this, &ThisClass::OpenRoomMenu);
    if (RoomMenu) RoomMenu->OnBack.RemoveDynamic(this, &ThisClass::CloseRoomMenu);
	if (GameSessionsManager)
	{
		GameSessionsManager->CancelJoinGameSession();
		if (JoinGameWidget) GameSessionsManager->BroadcastJoinGameSessionMessage.RemoveDynamic(JoinGameWidget, &UJoinGame::SetStatusMessage);
	}
	if (JoinGameWidget && JoinGameWidget->Button_JoinGame)
		JoinGameWidget->Button_JoinGame->OnClicked.RemoveDynamic(this, &ThisClass::JoinGameButtonClicked);
	Super::NativeDestruct();
}

void UGamePage::JoinGameButtonClicked()
{
	if (!GameSessionsManager || !JoinGameWidget || !JoinGameWidget->Button_JoinGame) return;
	JoinGameWidget->Button_JoinGame->SetIsEnabled(false);
	GameSessionsManager->JoinGameSession();
}

void UGamePage::OpenRoomMenu()
{
    if (!RoomMenu) { UE_LOG(LogTemp, Error, TEXT("Play room menu Widget Blueprint is not assigned.")); return; }
    RoomMenu->SetVisibility(ESlateVisibility::Visible);
    RoomMenu->RefreshRoomState();
    RoomMenu->SetKeyboardFocus();
}
void UGamePage::CloseRoomMenu()
{
    if (RoomMenu && RoomMenu->bBusy) RoomMenu->CancelJoin();
    if (RoomMenu) RoomMenu->SetVisibility(ESlateVisibility::Collapsed);
    if (JoinGameWidget && JoinGameWidget->Button_JoinGame) JoinGameWidget->Button_JoinGame->SetKeyboardFocus();
}

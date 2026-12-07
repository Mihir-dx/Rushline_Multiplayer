#include "UI/Lobby/LobbyPlayerBox.h"
#include "Components/ScrollBox.h"
#include "Components/ScrollBoxSlot.h"
#include "Components/TextBlock.h"
#include "Game/DS_GameState.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Lobby/LobbyState.h"
#include "UI/Lobby/PlayerLabel.h"

void ULobbyPlayerBox::NativePreConstruct()
{
	Super::NativePreConstruct();
#if WITH_EDITOR
	if (!IsDesignTime() || !ScrollBox_PlayerInfo || !PlayerLabelClass) return;
	ScrollBox_PlayerInfo->ClearChildren();
	if (!bPreviewRoster) return;
	const TCHAR* Names[] = { TEXT("TESTUSER"), TEXT("JOEUSER"), TEXT("INGAME") };
	for (int32 Index = 0; Index < 6; ++Index)
	{
		UPlayerLabel* Row = CreateWidget<UPlayerLabel>(this, PlayerLabelClass);
		if (!Row) continue;
		// Build the row first so its own PreConstruct cannot replace this sample.
		Row->TakeWidget();
		if (Index < 3) Row->SetUsername(Names[Index]); else Row->SetEmptySlot();
		Row->SetLobbyPresentation(Index == 0, Index == 0);
		UScrollBoxSlot* RowSlot = CastChecked<UScrollBoxSlot>(ScrollBox_PlayerInfo->AddChild(Row));
		RowSlot->SetHorizontalAlignment(HAlign_Fill);
		RowSlot->SetVerticalAlignment(VAlign_Top);
	}
	if (TextBlock_RosterCount) TextBlock_RosterCount->SetText(FText::FromString(TEXT("3 / 6")));
#endif
}

void ULobbyPlayerBox::NativeConstruct()
{
	Super::NativeConstruct();
	GetWorld()->GetTimerManager().SetTimer(BindRetryTimer, this, &ThisClass::TryBindLobbyState, .25f, true);
	TryBindLobbyState();
}

void ULobbyPlayerBox::NativeDestruct()
{
	if (GetWorld()) GetWorld()->GetTimerManager().ClearTimer(BindRetryTimer);
	if (BoundState.IsValid())
	{
		BoundState->OnPlayerInfoAdded.RemoveDynamic(this, &ThisClass::CreateAndAddPlayerLabel);
		BoundState->OnPlayerInfoRemoved.RemoveDynamic(this, &ThisClass::OnPlayerRemoved);
		BoundState->OnLobbyControlChanged.RemoveDynamic(this, &ThisClass::RefreshPresentation);
	}
	if (BoundGameState.IsValid()) BoundGameState->OnLobbyStateInitialized.RemoveDynamic(this, &ThisClass::OnLobbyStateInitialized);
	BoundState.Reset();
	BoundGameState.Reset();
	Super::NativeDestruct();
}

void ULobbyPlayerBox::TryBindLobbyState()
{
	ADS_GameState* DSGameState = GetWorld()->GetGameState<ADS_GameState>();
	if (!IsValid(DSGameState)) return;
	if (BoundGameState.IsValid() && BoundGameState.Get() != DSGameState)
		BoundGameState->OnLobbyStateInitialized.RemoveDynamic(this, &ThisClass::OnLobbyStateInitialized);
	BoundGameState = DSGameState;
	DSGameState->OnLobbyStateInitialized.AddUniqueDynamic(this, &ThisClass::OnLobbyStateInitialized);
	if (IsValid(DSGameState->LobbyState))
	{
		OnLobbyStateInitialized(DSGameState->LobbyState);
	}
}

void ULobbyPlayerBox::UpdatePlayerInfo(ALobbyState* LobbyState)
{
	ScrollBox_PlayerInfo->ClearChildren();
	OpenSlots.Reset();
	for (const FLobbyPlayerInfo& PlayerInfo : LobbyState->GetPlayers())
	{
		CreateAndAddPlayerLabel(PlayerInfo);
	}
	RefreshPresentation();
}

void ULobbyPlayerBox::OnLobbyStateInitialized(ALobbyState* LobbyState)
{
	if (!IsValid(LobbyState) || !ScrollBox_PlayerInfo) return;
	if (BoundState.Get() == LobbyState) { RefreshPresentation(); return; }
	if (BoundState.IsValid() && BoundState.Get() != LobbyState)
	{
		BoundState->OnPlayerInfoAdded.RemoveDynamic(this, &ThisClass::CreateAndAddPlayerLabel);
		BoundState->OnPlayerInfoRemoved.RemoveDynamic(this, &ThisClass::OnPlayerRemoved);
		BoundState->OnLobbyControlChanged.RemoveDynamic(this, &ThisClass::RefreshPresentation);
	}
	BoundState = LobbyState;
	// Keep the existing low-frequency lookup alive for late local PlayerState/name replication.
	// The same-state path refreshes badges only; it does not rebuild the roster.

	LobbyState->OnPlayerInfoAdded.AddUniqueDynamic(this, &ULobbyPlayerBox::CreateAndAddPlayerLabel);
	LobbyState->OnPlayerInfoRemoved.AddUniqueDynamic(this, &ULobbyPlayerBox::OnPlayerRemoved);
	LobbyState->OnLobbyControlChanged.AddUniqueDynamic(this, &ThisClass::RefreshPresentation);

	UpdatePlayerInfo(LobbyState);
}

void ULobbyPlayerBox::CreateAndAddPlayerLabel(const FLobbyPlayerInfo& PlayerInfo)
{
	if (!ScrollBox_PlayerInfo || !PlayerLabelClass || FindPlayerLabel(PlayerInfo.Username)) return;
	for (UPlayerLabel* OpenRow : OpenSlots) ScrollBox_PlayerInfo->RemoveChild(OpenRow);
	OpenSlots.Reset();

	UPlayerLabel* PlayerLabel = CreateWidget<UPlayerLabel>(this, PlayerLabelClass);
	if (!IsValid(PlayerLabel)) return;

	PlayerLabel->SetUsername(PlayerInfo.Username);
	ScrollBox_PlayerInfo->AddChild(PlayerLabel);
	RefreshPresentation();
}

void ULobbyPlayerBox::OnPlayerRemoved(const FLobbyPlayerInfo& PlayerInfo)
{
	if (UPlayerLabel* PlayerLabel = FindPlayerLabel(PlayerInfo.Username))
	{
		ScrollBox_PlayerInfo->RemoveChild(PlayerLabel);
	}
	RefreshPresentation();
}

UPlayerLabel* ULobbyPlayerBox::FindPlayerLabel(const FString& Username)
{
	for (UWidget* Child : ScrollBox_PlayerInfo->GetAllChildren())
	{
		UPlayerLabel* PlayerLabel = Cast<UPlayerLabel>(Child);
		if (IsValid(PlayerLabel) && !PlayerLabel->IsEmptySlot() && PlayerLabel->GetUsername() == Username)
		{
			return PlayerLabel;
		}
	}
	return nullptr;
}

void ULobbyPlayerBox::RefreshPresentation()
{
	if (!BoundState.IsValid() || !ScrollBox_PlayerInfo) return;
	const FLobbyControlState Control = BoundState->GetControlState();
	const APlayerController* PC = GetOwningPlayer();
	const APlayerState* LocalPlayer = PC ? PC->GetPlayerState<APlayerState>() : nullptr;
	const FString LocalName = LocalPlayer ? LocalPlayer->GetPlayerName() : FString();
	for (UWidget* Child : ScrollBox_PlayerInfo->GetAllChildren())
		if (UPlayerLabel* Row = Cast<UPlayerLabel>(Child); Row && !Row->IsEmptySlot())
			Row->SetLobbyPresentation(!LocalName.IsEmpty() && Row->GetUsername() == LocalName,
				!Control.LeaderUsername.IsEmpty() && Row->GetUsername() == Control.LeaderUsername);
	if (TextBlock_RosterCount)
	{
		FFormatNamedArguments Args;
		Args.Add(TEXT("Count"), FText::AsNumber(Control.PlayerCount));
		Args.Add(TEXT("Max"), FText::AsNumber(Control.MaxPlayers));
		const FText Text = FText::Format(RosterCountFormat, Args);
		if (!TextBlock_RosterCount->GetText().EqualTo(Text)) TextBlock_RosterCount->SetText(Text);
	}
	UpdateOpenSlots(Control.MaxPlayers);
}

void ULobbyPlayerBox::UpdateOpenSlots(int32 MaxPlayers)
{
	const int32 ActualRows = ScrollBox_PlayerInfo->GetChildrenCount() - OpenSlots.Num();
	const int32 Desired = bShowOpenSlots && PlayerLabelClass ? FMath::Max(0, FMath::Clamp(MaxPlayers, 0, 6) - ActualRows) : 0;
	while (OpenSlots.Num() > Desired)
	{
		ScrollBox_PlayerInfo->RemoveChild(OpenSlots.Last());
		OpenSlots.Pop();
	}
	while (OpenSlots.Num() < Desired)
	{
		UPlayerLabel* OpenRow = CreateWidget<UPlayerLabel>(this, PlayerLabelClass);
		if (!OpenRow) break;
		OpenRow->SetEmptySlot();
		ScrollBox_PlayerInfo->AddChild(OpenRow);
		OpenSlots.Add(OpenRow);
	}
}

#include "UI/Lobby/PlayerLabel.h"

#include "Components/Border.h"

void UPlayerLabel::NativePreConstruct()
{
	Super::NativePreConstruct();
	if (IsDesignTime())
	{
		if (bPreviewEmptySlot) SetEmptySlot();
		else SetUsername(PreviewUsername);
		SetLobbyPresentation(bPreviewLocalPlayer, bPreviewLeader);
	}
	ApplyPresentation();
}

void UPlayerLabel::SetUsername(const FString& Username)
{
	StoredUsername = Username;
	bHasUsername = true;
	bEmptySlot = false;
	ApplyPresentation();
}

FString UPlayerLabel::GetUsername() const
{
	// Display decorations/translations must never become the roster lookup key.
	return StoredUsername;
}

void UPlayerLabel::SetLobbyPresentation(bool bLocalPlayer, bool bLeader)
{
	bIsLocalPlayer = !bEmptySlot && bLocalPlayer;
	bIsLeader = !bEmptySlot && bLeader;
	ApplyPresentation();
}

void UPlayerLabel::SetEmptySlot()
{
	StoredUsername.Reset();
	bHasUsername = true;
	bEmptySlot = true;
	SetLobbyPresentation(false, false);
}

void UPlayerLabel::ApplyPresentation()
{
	auto SetText = [](UTextBlock* Block, const FText& Text)
	{
		if (Block && !Block->GetText().EqualTo(Text)) Block->SetText(Text);
	};
	if (bHasUsername) SetText(TextBlock_Username, bEmptySlot ? EmptySlotText : FText::FromString(StoredUsername));
	SetText(TextBlock_LocalPlayer, LocalPlayerText);
	SetText(TextBlock_Leader, LeaderText);
	SetText(TextBlock_ConnectionStatus, ConnectedText);
	if (TextBlock_LocalPlayer) TextBlock_LocalPlayer->SetVisibility(bIsLocalPlayer ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	if (TextBlock_Leader) TextBlock_Leader->SetVisibility(bIsLeader ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Hidden);
	if (TextBlock_ConnectionStatus) TextBlock_ConnectionStatus->SetVisibility(bEmptySlot ? ESlateVisibility::Hidden : ESlateVisibility::HitTestInvisible);
	if (Border_LeaderMarker) Border_LeaderMarker->SetVisibility(bIsLeader ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Hidden);
	if (!bApplyStateColors) return;
	const FLinearColor TextColor = bEmptySlot ? EmptyTextColor : bIsLocalPlayer ? LocalPlayerTextColor : PlayerTextColor;
	if (Border_RowBackground) Border_RowBackground->SetBrushColor(bEmptySlot ? EmptyRowBackgroundColor : bIsLocalPlayer ? LocalRowBackgroundColor : RowBackgroundColor);
	if (TextBlock_Username) TextBlock_Username->SetColorAndOpacity(TextColor);
	if (TextBlock_LocalPlayer) TextBlock_LocalPlayer->SetColorAndOpacity(TextColor);
	if (TextBlock_ConnectionStatus) TextBlock_ConnectionStatus->SetColorAndOpacity(SecondaryTextColor);
	if (TextBlock_Leader) TextBlock_Leader->SetColorAndOpacity(LeaderAccentColor);
	if (Border_LeaderMarker) Border_LeaderMarker->SetBrushColor(LeaderAccentColor);
}

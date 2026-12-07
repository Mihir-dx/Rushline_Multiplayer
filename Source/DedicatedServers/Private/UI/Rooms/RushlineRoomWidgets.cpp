#include "UI/Rooms/RushlineRoomWidgets.h"
#include "Components/Button.h"
#include "Components/EditableTextBox.h"
#include "Components/TextBlock.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "Framework/Application/IInputProcessor.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Application/SlateUser.h"
#include "HAL/PlatformApplicationMisc.h"
#include "InputCoreTypes.h"
#include "Player/DSLocalPlayerSubsystem.h"
#include "Player/DSPlayerController.h"
#include "Player/RushlineRoomCode.h"

namespace
{
UDSLocalPlayerSubsystem* PlayerFor(const UUserWidget* Widget)
{
    return ULocalPlayer::GetSubsystem<UDSLocalPlayerSubsystem>(Widget->GetOwningLocalPlayer());
}

class FRoomConfirmationInput : public IInputProcessor
{
public:
    explicit FRoomConfirmationInput(URushlineLobbyRoomActions& InActions) : Actions(&InActions) {}

    void Tick(float, FSlateApplication&, TSharedRef<ICursor>) override {}

    bool HandleKeyDownEvent(FSlateApplication& SlateApp, const FKeyEvent& Event) override
    {
        URushlineLobbyRoomActions* Footer = Actions.Get();
        if (Event.GetKey() != EKeys::Escape || !Footer || !Footer->bConfirming) return false;

        ULocalPlayer* Player = Footer->GetOwningLocalPlayer();
        if (!Player || !Player->ViewportClient) return false;

        const TSharedPtr<FSlateUser> User = Player->GetSlateUser();
        const TSharedPtr<SWindow> Window = Player->ViewportClient->GetWindow();
        if (!User || User->GetUserIndex() != Event.GetUserIndex() ||
            !Window || Window != SlateApp.GetActiveTopLevelWindow()) return false;

        Footer->CancelQuit();
        return true;
    }

private:
    TWeakObjectPtr<URushlineLobbyRoomActions> Actions;
};
}

void URushlinePeerRoomMenu::NativeConstruct()
{
    Super::NativeConstruct();
    BoundPlayer = PlayerFor(this);
    if (BoundPlayer.IsValid()) BoundPlayer->OnPeerRoomChanged.AddUniqueDynamic(this, &ThisClass::PeerChanged);
    if (Input_RoomCode)
    {
        Input_RoomCode->OnTextChanged.AddUniqueDynamic(this, &ThisClass::InputChanged);
        Input_RoomCode->OnTextCommitted.AddUniqueDynamic(this, &ThisClass::InputCommitted);
    }
    RefreshRoomState();
}
void URushlinePeerRoomMenu::NativeDestruct()
{
    if (BoundPlayer.IsValid()) BoundPlayer->OnPeerRoomChanged.RemoveDynamic(this, &ThisClass::PeerChanged);
    if (Input_RoomCode)
    {
        Input_RoomCode->OnTextChanged.RemoveDynamic(this, &ThisClass::InputChanged);
        Input_RoomCode->OnTextCommitted.RemoveDynamic(this, &ThisClass::InputCommitted);
    }
    BoundPlayer.Reset();
    Super::NativeDestruct();
}
void URushlinePeerRoomMenu::PeerChanged() { RefreshRoomState(); }
void URushlinePeerRoomMenu::RefreshRoomState()
{
    const auto* Local = PlayerFor(this);
    bBusy = Local && Local->IsPeerRoomBusy();
    Status = FText::FromString(Local ? Local->PeerStatus : FString());
    const bool bAvailable = Local && !bBusy && !Local->bPeerRoomActive;
    if (Button_Host) Button_Host->SetIsEnabled(bAvailable && WITH_SERVER_CODE && Local->GetEOSStatus() == ERushlineEOSStatus::Online);
    if (Button_Join) Button_Join->SetIsEnabled(bAvailable && Input_RoomCode && RushlineRooms::IsNumericCode(Input_RoomCode->GetText().ToString()));
    if (Input_RoomCode) Input_RoomCode->SetIsEnabled(bAvailable);
    if (Text_RoomStatus) Text_RoomStatus->SetText(Status);
    if (Button_CancelJoin) Button_CancelJoin->SetVisibility(bBusy ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
    RoomStateChanged();
}
void URushlinePeerRoomMenu::InputChanged(const FText& Text)
{
    if (bChangingInput || !Input_RoomCode) return;
    FString Value = Text.ToString().TrimStartAndEnd();
    // Reject a paste containing letters instead of silently turning an old invitation into a different code.
    bool bDigits = true;
    for (TCHAR C : Value) if (C < TEXT('0') || C > TEXT('9')) bDigits = false;
    if (!bDigits || Value.Len() > 4)
    {
        TGuardValue<bool> Guard(bChangingInput, true);
        Input_RoomCode->SetText(FText::GetEmpty());
    }
    else if (Value != Text.ToString())
    {
        TGuardValue<bool> Guard(bChangingInput, true);
        Input_RoomCode->SetText(FText::FromString(Value));
    }
    RefreshRoomState();
}
void URushlinePeerRoomMenu::InputCommitted(const FText&, ETextCommit::Type Method)
{
    if (Method == ETextCommit::OnEnter && Button_Join && Button_Join->GetIsEnabled()) JoinRoom();
}
void URushlinePeerRoomMenu::HostRoom()
{
    if (auto* Local = PlayerFor(this)) { Local->HostPeerRoom(); RefreshRoomState(); }
}
void URushlinePeerRoomMenu::JoinRoom()
{
    if (auto* Local = PlayerFor(this); Local && Input_RoomCode) { Local->JoinPeerRoom(Input_RoomCode->GetText().ToString()); RefreshRoomState(); }
}
void URushlinePeerRoomMenu::CancelJoin()
{
    if (auto* Local = PlayerFor(this)) Local->LeavePeerRoom();
    RefreshRoomState();
}
void URushlinePeerRoomMenu::Back()
{
    if (auto* Local = PlayerFor(this); Local && Local->IsPeerRoomBusy()) Local->LeavePeerRoom();
    OnBack.Broadcast();
}
FReply URushlinePeerRoomMenu::NativeOnKeyDown(const FGeometry& Geometry, const FKeyEvent& Event)
{
    if (Event.GetKey() == EKeys::Escape) { Back(); return FReply::Handled(); }
    return Super::NativeOnKeyDown(Geometry, Event);
}
FReply URushlineCloseRoomConfirm::NativeOnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event)
{
    FReply Reply = Super::NativeOnMouseButtonDown(Geometry, Event);
    if (Reply.IsEventHandled()) return Reply;

    // Buttons receive the click first. The backdrop keeps focus inside the dialog.
    return FReply::Handled().SetUserFocus(TakeWidget(), EFocusCause::Mouse);
}
FReply URushlineCloseRoomConfirm::NativeOnKeyDown(const FGeometry& Geometry, const FKeyEvent& Event)
{
    if (Event.GetKey() == EKeys::Escape) { CancelClose(); return FReply::Handled(); }
    return Super::NativeOnKeyDown(Geometry, Event);
}
FReply URushlinePeerRoomMenu::NativeOnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& Event)
{
    if (Event.GetKey() == EKeys::Escape) { Back(); return FReply::Handled(); }
    return Super::NativeOnPreviewKeyDown(Geometry, Event);
}
FReply URushlineCloseRoomConfirm::NativeOnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& Event)
{
    if (Event.GetKey() == EKeys::Escape) { CancelClose(); return FReply::Handled(); }
    return Super::NativeOnPreviewKeyDown(Geometry, Event);
}
void URushlineLobbyRoomActions::NativeConstruct()
{
    Super::NativeConstruct();
    BoundPlayer = PlayerFor(this);
    if (BoundPlayer.IsValid()) BoundPlayer->OnPeerRoomChanged.AddUniqueDynamic(this, &ThisClass::PeerChanged);
    if (CloseConfirmation)
    {
        CloseConfirmation->OnConfirmed.AddUniqueDynamic(this, &ThisClass::ConfirmQuit);
        CloseConfirmation->OnCancelled.AddUniqueDynamic(this, &ThisClass::CancelQuit);
        CloseConfirmation->SetVisibility(ESlateVisibility::Collapsed);
    }
    RefreshRoomState();
}
void URushlineLobbyRoomActions::NativeDestruct()
{
    StopConfirmationInput();
    bConfirming = false;
    if (auto* Controller = Cast<ADSPlayerController>(GetOwningPlayer())) Controller->SetSettingsBlockedByRoomDialog(false);
    if (BoundPlayer.IsValid()) BoundPlayer->OnPeerRoomChanged.RemoveDynamic(this, &ThisClass::PeerChanged);
    if (CloseConfirmation)
    {
        CloseConfirmation->OnConfirmed.RemoveDynamic(this, &ThisClass::ConfirmQuit);
        CloseConfirmation->OnCancelled.RemoveDynamic(this, &ThisClass::CancelQuit);
    }
    BoundPlayer.Reset();
    Super::NativeDestruct();
}
void URushlineLobbyRoomActions::PeerChanged()
{
    if (const auto* Local = PlayerFor(this)) Status = FText::FromString(Local->PeerStatus);
    RefreshRoomState();
}
void URushlineLobbyRoomActions::RefreshRoomState()
{
    // Settings is a separate viewport layer above the lobby. Block its entry while the host dialog is modal.
    if (auto* Controller = Cast<ADSPlayerController>(GetOwningPlayer()))
        Controller->SetSettingsBlockedByRoomDialog(bConfirming);
    const auto* Local = PlayerFor(this);
    const bool bHost = GetWorld() && GetWorld()->GetNetMode() == NM_ListenServer;
    bCanCopy = bHost && Local && Local->bPeerCodeReady && RushlineRooms::IsNumericCode(Local->PeerRoomCode);
    RoomCode = FText::FromString(bHost && Local ? Local->PeerRoomCode : FString());
    if (Button_CopyCode)
    {
        Button_CopyCode->SetVisibility(bHost ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
        Button_CopyCode->SetIsEnabled(bCanCopy && !bConfirming);
    }
    if (Text_RoomCode) { Text_RoomCode->SetText(RoomCode); Text_RoomCode->SetVisibility(bHost ? ESlateVisibility::Visible : ESlateVisibility::Collapsed); }
    if (Button_Quit) Button_Quit->SetIsEnabled(!Local || !Local->IsPeerRoomClosing());
    if (Text_CopyStatus) Text_CopyStatus->SetText(Status);
    RoomStateChanged();
}
void URushlineLobbyRoomActions::CopyRoomCode()
{
    RefreshRoomState();
    if (!bCanCopy) return;
    FPlatformApplicationMisc::ClipboardCopy(*RoomCode.ToString());
    Status = CopiedText;
    RefreshRoomState();
}
void URushlineLobbyRoomActions::RequestQuit()
{
    if (bConfirming) return;
    if (GetWorld() && GetWorld()->GetNetMode() == NM_ListenServer)
    {
        if (!CloseConfirmation) { Status = NSLOCTEXT("RoomUI", "MissingConfirm", "The close-room confirmation widget is not assigned."); RefreshRoomState(); return; }
        bConfirming = true;
        CloseConfirmation->SetVisibility(ESlateVisibility::Visible);
        if (APlayerController* Controller = GetOwningPlayer()) CloseConfirmation->SetUserFocus(Controller);
        if (FSlateApplication::IsInitialized())
        {
            // The Settings viewport layer can clear the dialog's focus even while disabled.
            ConfirmationInput = MakeShared<FRoomConfirmationInput>(*this);
            FSlateApplication::Get().RegisterInputPreProcessor(ConfirmationInput, 0);
        }
        RefreshRoomState();
        return;
    }
    if (auto* Local = PlayerFor(this)) Local->LeavePeerRoom();
}
void URushlineLobbyRoomActions::ConfirmQuit()
{
    if (!bConfirming) return;
    bConfirming = false;
    StopConfirmationInput();
    if (CloseConfirmation) CloseConfirmation->SetVisibility(ESlateVisibility::Collapsed);
    if (auto* Local = PlayerFor(this)) Local->LeavePeerRoom();
}
void URushlineLobbyRoomActions::CancelQuit()
{
    if (!bConfirming) return;
    bConfirming = false;
    StopConfirmationInput();
    if (CloseConfirmation) CloseConfirmation->SetVisibility(ESlateVisibility::Collapsed);
    RefreshRoomState();
    if (Button_Quit)
        if (APlayerController* Controller = GetOwningPlayer()) Button_Quit->SetUserFocus(Controller);
}

void URushlineLobbyRoomActions::StopConfirmationInput()
{
    if (ConfirmationInput && FSlateApplication::IsInitialized())
        FSlateApplication::Get().UnregisterInputPreProcessor(ConfirmationInput);
    ConfirmationInput.Reset();
}

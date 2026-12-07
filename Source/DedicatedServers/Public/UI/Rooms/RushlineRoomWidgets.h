#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "RushlineRoomWidgets.generated.h"

class UButton;
class UEditableTextBox;
class UTextBlock;
class UDSLocalPlayerSubsystem;
class IInputProcessor;

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FRushlineRoomUIAction);

/** These classes provide actions/state only. All geometry and styling live in saved Widget Blueprints. */
UCLASS(Abstract, Blueprintable)
class DEDICATEDSERVERS_API URushlinePeerRoomMenu : public UUserWidget
{
    GENERATED_BODY()
public:
    UFUNCTION(BlueprintCallable, Category="Rooms") void HostRoom();
    UFUNCTION(BlueprintCallable, Category="Rooms") void JoinRoom();
    UFUNCTION(BlueprintCallable, Category="Rooms") void Back();
    UFUNCTION(BlueprintCallable, Category="Rooms") void CancelJoin();
    UFUNCTION(BlueprintCallable, Category="Rooms") void RefreshRoomState();
    UFUNCTION(BlueprintImplementableEvent, Category="Rooms") void RoomStateChanged();
    UPROPERTY(BlueprintAssignable, Category="Rooms") FRushlineRoomUIAction OnBack;
    UPROPERTY(BlueprintReadOnly, Category="Rooms") bool bBusy = false;
    UPROPERTY(BlueprintReadOnly, Category="Rooms") FText Status;
    virtual void NativeConstruct() override;
    virtual void NativeDestruct() override;
    virtual FReply NativeOnKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override;
    virtual FReply NativeOnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override;
protected:
    UPROPERTY(BlueprintReadOnly, meta=(BindWidgetOptional)) TObjectPtr<UButton> Button_Host;
    UPROPERTY(BlueprintReadOnly, meta=(BindWidgetOptional)) TObjectPtr<UButton> Button_Join;
    UPROPERTY(BlueprintReadOnly, meta=(BindWidgetOptional)) TObjectPtr<UButton> Button_Back;
    UPROPERTY(BlueprintReadOnly, meta=(BindWidgetOptional)) TObjectPtr<UButton> Button_CancelJoin;
    UPROPERTY(BlueprintReadOnly, meta=(BindWidgetOptional)) TObjectPtr<UEditableTextBox> Input_RoomCode;
    UPROPERTY(BlueprintReadOnly, meta=(BindWidgetOptional)) TObjectPtr<UTextBlock> Text_RoomStatus;
private:
    UFUNCTION() void InputChanged(const FText& Text);
    UFUNCTION() void InputCommitted(const FText& Text, ETextCommit::Type Method);
    UFUNCTION() void PeerChanged();
    TWeakObjectPtr<UDSLocalPlayerSubsystem> BoundPlayer;
    bool bChangingInput = false;
};

UCLASS(Abstract, Blueprintable)
class DEDICATEDSERVERS_API URushlineCloseRoomConfirm : public UUserWidget
{
    GENERATED_BODY()
public:
    UFUNCTION(BlueprintCallable, Category="Rooms") void ConfirmClose() { OnConfirmed.Broadcast(); }
    UFUNCTION(BlueprintCallable, Category="Rooms") void CancelClose() { OnCancelled.Broadcast(); }
    UPROPERTY(BlueprintAssignable, Category="Rooms") FRushlineRoomUIAction OnConfirmed;
    UPROPERTY(BlueprintAssignable, Category="Rooms") FRushlineRoomUIAction OnCancelled;
    virtual FReply NativeOnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event) override;
    virtual FReply NativeOnKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override;
    virtual FReply NativeOnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override;
};

UCLASS(Abstract, Blueprintable)
class DEDICATEDSERVERS_API URushlineLobbyRoomActions : public UUserWidget
{
    GENERATED_BODY()
public:
    UFUNCTION(BlueprintCallable, Category="Rooms") void CopyRoomCode();
    UFUNCTION(BlueprintCallable, Category="Rooms") void RequestQuit();
    UFUNCTION(BlueprintCallable, Category="Rooms") void ConfirmQuit();
    UFUNCTION(BlueprintCallable, Category="Rooms") void CancelQuit();
    UFUNCTION(BlueprintCallable, Category="Rooms") void RefreshRoomState();
    UFUNCTION(BlueprintImplementableEvent, Category="Rooms") void RoomStateChanged();
    UPROPERTY(BlueprintReadOnly, Category="Rooms") bool bCanCopy = false;
    UPROPERTY(BlueprintReadOnly, Category="Rooms") bool bConfirming = false;
    UPROPERTY(BlueprintReadOnly, Category="Rooms") FText RoomCode;
    UPROPERTY(BlueprintReadOnly, Category="Rooms") FText Status;
    UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category="Rooms|Text") FText CopiedText = NSLOCTEXT("RoomUI", "Copied", "Room code copied.");
    virtual void NativeConstruct() override;
    virtual void NativeDestruct() override;
protected:
    UPROPERTY(BlueprintReadOnly, meta=(BindWidgetOptional)) TObjectPtr<UButton> Button_CopyCode;
    UPROPERTY(BlueprintReadOnly, meta=(BindWidgetOptional)) TObjectPtr<UButton> Button_Quit;
    UPROPERTY(BlueprintReadOnly, meta=(BindWidgetOptional)) TObjectPtr<UTextBlock> Text_RoomCode;
    UPROPERTY(BlueprintReadOnly, meta=(BindWidgetOptional)) TObjectPtr<UTextBlock> Text_CopyStatus;
    UPROPERTY(BlueprintReadOnly, meta=(BindWidgetOptional)) TObjectPtr<URushlineCloseRoomConfirm> CloseConfirmation;
private:
    void StopConfirmationInput();
    UFUNCTION() void PeerChanged();
    TWeakObjectPtr<UDSLocalPlayerSubsystem> BoundPlayer;
    TSharedPtr<IInputProcessor> ConfirmationInput;
};

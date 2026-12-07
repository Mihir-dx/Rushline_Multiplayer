#include "UI/Portal/Dashboard/DashboardOverlay.h"
#include "Components/Button.h"
#include "Blueprint/WidgetTree.h"
#include "Components/TextBlock.h"
#include "UI/Settings/RushlineSettingsScreen.h"
#include "UI/Portal/Dropdown/Dropdown.h"
#include "Components/Border.h"
#include "Components/WidgetSwitcher.h"
#include "UI/GameStats/GameStatsManager.h"
#include "UI/Portal/Dashboard/CareerPage.h"
#include "UI/Portal/Dashboard/GamePage.h"
#include "UI/Portal/Dashboard/LeaderboardPage.h"
#include "Engine/LocalPlayer.h"
#include "Player/DSLocalPlayerSubsystem.h"

void UDashboardOverlay::NativeConstruct()
{
	Super::NativeConstruct();
    if (auto* Local = ULocalPlayer::GetSubsystem<UDSLocalPlayerSubsystem>(GetOwningLocalPlayer()))
    {
        Local->OnPeerRoomChanged.AddUniqueDynamic(this, &ThisClass::RefreshEOSStatus);
        if (!Local->GetAuthResult().AccessToken.IsEmpty()) Local->GetResultManager(GameStatsManagerClass);
    }
    RefreshEOSStatus();
	
	if (!GameStatsManager) GameStatsManager = NewObject<UGameStatsManager>(this, GameStatsManagerClass);
	GameStatsManager->OnRetrieveMatchStatsResponseReceived.AddUniqueDynamic(CareerPage, &UCareerPage::OnRetrieveMatchStats);
	GameStatsManager->RetrieveMatchStatusMessage.AddUniqueDynamic(CareerPage, &UCareerPage::SetStatusMessage);
	GameStatsManager->OnRetrieveLeaderboard.AddUniqueDynamic(LeaderboardPage, &ULeaderboardPage::PopulateLeaderboard);
	GameStatsManager->RetrieveLeaderboardStatusMessage.AddUniqueDynamic(LeaderboardPage, &ULeaderboardPage::SetStatusMessage);
	
	GameButton->OnClicked.AddUniqueDynamic(this, &UDashboardOverlay::ShowGamePage);
	CareerButton->OnClicked.AddUniqueDynamic(this, &UDashboardOverlay::ShowCareerPage);
	LeaderboardButton->OnClicked.AddUniqueDynamic(this, &UDashboardOverlay::ShowLeaderboardPage);
    if (SettingsScreen && SettingsHost)
    {
        SettingsScreen->SetControlsReference(ControlsPage);
        SettingsScreen->OnBack = [this] { ShowGamePage(); };
    }
    if (ControlsButton && SettingsScreen && SettingsHost)
        ControlsButton->OnClicked.AddUniqueDynamic(this, &UDashboardOverlay::ShowControlsPage);
    else if (ControlsButton && ControlsPage)
        ControlsButton->OnClicked.AddUniqueDynamic(this, &UDashboardOverlay::ShowControlsPage);

    if (CreditsButton && CreditsPage)
    {
        CreditsButton->OnClicked.AddUniqueDynamic(this, &ThisClass::OpenCredits);
        if (auto* Back = Cast<UButton>(CreditsPage->GetWidgetFromName(TEXT("BackButton"))))
            Back->OnClicked.AddUniqueDynamic(this, &ThisClass::CloseCredits);
    }
	ShowGamePage();
}

void UDashboardOverlay::RefreshEOSStatus()
{
    const auto* Local = ULocalPlayer::GetSubsystem<UDSLocalPlayerSubsystem>(GetOwningLocalPlayer());
    const auto Status = Local ? Local->GetEOSStatus() : ERushlineEOSStatus::Offline;
    FText Label = NSLOCTEXT("RushlineEOS", "Offline", "OFFLINE");
    FLinearColor Color = OfflineColor;
    if (Status == ERushlineEOSStatus::Connecting)
    {
        Label = NSLOCTEXT("RushlineEOS", "Connecting", "CONNECTING");
        Color = ConnectingColor;
    }
    else if (Status == ERushlineEOSStatus::Online)
    {
        Label = NSLOCTEXT("RushlineEOS", "Online", "ONLINE");
        Color = OnlineColor;
    }
    if (auto* Text = Cast<UTextBlock>(GetWidgetFromName(TEXT("Text_Brand")))) Text->SetText(Label);
    if (auto* Dot = Cast<UBorder>(GetWidgetFromName(TEXT("Border_BrandAccent")))) Dot->SetBrushColor(Color);
}

void UDashboardOverlay::NativeDestruct()
{
    if (auto* Local = ULocalPlayer::GetSubsystem<UDSLocalPlayerSubsystem>(GetOwningLocalPlayer()))
        Local->OnPeerRoomChanged.RemoveDynamic(this, &ThisClass::RefreshEOSStatus);
    if (CreditsPage && CreditsPage->IsVisible()) CloseCredits();
    if (SettingsScreen) SettingsScreen->SetEditingActive(false);
	if (GameStatsManager)
	{
		GameStatsManager->CancelReadRequests();
		GameStatsManager->OnRetrieveMatchStatsResponseReceived.RemoveDynamic(CareerPage, &UCareerPage::OnRetrieveMatchStats);
		GameStatsManager->RetrieveMatchStatusMessage.RemoveDynamic(CareerPage, &UCareerPage::SetStatusMessage);
		GameStatsManager->OnRetrieveLeaderboard.RemoveDynamic(LeaderboardPage, &ULeaderboardPage::PopulateLeaderboard);
		GameStatsManager->RetrieveLeaderboardStatusMessage.RemoveDynamic(LeaderboardPage, &ULeaderboardPage::SetStatusMessage);
	}
	GameButton->OnClicked.RemoveDynamic(this, &UDashboardOverlay::ShowGamePage);
	CareerButton->OnClicked.RemoveDynamic(this, &UDashboardOverlay::ShowCareerPage);
	LeaderboardButton->OnClicked.RemoveDynamic(this, &UDashboardOverlay::ShowLeaderboardPage);
	if (ControlsButton) ControlsButton->OnClicked.RemoveDynamic(this, &UDashboardOverlay::ShowControlsPage);
	Super::NativeDestruct();
}

void UDashboardOverlay::ShowGamePage()
{
    if (TryLeaveSettings([this] { ShowGamePage(); })) return;
	DisableButton(GameButton);
	WidgetSwitcher->SetActiveWidget(GamePage);
}

void UDashboardOverlay::ShowCareerPage()
{
    if (TryLeaveSettings([this] { ShowCareerPage(); })) return;
	if (GamePage) GamePage->CloseRoomMenu();
	if (WidgetSwitcher->GetActiveWidget() == CareerPage) return;
	DisableButton(CareerButton);
	WidgetSwitcher->SetActiveWidget(CareerPage);
	GameStatsManager->RetrieveMatchStats();
}

void UDashboardOverlay::ShowLeaderboardPage()
{
    if (TryLeaveSettings([this] { ShowLeaderboardPage(); })) return;
	if (GamePage) GamePage->CloseRoomMenu();
	if (WidgetSwitcher->GetActiveWidget() == LeaderboardPage) return;
	DisableButton(LeaderboardButton);
	WidgetSwitcher->SetActiveWidget(LeaderboardPage);
	GameStatsManager->RetrieveLeaderboard();
}

void UDashboardOverlay::DisableButton(UButton* Button) const
{
    if (auto* Account = GetWidgetFromName(TEXT("WBP_Dropdown"))) Account->SetIsEnabled(Button != ControlsButton);
	GameButton->SetIsEnabled(true);
	CareerButton->SetIsEnabled(true);
	LeaderboardButton->SetIsEnabled(true);
	if (ControlsButton) ControlsButton->SetIsEnabled(true);
	// The new layout uses an explicit selection marker. Keep its selected label
	// enabled so Slate does not gray it out; the handlers prevent repeat requests.
	if (!GameSelectionMarker) Button->SetIsEnabled(false);
	else
	{
		for (UButton* Tab : {GameButton.Get(), CareerButton.Get(), LeaderboardButton.Get(), ControlsButton.Get()})
		{
			if (!Tab) continue;
			FButtonStyle Style = Tab->GetStyle();
			Style.SetNormalForeground(FLinearColor::FromSRGBColor(FColor::FromHex(Tab == Button ? TEXT("F0F2F1FF") : TEXT("B3BCBFFF"))));
			Tab->SetStyle(Style);
		}
	}
	const auto Mark = [Button](UBorder* Marker, UButton* Tab)
	{
		if (Marker) Marker->SetVisibility(Button == Tab ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	};
	Mark(GameSelectionMarker, GameButton);
	Mark(CareerSelectionMarker, CareerButton);
	Mark(LeaderboardSelectionMarker, LeaderboardButton);
	Mark(ControlsSelectionMarker, ControlsButton);
}

void UDashboardOverlay::ShowControlsPage()
{
	if (GamePage) GamePage->CloseRoomMenu();
	if (!ControlsButton) return;
    if (!SettingsScreen || !SettingsHost) { if (ControlsPage) WidgetSwitcher->SetActiveWidget(ControlsPage); return; }
    if (auto* Account = Cast<UDropdown>(GetWidgetFromName(TEXT("WBP_Dropdown")))) Account->CloseDropdown();
	DisableButton(ControlsButton);
	WidgetSwitcher->SetActiveWidget(SettingsHost);
    SettingsScreen->SetEditingActive(true);
    if (GetOwningPlayer()) SettingsScreen->SetUserFocus(GetOwningPlayer());
}


bool UDashboardOverlay::TryLeaveSettings(TFunction<void()> Callback)
{
    if (!SettingsHost || WidgetSwitcher->GetActiveWidget() != SettingsHost || bApprovedSettingsLeave) return false;
    SettingsScreen->RequestLeave([this, Callback = MoveTemp(Callback)]
    {
        TGuardValue<bool> Guard(bApprovedSettingsLeave, true);
        Callback();
        if (GetOwningPlayer()) ControlsButton->SetUserFocus(GetOwningPlayer());
    });
    return true;
}

void UDashboardOverlay::OpenCredits()
{
    if (!CreditsPage || CreditsPage->IsVisible()) return;
    if (GamePage) GamePage->CloseRoomMenu();
    if (auto* Account = Cast<UDropdown>(GetWidgetFromName(TEXT("WBP_Dropdown")))) Account->CloseDropdown();
    for (auto* Child : CreditsPage->GetParent()->GetAllChildren())
    {
        if (Child != CreditsPage && Child->GetIsEnabled())
        {
            CreditsDisabledSiblings.Add(Child);
            Child->SetIsEnabled(false);
        }
    }
    if (auto* Music = Cast<UTextBlock>(CreditsPage->GetWidgetFromName(TEXT("MusicValue"))))
        if (auto* Row = CreditsPage->GetWidgetFromName(TEXT("MusicRow")))
            Row->SetVisibility(Music->GetText().IsEmptyOrWhitespace() ? ESlateVisibility::Collapsed : ESlateVisibility::SelfHitTestInvisible);
    CreditsPage->SetVisibility(ESlateVisibility::Visible);
    if (GetOwningPlayer())
        if (auto* Back = CreditsPage->GetWidgetFromName(TEXT("BackButton"))) Back->SetUserFocus(GetOwningPlayer());
}

void UDashboardOverlay::CloseCredits()
{
    CreditsPage->SetVisibility(ESlateVisibility::Collapsed);
    for (auto Sibling : CreditsDisabledSiblings)
        if (Sibling.IsValid()) Sibling->SetIsEnabled(true);
    CreditsDisabledSiblings.Reset();
    if (CreditsButton && GetOwningPlayer()) CreditsButton->SetUserFocus(GetOwningPlayer());
}

FReply UDashboardOverlay::NativeOnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& Event)
{
    if (CreditsPage && CreditsPage->IsVisible() && Event.GetKey() == EKeys::Escape)
    {
        CloseCredits();
        return FReply::Handled();
    }
    return Super::NativeOnPreviewKeyDown(Geometry, Event);
}

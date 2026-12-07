#include "UI/Portal/Dashboard/LeaderboardPage.h"
#include "Components/ScrollBox.h"
#include "Components/TextBlock.h"
#include "UI/HTTP/HTTPRequestTypes.h"
#include "UI/Portal/Dashboard/LeaderboardCard.h"
#include "Components/ScrollBoxSlot.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "HAL/PlatformTime.h"
#include "Player/DSLocalPlayerSubsystem.h"

void ULeaderboardPage::NativeConstruct()
{
	Super::NativeConstruct();
	ScrollBox_Leaderboard->OnUserScrolled.AddUniqueDynamic(this, &ThisClass::UpdateScrollHint);
	if (TextBlock_LeaderboardEmpty) TextBlock_LeaderboardEmpty->SetVisibility(ESlateVisibility::Collapsed);
	UpdateScrollHint(0.f);
}

void ULeaderboardPage::NativeDestruct()
{
	ScrollBox_Leaderboard->OnUserScrolled.RemoveDynamic(this, &ThisClass::UpdateScrollHint);
	Super::NativeDestruct();
}

void ULeaderboardPage::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	UpdatePulse(FPlatformTime::Seconds());
}

void ULeaderboardPage::UpdatePulse(double CurrentTime) const
{
	const double Phase = FMath::Fmod(CurrentTime, FMath::Max(.1f, PulsePeriod)) / FMath::Max(.1f, PulsePeriod);
	const float Alpha = bEnablePulse ? FMath::Lerp(FMath::Clamp(PulseMinimumOpacity, 0.f, 1.f), 1.f,
		static_cast<float>((1. + FMath::Cos(2. * UE_PI * Phase)) * .5)) : 1.f;
	for (UWidget* Child : ScrollBox_Leaderboard->GetAllChildren())
		if (auto* Card = Cast<ULeaderboardCard>(Child)) Card->SetGlowOpacity(Alpha);
}

void ULeaderboardPage::PopulateLeaderboard(TArray<FDSLeaderboardItem>& Leaderboard)
{
	ScrollBox_Leaderboard->ClearChildren();
	ScrollBox_Leaderboard->ScrollToStart();
	CalculateLeaderboardPlaces(Leaderboard);
	ULocalPlayer* LocalPlayer = GetOwningLocalPlayer();
	if (!LocalPlayer && GetGameInstance()) LocalPlayer = GetGameInstance()->GetFirstGamePlayer();
	const auto* Local = LocalPlayer ? LocalPlayer->GetSubsystem<UDSLocalPlayerSubsystem>() : nullptr;
	const FString AccountId = Local ? Local->GetAccountId() : FString();
	const int32 Leaders = Leaderboard.FilterByPredicate([](const FDSLeaderboardItem& Item) { return Item.place == 1; }).Num();
	
	for (const FDSLeaderboardItem& Item : Leaderboard)
	{
		ULeaderboardCard* LeaderboardCard = CreateWidget<ULeaderboardCard>(this, LeaderboardCardClass);
		if (IsValid(LeaderboardCard))
		{
			LeaderboardCard->SetPlayerInfo(Item.username, Item.matchWins, Item.place);
			LeaderboardCard->SetPresentation(ScrollBox_Leaderboard->GetChildrenCount(), Item.place, Leaders > 1,
				!AccountId.IsEmpty() && !Item.databaseid.IsEmpty() && AccountId == Item.databaseid);
			auto* RowSlot = CastChecked<UScrollBoxSlot>(ScrollBox_Leaderboard->AddChild(LeaderboardCard));
			RowSlot->SetHorizontalAlignment(HAlign_Left);
		}
	}
	// End padding includes the final corner halo, so it remains visible at the end of scrolling.
	if (TextBlock_LeaderboardEmpty && ScrollBox_Leaderboard->GetChildrenCount() > 0)
		CastChecked<UScrollBoxSlot>(ScrollBox_Leaderboard->GetChildAt(ScrollBox_Leaderboard->GetChildrenCount()-1)->Slot)->SetPadding(FMargin(0,0,0,16));
	if (TextBlock_LeaderboardEmpty) TextBlock_LeaderboardEmpty->SetVisibility(Leaderboard.IsEmpty() ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	TextBlock_StatusMessage->SetText(FText::GetEmpty());
	UpdateScrollHint(0.f);
	UpdatePulse(FPlatformTime::Seconds());
}

void ULeaderboardPage::CalculateLeaderboardPlaces(TArray<FDSLeaderboardItem>& OutLeaderboard)
{
	// Sort Descending (O(N log N))
	OutLeaderboard.StableSort([](const FDSLeaderboardItem& A, const FDSLeaderboardItem& B)
	{
		return A.matchWins > B.matchWins;	//Player with the most Match wins A,Player B with the second most Match wins and so on.
	});
	
	// Dense ranking (1,2,2,3)
	int32 CurrentRank = 1;
	for (int32 i = 0; i < OutLeaderboard.Num(); ++i)
	{
		// If not first time and have fewer wins than person above them then drop the rank.
		if (i > 0 && OutLeaderboard[i].matchWins < OutLeaderboard[i -1].matchWins)
		{
			CurrentRank++;
		}
		// Every player gets assigned the CurrentRank, whether they tied or not.
		OutLeaderboard[i].place = CurrentRank;
	}
}

void ULeaderboardPage::SetStatusMessage(const FString& StatusMessage, bool bShouldResetWidgets)
{
	TextBlock_StatusMessage->SetText(FText::FromString(StatusMessage));
	if (TextBlock_LeaderboardEmpty && !StatusMessage.IsEmpty()) TextBlock_LeaderboardEmpty->SetVisibility(ESlateVisibility::Collapsed);
	if (bShouldResetWidgets && TextBlock_LeaderboardEmpty)
	{
		ScrollBox_Leaderboard->ClearChildren();
		ScrollBox_Leaderboard->ScrollToStart();
		UpdateScrollHint(0.f);
	}
}

void ULeaderboardPage::UpdateScrollHint(float Offset)
{
	if (TextBlock_ScrollHint) TextBlock_ScrollHint->SetVisibility(ScrollBox_Leaderboard->GetChildrenCount() > 4 &&
		(Offset <= 0.f || Offset < ScrollBox_Leaderboard->GetScrollOffsetOfEnd() - 1.f)
		? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
}

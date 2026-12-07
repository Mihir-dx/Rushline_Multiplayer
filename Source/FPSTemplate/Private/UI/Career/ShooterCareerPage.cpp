#include "UI/Career/ShooterCareerPage.h"
#include "Components/ScrollBox.h"
#include "Components/TextBlock.h"
#include "Data/SpecialElimData.h"
#include "UI/HTTP/HTTPRequestTypes.h"
#include "UI/Portal/Dashboard/CareerAchievement.h"

bool UShooterCareerPage::UsesGroupedLayout() const
{
	return TextBlock_Hits && TextBlock_Misses && TextBlock_Defeats && TextBlock_ScoredElims;
}

void UShooterCareerPage::NativeConstruct()
{
	Super::NativeConstruct();
	ScrollBox_Achievements->OnUserScrolled.AddUniqueDynamic(this, &ThisClass::UpdateScrollHint);
	// Designer samples never become a signed-in player's statistics.
	if (UsesGroupedLayout()) OnRetrieveMatchStats(FDSRetrieveMatchStatsResponse());
}

void UShooterCareerPage::NativeDestruct()
{
	ScrollBox_Achievements->OnUserScrolled.RemoveDynamic(this, &ThisClass::UpdateScrollHint);
	Super::NativeDestruct();
}

void UShooterCareerPage::UpdateScrollHint(float CurrentOffset)
{
	if (!TextBlock_ScrollHint) return;
	const bool bMore = ScrollBox_Achievements->GetChildrenCount() > 4 &&
		(CurrentOffset <= 0.f || CurrentOffset < ScrollBox_Achievements->GetScrollOffsetOfEnd() - 1.f);
	TextBlock_ScrollHint->SetVisibility(bMore ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
}

void UShooterCareerPage::OnRetrieveMatchStats(const FDSRetrieveMatchStatsResponse& Stats)
{
	Super::OnRetrieveMatchStats(Stats);
	ScrollBox_Achievements->ClearChildren();
	ScrollBox_Achievements->ScrollToStart();
	const bool bGrouped = UsesGroupedLayout();
	if (bGrouped)
	{
		TextBlock_Hits->SetText(FText::AsNumber(Stats.hits));
		TextBlock_Misses->SetText(FText::AsNumber(Stats.misses));
		TextBlock_Defeats->SetText(FText::AsNumber(Stats.defeats));
		TextBlock_ScoredElims->SetText(FText::AsNumber(Stats.scoredElims));
	}

	// Explicit order keeps the approved first four achievements stable across refreshes.
	const auto Add = [&](ESpecialElimType Type, int32 Value)
	{
		if (Value <= 0 || !SpecialElimDataClass || !CareerAchievementClass) return;
		const FSpecialElimInfo* Info = SpecialElimDataClass->SpecialElimInfo.Find(Type);
		if (!Info) return;
		auto* Row = CreateWidget<UCareerAchievement>(this, CareerAchievementClass);
		if (!Row) return;
		FString Label = Info->CareerPageAchievementName;
		if (bGrouped)
		{
			Label.TrimEndInline();
			Label.RemoveFromEnd(TEXT(":"));
			if (Type == ESpecialElimType::Streak) Label = TEXT("Highest Streak");
		}
		Row->SetAchievementText(Label, Value);
		Row->SetAchievementIcon(Info->ElimIcon);
		Row->SetRowIndex(ScrollBox_Achievements->GetChildrenCount());
		ScrollBox_Achievements->AddChild(Row);
	};
	if (!bGrouped)
	{
		Add(ESpecialElimType::Hits, Stats.hits);
		Add(ESpecialElimType::Misses, Stats.misses);
		Add(ESpecialElimType::Defeats, Stats.defeats);
		Add(ESpecialElimType::ScoredElims, Stats.scoredElims);
	}
	Add(ESpecialElimType::Streak, Stats.highestStreak);
	Add(ESpecialElimType::Dethrone, Stats.dethroneElims);
	Add(ESpecialElimType::FirstBlood, Stats.gotFirstBlood);
	Add(ESpecialElimType::Revenge, Stats.revengeElims);
	Add(ESpecialElimType::Showstopper, Stats.showstopperElims);
	Add(ESpecialElimType::Headshot, Stats.headShotElims);
	if (TextBlock_AchievementsEmpty)
		TextBlock_AchievementsEmpty->SetVisibility(ScrollBox_Achievements->GetChildrenCount() == 0
			? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	UpdateScrollHint(0.f);
}

void UShooterCareerPage::SetStatusMessage(const FString& StatusMessage, bool bShouldResetWidgets)
{
	Super::SetStatusMessage(StatusMessage, bShouldResetWidgets);
	if (bShouldResetWidgets && UsesGroupedLayout())
	{
		const FText Unavailable = FText::FromString(TEXT("\u2014"));
		TextBlock_Hits->SetText(Unavailable);
		TextBlock_Misses->SetText(Unavailable);
		TextBlock_Defeats->SetText(Unavailable);
		TextBlock_ScoredElims->SetText(Unavailable);
	}
	// Loading and errors must not claim that the player has no achievements.
	if (TextBlock_AchievementsEmpty)
		TextBlock_AchievementsEmpty->SetVisibility(StatusMessage.IsEmpty() && !bShouldResetWidgets &&
			ScrollBox_Achievements->GetChildrenCount() == 0 ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	UpdateScrollHint(ScrollBox_Achievements->GetScrollOffset());
}

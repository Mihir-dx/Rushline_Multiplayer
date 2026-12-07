#include "UI/Portal/Dashboard/CareerPage.h"
#include "Components/TextBlock.h"
#include "Components/ScrollBox.h"
#include "UI/HTTP/HTTPRequestTypes.h"

void UCareerPage::NativeConstruct()
{
	Super::NativeConstruct();
	
	TextBlock_Username->SetText(FText::GetEmpty());
	TextBlock_Wins->SetText(FText::AsNumber(0));
	TextBlock_Losses->SetText(FText::AsNumber(0));
}

void UCareerPage::OnRetrieveMatchStats(const FDSRetrieveMatchStatsResponse& RetrieveMatchStatsResponse)
{
	TextBlock_Username->SetText(FText::FromString(RetrieveMatchStatsResponse.username));
	TextBlock_Wins->SetText(FText::AsNumber(RetrieveMatchStatsResponse.matchWins));
	TextBlock_Losses->SetText(FText::AsNumber(RetrieveMatchStatsResponse.matchLosses));
}

void UCareerPage::SetStatusMessage(const FString& StatusMessage, bool bShouldResetWidgets)
{
	TextBlock_StatusMessage->SetText(FText::FromString(StatusMessage));
	if (bShouldResetWidgets)
	{
		TextBlock_Username->SetText(FText::GetEmpty());
		const FText Unavailable = FText::FromString(TEXT("\u2014"));
		TextBlock_Wins->SetText(Unavailable);
		TextBlock_Losses->SetText(Unavailable);
		ScrollBox_Achievements->ClearChildren();
		ScrollBox_Achievements->ScrollToStart();
	}
}

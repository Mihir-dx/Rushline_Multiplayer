#include "UI/Portal/Dashboard/LeaderboardCard.h"
#include "Components/TextBlock.h"
#include "Components/Border.h"
#include "Components/Image.h"
#include "Components/CanvasPanelSlot.h"
#include "Framework/Application/SlateApplication.h"
#include "Rendering/SlateRenderer.h"
#include "Fonts/FontMeasure.h"

void ULeaderboardCard::SetPlayerInfo(const FString& Username, int32 Wins, int32 Place) const
{
	TextBlock_Username->SetText(FText::FromString(Username));
	TextBlock_Wins->SetText(FText::AsNumber(Wins));
	TextBlock_Place->SetText(FText::AsNumber(Place));
	UpdateIdentityLayout();
}

void ULeaderboardCard::SetPresentation(int32 RowIndex, int32 Place, bool bJointLead, bool bLocalPlayer)
{
	bLeader = Place == 1;
	bIsLocalPlayer = bLocalPlayer;
	const auto DisplayState = [](bool bVisible) { return bVisible ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed; };
	if (Border_Row) Border_Row->SetBrushColor(RowIndex % 2 == 0 ? RowColor : AlternateRowColor);
	if (Image_LeaderOverlay) Image_LeaderOverlay->SetVisibility(DisplayState(bLeader));
	if (Image_LeaderGlow) Image_LeaderGlow->SetVisibility(DisplayState(bLeader));
	if (Border_LeaderBadge) Border_LeaderBadge->SetVisibility(DisplayState(bLeader));
	if (TextBlock_LeaderBadge) TextBlock_LeaderBadge->SetText(bJointLead ? NSLOCTEXT("Leaderboard", "JointLead", "JOINT LEAD") : NSLOCTEXT("Leaderboard", "Leader", "LEADER"));
	if (Border_YouBadge) Border_YouBadge->SetVisibility(DisplayState(bIsLocalPlayer));
	if (Border_Row) TextBlock_Place->SetColorAndOpacity(bLeader ? LeaderColor : FLinearColor::FromSRGBColor(FColor::FromHex(TEXT("F0F2F1FF"))));
	UpdateIdentityLayout();
}

void ULeaderboardCard::UpdateIdentityLayout() const
{
	// Optional bindings keep the original Blueprint's layout usable for rollback.
	if (!Border_YouBadge || !TextBlock_Username || !FSlateApplication::IsInitialized()) return;
	auto* NameSlot = Cast<UCanvasPanelSlot>(TextBlock_Username->Slot);
	auto* BadgeSlot = Cast<UCanvasPanelSlot>(Border_YouBadge->Slot);
	if (!NameSlot || !BadgeSlot) return;
	const float Measured = FSlateApplication::Get().GetRenderer()->GetFontMeasureService()->Measure(
		TextBlock_Username->GetText(), TextBlock_Username->GetFont()).X;
	const float Width = FMath::Clamp(Measured, 1.f, UsernameMaxWidth - (bIsLocalPlayer ? 68.f : 0.f));
	NameSlot->SetSize(FVector2D(Width, NameSlot->GetSize().Y));
	BadgeSlot->SetPosition(FVector2D(NameSlot->GetPosition().X + Width + 16.f, BadgeSlot->GetPosition().Y));
}

void ULeaderboardCard::SetGlowOpacity(float Opacity) const
{
	if (Image_LeaderGlow && bLeader) Image_LeaderGlow->SetRenderOpacity(Opacity);
}

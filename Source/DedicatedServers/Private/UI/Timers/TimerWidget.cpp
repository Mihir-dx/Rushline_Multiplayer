#include "UI/Timers/TimerWidget.h"
#include "Components/TextBlock.h"
#include "Kismet/KismetStringLibrary.h"
#include "Player/DSPlayerController.h"


void UTimerWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	
	OwningPlayerController = Cast<ADSPlayerController>(GetOwningPlayer());
	
	if (IsValid(OwningPlayerController))
	{
		OwningPlayerController->OnTimerUpdated.AddDynamic(this, &UTimerWidget::OnTimerUpdated);
		OwningPlayerController->OnTimerStopped.AddDynamic(this, &UTimerWidget::OnTimerStopped);
	}
	
	if (bHiddenWhenInactive) TextBlock_Time->SetRenderOpacity(0.f);
}

void UTimerWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	
	if (bActive) UpdateCountdown(InternalCountdown - InDeltaTime);
}

void UTimerWidget::OnTimerUpdated(float CountdownTimeLeft, ECountdownTimerType Type)
{
	if (Type != TimerType) return;
	if (!bActive) TimerStarted(CountdownTimeLeft);
	UpdateCountdown(CountdownTimeLeft);
	K2_OnTimerUpdated(CountdownTimeLeft,TimerType);
}

void UTimerWidget::OnTimerStopped(float CountdownTimeLeft, ECountdownTimerType Type)
{
	if (Type != TimerType) return;
	TimerStopped();
	K2_OnTimerStopped(CountdownTimeLeft,TimerType);
}

FString UTimerWidget::FormatTimeAsString(float TimeSeconds) const
{
	if (!FMath::IsFinite(TimeSeconds)) TimeSeconds = 0.f;
	TimeSeconds = bCanBeNegative ? TimeSeconds : FMath::Max(0.f, TimeSeconds);
	FString DisplayTimeString;
	if (bShowCentiSeconds)
	{
		DisplayTimeString = UKismetStringLibrary::TimeSecondsToString(TimeSeconds);
	}
	else
	{
		const TCHAR* NegativeModifier = TimeSeconds < 0.f? TEXT("-") : TEXT("");
		TimeSeconds = FMath::Abs(TimeSeconds);
		// Round the total before splitting, so 59.9 becomes 01:00 instead of 00:60.
		// Preserve the existing truncation for deliberately signed timers.
		const int32 WholeSeconds = bCanBeNegative ? FMath::FloorToInt(TimeSeconds) : FMath::CeilToInt(TimeSeconds);
		const int32 NumMinutes = WholeSeconds / 60;
		const int32 NumSeconds = WholeSeconds % 60;
		
		// Create string, including leading zeroes
		DisplayTimeString = FString::Printf(TEXT("%s%02d:%02d"), NegativeModifier, NumMinutes, NumSeconds);
	}
	return DisplayTimeString;
}

void UTimerWidget::TimerStarted(float InitialTime)
{
	bActive = true;
	TextBlock_Time->SetRenderOpacity(1.f);
	K2_OnTimerStarted(InitialTime,TimerType);
}

void UTimerWidget::TimerStopped()
{
	bActive = false;
	UpdateCountdown(0.f);
	if (bHiddenWhenInactive) TextBlock_Time->SetRenderOpacity(0.f);
}

void UTimerWidget::UpdateCountdown(float TimeSeconds)
{
	InternalCountdown = TimeSeconds;
	const FText TimeText = FText::FromString(FormatTimeAsString(InternalCountdown));
	TextBlock_Time->SetText(TimeText);
}

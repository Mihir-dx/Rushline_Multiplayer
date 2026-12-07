#include "UI/Portal/Dropdown/Dropdown.h"
#include "Components/Button.h"
#include "Components/Image.h"
#include "Components/TextBlock.h"
#include "Components/WidgetSwitcher.h"

void UDropdown::NativeConstruct()
{
	Super::NativeConstruct();
	Button_Expander->OnClicked.AddUniqueDynamic(this, &UDropdown::ToggleDropdown);
	Button_Expander->OnHovered.AddUniqueDynamic(this, &UDropdown::Hover);
	Button_Expander->OnUnhovered.AddUniqueDynamic(this, &UDropdown::UnHover);
}

void UDropdown::NativeDestruct()
{
	Button_Expander->OnClicked.RemoveDynamic(this, &UDropdown::ToggleDropdown);
	Button_Expander->OnHovered.RemoveDynamic(this, &UDropdown::Hover);
	Button_Expander->OnUnhovered.RemoveDynamic(this, &UDropdown::UnHover);
	Super::NativeDestruct();
}

void UDropdown::SetStyleTransparent()
{
	FButtonStyle Style;
	FSlateBrush Brush;
	Brush.TintColor = FSlateColor(FLinearColor(0.f,0.f,0.f));  //Button is Transparent
	Style.Disabled = Brush;
	Style.Hovered = Brush;
	Style.Pressed = Brush;
	Style.Normal = Brush;
	Button_Expander->SetStyle(Style);
}

void UDropdown::NativePreConstruct()
{
	Super::NativePreConstruct();
	
	if (!bUseDesignerButtonStyle) SetStyleTransparent();
	Collapse();
	UnHover();
}

void UDropdown::ToggleDropdown()
{
	if (bIsExpanded)
	{
		Collapse();
	}
	else
	{
		Expand();
	}
}

void UDropdown::Expand()
{
	WidgetSwitcher->SetActiveWidget(ExpandedWidget);
	bIsExpanded = true;
	Image_Triangle->SetBrush(Triangle_Up);
}

void UDropdown::Collapse()
{
	WidgetSwitcher->SetActiveWidget(CollapsedWidget);
	bIsExpanded = false;
	Image_Triangle->SetBrush(Triangle_Down);
}

void UDropdown::Hover()
{
	TextBlock_ButtonText->SetColorAndOpacity(HoveredTextColor);
}

void UDropdown::UnHover()
{
	TextBlock_ButtonText->SetColorAndOpacity(UnHoveredTextColor);
}

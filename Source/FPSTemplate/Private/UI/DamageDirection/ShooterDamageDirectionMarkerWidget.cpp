#include "UI/DamageDirection/ShooterDamageDirectionMarkerWidget.h"
#include "Components/Image.h"

void UShooterDamageDirectionMarkerWidget::Present(float Angle, float Opacity, const FLinearColor& Tint)
{
    if (!Image_Marker) return;
    SetRenderTransformAngle(Angle);
    Image_Marker->SetColorAndOpacity(Tint);
    SetRenderOpacity(FMath::Clamp(Opacity, 0.f, 1.f));
    SetVisibility(Opacity > 0.f ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
}

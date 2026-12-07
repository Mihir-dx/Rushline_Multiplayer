#include "UI/DamageDirection/ShooterDamageDirectionWidget.h"

#include "Combat/ShooterDamageDirectionComponent.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Data/ShooterDamageDirectionStyle.h"
#include "GameFramework/PlayerController.h"
#include "UI/DamageDirection/ShooterDamageDirectionMarkerWidget.h"

void UShooterDamageDirectionWidget::SetMarkerScale(float Scale)
{
    if (!FMath::IsFinite(Scale) || Scale <= 0.f) return;
    MarkerScale = Scale;
    if (Overlay_Markers) Overlay_Markers->SetRenderScale(FVector2D(Scale));
}

bool UShooterDamageDirectionWidget::BuildPool(int32 Count)
{
    if (!Overlay_Markers || !Style || !Style->MarkerWidgetClass) return false;
    if (PooledClass == Style->MarkerWidgetClass && MarkerWidgets.Num() == Count) return true;
    Overlay_Markers->ClearChildren();
    MarkerWidgets.Reset(Count);
    PooledClass = Style->MarkerWidgetClass;
    for (int32 Index = 0; Index < Count; ++Index)
    {
        auto* Marker = CreateWidget<UShooterDamageDirectionMarkerWidget>(this, PooledClass);
        if (!Marker) return false;
        UOverlaySlot* MarkerSlot = Overlay_Markers->AddChildToOverlay(Marker);
        MarkerSlot->SetHorizontalAlignment(HAlign_Fill);
        MarkerSlot->SetVerticalAlignment(VAlign_Fill);
        Marker->SetIsFocusable(false);
        Marker->SetVisibility(ESlateVisibility::Collapsed);
        MarkerWidgets.Add(Marker);
    }
    return true;
}

void UShooterDamageDirectionWidget::NativePreConstruct()
{
    Super::NativePreConstruct();
    SetMarkerScale(MarkerScale);
    if (IsDesignTime() && BuildPool(1))
    {
        Overlay_Markers->SetVisibility(bPreviewMarker ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
        MarkerWidgets[0]->Present(PreviewAngleDegrees, bPreviewMarker ? 1.f : 0.f, Style->MarkerTint);
    }
}

void UShooterDamageDirectionWidget::NativeConstruct()
{
    Super::NativeConstruct();
    if (IsDesignTime()) return;
    ClearBindings();
    SetIsFocusable(false);
    SetVisibility(ESlateVisibility::HitTestInvisible);
    bConfigurationValid = Style && BuildPool(Style->Presentation.Sanitized().MaximumMarkers);
    if (Overlay_Markers) Overlay_Markers->SetVisibility(ESlateVisibility::Collapsed);
    if (!bConfigurationValid)
    {
        if (!bWarnedConfiguration)
        {
            UE_LOG(LogTemp, Warning, TEXT("Damage direction needs an assigned style, marker widget class and Designer marker host: %s"), *GetName());
            bWarnedConfiguration = true;
        }
        return;
    }
    BoundController = GetOwningPlayer();
    if (BoundController.IsValid() && BoundController->IsLocalController())
    {
        BoundController->OnPossessedPawnChanged.AddUniqueDynamic(this, &ThisClass::OnPossessedPawnChanged);
        OnPossessedPawnChanged(nullptr, BoundController->GetPawn());
    }
}

void UShooterDamageDirectionWidget::UnbindComponent()
{
    if (BoundComponent.IsValid())
    {
        BoundComponent->OnPresentationUpdated.Remove(PresentationHandle);
        BoundComponent->DisableLocalPresentation(this);
    }
    PresentationHandle.Reset();
    BoundComponent.Reset();
    if (Overlay_Markers) Overlay_Markers->SetVisibility(ESlateVisibility::Collapsed);
}

void UShooterDamageDirectionWidget::ClearBindings()
{
    UnbindComponent();
    if (BoundController.IsValid()) BoundController->OnPossessedPawnChanged.RemoveDynamic(this, &ThisClass::OnPossessedPawnChanged);
    BoundController.Reset();
}

void UShooterDamageDirectionWidget::NativeDestruct()
{
    ClearBindings();
    Super::NativeDestruct();
}

void UShooterDamageDirectionWidget::SetPresentationEnabled(bool bEnabled)
{
    if (bPresentationEnabled == bEnabled) return;
    bPresentationEnabled = bEnabled;
    OnPossessedPawnChanged(nullptr, BoundController.IsValid() ? BoundController->GetPawn() : nullptr);
}

void UShooterDamageDirectionWidget::OnPossessedPawnChanged(APawn* OldPawn, APawn* NewPawn)
{
    UnbindComponent();
    if (!bPresentationEnabled || !BoundController.IsValid() || !NewPawn) return;
    bConfigurationValid = Style && BuildPool(Style->Presentation.Sanitized().MaximumMarkers);
    if (!bConfigurationValid) return;
    BoundComponent = UShooterDamageDirectionComponent::Find(NewPawn);
    if (!BoundComponent.IsValid()) return;
    BoundComponent->EnableLocalPresentation(BoundController.Get(), Style->Presentation, this);
    PresentationHandle = BoundComponent->OnPresentationUpdated.AddUObject(this, &ThisClass::UpdatePresentation);
    UpdatePresentation();
}

void UShooterDamageDirectionWidget::UpdatePresentation()
{
    if (!BoundComponent.IsValid() || !Overlay_Markers || !Style) return;
    if (BoundComponent->GetPresentationOwner() != this)
    {
        Overlay_Markers->SetVisibility(ESlateVisibility::Collapsed);
        return;
    }
    const auto& Markers = BoundComponent->GetMarkers();
    bool bAnyVisible = false;
    for (int32 Index = 0; Index < MarkerWidgets.Num(); ++Index)
    {
        const bool bActive = Markers.IsValidIndex(Index) && Markers[Index].bActive;
        MarkerWidgets[Index]->Present(bActive ? Markers[Index].AngleDegrees : 0.f, bActive ? Markers[Index].Opacity : 0.f, Style->MarkerTint);
        bAnyVisible |= bActive;
    }
    Overlay_Markers->SetVisibility(bAnyVisible ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
}

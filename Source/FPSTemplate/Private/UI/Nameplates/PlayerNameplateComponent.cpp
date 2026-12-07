#include "UI/Nameplates/PlayerNameplateComponent.h"

#include "Character/ShooterCharacter.h"
#include "Character/ShooterHealthComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "Game/MatchGameState.h"
#include "GameFramework/PlayerController.h"
#include "Player/MatchPlayerState.h"
#include "SceneView.h"
#include "UI/Nameplates/PlayerNameplateWidget.h"
#include "Weapon/Weapon.h"

UPlayerNameplateComponent::UPlayerNameplateComponent()
{
    PrimaryComponentTick.bCanEverTick = true;
    PrimaryComponentTick.bStartWithTickEnabled = true;
    PrimaryComponentTick.bAllowTickOnDedicatedServer = false;
    PrimaryComponentTick.TickGroup = TG_PostUpdateWork;
    SetIsReplicatedByDefault(false);
    SetCollisionEnabled(ECollisionEnabled::NoCollision);
    SetGenerateOverlapEvents(false);
    SetCanEverAffectNavigation(false);
    SetCastShadow(false);
    SetWidgetSpace(EWidgetSpace::Screen);
    SetDrawAtDesiredSize(true);
    SetDrawSize(FVector2D(220.f, 26.f));
    SetPivot(FVector2D(.5f, 1.f));
    SetTickMode(ETickMode::Enabled);
    SetInitialSharedLayerName(TEXT("PlayerNameplates"));
    SetInitialLayerZOrder(-20);
    SetWidgetClass(UPlayerNameplateWidget::StaticClass());
    SetVisibility(false);
}

void UPlayerNameplateComponent::BeginPlay()
{
    Super::BeginPlay();
    Character = Cast<AShooterCharacter>(GetOwner());
    if (GetNetMode() == NM_DedicatedServer)
    {
        SetComponentTickEnabled(false);
        return;
    }
    if (Character.IsValid() && Character->GetMesh()) AddTickPrerequisiteComponent(Character->GetMesh());
    RefreshPlayerState();
}

void UPlayerNameplateComponent::InitWidget()
{
    // IsRunningDedicatedServer alone does not detect a separate server world in single-process PIE.
    if (GetWorld() && GetWorld()->GetNetMode() == NM_DedicatedServer) return;
    Super::InitWidget();
}

void UPlayerNameplateComponent::RefreshPlayerState()
{
    AMatchPlayerState* CurrentState = Character.IsValid() ? Character->GetPlayerState<AMatchPlayerState>() : nullptr;
    if (CurrentState != BoundPlayerState.Get())
    {
        UnbindPlayerState();
        BoundPlayerState = CurrentState;
        if (CurrentState)
        {
            PlayerChangedHandle = CurrentState->OnScorecardPlayerChanged.AddUObject(this, &ThisClass::HandlePlayerChanged);
            HandlePlayerChanged(CurrentState, false);
        }
        else
        {
            CachedPlayerName.Reset();
        }
    }

    if (UPlayerNameplateWidget* NameWidget = Cast<UPlayerNameplateWidget>(GetUserWidgetObject()))
    {
        if (LastNameWidget.Get() != NameWidget)
        {
            LastNameWidget = NameWidget;
            NameWidget->SetPlayerName(CachedPlayerName);
        }
    }
}

void UPlayerNameplateComponent::HandlePlayerChanged(AMatchPlayerState* Player, bool bOrderMayChange)
{
    if (Player != BoundPlayerState.Get() || !IsValid(Player)) return;
    CachedPlayerName = Player->GetPlayerName().TrimStartAndEnd();
    if (UPlayerNameplateWidget* NameWidget = Cast<UPlayerNameplateWidget>(GetUserWidgetObject()))
    {
        NameWidget->SetPlayerName(CachedPlayerName);
    }
}

void UPlayerNameplateComponent::UnbindPlayerState()
{
    if (BoundPlayerState.IsValid()) BoundPlayerState->OnScorecardPlayerChanged.Remove(PlayerChangedHandle);
    PlayerChangedHandle.Reset();
    BoundPlayerState.Reset();
}

FVector UPlayerNameplateComponent::GetHeadLocation() const
{
    if (!Character.IsValid()) return GetComponentLocation();
    const USkeletalMeshComponent* Mesh = Character->GetMesh();
    if (Mesh && Mesh->DoesSocketExist(HeadSocketName)) return Mesh->GetSocketLocation(HeadSocketName);
    // Handles a replacement mesh without Manny's bone, and respects the crouched capsule height.
    const float HalfHeight = Character->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
    return Character->GetActorLocation() + FVector(0.f, 0.f, FMath::Max(0.f, HalfHeight - 15.f));
}

bool UPlayerNameplateComponent::IsEligibleForViewer(const APlayerController* Viewer) const
{
    const AShooterCharacter* Target = Character.Get();
    const AMatchPlayerState* State = BoundPlayerState.Get();
    if (!bEnableNameplates || !IsValid(Viewer) || !Viewer->IsLocalController() || !IsValid(Target)
        || GetNetMode() == NM_DedicatedServer || !IsValid(State) || State != Target->GetPlayerState()
        || CachedPlayerName.IsEmpty() || State->IsInactive() || State->IsOnlyASpectator()
        || Target->IsLocallyControlled() || Viewer->GetPawn() == Target || Viewer->GetViewTarget() == Target
        || Target->IsHidden() || !Target->GetMesh()->IsVisible()) return false;

    const UShooterHealthComponent* Health = UShooterHealthComponent::FindHealthComponent(Target);
    if (!Health || Health->IsDeadOrDying()) return false;
    const AMatchGameState* MatchState = GetWorld()->GetGameState<AMatchGameState>();
    return !MatchState || !MatchState->GetPostMatchResults().bFinalized;
}

float UPlayerNameplateComponent::GetDistanceOpacity(const FVector& CameraLocation) const
{
    if (!Character.IsValid() || !FMath::IsFinite(MaximumDisplayDistance) || MaximumDisplayDistance <= 0.f) return 0.f;
    const double Distance = FVector::Distance(CameraLocation, Character->GetActorLocation());
    if (Distance >= MaximumDisplayDistance) return 0.f;
    const float FadeFraction = FMath::Clamp(DistanceFadeStartFraction, 0.f, 1.f);
    const float FadeStart = MaximumDisplayDistance * FadeFraction;
    if (Distance <= FadeStart || FadeFraction >= 1.f) return 1.f;
    return static_cast<float>((MaximumDisplayDistance - Distance) / (MaximumDisplayDistance - FadeStart));
}

bool UPlayerNameplateComponent::HasLineOfSight(const APlayerController* Viewer, const FVector& CameraLocation, const FVector& HeadLocation) const
{
    if (!Character.IsValid() || !IsValid(Viewer) || !GetWorld()) return false;
    FCollisionQueryParams Params(SCENE_QUERY_STAT(PlayerNameplateVisibility), true, Character.Get());
    Params.AddIgnoredActor(Viewer->GetPawn());
    Params.AddIgnoredActor(Viewer->GetViewTarget());
    Params.AddIgnoredActor(Character->GetCurrentWeapon_Implementation());
    if (AShooterCharacter* LocalCharacter = Cast<AShooterCharacter>(Viewer->GetPawn()))
    {
        Params.AddIgnoredActor(LocalCharacter->GetCurrentWeapon_Implementation());
    }
    // Test actual body points, never the floating label: a label above a wall must not reveal a hidden player.
    if (!GetWorld()->LineTraceTestByChannel(CameraLocation, HeadLocation, VisibilityTraceChannel, Params)) return true;
    const FVector UpperBody = FMath::Lerp(Character->GetActorLocation(), HeadLocation, .5f);
    return !GetWorld()->LineTraceTestByChannel(CameraLocation, UpperBody, VisibilityTraceChannel, Params);
}

bool UPlayerNameplateComponent::IsAnchorOnScreen(const FVector& WorldLocation, const FMatrix& ViewProjectionMatrix, const FIntRect& ViewRect)
{
    FVector2D Screen;
    return FSceneView::ProjectWorldToScreen(WorldLocation, ViewRect, ViewProjectionMatrix, Screen)
        && Screen.X >= ViewRect.Min.X && Screen.Y >= ViewRect.Min.Y
        && Screen.X < ViewRect.Max.X && Screen.Y < ViewRect.Max.Y;
}

void UPlayerNameplateComponent::HideNameplate()
{
    if (IsVisible()) SetVisibility(false);
}

void UPlayerNameplateComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
    if (!GetWorld() || GetWorld()->GetNetMode() == NM_DedicatedServer)
    {
        HideNameplate();
        SetComponentTickEnabled(false);
        return;
    }
    if (!Character.IsValid()) Character = Cast<AShooterCharacter>(GetOwner());
    RefreshPlayerState();

    // On a listen host, a remote pawn's controller has no local player. Use this world's viewer
    // explicitly for both the visibility checks and the screen-space widget layer.
    UGameInstance* GameInstance = GetWorld()->GetGameInstance();
    ULocalPlayer* LocalPlayer = GameInstance ? GameInstance->GetFirstGamePlayer() : nullptr;
    SetOwnerPlayer(LocalPlayer);
    APlayerController* Viewer = LocalPlayer ? LocalPlayer->GetPlayerController(GetWorld()) : nullptr;
    if (!LocalPlayer || !IsEligibleForViewer(Viewer) || !LocalPlayer->ViewportClient || !LocalPlayer->ViewportClient->Viewport)
    {
        HideNameplate();
        Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
        return;
    }

    FSceneViewProjectionData Projection;
    if (!LocalPlayer->GetProjectionData(LocalPlayer->ViewportClient->Viewport, Projection))
    {
        HideNameplate();
        Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
        return;
    }

    const FVector HeadLocation = GetHeadLocation();
    const FVector LabelLocation = HeadLocation + FVector(0.f, 0.f, HeadOffset);
    const float Opacity = GetDistanceOpacity(Projection.ViewOrigin);
    const bool bShouldDisplay = Opacity > 0.f
        && IsAnchorOnScreen(LabelLocation, Projection.ComputeViewProjectionMatrix(), Projection.GetConstrainedViewRect())
        && HasLineOfSight(Viewer, Projection.ViewOrigin, HeadLocation);
    if (bShouldDisplay)
    {
        SetWorldLocation(LabelLocation);
        InitWidget();
        RefreshPlayerState();
        if (UPlayerNameplateWidget* NameWidget = Cast<UPlayerNameplateWidget>(GetUserWidgetObject()))
        {
            if (NameWidget->GetOwningLocalPlayer() != LocalPlayer) NameWidget->SetOwningLocalPlayer(LocalPlayer);
            NameWidget->SetRenderOpacity(Opacity);
            if (!IsVisible()) SetVisibility(true);
        }
        else HideNameplate();
    }
    else HideNameplate();

    // Screen-space positioning is updated by the viewport. Enabled tick mode allows hidden labels to reappear.
    Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
}

void UPlayerNameplateComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    HideNameplate();
    UnbindPlayerState();
    CachedPlayerName.Reset();
    LastNameWidget.Reset();
    Super::EndPlay(EndPlayReason);
}

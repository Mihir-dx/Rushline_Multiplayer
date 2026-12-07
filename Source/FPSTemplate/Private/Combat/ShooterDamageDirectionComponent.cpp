#include "Combat/ShooterDamageDirectionComponent.h"

#include "Camera/PlayerCameraManager.h"
#include "Character/ShooterHealthComponent.h"
#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"

UShooterDamageDirectionComponent::UShooterDamageDirectionComponent()
{
    SetIsReplicatedByDefault(true);
    PrimaryComponentTick.bCanEverTick = true;
    PrimaryComponentTick.bStartWithTickEnabled = false;
    PrimaryComponentTick.TickGroup = TG_PostUpdateWork;
}

UShooterDamageDirectionComponent* UShooterDamageDirectionComponent::Find(const AActor* Actor)
{
    return Actor ? Actor->FindComponentByClass<UShooterDamageDirectionComponent>() : nullptr;
}

void UShooterDamageDirectionComponent::BeginPlay()
{
    Super::BeginPlay();
    Health = UShooterHealthComponent::FindHealthComponent(GetOwner());
    if (Health.IsValid()) Health->OnDeathStarted.AddUniqueDynamic(this, &ThisClass::OnDeathStarted);
    SetComponentTickEnabled(false);
}

void UShooterDamageDirectionComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    DisableLocalPresentation();
    if (Health.IsValid()) Health->OnDeathStarted.RemoveDynamic(this, &ThisClass::OnDeathStarted);
    Health.Reset();
    OnPresentationUpdated.Clear();
    Super::EndPlay(EndPlayReason);
}

double UShooterDamageDirectionComponent::GetHitClock() const
{
    const UWorld* World = GetWorld();
    if (!World) return 0.;
    const AGameStateBase* State = World->GetGameState();
    return State ? State->GetServerWorldTimeSeconds() : World->GetTimeSeconds();
}

void UShooterDamageDirectionComponent::NotifyAcceptedDamage(float AppliedDamage, const FVector& Source)
{
    const APawn* Pawn = Cast<APawn>(GetOwner());
    const auto* OwnerHealth = UShooterHealthComponent::FindHealthComponent(Pawn);
    if (!Pawn || !Pawn->HasAuthority() || !Pawn->GetController() || !OwnerHealth || OwnerHealth->IsDeadOrDying()
        || !FMath::IsFinite(AppliedDamage) || AppliedDamage <= 0.f || Source.ContainsNaN()) return;
    const uint32 Sequence = ++NextServerSequence;
    if (Pawn->IsLocallyControlled() && GetNetMode() != NM_DedicatedServer)
        ReceiveGunHit(Source, GetHitClock(), Sequence);
    else Client_ReceiveGunHit(Source, GetHitClock(), Sequence);
}

void UShooterDamageDirectionComponent::Client_ReceiveGunHit_Implementation(const FVector_NetQuantize& Source, double ServerHitTime, uint32 Sequence)
{
    ReceiveGunHit(Source, ServerHitTime, Sequence);
}

void UShooterDamageDirectionComponent::ReceiveGunHit(const FVector& Source, double ServerHitTime, uint32 Sequence)
{
    const APawn* Pawn = Cast<APawn>(GetOwner());
    if (!Pawn || !Pawn->IsLocallyControlled() || GetNetMode() == NM_DedicatedServer
        || (Health.IsValid() && Health->IsDeadOrDying()) || Source.ContainsNaN() || !FMath::IsFinite(ServerHitTime)
        || (bHasSequence && int32(Sequence - LastClientSequence) <= 0)) return;
    bHasSequence = true;
    LastClientSequence = Sequence;
    ++ReceivedCueCount;
    FVector Location;
    float Yaw;
    if (!bPresentationEnabled || !GetLocalView(Location, Yaw)) return;
    if (!Pool.AddHit(Source, ServerHitTime, GetHitClock(), Location, Yaw)) return;
    SetComponentTickEnabled(true);
    OnPresentationUpdated.Broadcast();
}

bool UShooterDamageDirectionComponent::GetLocalView(FVector& Location, float& Yaw) const
{
    const APlayerController* PC = PresentationController.Get();
    const APawn* Pawn = Cast<APawn>(GetOwner());
    if (!bPresentationEnabled || !PresentationOwner.IsValid() || !PC || !PC->IsLocalController() || !Pawn || PC->GetPawn() != Pawn
        || !Pawn->IsLocallyControlled() || GetNetMode() == NM_DedicatedServer || (Health.IsValid() && Health->IsDeadOrDying())) return false;
    FRotator Rotation;
    PC->GetPlayerViewPoint(Location, Rotation);
    Yaw = Rotation.Yaw;
    return !Location.ContainsNaN() && FMath::IsFinite(Yaw);
}

void UShooterDamageDirectionComponent::EnableLocalPresentation(APlayerController* Controller, const FDamageDirectionSettings& Settings, UObject* InPresentationOwner)
{
    DisableLocalPresentation();
    if (!IsValid(InPresentationOwner) || !Controller || !Controller->IsLocalController() || Controller->GetPawn() != GetOwner() || GetNetMode() == NM_DedicatedServer) return;
    PresentationController = Controller;
    PresentationOwner = InPresentationOwner;
    Pool.Configure(Settings);
    bPresentationEnabled = true;
}

void UShooterDamageDirectionComponent::ClearPresentation()
{
    Pool.Clear();
    SetComponentTickEnabled(false);
    OnPresentationUpdated.Broadcast();
}

void UShooterDamageDirectionComponent::DisableLocalPresentation(const UObject* RequestingOwner)
{
    if (RequestingOwner && PresentationOwner.Get() != RequestingOwner) return;
    bPresentationEnabled = false;
    PresentationController.Reset();
    PresentationOwner.Reset();
    ClearPresentation();
}

void UShooterDamageDirectionComponent::OnDeathStarted(AActor* DyingActor, AActor* Instigator)
{
    ClearPresentation();
}

void UShooterDamageDirectionComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
    Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
    FVector Location;
    float Yaw;
    if (!GetLocalView(Location, Yaw)) { ClearPresentation(); return; }
    ++PresentationUpdateCount;
    const bool bActive = Pool.Update(GetHitClock(), Location, Yaw);
    OnPresentationUpdated.Broadcast();
    if (!bActive) SetComponentTickEnabled(false);
}

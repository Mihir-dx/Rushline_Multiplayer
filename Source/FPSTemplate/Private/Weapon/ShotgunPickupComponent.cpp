#include "Weapon/ShotgunPickupComponent.h"
#include "Weapon/Weapon.h"
#include "Combat/CombatComponent.h"
#include "Character/ShooterCharacter.h"
#include "Components/SphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Game/ShooterGameModeBase.h"
#include "Net/UnrealNetwork.h"

UShotgunPickupComponent::UShotgunPickupComponent()
{
	SetIsReplicatedByDefault(true);
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickInterval = .1f;
}

void UShotgunPickupComponent::BeginPlay()
{
	Super::BeginPlay();
	AActor* Pad = GetOwner();
	Sphere = Pad->FindComponentByClass<USphereComponent>();
	TInlineComponentArray<UStaticMeshComponent*> Meshes(Pad);
	for (UStaticMeshComponent* Mesh : Meshes)
		if (Mesh->GetFName() == TEXT("GunMesh")) Display = Mesh;
	// The parent Blueprint uses this trigger to award ammo and start its own respawn timer.
	// Keep its overlap tracking and spinning mesh, and replace the grant on this pad only.
	if (Sphere) Sphere->OnComponentBeginOverlap.RemoveAll(Pad);
	SetComponentTickEnabled(Pad->HasAuthority() && Sphere && Display && WeaponClass);
	RefreshDisplay();
}

void UShotgunPickupComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(UShotgunPickupComponent, bAvailable);
}

void UShotgunPickupComponent::RefreshDisplay()
{
	if (Display)
	{
		// The inherited ammo Blueprint also writes visibility. HiddenInGame
		// keeps it from revealing the weapon during the server cooldown.
		Display->SetHiddenInGame(!bAvailable, true);
		Display->SetVisibility(bAvailable, true);
	}
}

void UShotgunPickupComponent::SetAvailable(bool bNewAvailable)
{
	if (bNewAvailable == bAvailable) return;
	bAvailable = bNewAvailable;
	RefreshDisplay();
	GetOwner()->ForceNetUpdate();
}

void UShotgunPickupComponent::TickComponent(float Delta, ELevelTick Type, FActorComponentTickFunction* Tick)
{
	Super::TickComponent(Delta, Type, Tick);
	AShooterGameModeBase* Mode = GetWorld()->GetAuthGameMode<AShooterGameModeBase>();
	SetAvailable(Mode && Mode->IsShotgunAvailable());
	if (!bAvailable) return;
	TArray<AActor*> Players;
	Sphere->GetOverlappingActors(Players, AShooterCharacter::StaticClass());
	for (AActor* Player : Players)
	{
		UCombatComponent* Combat = UCombatComponent::FindCombatComponent(Player);
		if (!Mode->TryCollectShotgun(Combat, WeaponClass, Cooldown)) continue;
		SetAvailable(false);
		break;
	}
}

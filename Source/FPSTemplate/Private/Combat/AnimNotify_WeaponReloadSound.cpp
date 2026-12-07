#include "Combat/AnimNotify_WeaponReloadSound.h"
#include "Combat/CombatComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"

UAnimNotify_WeaponReloadSound::UAnimNotify_WeaponReloadSound()
{
	bIsNativeBranchingPoint = true;
}

void UAnimNotify_WeaponReloadSound::BranchingPointNotify(FBranchingPointNotifyPayload& Payload)
{
	USkeletalMeshComponent* Mesh = Payload.SkelMeshComponent;
	if (!Mesh || !Mesh->GetWorld()) return;
	if (Mesh->GetWorld()->IsGameWorld())
	{
		UCombatComponent* Combat = UCombatComponent::FindCombatComponent(Mesh->GetOwner());
		if (Combat) Combat->PlayReloadSound(this, Payload);
		return;
	}
	Super::BranchingPointNotify(Payload);
}

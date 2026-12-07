#include "Combat/AnimNotify_MeleeSwing.h"
#include "Character/ShooterCharacter.h"
#include "Combat/CombatComponent.h"
#include "Data/WeaponData.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundBase.h"

void UAnimNotify_MeleeSwing::Notify(USkeletalMeshComponent* Mesh, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& Event)
{
	AShooterCharacter* Pawn = Mesh ? Cast<AShooterCharacter>(Mesh->GetOwner()) : nullptr;
	if (!Pawn || Pawn->GetNetMode() == NM_DedicatedServer || IPlayerInterface::Execute_GetPawnMesh(Pawn) != Mesh) return;
	const auto* Combat = UCombatComponent::FindCombatComponent(Pawn);
	const UWeaponData* Data = Combat ? Combat->WeaponData.Get() : nullptr;
	if (Data && Data->MeleeSwingSound)
		UGameplayStatics::PlaySoundAtLocation(Pawn, Data->MeleeSwingSound, Mesh->GetComponentLocation(), FRotator::ZeroRotator,
			1.f, 1.f, 0.f, Data->MeleeAttenuation);
}

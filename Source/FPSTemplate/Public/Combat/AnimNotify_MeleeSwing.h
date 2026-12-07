#pragma once

#include "Animation/AnimNotifies/AnimNotify.h"
#include "AnimNotify_MeleeSwing.generated.h"

UCLASS(meta=(DisplayName="Melee swing sound"))
class FPSTEMPLATE_API UAnimNotify_MeleeSwing : public UAnimNotify
{
	GENERATED_BODY()
	virtual void Notify(USkeletalMeshComponent* Mesh, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& Event) override;
};

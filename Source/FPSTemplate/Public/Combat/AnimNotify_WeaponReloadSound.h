#pragma once

#include "Animation/AnimNotifies/AnimNotify_PlaySound.h"
#include "AnimNotify_WeaponReloadSound.generated.h"

UCLASS(meta=(DisplayName="Weapon Reload Sound"))
class FPSTEMPLATE_API UAnimNotify_WeaponReloadSound : public UAnimNotify_PlaySound
{
	GENERATED_BODY()

public:
	UAnimNotify_WeaponReloadSound();
	virtual void BranchingPointNotify(FBranchingPointNotifyPayload& Payload) override;
};

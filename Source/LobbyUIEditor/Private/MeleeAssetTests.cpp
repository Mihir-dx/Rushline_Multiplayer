#include "Misc/AutomationTest.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimSequence.h"
#include "Combat/AnimNotify_MeleeSwing.h"
#include "Data/WeaponData.h"
#include "Tags/ShooterGameplayTags.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMeleeAssetTest, "Rushline.Melee.WeaponPresentation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMeleeAssetTest::RunTest(const FString&)
{
	const auto* Data = LoadObject<UWeaponData>(nullptr, TEXT("/Game/Blueprints/Data/DA_WeaponData"));
	if (!TestNotNull(TEXT("Weapon data"), Data)) return false;
	TestTrue(TEXT("Shared settings are playable"), Data->MeleeDamage > 0.f && Data->MeleeDuration > 0.f &&
		Data->MeleeReach > 0.f && Data->MeleeRadius >= 0.f && Data->MeleeRadius < Data->MeleeReach);
	TestTrue(TEXT("Swing and confirmed hit have spatial audio"), Data->MeleeSwingSound && Data->MeleeImpactSound && Data->MeleeAttenuation);
	for (bool bArms : {false, true})
	{
		const auto& Rows = bArms ? Data->FirstPersonMontages : Data->ThirdPersonMontages;
		const auto& Poses = bArms ? Data->FirstPersonAnims : Data->ThirdPersonAnims;
		const auto* Rifle = Rows.Find(ShooterTags::TAG_WeaponType_Rifle);
		const auto* Shotgun = Rows.Find(ShooterTags::TAG_WeaponType_Shotgun);
		if (!Rifle || !Shotgun) return false;
		TestTrue(TEXT("Shotgun uses the same montage as rifle"), Shotgun->MeleeMontage == Rifle->MeleeMontage);
		for (FGameplayTag Type : {ShooterTags::TAG_WeaponType_Pistol.GetTag(), ShooterTags::TAG_WeaponType_Rifle.GetTag()})
		{
			const auto* Row = Rows.Find(Type);
			const auto* Pose = Poses.Find(Type);
			if (!Row || !Row->MeleeMontage || !Pose || !Pose->IdleAnim) return false;
			const UAnimMontage* Montage = Row->MeleeMontage;
			TestTrue(TEXT("Montage uses the playable skeleton"), Montage->GetSkeleton() == Pose->IdleAnim->GetSkeleton());
			TestTrue(TEXT("Default slot contains the motion"), Montage->SlotAnimTracks.Num() == 1 &&
				Montage->SlotAnimTracks[0].SlotName == FName(TEXT("DefaultSlot")) &&
				!Montage->SlotAnimTracks[0].AnimTrack.AnimSegments.IsEmpty() &&
				Montage->SlotAnimTracks[0].AnimTrack.AnimSegments[0].GetAnimReference());
			int32 Swings = 0, Contacts = 0;
			for (const FAnimNotifyEvent& E : Montage->Notifies)
			{
				if (Cast<UAnimNotify_MeleeSwing>(E.Notify)) ++Swings;
				if (E.Notify && E.Notify->GetNotifyName() == TEXT("MeleeContact") &&
					E.IsBranchingPoint() && E.bTriggerOnDedicatedServer && E.GetTime() > 0.f && E.GetTime() < Montage->GetPlayLength()) ++Contacts;
			}
			TestEqual(TEXT("One swing sound"), Swings, 1);
			TestEqual(TEXT("One server contact marker on body only"), Contacts, bArms ? 0 : 1);
		}
	}
	return true;
}

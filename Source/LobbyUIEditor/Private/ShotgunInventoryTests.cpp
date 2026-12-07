#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Character/ShooterCharacter.h"
#include "Combat/CombatComponent.h"
#include "Data/WeaponData.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Tags/ShooterGameplayTags.h"
#include "Weapon/Weapon.h"
#include "Animation/AnimMontage.h"
#include "Combat/AnimNotify_WeaponReloadSound.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "Settings/RushlineBindings.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FShotgunInventoryTest, "Rushline.Shotgun.SpawnAndAmmo",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWeaponSlotAssetsTest, "Rushline.Shotgun.SlotsAndMontages",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FWeaponSlotAssetsTest::RunTest(const FString&)
{
	const auto* Context = LoadObject<UInputMappingContext>(nullptr, TEXT("/Game/Input/IMC_ShooterCharacter"));
	const auto* Data = LoadObject<UWeaponData>(nullptr, TEXT("/Game/Blueprints/Data/DA_WeaponData"));
	if (!TestNotNull(TEXT("Gameplay input mapping"), Context) || !TestNotNull(TEXT("Weapon animation data"), Data)) return false;
	for (FName Id : { FName(TEXT("SelectPistol")), FName(TEXT("SelectRifle")), FName(TEXT("SelectShotgun")), FName(TEXT("Melee")) })
	{
		const auto* Definition = RushlineBindings::Find(Id);
		if (!TestNotNull(TEXT("Editable slot binding"), Definition)) return false;
		int32 Count = 0;
		for (const auto& Mapping : Context->GetMappings())
			if (Mapping.Action && Mapping.Action->GetFName() == Definition->ActionName && Mapping.Key == Definition->DefaultKey) ++Count;
		TestEqual(*Id.ToString(), Count, 1);
	}
	for (const auto& Mapping : Context->GetMappings())
		if (Mapping.Key == EKeys::E) TestTrue(TEXT("Default E belongs to melee"), Mapping.Action && Mapping.Action->GetFName() == TEXT("IA_Melee"));

	for (const FGameplayTag Tag : {ShooterTags::TAG_WeaponType_Pistol.GetTag(), ShooterTags::TAG_WeaponType_Rifle.GetTag(), ShooterTags::TAG_WeaponType_Shotgun.GetTag()})
	{
		const auto* Body = Data->ThirdPersonMontages.Find(Tag);
		if (!Body || !TestNotNull(TEXT("Authority equip montage"), Body->EquipMontage.Get())) return false;
		const auto CountMarker = [](UAnimMontage* Montage, FName Name)
		{
			int32 Count = 0;
			for (const auto& Event : Montage->Notifies)
				if (Event.Notify && Event.NotifyName == Name && Event.IsBranchingPoint() && Event.bTriggerOnDedicatedServer) ++Count;
			return Count;
		};
		TestEqual(TEXT("One authoritative equip marker"), CountMarker(Body->EquipMontage, TEXT("EquipCommit")), 1);
		if (!TestNotNull(TEXT("Body reload montage"), Body->ReloadMontage.Get())) return false;
		if (Tag == ShooterTags::TAG_WeaponType_Shotgun)
			TestEqual(TEXT("One authoritative shotgun refill marker"), CountMarker(Body->ReloadMontage, TEXT("ShotgunReloadCommit")), 1);
		int32 Cues = 0;
		for (const auto& Event : Body->ReloadMontage->Notifies)
		{
			if (!Cast<UAnimNotify_PlaySound>(Event.Notify)) continue;
			const auto* Cue = Cast<UAnimNotify_WeaponReloadSound>(Event.Notify);
			if (!TestNotNull(TEXT("Reload sound uses the two-meter listener check"), Cue)) continue;
			if (Cue->Sound && Event.IsBranchingPoint() && !Event.bTriggerOnDedicatedServer) ++Cues;
		}
		TestEqual(TEXT("Three per-instance reload sound cues"), Cues, 3);
	}
	return true;
}

bool FShotgunInventoryTest::RunTest(const FString& Parameters)
{
	auto* CharacterClass = LoadClass<AShooterCharacter>(nullptr, TEXT("/Game/Blueprints/Character/BP_ShooterCharacter.BP_ShooterCharacter_C"));
	auto* ShotgunClass = LoadClass<AWeapon>(nullptr, TEXT("/Game/Blueprints/Weapons/BP_Shotgun.BP_Shotgun_C"));
	if (!TestNotNull(TEXT("Character"), CharacterClass) || !TestNotNull(TEXT("Shotgun"), ShotgunClass)) return false;

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
	ON_SCOPE_EXIT
	{
		World->DestroyWorld(false);
		GEngine->DestroyWorldContext(World);
	};
	auto* Pawn = World->SpawnActor<AShooterCharacter>(CharacterClass);
	auto* Combat = UCombatComponent::FindCombatComponent(Pawn);
	if (!TestNotNull(TEXT("Combat component"), Combat)) return false;
	TestEqual(TEXT("Saved default loadout has two slots"), Combat->DefaultInventoryClasses.Num(), 2);
	Combat->SpawnDefaultInventory();
	if (!TestEqual(TEXT("Two registered weapons"), Combat->Inventory.Num(), 2)) return false;
	AWeapon* Pistol = Combat->Inventory[0];
	AWeapon* Rifle = Combat->Inventory[1];
	TestTrue(TEXT("Pistol starts equipped"), Pistol == Combat->CurrentWeapon && Pistol->WeaponType == ShooterTags::TAG_WeaponType_Pistol);
	TestTrue(TEXT("Rifle is second"), Rifle->WeaponType == ShooterTags::TAG_WeaponType_Rifle);
	TestEqual(TEXT("Legacy pistol pellet count"), Pistol->PelletsPerShot, 1);
	TestEqual(TEXT("Legacy rifle pellet count"), Rifle->PelletsPerShot, 1);
	const AWeapon* Shotgun = ShotgunClass->GetDefaultObject<AWeapon>();
	TestTrue(TEXT("Shotgun identity"), Shotgun->WeaponType == ShooterTags::TAG_WeaponType_Shotgun);
	TestEqual(TEXT("Pellets per shell"), Shotgun->PelletsPerShot, 9);
	TestEqual(TEXT("Falloff at 640 cm"), Shotgun->DistanceDamageMultiplier.GetRichCurveConst()->Eval(640.f), .7f);

	Combat->AddAmmo(Shotgun->WeaponType, 8);
	TestFalse(TEXT("A non-holder does not acquire a reserve from ammo"), Combat->CarriedAmmoMap.Contains(Shotgun->WeaponType));
	TestEqual(TEXT("Unknown ammo cannot change rifle reserves"), Combat->CarriedAmmoMap.FindRef(Rifle->WeaponType), Rifle->StartingCarriedAmmo);
	Combat->CarriedAmmoMap.Add(Shotgun->WeaponType, 16);
	Combat->AddAmmo(Shotgun->WeaponType, 8);
	TestEqual(TEXT("Independent shotgun reserve"), Combat->CarriedAmmoMap.FindRef(Shotgun->WeaponType), 24);
	TestEqual(TEXT("Holstered ammo leaves equipped counter unchanged"), Combat->CarriedAmmo, Pistol->StartingCarriedAmmo);
	Combat->CarriedAmmoMap.Remove(Shotgun->WeaponType);

	Combat->AddAmmo(Rifle->WeaponType, 100);
	TestEqual(TEXT("Combat component adds 100 rounds to rifle reserve"), Combat->CarriedAmmoMap.FindRef(Rifle->WeaponType), Rifle->StartingCarriedAmmo + 100);
	TestEqual(TEXT("Holstered rifle grant leaves pistol reserve alone"), Combat->CarriedAmmo, Pistol->StartingCarriedAmmo);

	Combat->DestroyInventory();
	Combat->DefaultInventoryClasses.Add(ShotgunClass);
	Combat->DefaultInventoryClasses.Add(Combat->DefaultInventoryClasses[0].Get());
	Combat->DefaultInventoryClasses.Add(nullptr);
	AddExpectedError(TEXT("Skipping default weapon BP_Shotgun_C"), EAutomationExpectedErrorFlags::Contains, 1);
	AddExpectedError(TEXT("Skipping default weapon BP_Pistol_C"), EAutomationExpectedErrorFlags::Contains, 1);
	AddExpectedError(TEXT("empty or abstract default weapon"), EAutomationExpectedErrorFlags::Contains, 1);
	Combat->SpawnDefaultInventory();
	TestEqual(TEXT("Respawn skips pickup-only, duplicate and null classes"), Combat->Inventory.Num(), 2);
	TestFalse(TEXT("Respawn clears shotgun ammo"), Combat->CarriedAmmoMap.Contains(Shotgun->WeaponType));

	Combat->DestroyInventory();
	Combat->DefaultInventoryClasses.SetNum(2);
	Combat->WeaponData = DuplicateObject<UWeaponData>(Combat->WeaponData.Get(), Pawn);
	Combat->WeaponData->GripPoints.Remove(ShooterTags::TAG_WeaponType_Rifle);
	AddExpectedError(TEXT("Skipping default weapon BP_Rifle_C"), EAutomationExpectedErrorFlags::Contains, 1);
	Combat->SpawnDefaultInventory();
	TestEqual(TEXT("Missing grip data excludes the rifle"), Combat->Inventory.Num(), 1);
	TestFalse(TEXT("Skipped rifle has no reserve"), Combat->CarriedAmmoMap.Contains(ShooterTags::TAG_WeaponType_Rifle));
	return true;
}

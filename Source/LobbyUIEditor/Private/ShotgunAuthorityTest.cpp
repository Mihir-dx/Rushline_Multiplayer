#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Camera/CameraComponent.h"
#include "Character/ShooterCharacter.h"
#include "Character/ShooterHealthComponent.h"
#include "Combat/CombatComponent.h"
#include "Combat/ShooterDamageDirectionComponent.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Data/WeaponData.h"
#include "Elimination/EliminationComponent.h"
#include "Engine/GameInstance.h"
#include "FPSTemplate/FPSTemplate.h"
#include "Game/ShooterGameModeBase.h"
#include "GameFramework/WorldSettings.h"
#include "Physics/Experimental/PhysScene_Chaos.h"
#include "Player/MatchPlayerState.h"
#include "Player/ShooterPlayerController.h"
#include "Tags/ShooterGameplayTags.h"
#include "Weapon/Weapon.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FShotgunAuthorityTest, "Rushline.Shotgun.AuthoritativeCartridge",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FShotgunAuthorityTest::RunTest(const FString& Parameters)
{
	UGameInstance* Instance = NewObject<UGameInstance>(GEngine);
	Instance->InitializeStandalone();
	UWorld* World = Instance->GetWorld();
	ON_SCOPE_EXIT
	{
		Instance->Shutdown();
		World->DestroyWorld(false);
		GEngine->DestroyWorldContext(World);
	};
	FURL URL;
	URL.AddOption(TEXT("game=/Script/FPSTemplate.ShooterGameModeBase"));
	World->SetGameMode(URL);
	World->InitializeActorsForPlay(URL);
	auto* Mode = World->GetAuthGameMode<AShooterGameModeBase>();
	if (!TestNotNull(TEXT("Standalone authority match"), Mode)) return false;
	Mode->MatchStatus = EMatchStatus::Match;
	auto Player = [&](FVector Location)
	{
		auto* PC = World->SpawnActor<AShooterPlayerController>();
		PC->SetPlayerState(World->SpawnActor<AMatchPlayerState>());
		auto* Pawn = World->SpawnActor<AShooterCharacter>(AShooterCharacter::StaticClass(), Location, FRotator::ZeroRotator);
		PC->Possess(Pawn);
		return Pawn;
	};
	auto* Shooter = Player(FVector::ZeroVector);
	auto* Combat = UCombatComponent::FindCombatComponent(Shooter);
	auto* Score = Shooter->GetPlayerState<AMatchPlayerState>();
	auto* Scoring = Shooter->FindComponentByClass<UEliminationComponent>();
	Combat->OnRoundReported.AddUniqueDynamic(Scoring, &UEliminationComponent::OnRoundReported);
	Combat->WeaponData = LoadObject<UWeaponData>(nullptr, TEXT("/Game/Blueprints/Data/DA_WeaponData"));
	auto* PistolClass = LoadClass<AWeapon>(nullptr, TEXT("/Game/Blueprints/Weapons/BP_Pistol.BP_Pistol_C"));
	auto* ShotgunClass = LoadClass<AWeapon>(nullptr, TEXT("/Game/Blueprints/Weapons/BP_Shotgun.BP_Shotgun_C"));
	if (!TestNotNull(TEXT("Weapon data"), Combat->WeaponData.Get()) || !PistolClass || !ShotgunClass) return false;
	auto* RifleClass = LoadClass<AWeapon>(nullptr, TEXT("/Game/Blueprints/Weapons/BP_Rifle.BP_Rifle_C"));
	if (!TestNotNull(TEXT("Rifle class"), RifleClass)) return false;
	Combat->DefaultInventoryClasses = {PistolClass, RifleClass};
	Combat->SpawnDefaultInventory();
	if (!TestTrue(TEXT("First claim succeeds"), Mode->TryCollectShotgun(Combat, ShotgunClass, 120.f))) return false;
	AWeapon* Weapon = Combat->Inventory.Last();
	Combat->EquipWeapon(Weapon);
	const FVector Start = Shooter->FindComponentByClass<UCameraComponent>()->GetComponentLocation();
	// Controlled geometry uses the same collision channel and authoritative health and scoring paths as the arena.
	auto Box = [&](AActor* Actor, FVector Center, FVector Extent, ECollisionChannel ObjectType)
	{
		auto* Shape = NewObject<UBoxComponent>(Actor);
		Actor->AddInstanceComponent(Shape);
		Shape->SetBoxExtent(Extent);
		Shape->SetCollisionObjectType(ObjectType);
		Shape->SetCollisionResponseToAllChannels(ECR_Ignore);
		Shape->SetCollisionResponseToChannel(ECC_Weapon, ECR_Block);
		Shape->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
		Shape->RegisterComponent();
		Shape->SetWorldLocation(Center);
		Shape->CreatePhysicsState();
		return Shape;
	};
	auto* Left = Player(FVector(1000, -300, 0));
	auto* Right = Player(FVector(1000, 300, 0));
	auto* L = UShooterHealthComponent::FindHealthComponent(Left);
	auto* R = UShooterHealthComponent::FindHealthComponent(Right);
	auto* PlayerHealth = UShooterHealthComponent::FindHealthComponent(Shooter);
	Box(Left, Start + FVector(400,-100,0), FVector(5,100,100), ECC_Pawn);
	Box(Right, Start + FVector(400,100,0), FVector(5,100,100), ECC_Pawn);
	auto* Cover = Box(World->SpawnActor<AActor>(), Start + FVector(200,0,0), FVector(5,200,200), ECC_WorldStatic);
	World->GetPhysicsScene()->Flush();
	auto Fire = [&](uint32 Serial) { Combat->ServerFireCartridge_Implementation(Weapon, Serial, FVector::ForwardVector); };
	PlayerHealth->StartSpawnProtection(3.f);
	Fire(1);
	TestEqual(TEXT("A covered shell consumes exactly one round"), Weapon->Ammo, 7);
	TestFalse(TEXT("Shooting cover consumes spawn immunity"), PlayerHealth->IsSpawnProtected());
	TestEqual(TEXT("Cover records one miss"), Score->Misses, 1);
	TestEqual(TEXT("Cover protects the left target"), L->GetHealth(), 100.f);
	TestEqual(TEXT("Cover protects the right target"), R->GetHealth(), 100.f);
	Fire(1);
	Fire(2);
	TestEqual(TEXT("Duplicate and early requests spend no rounds"), Weapon->Ammo, 7);
	Cover->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	World->GetPhysicsScene()->Flush();
	for (float Y : {-10.f, 10.f})
	{
		FHitResult Hit;
		World->LineTraceSingleByChannel(Hit, Start, Start + FVector(500,Y,0), ECC_Weapon,
			FCollisionQueryParams(SCENE_QUERY_STAT(ShotgunFixture), false, Shooter));
		if (!TestTrue(FString::Printf(TEXT("Fixture ray %.0f reaches a victim (hit %s)"), Y, *GetNameSafe(Hit.GetActor())),
			Hit.GetActor() == (Y < 0.f ? Left : Right))) return false;
	}
	World->TimeSeconds += 1.;
	L->StartSpawnProtection(3.f);
	R->StartSpawnProtection(3.f);
	Fire(3);
	TestEqual(TEXT("Protected targets count as one miss"), Score->Misses, 2);
	TestEqual(TEXT("Protected shell causes no health change"), L->GetHealth() + R->GetHealth(), 200.f);
	L->EndSpawnProtection();
	R->EndSpawnProtection();
	// Repeat the same server-owned spread so exactly the same pellets reach both victims.
	World->TimeSeconds += 1.;
	Combat->CartridgeSeeds.Initialize(451);
	Fire(4);
	TestEqual(TEXT("Nine body pellets total 108 across both targets"), L->GetHealth() + R->GetHealth(), 92.f);
	TestTrue(TEXT("Both halves of the spread receive pellets"), L->GetHealth() < 100.f && R->GetHealth() < 100.f);
	TestEqual(TEXT("Multi-target shell records one hit"), Score->Hits, 1);
	L->ChangeHealthByAmount(1.f - L->GetHealth(), nullptr);
	R->ChangeHealthByAmount(1.f - R->GetHealth(), nullptr);
	World->TimeSeconds += 1.;
	Combat->CartridgeSeeds.Initialize(451);
	const int32 BeforeDouble = Weapon->Ammo;
	Fire(5);
	TestEqual(TEXT("Double elimination costs one shell"), Weapon->Ammo, BeforeDouble - 1);
	TestEqual(TEXT("Two lethal victims add one accuracy hit"), Score->Hits, 2);
	TestEqual(TEXT("Both eliminations credited"), Score->GetScoredElims(), 2);
	TestEqual(TEXT("Left defeat recorded once"), Left->GetPlayerState<AMatchPlayerState>()->Defeats, 1);
	TestEqual(TEXT("Right defeat recorded once"), Right->GetPlayerState<AMatchPlayerState>()->Defeats, 1);
	World->TimeSeconds = 119.99;
	TestFalse(TEXT("Pad stays empty before its deadline"), Mode->IsShotgunAvailable());
	World->TimeSeconds = 120.;
	TestTrue(TEXT("Pad reopens with the previous holder alive"), Mode->IsShotgunAvailable());
	TestFalse(TEXT("A holder cannot take a duplicate"), Mode->TryCollectShotgun(Combat, ShotgunClass, 120.f));
	Weapon->Ammo = 1;
	Combat->CarriedAmmoMap[Weapon->WeaponType] = 1;
	Fire(6);
	TestTrue(TEXT("Empty magazine with a reserve stays equipped"), Combat->CurrentWeapon == Weapon);
	// Set up the last loaded shell after the final reload.
	Weapon->Ammo = 1;
	Combat->CarriedAmmoMap[Weapon->WeaponType] = 0;
	World->TimeSeconds += 1.;
	Fire(7);
	TestEqual(TEXT("Final shell restores two inventory slots"), Combat->Inventory.Num(), 2);
	TestTrue(TEXT("Pistol equipped after depletion"), Combat->CurrentWeapon == Combat->Inventory[0]);
	TestFalse(TEXT("Spent shotgun reserve removed"), Combat->CarriedAmmoMap.Contains(Weapon->WeaponType));
	TestTrue(TEXT("Spent holder can collect the ready pickup again"), Mode->TryCollectShotgun(Combat, ShotgunClass, 120.f));
	return !HasAnyErrors();
}

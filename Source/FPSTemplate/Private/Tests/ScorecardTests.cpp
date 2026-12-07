#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Elimination/EliminationComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Game/MatchGameState.h"
#include "Player/MatchPlayerState.h"
#include "ShooterTypes/ScorecardTypes.h"

namespace
{
    struct FScorecardTestWorld
    {
        UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
        FScorecardTestWorld()
        {
            GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
        }
        ~FScorecardTestWorld()
        {
            if (World)
            {
                World->DestroyWorld(false);
                GEngine->DestroyWorldContext(World);
            }
        }
    };
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FScorecardCountersTest, "FPSTemplate.Scorecard.SequentialEventsAndFreeze",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FScorecardCountersTest::RunTest(const FString& Parameters)
{
    FScorecardTestWorld Context;
    AMatchPlayerState* Player = Context.World->SpawnActor<AMatchPlayerState>();
    if (!TestNotNull(TEXT("PlayerState spawned"), Player)) return false;
    int32 HostNotifications = 0;
    Player->OnScorecardPlayerChanged.AddLambda([&HostNotifications](AMatchPlayerState*, bool) { ++HostNotifications; });
    Player->AddSequentialElim(2); // An earlier unrelated double.
    Player->AddSequentialElim(2);
    Player->AddSequentialElim(3);
    Player->AddSequentialElim(4);
    TestEqual(TEXT("Two independent chains count as two events"), Player->SequentialElimEvents, 2);
    TestEqual(TEXT("Extending the second chain preserves the earlier double"), Player->SequentialElims.FindRef(2), 1);
    TestEqual(TEXT("Triple was upgraded"), Player->SequentialElims.FindRef(3), 0);
    TestEqual(TEXT("One completed quad"), Player->SequentialElims.FindRef(4), 1);
    TestEqual(TEXT("Multi-kill bookkeeping does not set Best Streak"), Player->GetScorecardStats().BestStreak, 0);
    TestEqual(TEXT("Multi-kill bookkeeping does not refresh the scorecard"), HostNotifications, 0);
    Player->AddScoredElim();
    Player->AddDefeat();
    Player->AddDethroneElim();
    TestEqual(TEXT("Server/listen-host receives all projection changes"), HostNotifications, 3);
    const FScorecardStats BeforeFreeze = Player->GetScorecardStats();
    Player->FreezeMatchStats(EScorecardOutcome::Win);
    Player->AddScoredElim();
    Player->AddDefeat();
    Player->AddDethroneElim();
    Player->AddSequentialElim(2);
    Player->UpdateHighestStreak(10);
    Player->AddHit();
    Player->AddMiss();
    Player->FreezeMatchStats(EScorecardOutcome::Loss);
    TestTrue(TEXT("Late events cannot change frozen counters"), BeforeFreeze == Player->GetScorecardStats());
    TestTrue(TEXT("Final outcome cannot be overwritten"), Player->GetFinalOutcome() == EScorecardOutcome::Win);
    TestEqual(TEXT("Frozen hits"), Player->Hits, 0);
    TestEqual(TEXT("Frozen misses"), Player->Misses, 0);
    TestEqual(TEXT("Frozen multi-kill events"), Player->SequentialElimEvents, 2);
    TestEqual(TEXT("Frozen persisted highest streak"), Player->HighestStreak, 0);
    Player->OnScorecardPlayerChanged.Clear();
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FScorecardBestStreakTest, "FPSTemplate.Scorecard.BestStreakAcrossLives",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FScorecardBestStreakTest::RunTest(const FString& Parameters)
{
    FScorecardTestWorld Context;
    AMatchPlayerState* Player = Context.World->SpawnActor<AMatchPlayerState>();
    AMatchPlayerState* Opponent = Context.World->SpawnActor<AMatchPlayerState>();
    if (!TestNotNull(TEXT("PlayerState spawned"), Player)
        || !TestNotNull(TEXT("Opponent PlayerState spawned"), Opponent)) return false;

    int32 HostNotifications = 0;
    int32 OrderNotifications = 0;
    Player->OnScorecardPlayerChanged.AddLambda(
        [&HostNotifications, &OrderNotifications](AMatchPlayerState*, bool bOrderMayChange)
        {
            ++HostNotifications;
            if (bOrderMayChange) ++OrderNotifications;
        });
    TestEqual(TEXT("A new match starts with no best streak"), Player->GetScorecardStats().BestStreak, 0);

    UEliminationComponent* FirstLife = NewObject<UEliminationComponent>(Player);
    for (int32 Kill = 1; Kill <= 6; ++Kill)
    {
        ESpecialElimType SpecialElimType = ESpecialElimType::None;
        FirstLife->ProcessStreaks(Player, Opponent, SpecialElimType);
        TestEqual(FString::Printf(TEXT("Kill %d updates Best Streak"), Kill), Player->GetScorecardStats().BestStreak, Kill);
        TestEqual(FString::Printf(TEXT("Kill %d preserves the five-kill medal threshold"), Kill),
            EnumHasAnyFlags(SpecialElimType, ESpecialElimType::Streak), Kill >= 5);
        TestEqual(FString::Printf(TEXT("Kill %d preserves the on-streak flag"), Kill), Player->IsOnStreak(), Kill >= 5);
    }
    TestEqual(TEXT("Each new record refreshes the listen-host scorecard"), HostNotifications, 6);
    TestEqual(TEXT("Best Streak updates never request reordering"), OrderNotifications, 0);

    // The existing respawn path creates a fresh pawn and elimination component.
    UEliminationComponent* OpponentLife = NewObject<UEliminationComponent>(Opponent);
    ESpecialElimType DeathElimType = ESpecialElimType::None;
    OpponentLife->ProcessStreaks(Opponent, Player, DeathElimType);
    Player->AddDefeat();
    TestFalse(TEXT("Death clears the current on-streak flag"), Player->IsOnStreak());
    TestEqual(TEXT("Death preserves the best streak"), Player->GetScorecardStats().BestStreak, 6);

    UEliminationComponent* NextLife = NewObject<UEliminationComponent>(Player);
    const int32 NotificationsAfterDeath = HostNotifications;
    for (int32 Kill = 1; Kill <= 7; ++Kill)
    {
        ESpecialElimType SpecialElimType = ESpecialElimType::None;
        NextLife->ProcessStreaks(Player, Opponent, SpecialElimType);
        TestEqual(FString::Printf(TEXT("New life kill %d keeps the match record"), Kill),
            Player->GetScorecardStats().BestStreak, FMath::Max(6, Kill));
        TestEqual(FString::Printf(TEXT("New life kill %d only notifies for a new record"), Kill),
            HostNotifications, NotificationsAfterDeath + (Kill > 6 ? 1 : 0));
    }

    Player->FreezeMatchStats(EScorecardOutcome::Win);
    const int32 NotificationsAtFreeze = HostNotifications;
    ESpecialElimType LateElimType = ESpecialElimType::None;
    NextLife->ProcessStreaks(Player, Opponent, LateElimType);
    TestEqual(TEXT("Late kills cannot increase the frozen record"), Player->GetScorecardStats().BestStreak, 7);
    TestEqual(TEXT("Late kills do not notify the scorecard"), HostNotifications, NotificationsAtFreeze);
    Player->OnScorecardPlayerChanged.Clear();
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FScorecardOrderTest, "FPSTemplate.Scorecard.OrderAndOutcomes",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FScorecardOrderTest::RunTest(const FString& Parameters)
{
    TArray<FScorecardPlayerRow> Rows;
    FScorecardPlayerRow A;
    A.PlayerId = 20;
    A.Stats.Kills = 4;
    A.Stats.Deaths = 0;
    A.Stats.BestStreak = 4;
    FScorecardPlayerRow B = A;
    B.PlayerId = 10;
    B.Stats.Deaths = 99;
    B.Stats.BestStreak = 1;
    FScorecardPlayerRow C = A;
    C.PlayerId = 5;
    C.Stats.Kills = 3;
    Rows = {A, C, B};
    Rows.Sort(Scorecard::IsBefore);
    TestEqual(TEXT("PlayerId breaks a kill tie regardless of deaths or Best Streak"), Rows[0].PlayerId, 10);
    TestEqual(TEXT("Other tied leader follows"), Rows[1].PlayerId, 20);
    TestEqual(TEXT("Fewer kills sorts last"), Rows[2].PlayerId, 5);
    TestTrue(TEXT("First tied leader wins"), Scorecard::GetOutcome(Rows[0].Stats.Kills, 4) == EScorecardOutcome::Win);
    TestTrue(TEXT("Second tied leader also wins"), Scorecard::GetOutcome(Rows[1].Stats.Kills, 4) == EScorecardOutcome::Win);
    TestTrue(TEXT("Other participant loses"), Scorecard::GetOutcome(3, 4) == EScorecardOutcome::Loss);
    TestTrue(TEXT("All-zero match is NoContest"), Scorecard::GetOutcome(0, 0) == EScorecardOutcome::NoContest);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FScorecardSnapshotTest, "FPSTemplate.Scorecard.FinalSnapshotAndRoster",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FScorecardSnapshotTest::RunTest(const FString& Parameters)
{
    FScorecardTestWorld Context;
    AMatchGameState* State = Context.World->SpawnActor<AMatchGameState>();
    AMatchPlayerState* Player = Context.World->SpawnActor<AMatchPlayerState>();
    if (!TestNotNull(TEXT("GameState spawned"), State) || !TestNotNull(TEXT("PlayerState spawned"), Player)) return false;
    int32 RosterEvents = 0;
    State->OnScorecardRosterChanged.AddLambda([&RosterEvents]() { ++RosterEvents; });
    State->AddPlayerState(Player);
    TestFalse(TEXT("Joining does not consume first blood"), State->HasFirstBloodBeenHad());
    Player->SetPlayerName(TEXT("Example"));
    Player->AddScoredElim();
    Player->UpdateHighestStreak(1);
    FPostMatchResults Results;
    Results.bFinalized = true;
    Results.ReturnToLobbyServerTime = 15.0;
    FScorecardPlayerRow& Row = Results.Players.AddDefaulted_GetRef();
    Row.PlayerId = Player->GetPlayerId();
    Row.Username = Player->GetPlayerName();
    Row.Stats = Player->GetScorecardStats();
    Row.Outcome = EScorecardOutcome::Win;
    int32 FinalEvents = 0;
    State->OnScorecardResultsChanged.AddLambda([&FinalEvents]() { ++FinalEvents; });
    State->PublishPostMatchResults(Results);
    Player->AddScoredElim();
    Player->UpdateHighestStreak(2);
    Player->SetPlayerName(TEXT("Changed after publication"));
    Results.Players.Reset();
    State->PublishPostMatchResults(Results);
    State->RemovePlayerState(Player);
    Player->Destroy();
    TestEqual(TEXT("Finalization notifies once and rejects replacement"), FinalEvents, 1);
    TestEqual(TEXT("Roster add/remove notifications"), RosterEvents, 2);
    TestEqual(TEXT("Departed participant remains in frozen results"), State->GetPostMatchResults().Players.Num(), 1);
    TestEqual(TEXT("Late live values cannot overwrite the snapshot"), State->GetPostMatchResults().Players[0].Stats.Kills, 1);
    TestEqual(TEXT("Best Streak is copied into the immutable snapshot"), State->GetPostMatchResults().Players[0].Stats.BestStreak, 1);
    TestEqual(TEXT("Final display name is a value copy"), State->GetPostMatchResults().Players[0].Username, FString(TEXT("Example")));
    State->OnScorecardResultsChanged.Clear();
    State->OnScorecardRosterChanged.Clear();
    return true;
}

#endif

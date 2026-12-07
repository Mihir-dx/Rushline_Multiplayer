#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "UI/Scorecard/MatchResultBannerWidget.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMatchResultOutcomesTest, "FPSTemplate.Scorecard.ResultPresentation",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMatchResultOutcomesTest::RunTest(const FString& Parameters)
{
    FPostMatchResults Results;
    TestFalse(TEXT("Live scores have no result banner"), MatchResult::Resolve(Results, 1).bVisible);
    Results.bFinalized = true;
    TestTrue(TEXT("Empty final result is NoContest"), MatchResult::Resolve(Results, INDEX_NONE).Outcome == EScorecardOutcome::NoContest);
    for (int32 Id = 1; Id <= 6; ++Id)
    {
        auto& Row = Results.Players.AddDefaulted_GetRef();
        Row.PlayerId = Id;
        Row.Username = TEXT("SameName");
        Row.Outcome = Id == 1 ? EScorecardOutcome::Win : EScorecardOutcome::Loss;
        Row.Stats.Kills = Id == 6 ? 100 : 1; // Presentation must obey outcomes, not recalculate scores.
    }
    TestEqual(TEXT("Authoritative winner"), MatchResult::Resolve(Results, 1).Title.ToString(), FString(TEXT("VICTORY")));
    TestEqual(TEXT("Duplicate names do not give another player the win"), MatchResult::Resolve(Results, 2).Title.ToString(), FString(TEXT("GAME OVER")));
    TestTrue(TEXT("Live score magnitude cannot override loss"), MatchResult::Resolve(Results, 6).Outcome == EScorecardOutcome::Loss);
    TestEqual(TEXT("Frozen name used"), MatchResult::Resolve(Results, 2).Detail.ToString(), FString(TEXT("WINNER: SameName")));
    TestTrue(TEXT("Missing identity is neutral"), MatchResult::Resolve(Results, INDEX_NONE).Outcome == EScorecardOutcome::Unfinalized);
    TestTrue(TEXT("Nonparticipant is neutral"), MatchResult::Resolve(Results, 99).Outcome == EScorecardOutcome::Unfinalized);
    Results.Players[1].Outcome = EScorecardOutcome::Win;
    TestEqual(TEXT("Second tied winner gets shared victory"), MatchResult::Resolve(Results, 2).Detail.ToString(), FString(TEXT("SHARED VICTORY")));
    TestEqual(TEXT("Loss against tied winners"), MatchResult::Resolve(Results, 3).Detail.ToString(), FString(TEXT("SHARED WIN: 2 PLAYERS")));
    Results.Players.Swap(0, 5);
    TestTrue(TEXT("Array position does not select winner"), MatchResult::Resolve(Results, 1).Outcome == EScorecardOutcome::Win);
    for (auto& Row : Results.Players) Row.Outcome = EScorecardOutcome::NoContest;
    TestTrue(TEXT("All-zero outcome is neutral even before local identity"), MatchResult::Resolve(Results, INDEX_NONE).Outcome == EScorecardOutcome::NoContest);
    Results.Players[0].Outcome = EScorecardOutcome::Unfinalized;
    TestTrue(TEXT("Unexpected unfinalized row is not a loss"), MatchResult::Resolve(Results, Results.Players[0].PlayerId).Outcome == EScorecardOutcome::Unfinalized);
    Results.Players[0].PlayerId = INDEX_NONE;
    Results.Players[0].Outcome = EScorecardOutcome::Win;
    TestTrue(TEXT("Unset PlayerIds cannot match each other"), MatchResult::Resolve(Results, INDEX_NONE).Outcome == EScorecardOutcome::Unfinalized);
    return true;
}
#endif

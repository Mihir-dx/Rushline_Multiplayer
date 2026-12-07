#pragma once

#include "CoreMinimal.h"
#include "ShooterTypes/ScorecardTypes.h"
#include "ScorecardEntryObject.generated.h"

class AMatchPlayerState;
DECLARE_MULTICAST_DELEGATE(FOnScorecardEntryChanged);

/* Local list data. Never replicated and never used to award stats. */
UCLASS()
class FPSTEMPLATE_API UScorecardEntryObject : public UObject
{
    GENERATED_BODY()
public:
    UPROPERTY(BlueprintReadOnly, Category="Scorecard") FScorecardPlayerRow Row;
    UPROPERTY(BlueprintReadOnly, Category="Scorecard") bool bLocalPlayer = false;
    UPROPERTY(BlueprintReadOnly, Category="Scorecard") bool bAlternateStripe = false;
    TWeakObjectPtr<AMatchPlayerState> SourcePlayer;
    FOnScorecardEntryChanged OnChanged;

    void Update(const FScorecardPlayerRow& NewRow, bool bIsLocal, bool bAlternate)
    {
        if (Row.PlayerId == NewRow.PlayerId && Row.Username == NewRow.Username
            && Row.Stats == NewRow.Stats && Row.Outcome == NewRow.Outcome
            && bLocalPlayer == bIsLocal && bAlternateStripe == bAlternate) return;
        Row = NewRow;
        bLocalPlayer = bIsLocal;
        bAlternateStripe = bAlternate;
        OnChanged.Broadcast();
    }
};

#pragma once

#include "CoreMinimal.h"
#include "InputCoreTypes.h"

/** Stable IDs describe individual directional mappings, not just their shared Input Action. */
struct DEDICATEDSERVERS_API FRushlineBindingDefinition
{
    FName Id;
    FName ActionName;
    FKey DefaultKey;
    FText Label;
};

namespace RushlineBindings
{
    DEDICATEDSERVERS_API const TArray<FRushlineBindingDefinition>& Catalog();
    DEDICATEDSERVERS_API const FRushlineBindingDefinition* Find(FName Id);
    DEDICATEDSERVERS_API FKey GetKey(const TMap<FName, FKey>& Overrides, FName Id);
    DEDICATEDSERVERS_API bool IsAllowed(FKey Key);
    DEDICATEDSERVERS_API FName FindConflict(const TMap<FName, FKey>& Overrides, FName Id, FKey Key);
    /** Conflict resolution is explicit. Replace unbinds the conflicting action; Swap exchanges keys. */
    DEDICATEDSERVERS_API bool Assign(TMap<FName, FKey>& Overrides, FName Id, FKey Key, bool bSwap);
    DEDICATEDSERVERS_API void Validate(TMap<FName, FKey>& Overrides);
    DEDICATEDSERVERS_API FText KeyText(FKey Key);
}

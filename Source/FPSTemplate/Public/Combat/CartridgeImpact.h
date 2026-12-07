#pragma once

#include "CoreMinimal.h"
#include "Engine/EngineTypes.h"
#include "CartridgeImpact.generated.h"

USTRUCT()
struct FCartridgeImpact
{
	GENERATED_BODY()

	UPROPERTY()
	FVector_NetQuantize Point;

	UPROPERTY()
	FVector_NetQuantizeNormal Normal;

	UPROPERTY()
	TEnumAsByte<EPhysicalSurface> Surface = SurfaceType_Default;

	UPROPERTY()
	bool bBlocking = false;
};

#pragma once

#include "Blueprint/UserWidget.h"
#include "RushlineTelemetry.generated.h"

UCLASS(Abstract)
class DEDICATEDSERVERS_API URushlineTelemetry : public UUserWidget
{
    GENERATED_BODY()
protected:
    virtual void NativeConstruct() override;
    virtual void NativeDestruct() override;
private:
    UFUNCTION() void ApplyGroups();
    void Refresh();
    void ReadHardware(double Now);
    void Value(FName Name, double Number, int32 Precision = 0);
    void SetReading(FName Name, const FString& Reading);
    FTimerHandle RefreshTimer;
    bool bFPS = false, bNetwork = false, bAdvanced = false;
    uint64 LastFrame = 0;
    double LastRefresh = 0, LastHardware = 0;
    TArray<int64> PreviousNodeTimes;
};

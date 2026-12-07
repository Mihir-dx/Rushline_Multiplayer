#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "ShooterTypes/PlayerColorTypes.h"
#include "PlayerColorComponent.generated.h"

class AMatchPlayerState;
class USkeletalMeshComponent;
class UMaterialInterface;
class UMaterialInstanceDynamic;

/** Local, event-driven appearance. The match server owns the slot; effects own their own parameters. */
UCLASS(ClassGroup=(Appearance), meta=(BlueprintSpawnableComponent))
class FPSTEMPLATE_API UPlayerColorComponent : public UActorComponent
{
    GENERATED_BODY()
public:
    UPlayerColorComponent();
    void InitializePresentation(USkeletalMeshComponent* InBody, USkeletalMeshComponent* InArms);
    void BindPlayerState(AMatchPlayerState* State);

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Player Colors")
    bool bEnablePlayerColors = true;
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Player Colors")
    FPlayerColorPalette Palette;

    UPROPERTY(EditDefaultsOnly, Category="Player Colors|Materials", meta=(EditFixedSize))
    TArray<FName> BodySlots;
    UPROPERTY(EditDefaultsOnly, Category="Player Colors|Materials", meta=(EditFixedSize))
    TArray<FName> ArmSlots;
    /** Original torso / head-leg materials. Only matching character materials can be replaced. */
    UPROPERTY(EditDefaultsOnly, Category="Player Colors|Materials", meta=(EditFixedSize))
    TArray<TObjectPtr<UMaterialInterface>> ExpectedMaterials;
    /** Compatible material copies with PlayerSurfaceColor isolated from the death edge. */
    UPROPERTY(EditDefaultsOnly, Category="Player Colors|Materials", meta=(EditFixedSize))
    TArray<TObjectPtr<UMaterialInterface>> SurfaceMaterials;

    uint8 GetAppliedSlot() const { return AppliedSlot; }
    int32 GetManagedMaterialCount() const { return MaterialInstances.Num(); }

protected:
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
    void OnPlayerColorChanged(AMatchPlayerState* State);
    void ApplyCurrentColor();
    void Unbind();
    void WarnOnce(const TCHAR* Reason);
    UPROPERTY(Transient) TObjectPtr<USkeletalMeshComponent> Body;
    UPROPERTY(Transient) TObjectPtr<USkeletalMeshComponent> Arms;
    UPROPERTY(Transient) TArray<TObjectPtr<UMaterialInstanceDynamic>> MaterialInstances;
    TArray<int32> MaterialIndices;
    TWeakObjectPtr<AMatchPlayerState> BoundState;
    FDelegateHandle ColorHandle;
    uint8 AppliedSlot = PlayerColors::Unassigned;
    bool bReady = false;
    bool bWarned = false;
};

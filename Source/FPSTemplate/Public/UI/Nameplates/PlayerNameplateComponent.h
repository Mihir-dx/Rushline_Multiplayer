#pragma once

#include "CoreMinimal.h"
#include "Components/WidgetComponent.h"
#include "PlayerNameplateComponent.generated.h"

class AMatchPlayerState;
class AShooterCharacter;
class UPlayerNameplateWidget;

/** Client-local presentation. Identity comes from the character's existing replicated PlayerState. */
UCLASS(ClassGroup=(UI), meta=(BlueprintSpawnableComponent))
class FPSTEMPLATE_API UPlayerNameplateComponent : public UWidgetComponent
{
    GENERATED_BODY()

public:
    UPlayerNameplateComponent();
    virtual void InitWidget() override;
    virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Nameplate|Visibility")
    bool bEnableNameplates = true;

    /** Camera-to-player distance. Zero disables nameplates. 2000 cm = 20 metres. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Nameplate|Visibility", meta=(ClampMin="0", UIMax="5000", Units="cm"))
    float MaximumDisplayDistance = 2000.f;

    /** Full opacity up to this fraction of the maximum distance; fades over the remaining range. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Nameplate|Visibility", meta=(ClampMin="0", ClampMax="1"))
    float DistanceFadeStartFraction = .8f;

    /** Cover must block this trace channel. Player weapons are ignored. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Nameplate|Visibility")
    TEnumAsByte<ECollisionChannel> VisibilityTraceChannel = ECC_Visibility;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Nameplate|Position")
    FName HeadSocketName = TEXT("head");

    /** World-up offset, unaffected by head rotation. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Nameplate|Position", meta=(ClampMin="0", UIMax="60", Units="cm"))
    float HeadOffset = 25.f;

protected:
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
    friend class FPlayerNameplateIdentityTest;
    friend class FPlayerNameplateVisibilityTest;
    friend class FPlayerNameplateProjectionTest;

    void RefreshPlayerState();
    void HandlePlayerChanged(AMatchPlayerState* Player, bool bOrderMayChange);
    void UnbindPlayerState();
    FVector GetHeadLocation() const;
    bool IsEligibleForViewer(const APlayerController* Viewer) const;
    bool HasLineOfSight(const APlayerController* Viewer, const FVector& CameraLocation, const FVector& HeadLocation) const;
    float GetDistanceOpacity(const FVector& CameraLocation) const;
    static bool IsAnchorOnScreen(const FVector& WorldLocation, const FMatrix& ViewProjectionMatrix, const FIntRect& ViewRect);
    void HideNameplate();

    TWeakObjectPtr<AShooterCharacter> Character;
    TWeakObjectPtr<AMatchPlayerState> BoundPlayerState;
    TWeakObjectPtr<UPlayerNameplateWidget> LastNameWidget;
    FDelegateHandle PlayerChangedHandle;
    FString CachedPlayerName;
};

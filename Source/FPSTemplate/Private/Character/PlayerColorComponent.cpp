#include "Character/PlayerColorComponent.h"

#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/Pawn.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Player/MatchPlayerState.h"

namespace
{
    const FName SurfaceParameter(TEXT("PlayerSurfaceColor"));

    bool UsesExpectedMaterial(UMaterialInterface* Current, UMaterialInterface* Expected)
    {
        if (!Expected) return false;
        // A pre-existing effects MID may wrap the original slot, but arbitrary replacement materials may not.
        while (auto* Dynamic = Cast<UMaterialInstanceDynamic>(Current)) Current = Dynamic->Parent;
        return Current == Expected;
    }
}

UPlayerColorComponent::UPlayerColorComponent()
{
    PrimaryComponentTick.bCanEverTick = false;
    PrimaryComponentTick.bStartWithTickEnabled = false;
    PrimaryComponentTick.bAllowTickOnDedicatedServer = false;
    SetIsReplicatedByDefault(false);
    BodySlots = {TEXT("M_torso"), TEXT("M_HeadLegs")};
    ArmSlots = {TEXT("MI_Manny_02_001"), TEXT("MI_Manny_01_001")};
    ExpectedMaterials.SetNum(2);
    SurfaceMaterials.SetNum(2);
}

void UPlayerColorComponent::InitializePresentation(USkeletalMeshComponent* InBody, USkeletalMeshComponent* InArms)
{
    if (GetNetMode() == NM_DedicatedServer || !bEnablePlayerColors) return;
    Body = InBody;
    Arms = InArms;
    bReady = true;
    const APawn* Pawn = Cast<APawn>(GetOwner());
    BindPlayerState(Pawn ? Pawn->GetPlayerState<AMatchPlayerState>() : nullptr);
}

void UPlayerColorComponent::BindPlayerState(AMatchPlayerState* State)
{
    if (GetNetMode() == NM_DedicatedServer || !bEnablePlayerColors) { Unbind(); return; }
    if (BoundState.Get() != State)
    {
        Unbind();
        BoundState = State;
        if (IsValid(State))
            ColorHandle = State->OnPlayerColorChanged.AddUObject(this, &ThisClass::OnPlayerColorChanged);
    }
    ApplyCurrentColor();
}

void UPlayerColorComponent::OnPlayerColorChanged(AMatchPlayerState* State)
{
    if (State == BoundState.Get()) ApplyCurrentColor();
}

void UPlayerColorComponent::ApplyCurrentColor()
{
    if (!bReady || !bEnablePlayerColors || GetNetMode() == NM_DedicatedServer || !BoundState.IsValid()) return;
    const uint8 Slot = BoundState->GetPlayerColorSlot();
    if (!PlayerColors::IsValidSlot(Slot)) return;
    FLinearColor Color;
    if (!Palette.IsValid() || !Palette.TryGet(Slot, Color)) { WarnOnce(TEXT("invalid or duplicate palette entries")); return; }
    if (!Body || !Arms || Body == Arms || BodySlots.Num() != 2 || ArmSlots.Num() != 2
        || ExpectedMaterials.Num() != 2 || SurfaceMaterials.Num() != 2)
    { WarnOnce(TEXT("missing body/arm material configuration")); return; }

    if (MaterialInstances.Num() == 4)
    {
        for (int32 I = 0; I < 4; ++I)
        {
            USkeletalMeshComponent* Mesh = I < 2 ? Body.Get() : Arms.Get();
            if (Mesh->GetMaterial(MaterialIndices[I]) != MaterialInstances[I])
            { WarnOnce(TEXT("an installed material was replaced; preserving the replacement")); return; }
        }
        if (AppliedSlot == Slot) return;
    }
    else
    {
        TArray<int32> Indices;
        TArray<UMaterialInterface*> Current;
        for (int32 I = 0; I < 4; ++I)
        {
            const int32 Part = I % 2;
            USkeletalMeshComponent* Mesh = I < 2 ? Body.Get() : Arms.Get();
            const FName Name = I < 2 ? BodySlots[Part] : ArmSlots[Part];
            const int32 Index = Mesh->GetMaterialIndex(Name);
            UMaterialInterface* Source = Index >= 0 ? Mesh->GetMaterial(Index) : nullptr;
            FLinearColor Ignored;
            if (Index < 0 || (I % 2 == 1 && Index == Indices.Last())
                || !UsesExpectedMaterial(Source, ExpectedMaterials[Part]) || !SurfaceMaterials[Part]
                || !SurfaceMaterials[Part]->GetVectorParameterValue(FMaterialParameterInfo(SurfaceParameter), Ignored))
            { WarnOnce(TEXT("incompatible material slot or missing surface-only parameter")); return; }
            Indices.Add(Index);
            Current.Add(Source);
        }
        TArray<TObjectPtr<UMaterialInstanceDynamic>> Prepared;
        for (int32 I = 0; I < 4; ++I)
        {
            USkeletalMeshComponent* Mesh = I < 2 ? Body.Get() : Arms.Get();
            UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(SurfaceMaterials[I % 2], Mesh);
            if (!MID) { WarnOnce(TEXT("could not prepare all color materials")); return; }
            // Only runtime overrides are copied; the compatible parent already preserves authored values.
            if (auto* Existing = Cast<UMaterialInstanceDynamic>(Current[I])) MID->CopyInterpParameters(Existing);
            Prepared.Add(MID);
        }
        MaterialIndices = MoveTemp(Indices);
        MaterialInstances = MoveTemp(Prepared);
        for (int32 I = 0; I < 4; ++I)
            (I < 2 ? Body.Get() : Arms.Get())->SetMaterial(MaterialIndices[I], MaterialInstances[I]);
    }
    for (UMaterialInstanceDynamic* MID : MaterialInstances) MID->SetVectorParameterValue(SurfaceParameter, Color);
    AppliedSlot = Slot;
}

void UPlayerColorComponent::WarnOnce(const TCHAR* Reason)
{
    if (bWarned) return;
    bWarned = true;
    UE_LOG(LogTemp, Warning, TEXT("Player colors on %s: %s. Existing appearance/effects retained."), *GetNameSafe(GetOwner()), Reason);
}

void UPlayerColorComponent::Unbind()
{
    if (BoundState.IsValid()) BoundState->OnPlayerColorChanged.Remove(ColorHandle);
    ColorHandle.Reset();
    BoundState.Reset();
}

void UPlayerColorComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    Unbind();
    bReady = false;
    MaterialInstances.Reset();
    MaterialIndices.Reset();
    Body = nullptr;
    Arms = nullptr;
    Super::EndPlay(EndPlayReason);
}

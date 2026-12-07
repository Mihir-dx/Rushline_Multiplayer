#include "Player/DSPlayerController.h"
#include "Settings/RushlineMusicSubsystem.h"
#include "Engine/GameInstance.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundBase.h"
#include "UObject/ConstructorHelpers.h"

#include "Game/DS_LobbyGameMode.h"
#include "Game/DS_GameState.h"
#include "Game/DS_GameInstanceSubsystem.h"
#include "Lobby/LobbyState.h"
#include "UI/Lobby/LobbyControlWidget.h"
#include "UI/Settings/RushlineSettingsLauncher.h"
#include "UI/Settings/RushlineSettingsUIConfig.h"
#include "UI/Settings/RushlineTelemetry.h"
#include "Game/DS_MatchGameMode.h"
#include "Blueprint/UserWidget.h"
#include "EngineUtils.h"
#include "HAL/IConsoleManager.h"
#include "GameFramework/Pawn.h"
#include "Engine/LocalPlayer.h"
#include "Player/DSLocalPlayerSubsystem.h"

static TAutoConsoleVariable<int32> CVarMatchTimingDiagnostics(TEXT("ds.MatchTiming.Diagnostics"), 0,
	TEXT("Log match deadlines, monotonic clock estimates and legacy world time once per second."));

void ADSPlayerController::BeginPlay()
{
	Super::BeginPlay();
	
	if (GetNetMode() == NM_Standalone)
		DisableInput(this);
	RefreshLobbyPresentation();
}

ADSPlayerController::ADSPlayerController()
{
#if !UE_SERVER
    if (!IsRunningDedicatedServer())
    {
        static ConstructorHelpers::FObjectFinder<USoundBase> TickSound(TEXT("/Game/Audio/SFX/SFX_PreMatchTick"));
        CountdownTickSound = TickSound.Object;
    }
#endif
	SingleTripTime = 0.f;
	Username = "";
	PlayerSessionId = "";
	LobbyControlWidgetClass = ULobbyControlWidget::StaticClass();
}

void ADSPlayerController::ReceivedPlayer()
{
	Super::ReceivedPlayer();
    if (IsLocalController() && GetNetMode() == NM_Client && GetLocalPlayer())
        if (auto* Local = GetLocalPlayer()->GetSubsystem<UDSLocalPlayerSubsystem>()) Local->PeerConnected();
	RefreshLobbyPresentation();
	if (GetNetMode() == NM_Standalone) return;
	
	if (IsLocalController())
		Server_Ping(GetWorld()->GetTimeSeconds());
}

void ADSPlayerController::OnRep_PlayerState()
{
	Super::OnRep_PlayerState();
	
	if (IsLocalController())
		DisableInput(this);
	RefreshLobbyPresentation();
}

void ADSPlayerController::PostSeamlessTravel()
{
	Super::PostSeamlessTravel();
	// Seamless clients can retain their controller without PreClientTravel.
	// Release the old world's lobby/Settings UI before choosing new presentation.
	RemoveTelemetry();
	RemoveLobbyPresentation();
	
	if (IsLocalController())
	{
		Server_Ping(GetWorld()->GetTimeSeconds());
		DisableInput(this);
	}
	RefreshLobbyPresentation();
}

void ADSPlayerController::ReceivedGameModeClass(TSubclassOf<AGameModeBase> GameModeClass)
{
	// Clients also learn about seamless world changes through the replicated game
	// class. Their old lobby widgets may otherwise outlive the old world.
	if (GameModeClass && !GameModeClass->IsChildOf(ADS_LobbyGameMode::StaticClass()))
		RemoveLobbyPresentation();
	Super::ReceivedGameModeClass(GameModeClass);
	RefreshLobbyPresentation();
}

void ADSPlayerController::SeamlessTravelTo(APlayerController* NewPC)
{
	Super::SeamlessTravelTo(NewPC);
	if (!HasAuthority()) return;
	if (ADSPlayerController* NewDS = Cast<ADSPlayerController>(NewPC))
	{
		NewDS->Username = Username;
		NewDS->PlayerSessionId = PlayerSessionId;
		NewDS->LobbyJoinSequence = LobbyJoinSequence;
		bConnectionTransferred = true;
		if (GetGameInstance())
			if (UDS_GameInstanceSubsystem* Subsystem = GetGameInstance()->GetSubsystem<UDS_GameInstanceSubsystem>())
				Subsystem->TransferConnection(this, NewDS);
	}
}

void ADSPlayerController::Server_RequestLobbyStart_Implementation(int32 ExpectedRevision)
{
	if (ADS_LobbyGameMode* Mode = GetWorld()->GetAuthGameMode<ADS_LobbyGameMode>()) Mode->RequestLobbyStart(this, ExpectedRevision);
}

void ADSPlayerController::Server_RequestLobbyPause_Implementation(int32 ExpectedRevision)
{
	if (ADS_LobbyGameMode* Mode = GetWorld()->GetAuthGameMode<ADS_LobbyGameMode>()) Mode->RequestLobbyPause(this, ExpectedRevision);
}

void ADSPlayerController::Server_RequestLobbyResume_Implementation(int32 ExpectedRevision)
{
	if (ADS_LobbyGameMode* Mode = GetWorld()->GetAuthGameMode<ADS_LobbyGameMode>()) Mode->RequestLobbyResume(this, ExpectedRevision);
}

void ADSPlayerController::Client_LobbyActionRejected_Implementation(const FString& Message)
{
	OnLobbyActionRejected.Broadcast(Message);
}

void ADSPlayerController::RefreshLobbyPresentation()
{
	if (!bAutoShowLobbyControls || !IsLocalController() || !GetLocalPlayer() ||
		!GetWorld() || GetWorld()->bIsTearingDown) return;
	const ADS_GameState* State = GetWorld()->GetGameState<ADS_GameState>();
	if (!State || !State->LobbyState || !State->LobbyState->GetControlState().bIsLobby) return;
	if (LobbyPresentationWorld.Get() != GetWorld()) RemoveLobbyPresentation();
	if (!IsValid(LobbyControlWidget))
	{
		UClass* WidgetClass = LobbyControlWidgetClass ? LobbyControlWidgetClass.Get() : ULobbyControlWidget::StaticClass();
		LobbyControlWidget = CreateWidget<ULobbyControlWidget>(this, WidgetClass);
		if (!LobbyControlWidget) return;
		LobbyControlWidget->AddToViewport(10);
        ShowTelemetry();
        ShowSettingsEntry();
		LobbyPresentationWorld = GetWorld();
		FInputModeGameAndUI InputMode;
		InputMode.SetHideCursorDuringCapture(false);
		SetInputMode(InputMode);
		SetShowMouseCursor(true);
	}
}

void ADSPlayerController::RemoveLobbyPresentation()
{
    RemoveSettingsEntry();
	if (IsValid(LobbyControlWidget))
	{
		LobbyControlWidget->RemoveFromParent();
		if (IsLocalController())
		{
			SetInputMode(FInputModeGameOnly());
			SetShowMouseCursor(false);
		}
	}
	LobbyControlWidget = nullptr;
	LobbyPresentationWorld.Reset();
}

void ADSPlayerController::PreClientTravel(const FString& PendingURL, ETravelType TravelType, bool bIsSeamlessTravel)
{
	ResetMatchTiming();
	RemoveTelemetry();
	RemoveLobbyPresentation();
	Super::PreClientTravel(PendingURL, TravelType, bIsSeamlessTravel);
}

void ADSPlayerController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	ResetMatchTiming();
	RemoveTelemetry();
	RemoveLobbyPresentation();
	Super::EndPlay(EndPlayReason);
}

void ADSPlayerController::Client_SetInputEnabled_Implementation(bool Enabled)
{
    if (IsLocalController() && GetGameInstance())
        if (auto* Music = GetGameInstance()->GetSubsystem<URushlineMusicSubsystem>()) Music->SetMatchPlayable(*GetWorld(), Enabled);
	if (Enabled)
		EnableInput(this);
	else
		DisableInput(this);
}

void ADSPlayerController::Client_TimerUpdated_Implementation(float CountdownTimeLeft, ECountdownTimerType Type) const
{
	OnTimerUpdated.Broadcast(CountdownTimeLeft - SingleTripTime, Type);
}

void ADSPlayerController::Client_TimerStopped_Implementation(float CountdownTimeLeft, ECountdownTimerType Type) const
{
	OnTimerStopped.Broadcast(CountdownTimeLeft - SingleTripTime, Type);
}

void ADSPlayerController::Server_Ping_Implementation(float TimeOfRequest)
{
	Client_Pong(TimeOfRequest);
}

void ADSPlayerController::Client_Pong_Implementation(float TimeOfRequest)
{
	const float RoundTripTime = GetWorld()->GetTimeSeconds() - TimeOfRequest;
	SingleTripTime = RoundTripTime * .5f;
}

void ADSPlayerController::ResetMatchTiming()
{
	MatchTimingState.Reset();
	MatchTimingWorld.Reset();
	MatchPreparationWidget.Reset();
	ClockMatchId.Invalidate();
	ServerClockMatchId.Invalidate();
	MatchClock.Reset(FGuid());
	ClockRequests.Reset();
	NextClockRequestTime = NextTimingLookup = NextReadyReportTime = NextTimingDiagnostic = 0.0;
	LastMatchTimingTick = 0.0;
	LastServerClockRequest = -1.0;
	MatchInputPawn.Reset();
	bMatchInputApplied = false;
}

AMatchTimingState* ADSPlayerController::GetMatchTimingState()
{
	if (MatchTimingWorld.Get() != GetWorld())
	{
		ResetMatchTiming();
		MatchTimingWorld = GetWorld();
	}
	const double Now = FPlatformTime::Seconds();
	if (!MatchTimingState.IsValid() && GetWorld() && Now >= NextTimingLookup)
	{
		NextTimingLookup = Now + 0.1;
		for (TActorIterator<AMatchTimingState> It(GetWorld()); It; ++It)
		{
			MatchTimingState = *It;
			break;
		}
	}
	return MatchTimingState.Get();
}

bool ADSPlayerController::GetMatchServerTime(double& OutSeconds) const
{
	if (!MatchTimingState.IsValid() || MatchTimingState->GetWorld() != GetWorld()) return false;
	const FGuid& CurrentId = MatchTimingState->GetSnapshot().MatchId;
	if (!CurrentId.IsValid()) return false;
	if (HasAuthority()) { OutSeconds = FPlatformTime::Seconds(); return true; }
	if (ClockMatchId != CurrentId || !MatchClock.IsValid()) return false;
	OutSeconds = MatchClock.Now(FPlatformTime::Seconds());
	return true;
}

void ADSPlayerController::SetMatchPreparationWidget(UUserWidget* Widget, bool bReady)
{
	GetMatchTimingState(); // Reset old-world state before recording the new widget.
	if (bReady) MatchPreparationWidget = Widget;
	else if (MatchPreparationWidget.Get() == Widget) MatchPreparationWidget.Reset();
}

void ADSPlayerController::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!IsLocalController()) return;
	AMatchTimingState* State = GetMatchTimingState();
	if (!State || !State->GetSnapshot().MatchId.IsValid()) return;
	const FMatchTimingSnapshot& Snapshot = State->GetSnapshot();
	const double Now = FPlatformTime::Seconds();
	const double FrameGap = LastMatchTimingTick > 0.0 ? Now - LastMatchTimingTick : 0.0;
	LastMatchTimingTick = Now;
	if (ClockMatchId != Snapshot.MatchId)
	{
		CountdownAudio = {};
		ClockMatchId = Snapshot.MatchId;
		MatchClock.Reset(ClockMatchId);
		ClockRequests.Reset();
		NextClockRequestTime = NextReadyReportTime = 0.0;
		bMatchInputApplied = false;
	}
	if (!HasAuthority() && Now >= NextClockRequestTime)
	{
		for (auto It = ClockRequests.CreateIterator(); It; ++It)
			if (Now - It.Value() > 1.0) It.RemoveCurrent();
		const uint32 Id = ++NextClockRequest;
		ClockRequests.Add(Id, Now);
		Server_RequestMatchClock(ClockMatchId, Id);
		NextClockRequestTime = Now + (MatchClock.IsValid() ? 1.0 : 0.2);
	}
	double ServerNow = 0.0;
	const bool bClockReady = GetMatchServerTime(ServerNow);
    if (bClockReady && CountdownTickSound && CountdownTickGain > 0.f && GetLocalPlayer()
        && GetLocalPlayer()->IsPrimaryPlayer() && CountdownAudio.Consume(Snapshot, ServerNow))
    {
        UGameplayStatics::PlaySound2D(this, CountdownTickSound, CountdownTickGain);
    }
	// A disable RPC can precede pawn replication. Apply the phase again to each new pawn.
	const bool bEnableInput = Snapshot.Phase == EMatchStatus::Match && !Snapshot.bPreparationFailed;
	if (!bMatchInputApplied || bMatchInputEnabled != bEnableInput || MatchInputPawn.Get() != GetPawn())
	{
		Client_SetInputEnabled_Implementation(bEnableInput);
		MatchInputPawn = GetPawn();
		bMatchInputEnabled = bEnableInput;
		bMatchInputApplied = true;
	}
	if (bClockReady && Now >= NextReadyReportTime && !Snapshot.bPreparationFailed
		&& Snapshot.Phase == EMatchStatus::WaitingForPlayers && MatchPreparationWidget.IsValid()
		&& MatchPreparationWidget->GetWorld() == GetWorld() && MatchPreparationWidget->IsInViewport()
		&& MatchPreparationWidget->GetOwningPlayer() == this
		&& IsValid(GetPawn()) && GetPawn()->GetController() == this)
	{
		NextReadyReportTime = Now + 0.5;
		Server_ReportMatchReady(Snapshot.MatchId);
		// Keep retrying while waiting: a reliable RPC can arrive before server possession is ready.
	}
	if (bClockReady && CVarMatchTimingDiagnostics.GetValueOnGameThread() && Now >= NextTimingDiagnostic)
	{
		NextTimingDiagnostic = Now + 1.0;
		const AGameStateBase* Legacy = GetWorld()->GetGameState();
		UE_LOG(LogTemp, Log, TEXT("MatchTimingDiagnostic: match=%s phase=%d deadline=%.6f server=%.6f remaining=%.3f shown=%d frameGap=%.3f localMono=%.6f legacyWorld=%.6f rtt=%.3f"),
			*Snapshot.MatchId.ToString(), static_cast<int32>(Snapshot.Phase), Snapshot.Deadline, ServerNow,
			Snapshot.Remaining(ServerNow), FMath::CeilToInt32(Snapshot.Remaining(ServerNow)), FrameGap,
			Now, Legacy ? Legacy->GetServerWorldTimeSeconds() : -1.0, MatchClock.GetRoundTripSeconds());
	}
}

void ADSPlayerController::Server_RequestMatchClock_Implementation(FGuid MatchId, uint32 RequestId)
{
	ADS_MatchGameMode* Mode = GetWorld()->GetAuthGameMode<ADS_MatchGameMode>();
	AMatchTimingState* State = Mode ? Mode->GetMatchTimingState() : nullptr;
	const double Now = FPlatformTime::Seconds();
	if (!State || MatchId != State->GetSnapshot().MatchId || Now - LastServerClockRequest < 0.1) return;
	LastServerClockRequest = Now;
	ServerClockMatchId = MatchId;
	Client_ReceiveMatchClock(MatchId, RequestId, Now);
}

void ADSPlayerController::Client_ReceiveMatchClock_Implementation(FGuid MatchId, uint32 RequestId, double ServerSeconds)
{
	AMatchTimingState* State = GetMatchTimingState();
	const double* SentAt = ClockRequests.Find(RequestId);
	if (!State || !SentAt || MatchId != ClockMatchId || State->GetSnapshot().MatchId != MatchId) return;
	MatchClock.ApplySample(MatchId, *SentAt, FPlatformTime::Seconds(), ServerSeconds);
	ClockRequests.Remove(RequestId);
}

void ADSPlayerController::Server_ReportMatchReady_Implementation(FGuid MatchId)
{
	if (!HasAuthority() || (!IsLocalController() && ServerClockMatchId != MatchId)) return;
	if (ADS_MatchGameMode* Mode = GetWorld()->GetAuthGameMode<ADS_MatchGameMode>())
		Mode->ReportClientReady(this, MatchId);
}


void ADSPlayerController::ShowTelemetry()
{
    if (!IsLocalController() || !GetLocalPlayer()) return;
    if (Telemetry && TelemetryWorld.Get() == GetWorld() && Telemetry->IsInViewport()) return;
    RemoveTelemetry();
    if (auto* Class = GetDefault<URushlineSettingsUIConfig>()->TelemetryClass.LoadSynchronous())
    {
        Telemetry = CreateWidget<URushlineTelemetry>(this, Class);
        if (Telemetry)
        {
            Telemetry->SetVisibility(ESlateVisibility::HitTestInvisible);
            Telemetry->AddToViewport(75);
            TelemetryWorld = GetWorld();
        }
    }
}

void ADSPlayerController::RemoveTelemetry()
{
    if (Telemetry) Telemetry->RemoveFromParent();
    Telemetry = nullptr;
    TelemetryWorld.Reset();
}

void ADSPlayerController::ShowSettingsEntry(bool bMatchMenu)
{
    if (!IsLocalController() || !GetLocalPlayer() || SettingsLauncher) return;
    const auto* Config = GetDefault<URushlineSettingsUIConfig>();
    const auto Class = (bMatchMenu && !Config->MatchLauncherClass.IsNull() ? Config->MatchLauncherClass : Config->LauncherClass).LoadSynchronous();
    if (!Class) { UE_LOG(LogTemp, Error, TEXT("Rushline Settings UI: configure Launcher Class in Project Settings.")); return; }
    SettingsLauncher = CreateWidget<URushlineSettingsLauncher>(this, Class);
    // Lobby and match overlays use the viewport layer, which is always above
    // the per-player layer regardless of a widget's local Z-order.
    if (SettingsLauncher)
    {
        SettingsLauncher->SetIsEnabled(!bSettingsBlockedByRoomDialog);
        SettingsLauncher->AddToViewport(80);
    }
}

void ADSPlayerController::SetSettingsBlockedByRoomDialog(bool bBlocked)
{
    bSettingsBlockedByRoomDialog = bBlocked;
    if (SettingsLauncher) SettingsLauncher->SetIsEnabled(!bBlocked);
}

void ADSPlayerController::RemoveSettingsEntry()
{
    if (SettingsLauncher) SettingsLauncher->RemoveFromParent();
    SettingsLauncher = nullptr;
}

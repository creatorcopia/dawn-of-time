// The Dawn of Time. Copyright (c) 2026 Joseph Sack.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "InputCoreTypes.h"
#include "DawnAnimal.generated.h"

class UAnimSequence;
class UAudioComponent;
class USoundWave;
class UBoxComponent;
class USkeletalMeshComponent;
class APlayerController;
class APawn;
class UDawnGatherSubsystem;
class ADawnSurvival;

UENUM(BlueprintType)
enum class EDawnAnimalState : uint8
{
	Grazing,
	Resting,
	Alert,
	Dead,
	Gone,
	Rising,
	Settling,
	Fleeing,
	Stunned,
	Winded,
	Dying,
	FacingThreat,
	Bracing,
	Charging,
	Chasing
};

/**
 * A grazing animal that bolts when approached and can turn on a persistent pursuer.
 */
UCLASS()
class DAWNOFTIME_API ADawnAnimal : public AActor
{
	GENERATED_BODY()

public:
	ADawnAnimal();
	virtual void Tick(float DeltaSeconds) override;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Dawn|Animal")
	TObjectPtr<UBoxComponent> Body;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Dawn|Animal")
	TObjectPtr<USkeletalMeshComponent> Mesh;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn|Animal")
	TObjectPtr<UAnimSequence> IdleAnim;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn|Animal")
	TObjectPtr<UAnimSequence> LyingAnim;

	/** Plays from lying to standing. Played in reverse when settling down. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn|Animal")
	TObjectPtr<UAnimSequence> RiseAnim;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn|Animal")
	TObjectPtr<UAnimSequence> TurnAnim;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn|Animal")
	TObjectPtr<UAnimSequence> DieAnim;

	/** Looping walk cycle. Built for WalkAnimSpeed cm/s of ground speed. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn|Animal")
	TObjectPtr<UAnimSequence> WalkAnim;

	/** Looping run cycle. Built for RunAnimSpeed cm/s of ground speed. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn|Animal")
	TObjectPtr<UAnimSequence> RunAnim;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn|Animal")
	FString AnimalName = TEXT("buffalo");

	/** Spear hits needed to bring it down. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn|Animal")
	int32 HitsToKill = 2;

	/** It notices you inside this distance (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn|Animal")
	float AlertRadius = 900.f;

	/** Shows hunting guidance inside this distance from its centre (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn|Animal")
	float StrikeRadius = 330.f;

	/** Maximum distance from the player to the near side of the animal to start a thrust (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn|Animal")
	float ThrustReach = 115.f;

	/** Degrees per second it turns to face you. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn|Animal")
	float TurnRate = 55.f;

	/** Rotation between the mesh's forward direction and the actor's. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn|Animal")
	float MeshYawOffset = -90.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn|Animal")
	int32 MeatYield = 3;

	/** Ground speed (cm/s) the walk and run clips were authored for; their play rate scales with the real speed. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn|Animal|Flee")
	float WalkAnimSpeed = 109.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn|Animal|Flee")
	float RunAnimSpeed = 630.f;

	/** Duration of the initial burst before slowing to a walk. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn|Animal|Flee")
	float FleeRunSeconds = 1.3f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn|Animal|Flee")
	float FleeWalkSeconds = 3.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn|Animal|Flee")
	float RunSpeed = 630.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn|Animal|Flee")
	float WalkSpeed = 109.f;

	/** Outer boundary (cm) for escape and pursuit, keeping the animal off the ridge. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn|Animal|Flee")
	float MaxRoamRadius = 4300.f;

	/** After the first jab it reels on the spot this long (seconds). A second jab now kills it. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn|Animal|Flee")
	float StunSeconds = 1.6f;

	/** After each run it stands winded this long (seconds) before it can bolt again. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn|Animal|Flee")
	float WindedSeconds = 3.5f;

	/** Approach distance in cm that spooks the animal. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn|Animal|Flee")
	float FleeTriggerRadius = 800.f;

	/** Crowding a buffalo can provoke it even before it finishes its escape. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn|Animal|Chase", meta = (ClampMin = "0"))
	float ProvokeRadius = 500.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn|Animal|Chase", meta = (ClampMin = "0"))
	float ChaseSeconds = 10.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn|Animal|Chase", meta = (ClampMin = "0"))
	float ChaseEscapeRadius = 2000.f;

	UPROPERTY(EditAnywhere, Category = "Dawn|Animal|Charge", meta = (ClampMin = "0.25"))
	float ChargeWarningSeconds = 0.95f;

	UPROPERTY(EditAnywhere, Category = "Dawn|Animal|Charge", meta = (ClampMin = "0"))
	float ChargeDamage = 30.f;

	/** The killed animal staggers on this long (seconds) before it collapses. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn|Animal|Flee")
	float DyingStumbleSeconds = 1.1f;

	/** Flip to -1 if the head drops the wrong way in the death stagger. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn|Animal|Flee")
	float NoseTiltSign = 1.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn|Animal")
	FKey ActionKey = EKeys::E;

	/** Seconds after harvesting before a new animal appears here. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn|Animal")
	float RespawnSeconds = 300.f;

	UPROPERTY(Transient, BlueprintReadOnly, Category = "Dawn|Animal")
	EDawnAnimalState State = EDawnAnimalState::Grazing;

	UPROPERTY(Transient, BlueprintReadOnly, Category = "Dawn|Animal")
	FString PromptText;

	/** Testing helper: one spear hit. */
	UFUNCTION(BlueprintCallable, Category = "Dawn|Animal")
	void TakeSpearHit();

	bool IntersectsSpear(const FVector& From, const FVector& To) const;
	bool IsFinalHit() const { return Hits + 1 >= HitsToKill; }
	bool CanHarvest() const;
	bool CompleteHarvest();
	FVector HarvestPoint(double Side) const;
	FTransform CutSurface(double Side) const;
	void RevealCut(double Side, float Amount);

protected:
	virtual void BeginPlay() override;

private:
	void TickIdleVoice(float DeltaSeconds);
	void TickWarning(float Distance, float DeltaSeconds);
	void PlayChargeVoice(bool bImpact);
	void PlayInjuryVoice();
	UPROPERTY() TObjectPtr<UAudioComponent> InjuryVoice;
	UPROPERTY() TArray<TObjectPtr<USoundWave>> InjurySounds;
	TArray<int32> RemainingInjuries;
	int32 LastInjury = INDEX_NONE;
	float InjuryPitch = 1.f;
	UPROPERTY() TObjectPtr<UAudioComponent> ChargeVoice;
	UPROPERTY() TArray<TObjectPtr<USoundWave>> ChargeSounds;
	int32 LastBrace = INDEX_NONE;
	int32 LastImpact = INDEX_NONE;
	float ChargeVoiceTime = 0.f;
	float ChargeVoicePitch = 1.f;
	bool bImpactVoice = false;
	UPROPERTY() TObjectPtr<UAudioComponent> WarningVoice;
	UPROPERTY() TArray<TObjectPtr<USoundWave>> WarningSounds;
	int32 LastWarning = INDEX_NONE;
	float WarningTime = 0.f;
	float WarningPitch = 1.f;
	float TimeClear = 0.f;
	bool bThreatNoticed = false;
	UPROPERTY() TObjectPtr<UAudioComponent> IdleVoice;
	UPROPERTY() TArray<TObjectPtr<USoundWave>> IdleSounds;
	int32 LastIdleSound = INDEX_NONE;
	float IdleDelay = 0.f;
	float VoiceTime = 0.f;
	float VoicePitch = 1.f;
	void PlayClip(UAnimSequence* Anim, bool bLooping);
	void SetState(EDawnAnimalState NewState);
	void StartPostureChange(bool bStandUp);
	bool UpdatePosture(bool bAlert);
	void Respawn();
	void StartFlee(const FVector& AwayFrom);
	void TickFlee(float DeltaSeconds, bool bBraking = false);
	float FleeSpeed = 0.f;
	void StartPursuit(const APawn& Player);
	void TickPursuit(APawn& Player, float DeltaSeconds);
	void TickDefense(APawn& Player, float DeltaSeconds);
	bool CanSeePlayer(const APawn& Player) const;
	bool HasChargeLane(const APawn& Player) const;
	bool HasGroundAhead(const FVector& Point) const;
	void PlayGait(float Speed);
	void TickHooves(float Phase, float Speed, bool bRunning, bool bPivot = false);
	UPROPERTY() TArray<TObjectPtr<UAudioComponent>> HoofVoices;
	UPROPERTY() TArray<TObjectPtr<USoundWave>> WalkImpacts;
	UPROPERTY() TArray<TObjectPtr<USoundWave>> RunImpacts;
	int32 LastWalkImpact = INDEX_NONE;
	int32 LastRunImpact = INDEX_NONE;
	float PreviousHoofPhase = 0.f;
	void PlayTurn(float DeltaSeconds);
	float Steer(float Error, float MaxRate, float DeltaSeconds);
	float YawVelocity = 0.f;
	bool bSteered = false;
	bool bWasPivoting = false;
	void SetHeadPitch(float Degrees);
	void StartStun();
	void StartWinded(bool bContact = false);
	void StartDying();
	void TickStun(float DeltaSeconds);
	void TickWinded(float DeltaSeconds);
	void TickDying(float DeltaSeconds);
	void TickCollapse();
	UPROPERTY() TObjectPtr<UAudioComponent> DeathVoice;
	UPROPERTY() TObjectPtr<UAudioComponent> LandingAudio;
	UPROPERTY() TArray<TObjectPtr<USoundWave>> DyingSounds;
	UPROPERTY() TArray<TObjectPtr<USoundWave>> LastBreaths;
	int32 LastGroan = INDEX_NONE;
	bool bLandingPending = false;
	void ApplyTilt(float Nose, float Lean);
	void FollowGround(float DeltaSeconds);
	void UpdateStrikePrompt(APlayerController* PC, APawn* Player, UDawnGatherSubsystem* Gather, float Dist);
	bool CanThrustFrom(const FVector& PlayerLocation) const;

	int32 Hits = 0;
	float StateTimer = 0.f;
	FRotator HomeRotation;
	FVector HomeLocation = FVector::ZeroVector;
	FVector FleeDirection = FVector::ForwardVector;
	float FleeTimer = 0.f;
	TOptional<double> LastGroundTarget;
	float DefendUntil = -1.f;
	FVector LastSeenPlayer = FVector::ZeroVector;
	float LostSightSeconds = 0.f;
	float PursuitSpeed = 0.f;
	float BlockedSeconds = 0.f;
	float DetourSide = 0.f;
	float ChargeDistance = 0.f;
	float ChargeTravel = 0.f;
	float FollowThrough = 0.f;
	float ContactSide = 0.f;
	FVector NormalBodyExtent = FVector::ZeroVector;
	bool bShortBody = false;
	TWeakObjectPtr<ADawnSurvival> Survival;
	float StateClock = 0.f;
	float DyingSpeed = 0.f;
	UPROPERTY() TObjectPtr<UAnimSequence> CurrentAnim;
	UPROPERTY() TObjectPtr<UBoxComponent> FallenBody;
	UPROPERTY() TObjectPtr<class UStaticMeshComponent> CutMark;
	FTimerHandle RespawnTimer;
};

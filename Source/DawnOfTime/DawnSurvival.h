// The Dawn of Time. Copyright (c) 2026 Joseph Sack.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "DawnSurvival.generated.h"

class ADawnDayNight;
class USkeletalMeshComponent;
class UMaterialInstanceDynamic;
class UNiagaraComponent;
class USoundBase;
class UAudioComponent;

/** Body warmth: drains slowly by day, faster at night, refills beside a lit fire. */
UCLASS()
class DAWNOFTIME_API ADawnSurvival : public AActor
{
	GENERATED_BODY()

public:
	ADawnSurvival();
	virtual void Tick(float DeltaSeconds) override;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn")
	float Warmth = 100.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn")
	float MaxWarmth = 100.f;

	/** Warmth lost per second in daylight and at night. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn")
	float DayDrain = 0.15f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn")
	float NightDrain = 0.6f;

	/** Warmth gained per second near a lit fire. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn")
	float FireGain = 5.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn")
	float FireRadius = 650.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn")
	float Health = 100.f;

	/** Health lost per second while freezing, and regained per second once warm again. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn")
	float FreezeDamage = 2.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn")
	float HealRate = 1.f;

	/** Walk speed multiplier while freezing. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn")
	float FrozenSpeedScale = 0.5f;

	/** Warmth you wake up with after collapsing. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn")
	float RespawnWarmth = 60.f;

	/** Health lost per second per burning body spot is Weight * BurnDamage (limbs 2.5, torso 4, head 5 at 1.0). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn|Burns")
	float BurnDamage = 1.f;

	/** One short vocal reaction when the garment first catches fire. */
	UPROPERTY(EditAnywhere, Category = "Dawn|Burns")
	TObjectPtr<USoundBase> IgnitionCry;

	/** How fast skin darkens while in the flame (1 / seconds to full). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn|Burns")
	float BurnBuildRate = 0.45f;

	/** Seconds after leaving a flame before the body starts healing again. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn|Burns")
	float HealDelayAfterBurn = 3.f;

	/** Seconds for a fully burned patch of skin to fade away (real time). Clothes, boots and hair never recover. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn|Burns")
	float SkinHealSeconds = 300.f;

	/** How fast cloth and boots char while touching a flame (1 / seconds to full). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn|Burns")
	float ClothCharRate = 0.35f;

	/** Ignition per second for hide at the very edge of the flames (1 = catches fire). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn|Burns")
	float IgniteEdgeRate = 0.57f;

	/** Ignition per second for hide in the heart of the fire. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn|Burns")
	float IgniteCoreRate = 2.f;

	/** Seconds the clothes keep burning after he leaves the flames. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn|Burns")
	float OnFireSeconds = 6.f;

	/** Extra health lost per second while the clothes are on fire. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn|Burns")
	float OnFireDamage = 4.f;

	UFUNCTION(BlueprintPure, Category = "Dawn")
	bool IsNearFire() const { return bNearFire; }

	UFUNCTION(BlueprintPure, Category = "Dawn")
	bool IsBurning() const { return bBurning; }

	UFUNCTION(BlueprintPure, Category = "Dawn")
	bool IsOnFire() const { return bOnFire; }

	bool IsDying() const { return bDying; }
	void ApplyBuffaloImpact(ACharacter& Player, FVector Heading, float Speed, float Offset, float Damage);

	static constexpr int32 NumSpots = 18;

private:
	float UpdateBurns(APawn& Player, float DeltaSeconds);
	void StartDeath(APawn& Player, FVector Impact = FVector::ZeroVector);
	struct FFallDrive
	{
		FName Joint;
		float Spring, Damping, MaxForce;
	};
	TArray<FFallDrive, TInlineAllocator<16>> SavedFallDrives;
	void MarkHornStrike(ACharacter& Player, const FVector& Incoming, float Side);
	void PlayImpactVoice(bool bHorn, float Strength);
	void PlayReaction(USkeletalMeshComponent& Body, USoundBase* Sound, float Volume, int32 Take = INDEX_NONE);
	UPROPERTY(Transient) TObjectPtr<UAudioComponent> ReactionVoice;
	UPROPERTY() TArray<TObjectPtr<USoundBase>> HitVoices;
	int32 LastReaction[3] = {INDEX_NONE, INDEX_NONE, INDEX_NONE};
	struct FStain
	{
		FVector Position = FVector::ZeroVector;
		float Start = -100.f;
	};
	FStain Stains[2];
	int32 NextStain = 0;
	bool bHasStains = false;
	void TickDeath(APawn& Player, float DeltaSeconds);
	void FindMeshes(APawn& Player);
	void BuildSpots();
	void ApplyBurnMarks();
	void ApplyHair();
	void SetFlames(bool bOn);
	void ClearBurns();
	bool bBurning = false;
	bool bOnFire = false;
	bool bSpotsReady = false;
	bool bMarksDirty = false;
	float FireLeft = 0.f;
	float LastBurnTime = -100.f;
	float LastImpactTime = -100.f;
	bool bDying = false;
	bool bBuffaloDeath = false;
	float LastApplyTime = -100.f;
	float HairSinge = 0.f;
	float Burn[NumSpots] = {};
	float Cloth[NumSpots] = {};
	float Ignite[NumSpots] = {};
	FVector SpotRef[NumSpots];
	TWeakObjectPtr<USkeletalMeshComponent> BodyMesh;
	TWeakObjectPtr<USkeletalMeshComponent> FaceMesh;
	TWeakObjectPtr<USkeletalMeshComponent> OutfitMesh;
	TWeakObjectPtr<USkeletalMeshComponent> BootMesh;
	TArray<TWeakObjectPtr<UPrimitiveComponent>> HairParts;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> SkinMaterial;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> ClothMaterial;
	UPROPERTY(Transient) TArray<TObjectPtr<UNiagaraComponent>> BodyFlames;
	UPROPERTY() TObjectPtr<ADawnDayNight> DayNight;
	bool bNearFire = false;
	bool bHaveStart = false;
	bool bSlowed = false;
	float BaseWalkSpeed = 0.f;
	FVector StartLocation = FVector::ZeroVector;
	FRotator StartRotation = FRotator::ZeroRotator;
};

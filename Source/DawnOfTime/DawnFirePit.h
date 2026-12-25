// The Dawn of Time. Copyright (c) 2026 Joseph Sack.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "InputCoreTypes.h"
#include "DawnFirePit.generated.h"

class ULightComponent;
class UAudioComponent;
class USceneComponent;
class UStaticMesh;
class UStaticMeshComponent;
class UMaterialInstanceDynamic;
class UDawnGatherSubsystem;
class ADawnStick;

/** An unlit hearth can hold grass and wood with or without an ornamental stone rim. */
UCLASS()
class DAWNOFTIME_API ADawnFirePit : public AActor
{
	GENERATED_BODY()

public:
	ADawnFirePit();
	static constexpr int32 RingSize = 6;
	static ADawnFirePit* StartSite(APawn& Builder, FString& Reason);
	bool CanAddStone() const { return !bLit && bPlayerBuilt && StonesPlaced < RingSize; }
	bool CanLayGrass() const { return !bLit && !GrassBed; }
	bool IsUnusedSite() const { return bPlayerBuilt && !StonesPlaced && CanLayGrass() && !PreparedSticks; }
	bool LayGrass(UStaticMeshComponent& Grass);
	int32 ChooseStoneSlot(const FVector& From) const;
	FVector StonePoint(int32 Slot) const { return RingPoints[Slot]; }
	bool PlaceStone(int32 Slot, ADawnStick& Stone);
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category = "Dawn")
	int32 StonesPlaced = 0;
	virtual void Tick(float DeltaSeconds) override;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn")
	int32 SticksNeeded = 5;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn")
	float InteractRadius = 260.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn")
	FName FireTag = TEXT("CampfireFX");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn")
	FKey LightKey = EKeys::E;

	/** Seconds of fire each stick is worth. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn")
	float StickBurnSeconds = 60.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn")
	float MaxFuelSeconds = 600.f;

	/** Below this many seconds of fuel the fire visibly shrinks. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn")
	float LowFuelSeconds = 90.f;

	/** Loudness of the crackle at full strength. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Fire")
	float FireVolume = 1.4f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Dawn")
	bool bLit = false;

	/** Seconds of fire left. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn")
	float Fuel = 0.f;

	/** What the HUD should show while the player stands at this pit; empty when out of range. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category = "Dawn")
	FString PromptText;

	UFUNCTION(BlueprintCallable, Category = "Dawn")
	void LightFire();

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn|Cooking", meta = (ClampMin = "0.1"))
	float RoastSeconds = 8.f;

	bool HasRoast() const { return RoastRemaining.IsSet(); }
	float GetRoastRemaining() const { return RoastRemaining.Get(0.f); }
	void StartRoast(UDawnGatherSubsystem& Gather);
	void CollectRoast(UDawnGatherSubsystem& Gather);
	FVector GetRoastPoint() const;
	void SetRoastGrip(TOptional<FVector> Grip, float Roll = 0.f);
	bool CanPlaceStick() const;
	bool ReadyForSpark() const { return GrassBed && !bLit && PreparedSticks >= SticksNeeded; }
	void AddTinderShaving(const FVector& Point);
	void StrikeSpark(const FVector& Point);
	UPROPERTY() TObjectPtr<class UNiagaraSystem> SparkEffect;
	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> Tinder;

	/** Flame size at full strength; the damage volume shrinks with the fire as fuel runs low. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn|Burns")
	float FlameRadius = 34.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn|Burns")
	float FlameHeight = 85.f;

	/** The small volume that actually burns. Empty while the pit is unlit or out of fuel. */
	bool GetFlameVolume(FVector& Center, float& Radius, float& Height) const;
	FTransform GetBranchRest(UStaticMeshComponent& Mesh, const FQuat& InHand, const FVector& Approach, FVector& Outward) const;
	bool PlaceStick(ADawnStick& Stick, const FVector& Outward);

private:
	bool bPlayerBuilt = false;
	FVector RingPoints[RingSize] = {};
	bool Occupied[RingSize] = {};
	UPROPERTY(Transient) TArray<TObjectPtr<UStaticMeshComponent>> Rim;
	void CreateLocalFire();
	void GatherFireParts();
	void SetFireOn(bool bOn);
	float FireStrength() const;
	void ApplyStrength();
	void UpdateRoastVisuals();
	static FString Clock(float Seconds);

	bool bPrimed = false;
	TOptional<float> RoastRemaining;
	TOptional<FVector> RoastGrip;
	float RoastRoll = 0.f;
	int32 PreparedSticks = 0;
	TArray<TWeakObjectPtr<ADawnStick>> PlacedSticks;

	UPROPERTY(VisibleAnywhere, Category = "Dawn|Cooking")
	TObjectPtr<UStaticMeshComponent> RoastSkewer;
	UPROPERTY(VisibleAnywhere, Category = "Dawn|Cooking")
	TObjectPtr<UStaticMeshComponent> RoastMeat;
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> RoastMaterial;

	UPROPERTY(VisibleAnywhere, Category = "Dawn")
	TObjectPtr<USceneComponent> Root;

	UPROPERTY()
	TObjectPtr<UStaticMesh> BranchMesh;

	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> GrassBed;
	float GrassBurnTime = 0.f;
	FVector WoodDirection = FVector::ForwardVector;
	TArray<int32> WoodSlots;
	int32 NextWoodSlot() const;

	TArray<TWeakObjectPtr<ULightComponent>> Lights;
	TArray<float> LightBase;
	TArray<TWeakObjectPtr<USceneComponent>> Effects;
	TArray<FVector> EffectBase;
	TArray<TWeakObjectPtr<UAudioComponent>> Sounds;
};

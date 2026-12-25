// The Dawn of Time. Copyright (c) 2026 Joseph Sack.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "DawnBlood.generated.h"

class UStaticMeshComponent;
class UInstancedStaticMeshComponent;
class UMaterialInterface;

/**
 * Runtime blood for hunting and harvesting. One of these lives in the level; the animal and
 * the harvest scene hand it positions. Pools spread under a fresh kill, drips fall from the cut
 * and leave spatter on the ground, and everything belonging to an animal is cleared when it respawns.
 */
UCLASS()
class DAWNOFTIME_API ADawnBlood : public AActor
{
	GENERATED_BODY()

public:
	ADawnBlood();
	virtual void Tick(float DeltaSeconds) override;

	static ADawnBlood* Get(UWorld* World);
	static UMaterialInterface* BloodMaterial(UObject* Outer);

	/** Starts (once per owner) a pool that spreads to Radius over GrowSeconds around Center. */
	void BeginPool(const AActor* Source, const FVector& Center, float Radius, float GrowSeconds);
	/** A drop of blood falling from Start. It splashes where it lands. */
	void AddDrip(const AActor* Source, const FVector& Start, const FVector& Velocity);
	void AddSpot(const AActor* Source, const FVector& Ground, float Radius);
	void ClearFor(const AActor* Source);

private:
	struct FPool { TWeakObjectPtr<const AActor> Owner; FVector Center; float Radius; float Grow; float Age; int32 First; };
	struct FDrip { TWeakObjectPtr<const AActor> Owner; FVector Position; FVector Velocity; int32 Index; };
	struct FSpot { TWeakObjectPtr<const AActor> Owner; };

	bool Ground(const FVector& Near, FVector& Point, FVector& Normal, const AActor* Ignore) const;
	void Rebuild();

	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Discs;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Drops;
	UPROPERTY() TObjectPtr<UMaterialInterface> Material;

	TArray<FPool> Pools;
	TArray<FDrip> Falling;
	TArray<TPair<TWeakObjectPtr<const AActor>, FTransform>> Spots;
	bool bDirty = false;
};

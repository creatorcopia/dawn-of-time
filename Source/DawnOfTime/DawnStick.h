// The Dawn of Time. Copyright (c) 2026 Joseph Sack.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "DawnStick.generated.h"

class USphereComponent;
class UBoxComponent;

UENUM(BlueprintType)
enum class EDawnItem : uint8
{
	Stick,
	Stone
};
class UStaticMeshComponent;

/** Something lying on the ground (a stick or a stone). Remains on the ground until a hand reaches it. */
UCLASS()
class DAWNOFTIME_API ADawnStick : public AActor
{
	GENERATED_BODY()

public:
	ADawnStick();

	/** Material represented by the visible mesh. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn")
	EDawnItem ItemType = EDawnItem::Stick;

	bool IsAvailable() const { return !bCollected && !IsHidden(); }
	UStaticMeshComponent* GetItemMesh() const { return Mesh; }
	bool HasOakHandholds() const;
	void TakeIntoHand(USceneComponent* Body, FName Socket);
	void PlaceOnGround();
	void Toss(const FVector& Velocity, const FVector& Spin);
	void Consume();
protected:
	virtual void BeginPlay() override;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Dawn")
	TObjectPtr<USphereComponent> PickupSphere;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Dawn")
	TObjectPtr<UStaticMeshComponent> Mesh;

	/** Seconds before a picked-up stick grows back in the same spot. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn")
	float RespawnSeconds = 120.f;

	void Respawn();
	void CheckLanding();
	UPROPERTY(Transient) TObjectPtr<UBoxComponent> FlightBody;
	FTimerHandle LandingTimer;
	FTimerHandle RespawnTimer;

	UPROPERTY()
	TArray<TObjectPtr<UStaticMesh>> BranchShapes;
	FTransform GroundTransform;
	bool bCollected = false;
};

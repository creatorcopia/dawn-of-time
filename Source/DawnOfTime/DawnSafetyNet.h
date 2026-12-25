// The Dawn of Time. Copyright (c) 2026 Joseph Sack.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "DawnSafetyNet.generated.h"

/** If the player ever falls below KillHeight, put them back where they started instead of falling forever. */
UCLASS()
class DAWNOFTIME_API ADawnSafetyNet : public AActor
{
	GENERATED_BODY()

public:
	ADawnSafetyNet();
	virtual void Tick(float DeltaSeconds) override;

	/** World height (cm) below which the player is rescued. The ground sits at 0. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn")
	float KillHeight = -800.f;

private:
	void CheckRockGap(ACharacter& Character, float DeltaSeconds);
	float UnsupportedSeconds = 0.f;
	float NormalRadius = 0.f;

	bool bHaveStart = false;
	FVector StartLocation = FVector::ZeroVector;
	FRotator StartRotation = FRotator::ZeroRotator;
};

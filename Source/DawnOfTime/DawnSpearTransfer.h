// The Dawn of Time. Copyright (c) 2026 Joseph Sack.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include "CoreMinimal.h"

struct FDawnSpearTransferPose
{
	FTransform Grip = FTransform::Identity;
	FVector GroundOffset = FVector::ZeroVector;
	float Bend = 0.f;
	float Reach = 0.f;
	float Fingers = 0.f;
	int32 Side = 0;
	bool bMaterial = false;
	bool bStick = false;
	bool bBraceFreeHand = false;
	bool bFollowForearm = false;
	bool bWorkGrip = false;
	bool bFirewood = false;
};

struct FDawnSpearHandoffPose
{
	FDawnSpearTransferPose Hands[2];
};

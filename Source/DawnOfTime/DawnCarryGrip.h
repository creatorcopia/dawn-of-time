// The Dawn of Time. Copyright (c) 2026 Joseph Sack.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include "CoreMinimal.h"

namespace DawnCarryGrip
{
	inline const FName Bones[] = {TEXT("index_01_r"), TEXT("index_03_r"), TEXT("pinky_01_r"), TEXT("pinky_03_r"), TEXT("middle_01_r"), TEXT("hand_r")};
	inline const FName LeftBones[] = {TEXT("index_01_l"), TEXT("index_03_l"), TEXT("pinky_01_l"), TEXT("pinky_03_l"), TEXT("middle_01_l"), TEXT("hand_l")};
	inline const auto& ForSide(int32 Side) { return Side == 0 ? Bones : LeftBones; }
	inline double AlongShaft(int32 Side) { return Side == 0 ? 0.0 : 24.0; }

	inline FTransform AtHand(const FTransform& Spear, int32 Side)
	{
		FTransform Grip = Spear;
		Grip.AddToTranslation(Spear.GetRotation().GetUpVector() * AlongShaft(Side));
		return Grip;
	}

	// Fit through the opening in the skinned hand. X points toward the knuckles,
	// Y runs from index to pinky, and the palm normal mirrors between hands.
	inline FTransform StickFrame(const FTransform& Frame, int32 Side)
	{
		const double Mirror = Side == 0 ? 1. : -1.;
		const FVector Center = Frame.TransformPosition(FVector(-2.02, 0., -0.34 * Mirror));
		const FVector Along = Frame.TransformVectorNoScale(FVector(-0.045, 1., -0.19 * Mirror));
		return FTransform(FRotationMatrix::MakeFromYX(Along, Frame.GetRotation().GetForwardVector()).ToQuat(), Center);
	}

	// In each curled finger the first and last joints are on opposite sides of the wood.
	// Y runs down the handle, X runs from the wrist toward the knuckles.
	inline FTransform Frame(const FVector (&Points)[UE_ARRAY_COUNT(Bones)])
	{
		const FVector Index = (Points[0] + Points[1]) * 0.5;
		const FVector Pinky = (Points[2] + Points[3]) * 0.5;
		return FTransform(FRotationMatrix::MakeFromYX(Pinky - Index, Points[4] - Points[5]).ToQuat(),
			(Index + Pinky) * 0.5);
	}
}



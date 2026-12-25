// The Dawn of Time. Copyright (c) 2026 Joseph Sack.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include "Animation/AnimSingleNodeInstance.h"
#include "DawnBuffaloAnimInstance.generated.h"

/** Game-thread steering and vocal cues sampled by the buffalo animation proxy. */
UCLASS(Transient)
class UDawnBuffaloAnimInstance : public UAnimSingleNodeInstance
{
	GENERATED_BODY()

public:
	float HeadPitch = 0.f;
	float MuzzlePitch = 0.f;
	float WarningPulse = 0.f;
	float LookYaw = 0.f;
	float TurnVelocity = 0.f;
	float GroundSpeed = 0.f;
	bool bPivot = false;
	float PivotPhase = 0.f;
	float PivotSweep = 0.f;
	float Brace = 0.f;

protected:
	virtual FAnimInstanceProxy* CreateAnimInstanceProxy() override;
};

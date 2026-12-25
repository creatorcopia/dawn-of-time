// The Dawn of Time. Copyright (c) 2026 Joseph Sack.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "DawnHUD.generated.h"

/** The in-game HUD: warmth and health bars, stick count, clock, fire prompt and fading messages. */
UCLASS()
class DAWNOFTIME_API ADawnHUD : public AHUD
{
	GENERATED_BODY()

public:
	virtual void DrawHUD() override;

private:
	void DrawPanel(float X, float Y, float W, float H, float Alpha = 0.45f);
	void DrawBar(float X, float Y, float W, float H, float Fraction, const FLinearColor& Fill);
	void DrawLabel(const FString& Text, float X, float Y, const FLinearColor& Color, float Scale, bool bCenter = false, bool bRight = false);
	float UI = 1.f;
};

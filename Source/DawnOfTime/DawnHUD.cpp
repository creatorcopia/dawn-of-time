// The Dawn of Time. Copyright (c) 2026 Joseph Sack.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "DawnHUD.h"
#include "DawnDayNight.h"
#include "DawnFirePit.h"
#include "DawnGatherSubsystem.h"
#include "DawnSurvival.h"
#include "DawnCrafting.h"
#include "DawnAnimal.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/Font.h"
#include "EngineUtils.h"

// Placeholder HUD: one knob to make every piece of text bigger or smaller.
static constexpr float TextBoost = 1.7f;

void ADawnHUD::DrawPanel(float X, float Y, float W, float H, float Alpha)
{
	DrawRect(FLinearColor(0.f, 0.f, 0.f, Alpha), X, Y, W, H);
}

void ADawnHUD::DrawBar(float X, float Y, float W, float H, float Fraction, const FLinearColor& Fill)
{
	DrawRect(FLinearColor(0.f, 0.f, 0.f, 0.55f), X, Y, W, H);
	DrawRect(Fill, X + 2.f, Y + 2.f, (W - 4.f) * FMath::Clamp(Fraction, 0.f, 1.f), H - 4.f);
}

void ADawnHUD::DrawLabel(const FString& Text, float X, float Y, const FLinearColor& Color, float Scale, bool bCenter, bool bRight)
{
	UFont* Font = GEngine->GetLargeFont();
	float W = 0.f, H = 0.f;
	GetTextSize(Text, W, H, Font, Scale * UI * TextBoost);
	const float DrawX = bCenter ? X - W * 0.5f : (bRight ? X - W : X);
	// Soft shadow keeps text readable on bright snow, sky or fire.
	DrawText(Text, FLinearColor(0.f, 0.f, 0.f, Color.A * 0.8f), DrawX + 1.5f * UI, Y + 1.5f * UI, Font, Scale * UI * TextBoost);
	DrawText(Text, Color, DrawX, Y, Font, Scale * UI * TextBoost);
}

void ADawnHUD::DrawHUD()
{
	Super::DrawHUD();
	if (!Canvas || !GetWorld())
	{
		return;
	}
	const float SW = Canvas->ClipX;
	const float SH = Canvas->ClipY;
	UI = FMath::Max(0.9f, SH / 900.f);
	const float Pad = 28.f * UI;

	ADawnSurvival* Survival = nullptr;
	for (TActorIterator<ADawnSurvival> It(GetWorld()); It; ++It) { Survival = *It; break; }
	ADawnDayNight* DayNight = nullptr;
	for (TActorIterator<ADawnDayNight> It(GetWorld()); It; ++It) { DayNight = *It; break; }
	UDawnGatherSubsystem* Gather = GetWorld()->GetSubsystem<UDawnGatherSubsystem>();
	TActorIterator<ADawnCrafting> Craft(GetWorld());
	if (Craft && Craft->InCloseup()) { return; }

	// Bottom left: warmth, health, sticks.
	if (Survival)
	{
		const float BarW = 340.f * UI;
		const float BarH = 20.f * UI;
		const float PanelH = 212.f * UI + 82.f * UI;
		const float PX = Pad;
		const float PY = SH - Pad - PanelH;
		DrawPanel(PX, PY, BarW + 32.f * UI, PanelH);

		const float W = Survival->Warmth / FMath::Max(1.f, Survival->MaxWarmth);
		const FLinearColor Cold(0.45f, 0.7f, 1.f, 1.f);
		const FLinearColor Warm(1.f, 0.55f, 0.18f, 1.f);
		const FLinearColor WarmthColor = FLinearColor::LerpUsingHSV(Cold, Warm, W);
		FString WarmthLabel = TEXT("WARMTH");
		if (Survival->IsNearFire()) { WarmthLabel += TEXT("   warming by the fire"); }
		else if (Survival->Warmth <= 0.f) { WarmthLabel += TEXT("   freezing"); }
		else if (W < 0.3f) { WarmthLabel += TEXT("   getting cold"); }
		float Y = PY + 12.f * UI;
		DrawLabel(WarmthLabel, PX + 16.f * UI, Y, FLinearColor(0.92f, 0.9f, 0.86f, 0.95f), 0.85f);
		Y += 44.f * UI;
		DrawBar(PX + 16.f * UI, Y, BarW, BarH, W, WarmthColor);
		Y += BarH + 10.f * UI;

		{
			FString HealthLabel = TEXT("HEALTH");
			if (Survival->IsOnFire()) { HealthLabel += TEXT("   ON FIRE"); }
			else if (Survival->IsBurning()) { HealthLabel += TEXT("   burning"); }
			else if (Survival->Warmth <= 0.f) { HealthLabel += TEXT("   freezing"); }
			DrawLabel(HealthLabel, PX + 16.f * UI, Y, FLinearColor(0.92f, 0.9f, 0.86f, 0.95f), 0.85f);
			Y += 44.f * UI;
			DrawBar(PX + 16.f * UI, Y, BarW, BarH, Survival->Health / 100.f, FLinearColor(0.85f, 0.18f, 0.15f, 1.f));
			Y += BarH + 10.f * UI;
		}
		const int32 Sticks = Gather ? Gather->GetSticks() : 0;
		const int32 Stones = Gather ? Gather->GetStones() : 0;
		const FLinearColor InventoryColor(1.f, 0.85f, 0.6f, 0.95f);
		DrawLabel(FString::Printf(TEXT("Sticks  %d      Stones  %d"), Sticks, Stones), PX + 16.f * UI, Y - 2.f * UI, InventoryColor, 0.85f);
		DrawLabel(FString::Printf(TEXT("Raw meat  %d      Roasted  %d%s"), Gather ? Gather->GetMeat() : 0, Gather ? Gather->GetCookedMeat() : 0,
			Gather && Gather->HasKnife() ? TEXT("     Knife") : TEXT("")),
			PX + 16.f * UI, Y + 36.f * UI, InventoryColor, 0.85f);
		const bool bSpear = Gather && Gather->HasSpear();
		const TCHAR* Held = Craft && Craft->HoldingGrass() ?
			(Sticks ? TEXT("Holding  grass and wood") : Stones ? TEXT("Holding  grass and stone") : TEXT("Holding  dry grass")) :
			Craft && Craft->IsAssembling() ? TEXT("Assembling stone spear") :
			(bSpear ? TEXT("Carrying  stone spear") : (Sticks && Stones ? TEXT("Holding  wood and stone") :
			(Sticks ? TEXT("Holding  wood") : (Stones ? TEXT("Holding  stone") : TEXT("Hands empty")))));
		const FString CarryLabel = Craft && Craft->HasPack() ? FString::Printf(TEXT("%s    Basket %d/6"), Held, Craft->PackCount()) : FString(Held);
		DrawLabel(CarryLabel, PX + 16.f * UI, Y + 80.f * UI,
			bSpear ? FLinearColor(0.95f, 0.9f, 0.75f, 0.95f) : FLinearColor(0.7f, 0.7f, 0.7f, 0.8f), 0.85f);
	}

	// Top right: clock.
	if (DayNight)
	{
		const FString Time = DayNight->GetTimeLabel();
		float TW = 0.f, TH = 0.f;
		GetTextSize(Time, TW, TH, GEngine->GetLargeFont(), 1.1f * UI * TextBoost);
		DrawPanel(SW - Pad - TW - 32.f * UI, Pad, TW + 32.f * UI, TH + 18.f * UI);
		const FLinearColor ClockColor = DayNight->IsNight() ? FLinearColor(0.7f, 0.8f, 1.f, 1.f) : FLinearColor(1.f, 0.9f, 0.7f, 1.f);
		DrawLabel(Time, SW - Pad - 16.f * UI, Pad + 9.f * UI, ClockColor, 1.1f, false, true);
	}

	// Bottom center: the prompt of whichever fire pit we stand at.
	if (Craft && (!Craft->GrassPrompt.IsEmpty() || !Craft->RingPrompt.IsEmpty()))
	{
		FString Actions = Craft->GrassPrompt;
		if (!Actions.IsEmpty() && !Craft->RingPrompt.IsEmpty()) { Actions += TEXT("     "); }
		Actions += Craft->RingPrompt;
		float TW = 0.f, TH = 0.f;
		GetTextSize(Actions, TW, TH, GEngine->GetLargeFont(), 0.95f * UI * TextBoost);
		const float BY = SH - Pad - 230.f * UI;
		DrawPanel(SW * 0.5f - TW * 0.5f - 19.f * UI, BY - 6.f * UI, TW + 38.f * UI, TH + 12.f * UI, 0.55f);
		DrawLabel(Actions, SW * 0.5f, BY, FLinearColor(1.f, 0.87f, 0.59f), 0.95f, true);
	}

	for (TActorIterator<ADawnFirePit> It(GetWorld()); It; ++It)
	{
		if (!It->PromptText.IsEmpty())
		{
			float TW = 0.f, TH = 0.f;
			GetTextSize(It->PromptText, TW, TH, GEngine->GetLargeFont(), 1.05f * UI * TextBoost);
			const float BY = SH - Pad - 90.f * UI;
			DrawPanel(SW * 0.5f - TW * 0.5f - 22.f * UI, BY - 8.f * UI, TW + 44.f * UI, TH + 16.f * UI, 0.5f);
			DrawLabel(It->PromptText, SW * 0.5f, BY, FLinearColor(1.f, 0.96f, 0.88f, 1.f), 1.05f, true);
			break;
		}
	}

	// Bottom center: a nearby animal's prompt (hunt or harvest).
	for (TActorIterator<ADawnAnimal> It(GetWorld()); It; ++It)
	{
		if (!It->PromptText.IsEmpty())
		{
			float TW = 0.f, TH = 0.f;
			GetTextSize(It->PromptText, TW, TH, GEngine->GetLargeFont(), 1.05f * UI * TextBoost);
			const float BY = SH - Pad - 90.f * UI;
			DrawPanel(SW * 0.5f - TW * 0.5f - 22.f * UI, BY - 8.f * UI, TW + 44.f * UI, TH + 16.f * UI, 0.5f);
			DrawLabel(It->PromptText, SW * 0.5f, BY, FLinearColor(1.f, 0.9f, 0.8f, 1.f), 1.05f, true);
			break;
		}
	}

	// Bottom center, one row higher: crafting.
	for (TActorIterator<ADawnCrafting> It(GetWorld()); It; ++It)
	{
		if (!It->PromptText.IsEmpty())
		{
			float TW = 0.f, TH = 0.f;
			GetTextSize(It->PromptText, TW, TH, GEngine->GetLargeFont(), 1.05f * UI * TextBoost);
			const float BY = SH - Pad - 160.f * UI;
			DrawPanel(SW * 0.5f - TW * 0.5f - 22.f * UI, BY - 8.f * UI, TW + 44.f * UI, TH + 16.f * UI, 0.5f);
			DrawLabel(It->PromptText, SW * 0.5f, BY, FLinearColor(0.95f, 0.92f, 0.8f, 1.f), 1.05f, true);
			break;
		}
	}

	// Top center: recent messages, fading out after a few seconds.
	if (Gather)
	{
		const float Now = GetWorld()->GetTimeSeconds();
		float Y = Pad + 70.f * UI;
		for (const FDawnNote& Note : Gather->GetNotes())
		{
			const float Age = Now - Note.Time;
			if (Age < 0.f || Age > 4.f) { continue; }
			FLinearColor C = Note.Color;
			C.A = Age < 3.f ? 1.f : 1.f - (Age - 3.f);
			DrawLabel(Note.Text, SW * 0.5f, Y, C, 1.15f, true);
			Y += 60.f * UI;
		}
	}
}

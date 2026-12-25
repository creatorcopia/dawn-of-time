// The Dawn of Time. Copyright (c) 2026 Joseph Sack.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "DawnDayNight.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/SkyLightComponent.h"
#include "Engine/DirectionalLight.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/SkyLight.h"
#include "EngineUtils.h"
#include "Components/AudioComponent.h"
#include "Sound/SoundBase.h"
#include "DawnFirePit.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/Pawn.h"

ADawnDayNight::ADawnDayNight()
{
	PrimaryActorTick.bCanEverTick = true;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	Moon = CreateDefaultSubobject<UDirectionalLightComponent>(TEXT("Moon"));
	Moon->SetupAttachment(RootComponent);
	Moon->SetMobility(EComponentMobility::Movable);
	Moon->SetRelativeRotation(FRotator(-50.f, 140.f, 0.f));
	Moon->SetLightColor(FLinearColor(0.55f, 0.65f, 1.f));
	Moon->SetIntensity(0.f);
	Moon->SetCastShadows(false);
	Moon->SetAtmosphereSunLight(false);

	NightAudio = CreateDefaultSubobject<UAudioComponent>(TEXT("NightAudio"));
	NightAudio->SetupAttachment(RootComponent);
	NightAudio->bAutoActivate = false;
	NightAudio->bAllowSpatialization = false;
	NightAudio->bIsUISound = false;
}

void ADawnDayNight::BeginPlay()
{
	Super::BeginPlay();
	for (TActorIterator<ADirectionalLight> It(GetWorld()); It; ++It)
	{
		Sun = Cast<UDirectionalLightComponent>(It->GetLightComponent());
		if (Sun) { BaseSunIntensity = Sun->Intensity; break; }
	}
	for (TActorIterator<AExponentialHeightFog> It(GetWorld()); It; ++It)
	{
		Fog = It->GetComponent();
		if (Fog) { BaseFogColor = Fog->FogInscatteringLuminance; break; }
	}
	for (TActorIterator<ASkyLight> It(GetWorld()); It; ++It)
	{
		Sky = It->GetLightComponent();
		if (Sky) { BaseSkyIntensity = Sky->Intensity; break; }
	}
	for (TActorIterator<AActor> It(GetWorld()); It; ++It)
	{
		if (!It->ActorHasTag(DayAmbienceTag)) { continue; }
		TArray<UAudioComponent*> Comps;
		It->GetComponents(Comps);
		for (UAudioComponent* A : Comps)
		{
			DayAudio.Add(A);
			DayAudioBase.Add(A->VolumeMultiplier);
		}
	}
	if (NightSound)
	{
		NightAudio->SetSound(NightSound);
		NightAudio->SetVolumeMultiplier(0.001f);
		NightAudio->Play();
	}
	Apply();
}

void ADawnDayNight::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (DayLengthMinutes > 0.f)
	{
		TimeOfDay = FMath::Fmod(TimeOfDay + DeltaSeconds * 24.f / (DayLengthMinutes * 60.f), 24.f);
	}
	Apply();
}

void ADawnDayNight::Apply()
{
	// 6:00 sunrise, 12:00 noon, 18:00 sunset.
	const float Angle = (TimeOfDay - 6.f) / 24.f * 360.f;
	const float Elevation = FMath::Sin(FMath::DegreesToRadians(Angle));
	Daylight = FMath::SmoothStep(-0.06f, 0.22f, Elevation);
	const float Night = 1.f - Daylight;

	if (Sun)
	{
		Sun->SetWorldRotation(FRotator(-FMath::Clamp(Angle, 2.f, 178.f), SunYaw, 0.f));
		Sun->SetIntensity(BaseSunIntensity * Daylight);
		Sun->SetVisibility(Daylight > 0.001f);
	}
	Moon->SetIntensity(MoonIntensity * Night);
	Moon->SetVisibility(Night > 0.001f);
	if (Fog)
	{
		Fog->SetFogInscatteringColor(BaseFogColor * (0.03f + 0.97f * Daylight));
	}
	if (Sky)
	{
		Sky->SetIntensity(BaseSkyIntensity * (0.06f + 0.94f * Daylight));
	}

	// Birds go quiet as dusk falls; crickets and wind take over, and swap back at dawn.
	const float DayMix = FMath::SmoothStep(0.15f, 0.6f, Daylight);
	const float NightMix = 1.f - FMath::SmoothStep(0.05f, 0.45f, Daylight);
	for (int32 i = 0; i < DayAudio.Num(); ++i)
	{
		if (DayAudio[i]) { DayAudio[i]->SetVolumeMultiplier(FMath::Max(0.001f, DayAudioBase[i] * DayMix)); }
	}
	if (NightAudio && NightSound)
	{
		// Near a burning fire its crackle drowns out the crickets, so they ease back.
		float FireNear = 0.f;
		const APlayerController* PC = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr;
		if (const APawn* P = PC ? PC->GetPawn() : nullptr)
		{
			for (TActorIterator<ADawnFirePit> It(GetWorld()); It; ++It)
			{
				if (!It->bLit) { continue; }
				const float D = FVector::Dist2D(P->GetActorLocation(), It->GetActorLocation());
				FireNear = FMath::Max(FireNear, 1.f - FMath::SmoothStep(400.f, 2500.f, D));
			}
		}
		NightAudio->SetVolumeMultiplier(FMath::Max(0.001f, NightVolume * NightMix * (1.f - 0.6f * FireNear)));
	}
}

FString ADawnDayNight::GetTimeLabel() const
{
	const int32 H = FMath::FloorToInt(TimeOfDay);
	const int32 M = FMath::FloorToInt((TimeOfDay - H) * 60.f);
	const TCHAR* Part = TimeOfDay < 5.f ? TEXT("Night") : TimeOfDay < 8.f ? TEXT("Dawn") : TimeOfDay < 17.f ? TEXT("Day")
		: TimeOfDay < 19.5f ? TEXT("Dusk") : TEXT("Night");
	return FString::Printf(TEXT("%s  %02d:%02d"), Part, H, M);
}

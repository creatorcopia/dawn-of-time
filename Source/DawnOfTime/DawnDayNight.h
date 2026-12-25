// The Dawn of Time. Copyright (c) 2026 Joseph Sack.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "DawnDayNight.generated.h"

class UDirectionalLightComponent;
class UExponentialHeightFogComponent;
class USkyLightComponent;
class UAudioComponent;
class USoundBase;

/** Moves the sun through the day, fades the sky and fog at night and brings up a dim moon. */
UCLASS()
class DAWNOFTIME_API ADawnDayNight : public AActor
{
	GENERATED_BODY()

public:
	ADawnDayNight();
	virtual void Tick(float DeltaSeconds) override;

	/** Hour of the day, 0 to 24. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn")
	float TimeOfDay = 7.f;

	/** Real minutes for one full day and night. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn")
	float DayLengthMinutes = 12.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn")
	float SunYaw = -30.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn")
	float MoonIntensity = 0.35f;

	/** Looping night bed (crickets, wind). Fades in as the light goes. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn|Sound")
	TObjectPtr<USoundBase> NightSound;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn|Sound")
	float NightVolume = 0.8f;

	/** Sounds with this actor tag (birds, daytime forest) fade out at night. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn|Sound")
	FName DayAmbienceTag = TEXT("DayAmbience");

	/** 1 in full day, 0 at night. */
	UFUNCTION(BlueprintPure, Category = "Dawn")
	float GetDaylight() const { return Daylight; }

	UFUNCTION(BlueprintPure, Category = "Dawn")
	bool IsNight() const { return Daylight < 0.3f; }

	UFUNCTION(BlueprintPure, Category = "Dawn")
	FString GetTimeLabel() const;

protected:
	virtual void BeginPlay() override;

	UPROPERTY(VisibleAnywhere, Category = "Dawn")
	TObjectPtr<UDirectionalLightComponent> Moon;

	UPROPERTY(VisibleAnywhere, Category = "Dawn|Sound")
	TObjectPtr<UAudioComponent> NightAudio;

private:
	void Apply();

	UPROPERTY() TObjectPtr<UDirectionalLightComponent> Sun;
	UPROPERTY() TObjectPtr<UExponentialHeightFogComponent> Fog;
	UPROPERTY() TObjectPtr<USkyLightComponent> Sky;
	UPROPERTY() TArray<TObjectPtr<UAudioComponent>> DayAudio;
	TArray<float> DayAudioBase;
	float BaseSunIntensity = 3.f;
	float BaseSkyIntensity = 1.f;
	FLinearColor BaseFogColor = FLinearColor::White;
	float Daylight = 1.f;
};

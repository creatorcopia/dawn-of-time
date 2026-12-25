// The Dawn of Time. Copyright (c) 2026 Joseph Sack.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Engine/World.h"
#include "DawnGatherSubsystem.generated.h"

/** A short message for the HUD that fades out after a few seconds. */
struct FDawnNote
{
	FString Text;
	FLinearColor Color;
	float Time = 0.f;
};

/** Tracks what the player has gathered in the current world, plus recent HUD messages. */
UCLASS()
class DAWNOFTIME_API UDawnGatherSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category = "Dawn|Gather")
	void AddSticks(int32 Count) { Sticks += Count; }

	UFUNCTION(BlueprintCallable, Category = "Dawn|Gather")
	bool SpendSticks(int32 Count)
	{
		if (Sticks < Count) { return false; }
		Sticks -= Count;
		return true;
	}

	UFUNCTION(BlueprintPure, Category = "Dawn|Gather")
	int32 GetSticks() const { return Sticks; }

	UFUNCTION(BlueprintCallable, Category = "Dawn|Gather")
	void AddStones(int32 Count) { Stones += Count; }

	UFUNCTION(BlueprintCallable, Category = "Dawn|Gather")
	bool SpendStones(int32 Count)
	{
		if (Stones < Count) { return false; }
		Stones -= Count;
		return true;
	}

	UFUNCTION(BlueprintPure, Category = "Dawn|Gather")
	int32 GetStones() const { return Stones; }

	UFUNCTION(BlueprintCallable, Category = "Dawn|Gather")
	void AddMeat(int32 Count) { Meat += FMath::Max(0, Count); }

	UFUNCTION(BlueprintCallable, Category = "Dawn|Gather")
	bool SpendMeat(int32 Count)
	{
		if (Count <= 0 || Meat < Count) { return false; }
		Meat -= Count;
		return true;
	}

	UFUNCTION(BlueprintPure, Category = "Dawn|Gather")
	int32 GetMeat() const { return Meat; }

	void AddCookedMeat() { ++CookedMeat; }

	bool SpendCookedMeat()
	{
		if (CookedMeat == 0) { return false; }
		--CookedMeat;
		return true;
	}

	UFUNCTION(BlueprintPure, Category = "Dawn|Gather")
	int32 GetCookedMeat() const { return CookedMeat; }

	UFUNCTION(BlueprintCallable, Category = "Dawn|Gather")
	void SetHasSpear(bool bValue) { bHasSpear = bValue; }

	UFUNCTION(BlueprintPure, Category = "Dawn|Gather")
	bool HasSpear() const { return bHasSpear; }

	UFUNCTION(BlueprintPure, Category = "Dawn|Gather")
	bool HasKnife() const { return bHasKnife; }
	void AddKnife() { bHasKnife = true; }

	UFUNCTION(BlueprintCallable, Category = "Dawn|HUD")
	void AddNote(const FString& Text, FLinearColor Color)
	{
		FDawnNote Note;
		Note.Text = Text;
		Note.Color = Color;
		Note.Time = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.f;
		Notes.Add(Note);
		if (Notes.Num() > 4) { Notes.RemoveAt(0); }
	}

	const TArray<FDawnNote>& GetNotes() const { return Notes; }

private:
	int32 Sticks = 0;
	int32 Stones = 0;
	int32 Meat = 0;
	int32 CookedMeat = 0;
	bool bHasSpear = false;
	bool bHasKnife = false;
	TArray<FDawnNote> Notes;
};

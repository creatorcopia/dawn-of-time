// The Dawn of Time. Copyright (c) 2026 Joseph Sack.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

// =============================================================================
//  DawnSimSubsystem.h
//  The simulation brain. Owns the persistent soul and world, runs the
//  death -> judgment -> echo -> time jump -> era advance -> rebirth pipeline.
//  Place at: Source/DawnOfTime/DawnSimSubsystem.h
//
//  A GameInstanceSubsystem is the right home because it outlives individual
//  levels: a life can be a level, death streams the next one in, and the soul
//  and world persist here the whole time. Everything is BlueprintCallable so
//  UI and gameplay can drive the loop without C++.
// =============================================================================
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Engine/DataTable.h"
#include "DawnTypes.h"
#include "DawnSimSubsystem.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnLifeBegan, const FLifeProfile&, Life);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnTransition, const FTransitionReport&, Report);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnGameEnded, const FString&, EndingName, const FString&, EndingText);

UCLASS()
class DAWNOFTIME_API UDawnSimSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	// --- Events the UI/gameplay can bind to -------------------------------
	UPROPERTY(BlueprintAssignable) FOnLifeBegan OnLifeBegan;
	UPROPERTY(BlueprintAssignable) FOnTransition OnTransition;
	UPROPERTY(BlueprintAssignable) FOnGameEnded OnGameEnded;

	// --- Authored content -------------------------------------------------
	// Assign a DataTable of FDilemmaRow in the project (config or Blueprint).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Dawn|Content")
	TObjectPtr<UDataTable> DilemmaTable = nullptr;

	// --- Persistent state -------------------------------------------------
	UPROPERTY(BlueprintReadOnly, Category="Dawn|State") FWorldState World;
	UPROPERTY(BlueprintReadOnly, Category="Dawn|State") FSoulProfile Soul;
	UPROPERTY(BlueprintReadOnly, Category="Dawn|State") FLifeProfile Life;
	UPROPERTY(BlueprintReadOnly, Category="Dawn|State") bool bGameOver = false;

	// --- Public API (mirrors the validated prototype engine) --------------

	// Start a fresh soul in the Dawn Age. Resets world and soul.
	UFUNCTION(BlueprintCallable, Category="Dawn") void NewGame();

	// Pick an eligible, not-yet-seen dilemma for the current life.
	// Returns false (and an empty row) if none remain this life.
	UFUNCTION(BlueprintCallable, Category="Dawn")
	bool GetNextDilemma(UPARAM(ref) TArray<FName>& UsedDilemmaIds, FDilemmaRow& OutDilemma, FName& OutDilemmaId);

	// Apply the chosen option of a dilemma to the world and the current life.
	UFUNCTION(BlueprintCallable, Category="Dawn")
	void ApplyOption(FName DilemmaId, const FDilemmaRow& Dilemma, int32 OptionIndex);

	// Resolve how this life ends, given its choices and the world.
	UFUNCTION(BlueprintCallable, Category="Dawn")
	EDeathType DetermineDeath();

	// Run the full death-to-rebirth transition. Broadcasts OnTransition, and
	// OnGameEnded if an ending condition was met.
	UFUNCTION(BlueprintCallable, Category="Dawn")
	FTransitionReport RunTransition();

	// Helpers exposed for UI.
	UFUNCTION(BlueprintPure, Category="Dawn") static FText TitleText(EHistoricalTitle Title);
	UFUNCTION(BlueprintPure, Category="Dawn") static int32 EraIndex(EEraType Era) { return (int32)Era; }
	UFUNCTION(BlueprintPure, Category="Dawn") TArray<ERoleArchetype> RolesFor(EEraType Era, ESocialRank Rank) const;

private:
	// pipeline steps, ported one-for-one from the prototype
	FLifeProfile MakeLife(EEraType Era, int32 Year, ESocialRank Rank, ERoleArchetype Role);
	void EvaluateAndJudge(FLegacyResult& Out);
	void ApplyDeathModifier(FLegacyResult& R, EDeathType Death);
	EHistoricalTitle DetermineTitle(const FLegacyResult& R) const;
	void UpdateSoul(const FLegacyResult& R);
	void WriteHistory(const FLegacyResult& R);
	int32 TimeJumpYears(EEraType Era) const;
	void SimulateAfterDeath(const FLegacyResult& R);
	void ApplyEchoes(const FLegacyResult& R);
	void AdvanceEra();
	void GenerateNextLife(const FLegacyResult& R, FString& OutReason);
	bool CheckEnding(FString& OutName, FString& OutText) const;

	int32 TagCount(const FLifeProfile& L, FName Tag) const;
	FString PickName(EEraType Era) const;
	int32 MaxAgeForEra(EEraType Era) const;
};

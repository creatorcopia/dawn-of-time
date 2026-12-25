// The Dawn of Time. Copyright (c) 2026 Joseph Sack.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

// =============================================================================
//  DawnTypes.h
//  Core reflection types for The Dawn of Time (UE 5.3+).
//  Place at: Source/DawnOfTime/DawnTypes.h
//
//  Everything the simulation touches is a USTRUCT/UENUM so it is visible to
//  Blueprint, serialisable into a SaveGame, and editable by designers. The
//  logic that consumes these types lives in UDawnSimSubsystem, and is a direct
//  port of the validated prototype engine (one soul, judged across deep time).
// =============================================================================
#pragma once

#include "CoreMinimal.h"
#include "Engine/DataTable.h"
#include "DawnTypes.generated.h"

// ----------------------------------------------------------------------------
//  Enums. Order of EEraType is meaningful: casting to int32 gives era index,
//  which the progression and time-jump systems rely on.
// ----------------------------------------------------------------------------
UENUM(BlueprintType)
enum class EEraType : uint8
{
	DawnAge, TribalAge, AncientKingdoms, ImperialAge, MedievalAge,
	RenaissanceAge, RevolutionAge, IndustrialAge, WorldWarAge, ModernAge, FutureAge
};

UENUM(BlueprintType)
enum class ESocialRank : uint8
{
	Outcast, Slave, Peasant, Worker, Soldier, Merchant, Scholar, Priest,
	Noble, General, Ruler, Emperor, President, RevolutionaryLeader,
	CorporateLeader, Scientist, Dictator
};

UENUM(BlueprintType)
enum class ERoleArchetype : uint8
{
	None, Hunter, Survivor, Farmer, Warrior, Builder, Rebel, Philosopher,
	Priest, Healer, Soldier, General, Merchant, Knight, Inventor, Activist,
	Scientist, Politician, CorporateLeader, King, Queen, Emperor, President,
	Dictator, TribalChief, Civilian
};

UENUM(BlueprintType)
enum class EDeathType : uint8
{
	Unknown, NaturalCauses, OldAge, KilledInBattle, Executed, Assassinated,
	Starvation, Disease, Betrayed, Sacrifice, MurderedByPeople, Revolution
};

UENUM(BlueprintType)
enum class EHistoricalTitle : uint8
{
	Remembered, Forgotten, Tyrant, Martyr, Conqueror, Reformer, Enlightened,
	Honored, Betrayer
};

// ----------------------------------------------------------------------------
//  A finished life, written permanently into world history (drives "The Thread").
// ----------------------------------------------------------------------------
USTRUCT(BlueprintType)
struct FHistoricalEvent
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite) EEraType Era = EEraType::DawnAge;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 Year = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Name;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) EHistoricalTitle Title = EHistoricalTitle::Remembered;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) ERoleArchetype Role = ERoleArchetype::None;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) ESocialRank Rank = ESocialRank::Peasant;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) EDeathType DeathType = EDeathType::Unknown;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 MoralWeight = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 PublicMemory = 0;
};

// ----------------------------------------------------------------------------
//  The persistent world. Fifteen scalar conditions plus era/year and flags.
//  Adjust() uses UE reflection so a designer-authored delta map keyed by the
//  property name ("WarCulture", "FearLevel", ...) clamps and applies cleanly.
// ----------------------------------------------------------------------------
USTRUCT(BlueprintType)
struct FWorldState
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite) EEraType CurrentEra = EEraType::DawnAge;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 CurrentYear = -10000;

	UPROPERTY(EditAnywhere, BlueprintReadWrite) float WarCulture = 20.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float ScienceProgress = 4.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float ReligiousInfluence = 35.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float EconomicStrength = 18.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float PublicTrust = 50.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float GovernmentStability = 28.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float FreedomLevel = 42.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float TechnologyLevel = 2.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float DiseaseResistance = 18.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float EducationLevel = 4.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float EnvironmentalHealth = 92.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float InequalityLevel = 30.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float RebellionPressure = 10.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float CulturalUnity = 25.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float FearLevel = 20.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bAgricultureDiscovered = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bActivePlague = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) TArray<FName> TimelineTags;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) TArray<FHistoricalEvent> History;

	// Apply a delta to a stat addressed by its property name, clamped 0..100.
	void Adjust(FName Stat, float Amount)
	{
		if (Stat.IsNone() || Amount == 0.f) return;
		if (FFloatProperty* Prop = CastField<FFloatProperty>(StaticStruct()->FindPropertyByName(Stat)))
		{
			float* Ptr = Prop->ContainerPtrToValuePtr<float>(this);
			*Ptr = FMath::Clamp(*Ptr + Amount, 0.f, 100.f);
		}
	}

	float Read(FName Stat) const
	{
		if (FFloatProperty* Prop = CastField<FFloatProperty>(StaticStruct()->FindPropertyByName(Stat)))
			return *Prop->ContainerPtrToValuePtr<float>(this);
		return 0.f;
	}

	void ClampAll()
	{
		for (TFieldIterator<FFloatProperty> It(StaticStruct()); It; ++It)
		{
			float* Ptr = It->ContainerPtrToValuePtr<float>(this);
			*Ptr = FMath::Clamp(*Ptr, 0.f, 100.f);
		}
	}
};

// ----------------------------------------------------------------------------
//  The soul. Carries across every life. Never resets within a playthrough.
// ----------------------------------------------------------------------------
USTRUCT(BlueprintType)
struct FSoulProfile
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString SoulId;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 TotalLivesLived = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 TotalDeaths = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite) float AccumulatedHonor = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float AccumulatedInfamy = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float AccumulatedKnowledge = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float AccumulatedViolence = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float AccumulatedCompassion = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float AccumulatedAmbition = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float AccumulatedWisdom = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float AccumulatedCorruption = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 RememberedAsHero = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 RememberedAsTyrant = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 RememberedAsMartyr = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 RememberedAsCoward = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 RememberedAsGenius = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 RememberedAsTraitor = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite) float LegacyRank = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float KarmicDebt = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float HistoricalInfluence = 0.f;
};

// ----------------------------------------------------------------------------
//  A single choice taken in a life. Retains the deltas and tags so the legacy
//  judge can re-sum the life after death.
// ----------------------------------------------------------------------------
USTRUCT(BlueprintType)
struct FChoiceRecord
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite) FName DilemmaId;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FText Label;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) TArray<FName> Tags;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) TMap<FName, float> WorldDeltas;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) TMap<FName, float> SoulDeltas;
};

// ----------------------------------------------------------------------------
//  The current incarnation.
// ----------------------------------------------------------------------------
USTRUCT(BlueprintType)
struct FLifeProfile
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Name;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) EEraType Era = EEraType::DawnAge;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 BirthYear = -10000;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 CurrentAge = 18;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) ESocialRank SocialRank = ESocialRank::Peasant;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) ERoleArchetype Role = ERoleArchetype::None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Health = 100.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Morality = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Reputation = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Wealth = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite) TArray<FChoiceRecord> CompletedMajorChoices;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) TArray<FString> PersonalGoals;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) TArray<FString> ActiveQuests;

	UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bIsAlive = true;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) EDeathType DeathType = EDeathType::Unknown;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) EDeathType ForcedDeath = EDeathType::Unknown;
};

// ----------------------------------------------------------------------------
//  Designer-authored content. One option inside a dilemma.
// ----------------------------------------------------------------------------
USTRUCT(BlueprintType)
struct FDilemmaOption
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite) FText Label;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, meta=(MultiLine=true)) FText Narrative;

	// Tags drive legacy scoring: Heroic, Cruel, Betrayal, Knowledge, War, Peace,
	// Power, Sacrifice, Coward.
	UPROPERTY(EditAnywhere, BlueprintReadWrite) TArray<FName> Tags;

	// Keys are FWorldState property names ("WarCulture", "FreedomLevel", ...).
	UPROPERTY(EditAnywhere, BlueprintReadWrite) TMap<FName, float> WorldDeltas;

	// Keys: Honor, Infamy, Knowledge, Violence, Compassion, Ambition, Wisdom, Corruption.
	UPROPERTY(EditAnywhere, BlueprintReadWrite) TMap<FName, float> SoulDeltas;

	UPROPERTY(EditAnywhere, BlueprintReadWrite) FName TimelineTag;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bForcesDeath = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) EDeathType ForcedDeath = EDeathType::Unknown;
};

// ----------------------------------------------------------------------------
//  A dilemma is a DataTable row. Designers author moral situations in the
//  editor; the gating fields decide when one is eligible for the current life.
// ----------------------------------------------------------------------------
USTRUCT(BlueprintType)
struct FDilemmaRow : public FTableRowBase
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, meta=(MultiLine=true)) FText Prompt;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) TArray<FDilemmaOption> Options;

	// Gating. Empty rank/role arrays mean "any". Era index follows EEraType order.
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 MinEraIndex = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 MaxEraIndex = 10;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) TArray<ESocialRank> AllowedRanks;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) TArray<ERoleArchetype> AllowedRoles;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bRequiresPlague = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float MinRebellionPressure = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float MinReligiousInfluence = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float MinInequality = 0.f;
};

// ----------------------------------------------------------------------------
//  Output of judging a finished life.
// ----------------------------------------------------------------------------
USTRUCT(BlueprintType)
struct FLegacyResult
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly) float HonorScore = 0.f;
	UPROPERTY(BlueprintReadOnly) float InfamyScore = 0.f;
	UPROPERTY(BlueprintReadOnly) float KnowledgeScore = 0.f;
	UPROPERTY(BlueprintReadOnly) float TyrantScore = 0.f;
	UPROPERTY(BlueprintReadOnly) float MartyrScore = 0.f;
	UPROPERTY(BlueprintReadOnly) float CowardScore = 0.f;
	UPROPERTY(BlueprintReadOnly) float ReformerScore = 0.f;
	UPROPERTY(BlueprintReadOnly) float ConquerorScore = 0.f;
	UPROPERTY(BlueprintReadOnly) float PublicMemory = 0.f;
	UPROPERTY(BlueprintReadOnly) float TotalLegacyScore = 0.f;
	UPROPERTY(BlueprintReadOnly) float KarmicDebtChange = 0.f;
	UPROPERTY(BlueprintReadOnly) EHistoricalTitle HistoricalTitle = EHistoricalTitle::Remembered;
};

// ----------------------------------------------------------------------------
//  One full death-to-rebirth transition, returned to the UI to narrate.
// ----------------------------------------------------------------------------
USTRUCT(BlueprintType)
struct FTransitionReport
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly) FLifeProfile PreviousLife;
	UPROPERTY(BlueprintReadOnly) FLegacyResult Legacy;
	UPROPERTY(BlueprintReadOnly) bool bEraChanged = false;
	UPROPERTY(BlueprintReadOnly) EEraType NewEra = EEraType::DawnAge;
	UPROPERTY(BlueprintReadOnly) int32 YearsPassed = 0;

	UPROPERTY(BlueprintReadOnly) bool bHasEnding = false;
	UPROPERTY(BlueprintReadOnly) FString EndingName;
	UPROPERTY(BlueprintReadOnly) FString EndingText;

	UPROPERTY(BlueprintReadOnly) FLifeProfile NextLife;
	UPROPERTY(BlueprintReadOnly) FString RebirthReason;
};

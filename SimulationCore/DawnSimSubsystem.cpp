// The Dawn of Time. Copyright (c) 2026 Joseph Sack.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

// =============================================================================
//  DawnSimSubsystem.cpp
//  Place at: Source/DawnOfTime/DawnSimSubsystem.cpp
//
//  Direct port of the validated prototype engine. Authored dilemma deltas must
//  key WorldDeltas by FWorldState property names (PascalCase: "WarCulture",
//  "FreedomLevel", ...) and SoulDeltas by: Honor, Infamy, Knowledge, Violence,
//  Compassion, Ambition, Wisdom, Corruption.
// =============================================================================
#include "DawnSimSubsystem.h"

namespace
{
	int32 RandRange(int32 A, int32 B) { return FMath::RandRange(A, B); }
	bool  Chance(float Pct) { return FMath::FRand() * 100.f < Pct; }
	float MapGet(const TMap<FName, float>& M, FName K) { const float* P = M.Find(K); return P ? *P : 0.f; }

	template <typename T>
	const T& Pick(const TArray<T>& Arr) { return Arr[FMath::RandRange(0, Arr.Num() - 1)]; }

	const TArray<FString> NamesEarly     = {"Oru","Kael","Vask","Mira","Tamn","Ssura","Brok","Ened","Lurr","Yana","Doss","Hekk"};
	const TArray<FString> NamesClassical = {"Aurelia","Cassian","Theon","Lysa","Marcus","Nadira","Sabal","Octavia","Dremos","Ifa"};
	const TArray<FString> NamesMiddle    = {"Rowan","Aldric","Beatrix","Godwin","Isolde","Conrad","Maren","Edric","Sable","Joss"};
	const TArray<FString> NamesModern    = {"Lena","Victor","Amara","Soren","Priya","Cole","Nina","Dmitri","Ines","Hale","Tomas","Reza"};
}

// -----------------------------------------------------------------------------
FString UDawnSimSubsystem::PickName(EEraType Era) const
{
	switch (Era)
	{
	case EEraType::DawnAge: case EEraType::TribalAge: return Pick(NamesEarly);
	case EEraType::AncientKingdoms: case EEraType::ImperialAge: return Pick(NamesClassical);
	case EEraType::MedievalAge: case EEraType::RenaissanceAge: return Pick(NamesMiddle);
	default: return Pick(NamesModern);
	}
}

int32 UDawnSimSubsystem::MaxAgeForEra(EEraType Era) const
{
	const int32 I = (int32)Era;
	if (I <= 1) return 45; if (I <= 3) return 55; if (I <= 5) return 62;
	if (I <= 7) return 70; return 82;
}

int32 UDawnSimSubsystem::TagCount(const FLifeProfile& L, FName Tag) const
{
	int32 N = 0;
	for (const FChoiceRecord& C : L.CompletedMajorChoices) if (C.Tags.Contains(Tag)) ++N;
	return N;
}

// -----------------------------------------------------------------------------
FLifeProfile UDawnSimSubsystem::MakeLife(EEraType Era, int32 Year, ESocialRank Rank, ERoleArchetype Role)
{
	FLifeProfile L;
	L.Name = PickName(Era);
	L.Era = Era; L.BirthYear = Year; L.CurrentAge = RandRange(16, 22);
	L.SocialRank = Rank; L.Role = Role;
	L.Health = 100.f; L.Morality = 0.f; L.Reputation = 0.f; L.Wealth = 0.f;
	L.bIsAlive = true; L.DeathType = EDeathType::Unknown; L.ForcedDeath = EDeathType::Unknown;
	return L;
}

TArray<ERoleArchetype> UDawnSimSubsystem::RolesFor(EEraType Era, ESocialRank Rank) const
{
	using R = ERoleArchetype; using K = ESocialRank;
	switch (Era)
	{
	case EEraType::DawnAge: case EEraType::TribalAge:
		switch (Rank) {
		case K::Peasant: return {R::Hunter, R::Farmer, R::Warrior};
		case K::Soldier: return {R::Warrior, R::Hunter};
		case K::Slave: case K::Outcast: return {R::Survivor, R::Rebel};
		case K::Ruler: return {R::TribalChief};
		default: return {R::Survivor, R::Hunter}; }
	case EEraType::AncientKingdoms: case EEraType::ImperialAge:
		switch (Rank) {
		case K::Peasant: return {R::Farmer, R::Builder, R::Soldier};
		case K::Slave: return {R::Builder, R::Rebel};
		case K::Soldier: return {R::Soldier, R::General, R::Warrior};
		case K::Scholar: return {R::Philosopher, R::Priest, R::Healer};
		case K::Noble: return {R::General, R::Merchant, R::Priest};
		case K::Ruler: case K::Emperor: return {R::King, R::Queen, R::Emperor};
		default: return {R::Farmer, R::Soldier}; }
	case EEraType::MedievalAge: case EEraType::RenaissanceAge:
		switch (Rank) {
		case K::Peasant: return {R::Farmer, R::Rebel, R::Builder};
		case K::Worker: return {R::Builder, R::Merchant};
		case K::Soldier: return {R::Soldier, R::Knight};
		case K::Scholar: return {R::Philosopher, R::Inventor, R::Healer, R::Priest};
		case K::Noble: return {R::Knight, R::Merchant, R::General, R::Politician};
		case K::Ruler: return {R::King, R::Queen};
		default: return {R::Farmer, R::Builder}; }
	case EEraType::RevolutionAge: case EEraType::IndustrialAge:
		switch (Rank) {
		case K::Peasant: case K::Worker: return {R::Worker, R::Rebel, R::Activist, R::Builder};
		case K::Soldier: return {R::Soldier, R::General};
		case K::Scholar: return {R::Inventor, R::Scientist, R::Philosopher, R::Activist};
		case K::Noble: return {R::Politician, R::CorporateLeader, R::General};
		case K::Ruler: return {R::President, R::Dictator};
		case K::RevolutionaryLeader: return {R::Rebel, R::Activist};
		default: return {R::Worker, R::Activist}; }
	default: // WorldWar, Modern, Future
		switch (Rank) {
		case K::Peasant: case K::Worker: return {R::Civilian, R::Activist, R::Worker, R::Soldier};
		case K::Soldier: case K::General: return {R::Soldier, R::General};
		case K::Scholar: case K::Scientist: return {R::Scientist, R::Inventor, R::Politician};
		case K::Noble: case K::CorporateLeader: return {R::CorporateLeader, R::Politician};
		case K::Ruler: case K::President: case K::Dictator: return {R::President, R::Dictator};
		default: return {R::Civilian, R::Activist}; }
	}
}

// -----------------------------------------------------------------------------
void UDawnSimSubsystem::NewGame()
{
	World = FWorldState();
	Soul = FSoulProfile();
	Soul.SoulId = FString::Printf(TEXT("soul-%08x"), FMath::Rand());
	bGameOver = false;
	Life = MakeLife(EEraType::DawnAge, World.CurrentYear, ESocialRank::Peasant, ERoleArchetype::Hunter);
	Life.ActiveQuests = {TEXT("Survive the hard season"), TEXT("Protect the people you love")};
	OnLifeBegan.Broadcast(Life);
}

// -----------------------------------------------------------------------------
bool UDawnSimSubsystem::GetNextDilemma(TArray<FName>& UsedDilemmaIds, FDilemmaRow& OutDilemma, FName& OutDilemmaId)
{
	if (!DilemmaTable) return false;
	const int32 EraIdx = (int32)World.CurrentEra;

	TArray<FName> RowNames = DilemmaTable->GetRowNames();
	TArray<FName> Eligible;
	for (const FName& RowName : RowNames)
	{
		if (UsedDilemmaIds.Contains(RowName)) continue;
		const FDilemmaRow* Row = DilemmaTable->FindRow<FDilemmaRow>(RowName, TEXT("Dawn"));
		if (!Row) continue;
		if (EraIdx < Row->MinEraIndex || EraIdx > Row->MaxEraIndex) continue;
		if (Row->AllowedRanks.Num() && !Row->AllowedRanks.Contains(Life.SocialRank)) continue;
		if (Row->AllowedRoles.Num() && !Row->AllowedRoles.Contains(Life.Role)) continue;
		if (Row->bRequiresPlague && !World.bActivePlague) continue;
		if (World.RebellionPressure < Row->MinRebellionPressure) continue;
		if (World.ReligiousInfluence < Row->MinReligiousInfluence) continue;
		if (World.InequalityLevel < Row->MinInequality) continue;
		Eligible.Add(RowName);
	}
	if (Eligible.Num() == 0)
	{
		// fall back to any unused row so a life is never starved of choices
		for (const FName& RowName : RowNames)
			if (!UsedDilemmaIds.Contains(RowName)) Eligible.Add(RowName);
		if (Eligible.Num() == 0) return false;
	}
	OutDilemmaId = Pick(Eligible);
	OutDilemma = *DilemmaTable->FindRow<FDilemmaRow>(OutDilemmaId, TEXT("Dawn"));
	return true;
}

// -----------------------------------------------------------------------------
void UDawnSimSubsystem::ApplyOption(FName DilemmaId, const FDilemmaRow& Dilemma, int32 OptionIndex)
{
	if (!Dilemma.Options.IsValidIndex(OptionIndex)) return;
	const FDilemmaOption& Opt = Dilemma.Options[OptionIndex];

	for (const TPair<FName, float>& D : Opt.WorldDeltas) World.Adjust(D.Key, D.Value);

	Life.Morality   += MapGet(Opt.SoulDeltas, "Honor") + MapGet(Opt.SoulDeltas, "Compassion")
	                 - MapGet(Opt.SoulDeltas, "Infamy") - MapGet(Opt.SoulDeltas, "Corruption")
	                 - MapGet(Opt.SoulDeltas, "Violence");
	Life.Reputation += MapGet(Opt.SoulDeltas, "Honor") + MapGet(Opt.SoulDeltas, "Ambition")
	                 - MapGet(Opt.SoulDeltas, "Infamy");
	if (Opt.Tags.Contains("Power")) Life.Wealth += 8.f;

	if (!Opt.TimelineTag.IsNone() && !World.TimelineTags.Contains(Opt.TimelineTag))
		World.TimelineTags.Add(Opt.TimelineTag);
	if (Opt.bForcesDeath) Life.ForcedDeath = Opt.ForcedDeath;

	FChoiceRecord Rec;
	Rec.DilemmaId = DilemmaId; Rec.Label = Opt.Label; Rec.Tags = Opt.Tags;
	Rec.WorldDeltas = Opt.WorldDeltas; Rec.SoulDeltas = Opt.SoulDeltas;
	Life.CompletedMajorChoices.Add(Rec);

	Life.CurrentAge += RandRange(6, 14);

	// soft coupling so the world breathes between explicit choices
	World.RebellionPressure = FMath::Clamp(
		World.RebellionPressure + (World.InequalityLevel - 50.f) * 0.02f + (World.FearLevel - 50.f) * 0.01f, 0.f, 100.f);
}

// -----------------------------------------------------------------------------
EDeathType UDawnSimSubsystem::DetermineDeath()
{
	if (Life.ForcedDeath != EDeathType::Unknown) return Life.ForcedDeath;

	const int32 War = TagCount(Life, "War"), Cruel = TagCount(Life, "Cruel"),
	            Peace = TagCount(Life, "Peace"), Betray = TagCount(Life, "Betrayal"),
	            Sac = TagCount(Life, "Sacrifice");
	const bool bMartial = Life.Role == ERoleArchetype::Soldier || Life.Role == ERoleArchetype::Warrior
	                   || Life.Role == ERoleArchetype::General || Life.Role == ERoleArchetype::Knight;
	const bool bThrone = Life.SocialRank == ESocialRank::Ruler || Life.SocialRank == ESocialRank::Emperor;

	if (World.bActivePlague && Chance(35)) return EDeathType::Disease;
	if (Sac > 0 && Chance(60)) return EDeathType::Sacrifice;
	if (Peace > War && World.WarCulture > 55.f && !bThrone && Chance(55)) return EDeathType::Executed;
	if (Cruel >= 2 && World.RebellionPressure > 55.f && Chance(55))
		return Pick(TArray<EDeathType>{EDeathType::MurderedByPeople, EDeathType::Revolution, EDeathType::Assassinated});
	if (Betray > 0 && Chance(45))
		return Pick(TArray<EDeathType>{EDeathType::Assassinated, EDeathType::Betrayed});
	if ((War > 0 || bMartial) && World.WarCulture > 45.f && Chance(50)) return EDeathType::KilledInBattle;
	if (Life.CurrentAge >= MaxAgeForEra(Life.Era)) return EDeathType::OldAge;
	return Chance(50) ? EDeathType::NaturalCauses : EDeathType::OldAge;
}

// -----------------------------------------------------------------------------
void UDawnSimSubsystem::EvaluateAndJudge(FLegacyResult& R)
{
	const int32 Heroic = TagCount(Life, "Heroic"), Cruel = TagCount(Life, "Cruel"),
	            Betray = TagCount(Life, "Betrayal"), Know = TagCount(Life, "Knowledge"),
	            War = TagCount(Life, "War"), Peace = TagCount(Life, "Peace"),
	            Sac = TagCount(Life, "Sacrifice"), Coward = TagCount(Life, "Coward");

	float AbsWorld = 0.f;
	for (const FChoiceRecord& C : Life.CompletedMajorChoices)
		for (const TPair<FName, float>& D : C.WorldDeltas) AbsWorld += FMath::Abs(D.Value);

	const float SuccessScore = (int32)Life.SocialRank * 4.f + Life.CurrentAge * 0.15f
	                         + FMath::Max(0.f, Life.Reputation) * 0.2f;
	R.PublicMemory = FMath::Clamp(AbsWorld * 0.45f, 0.f, 100.f);

	for (const FChoiceRecord& C : Life.CompletedMajorChoices)
	{
		R.HonorScore     += MapGet(C.SoulDeltas, "Honor");
		R.InfamyScore    += MapGet(C.SoulDeltas, "Infamy");
		R.KnowledgeScore += MapGet(C.SoulDeltas, "Knowledge");
		R.TyrantScore    += MapGet(C.SoulDeltas, "Corruption") + FMath::Max(0.f, MapGet(C.WorldDeltas, "FearLevel"));
		R.ReformerScore  += FMath::Max(0.f, MapGet(C.WorldDeltas, "FreedomLevel")) + FMath::Max(0.f, MapGet(C.WorldDeltas, "PublicTrust"));
		R.ConquerorScore += FMath::Max(0.f, MapGet(C.WorldDeltas, "WarCulture"));
	}
	R.ConquerorScore += War * 8.f;
	R.TyrantScore    += Cruel * 7.f;
	R.ReformerScore  += Peace * 5.f + Heroic * 4.f;
	R.KnowledgeScore += Know * 8.f;
	R.HonorScore     += Heroic * 6.f;
	R.InfamyScore    += Betray * 9.f;
	R.MartyrScore    += Sac * 16.f;
	R.CowardScore    += Coward * 12.f;

	ApplyDeathModifier(R, Life.DeathType);

	R.TotalLegacyScore = R.HonorScore + R.KnowledgeScore + R.ReformerScore
	                   + SuccessScore - R.CowardScore - Soul.KarmicDebt * 0.25f;
	R.KarmicDebtChange = R.InfamyScore + R.TyrantScore - R.HonorScore - R.MartyrScore;
	R.PublicMemory = FMath::Clamp(R.PublicMemory, 0.f, 100.f);
	R.HistoricalTitle = DetermineTitle(R);
}

void UDawnSimSubsystem::ApplyDeathModifier(FLegacyResult& R, EDeathType Death)
{
	switch (Death)
	{
	case EDeathType::Sacrifice:      R.HonorScore += 30; R.MartyrScore += 40; R.PublicMemory += 25; break;
	case EDeathType::KilledInBattle: R.HonorScore += 10; R.ConquerorScore += 10; R.PublicMemory += 10; break;
	case EDeathType::Executed:
		if (R.ReformerScore > R.TyrantScore) { R.MartyrScore += 35; R.PublicMemory += 30; }
		else { R.InfamyScore += 20; R.PublicMemory += 15; } break;
	case EDeathType::Assassinated:
		R.PublicMemory += 25;
		if (R.TyrantScore > R.HonorScore) R.InfamyScore += 15; else R.MartyrScore += 20; break;
	case EDeathType::MurderedByPeople: R.TyrantScore += 25; R.InfamyScore += 30; R.PublicMemory += 20; break;
	case EDeathType::Revolution:       R.TyrantScore += 20; R.PublicMemory += 22; break;
	case EDeathType::OldAge:           R.PublicMemory += 10; break;
	case EDeathType::Disease:          R.PublicMemory += 5; break;
	case EDeathType::Betrayed:         R.PublicMemory += 20; R.HonorScore += 5; break;
	default: break;
	}
}

EHistoricalTitle UDawnSimSubsystem::DetermineTitle(const FLegacyResult& R) const
{
	if (R.TyrantScore     >= 80) return EHistoricalTitle::Tyrant;
	if (R.MartyrScore     >= 70) return EHistoricalTitle::Martyr;
	if (R.ConquerorScore  >= 70) return EHistoricalTitle::Conqueror;
	if (R.ReformerScore   >= 70) return EHistoricalTitle::Reformer;
	if (R.KnowledgeScore  >= 70) return EHistoricalTitle::Enlightened;
	if (R.HonorScore      >= 70) return EHistoricalTitle::Honored;
	if (R.InfamyScore     >= 70) return EHistoricalTitle::Betrayer;
	if (R.TotalLegacyScore <= -50) return EHistoricalTitle::Forgotten;
	return EHistoricalTitle::Remembered;
}

// -----------------------------------------------------------------------------
void UDawnSimSubsystem::UpdateSoul(const FLegacyResult& R)
{
	Soul.TotalLivesLived++; Soul.TotalDeaths++;
	Soul.AccumulatedHonor += R.HonorScore; Soul.AccumulatedInfamy += R.InfamyScore;
	Soul.AccumulatedKnowledge += R.KnowledgeScore; Soul.AccumulatedViolence += R.ConquerorScore;
	Soul.AccumulatedCorruption += R.TyrantScore;
	Soul.LegacyRank += R.TotalLegacyScore * 0.10f;
	Soul.KarmicDebt = FMath::Max(0.f, Soul.KarmicDebt + R.KarmicDebtChange * 0.10f);
	Soul.HistoricalInfluence += R.PublicMemory * 0.10f;
	switch (R.HistoricalTitle)
	{
	case EHistoricalTitle::Tyrant: Soul.RememberedAsTyrant++; break;
	case EHistoricalTitle::Martyr: Soul.RememberedAsMartyr++; break;
	case EHistoricalTitle::Honored: Soul.RememberedAsHero++; break;
	case EHistoricalTitle::Enlightened: Soul.RememberedAsGenius++; break;
	case EHistoricalTitle::Betrayer: Soul.RememberedAsTraitor++; break;
	default: break;
	}
}

void UDawnSimSubsystem::WriteHistory(const FLegacyResult& R)
{
	FHistoricalEvent E;
	E.Era = Life.Era; E.Year = World.CurrentYear; E.Name = Life.Name;
	E.Title = R.HistoricalTitle; E.Role = Life.Role; E.Rank = Life.SocialRank;
	E.DeathType = Life.DeathType;
	E.MoralWeight = FMath::RoundToInt(R.HonorScore - R.InfamyScore);
	E.PublicMemory = FMath::RoundToInt(R.PublicMemory);
	World.History.Add(E);
}

int32 UDawnSimSubsystem::TimeJumpYears(EEraType Era) const
{
	switch (Era)
	{
	case EEraType::DawnAge: return RandRange(500, 1500);
	case EEraType::TribalAge: return RandRange(300, 800);
	case EEraType::AncientKingdoms: return RandRange(100, 400);
	case EEraType::ImperialAge: return RandRange(80, 250);
	case EEraType::MedievalAge: return RandRange(50, 200);
	case EEraType::RenaissanceAge: return RandRange(30, 100);
	case EEraType::RevolutionAge: return RandRange(20, 80);
	case EEraType::IndustrialAge: return RandRange(10, 50);
	case EEraType::WorldWarAge: return RandRange(5, 25);
	case EEraType::ModernAge: return RandRange(1, 15);
	default: return RandRange(1, 50);
	}
}

void UDawnSimSubsystem::SimulateAfterDeath(const FLegacyResult& R)
{
	const int32 Years = TimeJumpYears(World.CurrentEra);
	World.CurrentYear += Years;
	const float Pace = 1.f + (int32)World.CurrentEra * 0.15f;

	World.TechnologyLevel    = FMath::Clamp(World.TechnologyLevel + 0.9f * Pace + World.ScienceProgress * 0.01f, 0.f, 100.f);
	World.ScienceProgress    = FMath::Clamp(World.ScienceProgress + 0.6f * Pace, 0.f, 100.f);
	World.EducationLevel     = FMath::Clamp(World.EducationLevel + 0.5f * Pace, 0.f, 100.f);
	World.EconomicStrength   = FMath::Clamp(World.EconomicStrength + 0.3f * Pace, 0.f, 100.f);
	World.EnvironmentalHealth= FMath::Clamp(World.EnvironmentalHealth - World.TechnologyLevel * 0.02f, 0.f, 100.f);

	if (!World.bAgricultureDiscovered && (World.CurrentEra == EEraType::TribalAge || World.TechnologyLevel > 8.f))
		if (Chance(40)) World.bAgricultureDiscovered = true;

	auto Toward = [](float Cur, float Base, float Kf) { return Cur + (Base - Cur) * Kf; };
	World.GovernmentStability = FMath::Clamp(World.GovernmentStability + 0.5f * Pace, 0.f, 100.f);
	World.CulturalUnity   = FMath::Clamp(Toward(World.CulturalUnity, 45.f, 0.06f), 0.f, 100.f);
	World.InequalityLevel = FMath::Clamp(Toward(World.InequalityLevel, 45.f, 0.05f), 0.f, 100.f);
	World.WarCulture      = FMath::Clamp(Toward(World.WarCulture, 35.f, 0.04f), 0.f, 100.f);
	World.PublicTrust     = FMath::Clamp(Toward(World.PublicTrust, 50.f, 0.04f), 0.f, 100.f);
	World.FearLevel       = FMath::Clamp(Toward(World.FearLevel, 30.f, 0.06f) - 1.5f, 0.f, 100.f);
	World.RebellionPressure = FMath::Clamp(World.RebellionPressure - 3.0f, 0.f, 100.f);
	if (World.FreedomLevel > 55.f && World.PublicTrust > 55.f)
	{
		World.InequalityLevel = FMath::Clamp(World.InequalityLevel - 4.f, 0.f, 100.f);
		World.RebellionPressure = FMath::Clamp(World.RebellionPressure - 3.f, 0.f, 100.f);
	}

	if ((int32)World.CurrentEra >= 2 && World.DiseaseResistance < 40.f && Chance(20)) World.bActivePlague = true;
	else if (World.bActivePlague && Chance(50)) World.bActivePlague = false;

	ApplyEchoes(R);
}

void UDawnSimSubsystem::ApplyEchoes(const FLegacyResult& R)
{
	switch (R.HistoricalTitle)
	{
	case EHistoricalTitle::Tyrant:     World.FearLevel += 10; World.RebellionPressure += 8; World.FreedomLevel -= 8; break;
	case EHistoricalTitle::Martyr:     World.PublicTrust += 8; World.RebellionPressure += 7; World.FreedomLevel += 7; break;
	case EHistoricalTitle::Conqueror:  World.WarCulture += 10; World.CulturalUnity -= 5; World.FearLevel += 4; break;
	case EHistoricalTitle::Enlightened:World.ScienceProgress += 10; World.EducationLevel += 8; World.DiseaseResistance += 5; break;
	case EHistoricalTitle::Reformer:   World.FreedomLevel += 9; World.PublicTrust += 8; World.InequalityLevel -= 6; break;
	case EHistoricalTitle::Betrayer:   World.PublicTrust -= 10; World.GovernmentStability -= 8; World.FearLevel += 6; break;
	case EHistoricalTitle::Honored:    World.PublicTrust += 6; World.CulturalUnity += 5; break;
	default: break;
	}
	World.ClampAll();
}

void UDawnSimSubsystem::AdvanceEra()
{
	FWorldState& W = World; const EEraType E = W.CurrentEra;
	auto Set = [&](EEraType N) { W.CurrentEra = N; };
	if (E == EEraType::DawnAge && (W.TechnologyLevel >= 10.f || W.CurrentYear >= -6000)) Set(EEraType::TribalAge);
	else if (E == EEraType::TribalAge && ((W.bAgricultureDiscovered && W.CulturalUnity >= 35.f) || W.TechnologyLevel >= 14.f)) Set(EEraType::AncientKingdoms);
	else if (E == EEraType::AncientKingdoms && ((W.GovernmentStability >= 45.f && W.WarCulture >= 30.f) || W.TechnologyLevel >= 22.f)) Set(EEraType::ImperialAge);
	else if (E == EEraType::ImperialAge && (W.RebellionPressure >= 55.f || W.EducationLevel >= 30.f || W.TechnologyLevel >= 30.f)) Set(EEraType::MedievalAge);
	else if (E == EEraType::MedievalAge && ((W.ScienceProgress >= 42.f && W.EducationLevel >= 42.f) || W.TechnologyLevel >= 45.f)) Set(EEraType::RenaissanceAge);
	else if (E == EEraType::RenaissanceAge && (W.FreedomLevel >= 52.f || W.InequalityLevel >= 68.f || W.TechnologyLevel >= 55.f)) Set(EEraType::RevolutionAge);
	else if (E == EEraType::RevolutionAge && W.TechnologyLevel >= 60.f) Set(EEraType::IndustrialAge);
	else if (E == EEraType::IndustrialAge && W.WarCulture >= 55.f && W.TechnologyLevel >= 72.f) Set(EEraType::WorldWarAge);
	else if (E == EEraType::IndustrialAge && W.TechnologyLevel >= 85.f) Set(EEraType::ModernAge);
	else if (E == EEraType::WorldWarAge && W.TechnologyLevel >= 85.f) Set(EEraType::ModernAge);
	else if (E == EEraType::ModernAge && W.TechnologyLevel >= 95.f) Set(EEraType::FutureAge);
}

// -----------------------------------------------------------------------------
void UDawnSimSubsystem::GenerateNextLife(const FLegacyResult& R, FString& OutReason)
{
	TArray<FString> Reasons;
	float Score = Soul.LegacyRank * 0.5f + R.TotalLegacyScore * 0.4f + R.PublicMemory * 0.2f;
	Score -= Soul.KarmicDebt * 0.4f + World.InequalityLevel * 0.3f + World.FearLevel * 0.2f;
	if (World.GovernmentStability < 30.f) Score -= 15.f;
	if (World.RebellionPressure > 70.f) Score += RandRange(-20, 20);

	ESocialRank Rank = ESocialRank::Worker;
	bool bRankResolved = false;

	if (R.HistoricalTitle == EHistoricalTitle::Tyrant)
	{
		if (Chance(50)) { Rank = ESocialRank::Peasant; Reasons.Add(TEXT("You ruled by fear. You return a peasant beneath the empire your cruelty made.")); }
		else { Rank = ESocialRank::Noble; Reasons.Add(TEXT("Your name still terrifies, and corrupt power knows its own. You are born into it.")); }
		bRankResolved = true;
	}
	if (R.HistoricalTitle == EHistoricalTitle::Martyr) { Score += 25.f; Reasons.Add(TEXT("Your death moved a generation. You are born carrying their hope, and their expectation.")); }
	if (R.HistoricalTitle == EHistoricalTitle::Forgotten) { Score -= 20.f; Reasons.Add(TEXT("History closed over you without a ripple. You begin again from nothing.")); }
	if (R.HistoricalTitle == EHistoricalTitle::Conqueror) Reasons.Add(TEXT("The wars you started never ended. The age you return to is the one you made."));
	if (R.HistoricalTitle == EHistoricalTitle::Enlightened) Reasons.Add(TEXT("The knowledge you preserved outlived you, and pulls you back toward it."));
	if (R.HistoricalTitle == EHistoricalTitle::Reformer) Reasons.Add(TEXT("The freedoms you won shaped the world that now receives you."));

	if (!bRankResolved)
	{
		if (Score <= -60.f) Rank = ESocialRank::Outcast;
		else if (Score <= -40.f) Rank = ESocialRank::Slave;
		else if (Score <= -15.f) Rank = ESocialRank::Peasant;
		else if (Score <= 10.f)  Rank = ESocialRank::Worker;
		else if (Score <= 30.f)  Rank = ESocialRank::Soldier;
		else if (Score <= 50.f)  Rank = ESocialRank::Merchant;
		else if (Score <= 70.f)  Rank = ESocialRank::Scholar;
		else if (Score <= 90.f)  Rank = ESocialRank::Noble;
		else if (Score <= 110.f) Rank = ESocialRank::General;
		else Rank = ESocialRank::Ruler;
	}

	// role weighting
	const TArray<ERoleArchetype> Roles = RolesFor(World.CurrentEra, Rank);
	ERoleArchetype Role = Roles.Num() ? Roles[0] : ERoleArchetype::Civilian;
	{
		TArray<float> Weights; float Total = 0.f;
		for (ERoleArchetype Rl : Roles)
		{
			float Wt = 10.f;
			if (Rl == ERoleArchetype::Soldier || Rl == ERoleArchetype::Warrior) Wt += World.WarCulture * 0.4f + Soul.AccumulatedViolence * 0.05f;
			if (Rl == ERoleArchetype::Scholar || Rl == ERoleArchetype::Inventor || Rl == ERoleArchetype::Scientist || Rl == ERoleArchetype::Philosopher) Wt += World.ScienceProgress * 0.4f + Soul.AccumulatedKnowledge * 0.05f;
			if (Rl == ERoleArchetype::Rebel || Rl == ERoleArchetype::Activist) Wt += World.RebellionPressure * 0.5f + World.InequalityLevel * 0.3f;
			if (Rl == ERoleArchetype::Priest) Wt += World.ReligiousInfluence * 0.5f;
			if (Rl == ERoleArchetype::King || Rl == ERoleArchetype::Emperor || Rl == ERoleArchetype::President) Wt += Soul.LegacyRank * 0.2f + World.GovernmentStability * 0.2f;
			if (R.HistoricalTitle == EHistoricalTitle::Tyrant && (Rl == ERoleArchetype::Dictator || Rl == ERoleArchetype::General || Rl == ERoleArchetype::Emperor)) Wt += 20.f;
			if (R.HistoricalTitle == EHistoricalTitle::Martyr && (Rl == ERoleArchetype::Activist || Rl == ERoleArchetype::Priest || Rl == ERoleArchetype::Rebel || Rl == ERoleArchetype::Healer)) Wt += 20.f;
			Wt = FMath::Max(1.f, Wt); Weights.Add(Wt); Total += Wt;
		}
		float Roll = FMath::FRand() * Total;
		for (int32 i = 0; i < Roles.Num(); ++i) { Roll -= Weights[i]; if (Roll <= 0.f) { Role = Roles[i]; break; } }
	}

	Life = MakeLife(World.CurrentEra, World.CurrentYear, Rank, Role);

	// historical punishment
	if (Soul.RememberedAsTyrant > 0 && World.InequalityLevel > 60.f && Chance(40))
	{ Life.SocialRank = ESocialRank::Peasant; Life.PersonalGoals.Add(TEXT("Survive under the empire a past life of yours built.")); }
	if (Soul.AccumulatedViolence > 90.f && World.WarCulture > 70.f && Chance(40))
	{ Life.Role = ERoleArchetype::Soldier; Life.PersonalGoals.Add(TEXT("Escape the endless wars you helped make ordinary.")); }
	if (Soul.AccumulatedKnowledge > 90.f && World.ScienceProgress > 70.f && Chance(35))
	{ if (Life.SocialRank != ESocialRank::Outcast && Life.SocialRank != ESocialRank::Slave) Life.SocialRank = ESocialRank::Scholar;
	  Life.PersonalGoals.Add(TEXT("Finish the work a past life of yours began.")); }

	// starting quests
	const ESocialRank Rk = Life.SocialRank;
	if (Rk == ESocialRank::Peasant || Rk == ESocialRank::Worker || Rk == ESocialRank::Slave || Rk == ESocialRank::Outcast)
	{ Life.ActiveQuests.Add(TEXT("Survive the hard season")); Life.ActiveQuests.Add(TEXT("Protect the people you love"));
	  if (World.InequalityLevel > 60.f) Life.ActiveQuests.Add(TEXT("Decide whether to join the rebellion")); }
	if (Life.Role == ERoleArchetype::Soldier || Life.Role == ERoleArchetype::Warrior)
	{ Life.ActiveQuests.Add(TEXT("Survive the field")); Life.ActiveQuests.Add(TEXT("Choose loyalty or conscience")); }
	if (Life.Role == ERoleArchetype::Scholar || Life.Role == ERoleArchetype::Scientist || Life.Role == ERoleArchetype::Inventor || Life.Role == ERoleArchetype::Philosopher)
	{ Life.ActiveQuests.Add(TEXT("Preserve what others would burn")); Life.ActiveQuests.Add(TEXT("Choose truth or safety")); }
	if (Rk == ESocialRank::Ruler || Rk == ESocialRank::Emperor || Rk == ESocialRank::President || Rk == ESocialRank::Dictator)
	{ Life.ActiveQuests.Add(TEXT("Hold the realm together")); Life.ActiveQuests.Add(TEXT("Rule by fear or by trust")); Life.ActiveQuests.Add(TEXT("Prepare the next age")); }
	if (Life.ActiveQuests.Num() == 0) Life.ActiveQuests.Add(TEXT("Make a life worth remembering"));

	OutReason = Reasons.Num() ? Reasons[0] : TEXT("History turns, and the soul takes another shape.");
}

// -----------------------------------------------------------------------------
bool UDawnSimSubsystem::CheckEnding(FString& OutName, FString& OutText) const
{
	const FWorldState& W = World; const FSoulProfile& S = Soul;
	auto Done = [&](const TCHAR* N, const TCHAR* T) { OutName = N; OutText = T; return true; };

	if (W.FreedomLevel > 75 && W.ScienceProgress > 80 && W.PublicTrust > 70 && W.WarCulture < 40 && W.EnvironmentalHealth > 60)
		return Done(TEXT("A Golden Age"), TEXT("Humanity learned to be free and wise at the same time, which it was never promised it could. The world you ended in is the one your better lives kept reaching for."));
	if (W.ScienceProgress > 90 && W.EducationLevel > 85 && W.DiseaseResistance > 80)
		return Done(TEXT("An Enlightened Civilization"), TEXT("Knowledge outran fear at last. The minds you protected across the ages compounded into a species that finally understood itself."));
	if (W.GovernmentStability > 80 && W.FearLevel > 80 && W.FreedomLevel < 30)
		return Done(TEXT("The Eternal Empire"), TEXT("Order, total and permanent, sealed over the world like ice. It is stable. It is quiet. No one is free, and somewhere in its founding is a life that was yours."));
	if (W.WarCulture > 90 && W.TechnologyLevel > 85 && W.PublicTrust < 20)
		return Done(TEXT("The Ashes of Man"), TEXT("The tools got sharp enough and the trust got thin enough at the same moment. The age you reached has the means to end itself and the reasons to."));
	if (W.InequalityLevel > 80 && W.RebellionPressure > 90 && W.GovernmentStability < 28)
		return Done(TEXT("An Age of Rebellion"), TEXT("The gap grew until it could not hold. The world ends mid-uprising, the old order burning, the new one not yet born."));
	if (W.PublicTrust < 20 && W.CulturalUnity < 20 && S.HistoricalInfluence < 30)
		return Done(TEXT("A Forgotten Timeline"), TEXT("Nothing held. No shared story, no trust, no memory that lasted. History simply stops being kept."));

	// a soul cannot wander forever
	if (S.TotalLivesLived >= 45 || (W.CurrentEra == EEraType::FutureAge && S.TotalLivesLived >= 30))
	{
		struct FCand { const TCHAR* Name; const TCHAR* Text; float Score; };
		TArray<FCand> C = {
			{TEXT("A Golden Age"), TEXT("Humanity learned to be free and wise at once. The world your soul leaves behind is the one your better lives kept reaching for."), (W.FreedomLevel + W.PublicTrust + (100 - W.WarCulture) + W.EnvironmentalHealth) / 4},
			{TEXT("An Enlightened Civilization"), TEXT("Knowledge outran fear in the end. The minds you protected compounded into a species that finally understood itself."), (W.ScienceProgress + W.EducationLevel + W.DiseaseResistance) / 3},
			{TEXT("The Eternal Empire"), TEXT("Order, total and permanent, sealed over the world. It is stable, it is quiet, no one is free, and your hand is somewhere in its founding."), (W.GovernmentStability + W.FearLevel + (100 - W.FreedomLevel)) / 3},
			{TEXT("The Ashes of Man"), TEXT("The tools grew sharp and the trust grew thin together. The age your soul departs has the means to end itself and the reasons to."), (W.WarCulture + W.TechnologyLevel + (100 - W.PublicTrust)) / 3},
			{TEXT("An Age of Rebellion"), TEXT("The gap never closed. The world your soul leaves is one of permanent revolt, the order forever burning and never reborn."), (W.InequalityLevel + W.RebellionPressure) / 2},
			{TEXT("A Forgotten Timeline"), TEXT("In the end nothing held. No shared story survived your many lives. History simply stopped being kept."), ((100 - W.PublicTrust) + (100 - W.CulturalUnity)) / 2},
		};
		int32 Best = 0; for (int32 i = 1; i < C.Num(); ++i) if (C[i].Score > C[Best].Score) Best = i;
		return Done(C[Best].Name, C[Best].Text);
	}
	return false;
}

// -----------------------------------------------------------------------------
FTransitionReport UDawnSimSubsystem::RunTransition()
{
	FTransitionReport Report;
	Life.bIsAlive = false;
	if (Life.DeathType == EDeathType::Unknown) Life.DeathType = DetermineDeath();

	Report.PreviousLife = Life;

	FLegacyResult Legacy;
	EvaluateAndJudge(Legacy);
	Report.Legacy = Legacy;

	const EEraType EraBefore = World.CurrentEra;
	const int32 PrevBirth = Life.BirthYear, PrevAge = Life.CurrentAge;

	UpdateSoul(Legacy);
	WriteHistory(Legacy);
	SimulateAfterDeath(Legacy);
	AdvanceEra();

	Report.bEraChanged = EraBefore != World.CurrentEra;
	Report.NewEra = World.CurrentEra;
	Report.YearsPassed = FMath::Max(0, World.CurrentYear - PrevBirth - PrevAge);

	FString EndName, EndText;
	if (CheckEnding(EndName, EndText))
	{
		bGameOver = true;
		Report.bHasEnding = true; Report.EndingName = EndName; Report.EndingText = EndText;
		OnTransition.Broadcast(Report);
		OnGameEnded.Broadcast(EndName, EndText);
		return Report;
	}

	FString Reason;
	GenerateNextLife(Legacy, Reason);
	Report.NextLife = Life;
	Report.RebirthReason = Reason;

	OnTransition.Broadcast(Report);
	OnLifeBegan.Broadcast(Life);
	return Report;
}

// -----------------------------------------------------------------------------
FText UDawnSimSubsystem::TitleText(EHistoricalTitle Title)
{
	switch (Title)
	{
	case EHistoricalTitle::Tyrant: return NSLOCTEXT("Dawn","Tyrant","The Tyrant");
	case EHistoricalTitle::Martyr: return NSLOCTEXT("Dawn","Martyr","The Martyr");
	case EHistoricalTitle::Conqueror: return NSLOCTEXT("Dawn","Conqueror","The Conqueror");
	case EHistoricalTitle::Reformer: return NSLOCTEXT("Dawn","Reformer","The Reformer");
	case EHistoricalTitle::Enlightened: return NSLOCTEXT("Dawn","Enlightened","The Enlightened");
	case EHistoricalTitle::Honored: return NSLOCTEXT("Dawn","Honored","The Honored");
	case EHistoricalTitle::Betrayer: return NSLOCTEXT("Dawn","Betrayer","The Betrayer");
	case EHistoricalTitle::Forgotten: return NSLOCTEXT("Dawn","Forgotten","The Forgotten");
	default: return NSLOCTEXT("Dawn","Remembered","The Remembered");
	}
}

// The Dawn of Time. Copyright (c) 2026 Joseph Sack.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "DawnFirePit.h"
#include "DawnGatherSubsystem.h"
#include "DawnStick.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "Components/AudioComponent.h"
#include "Components/LightComponent.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Particles/ParticleSystemComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UObject/ConstructorHelpers.h"

int32 ADawnFirePit::NextWoodSlot() const
{
	// Opposite supports first. Extra fuel fills the gaps, reusing burnt slots.
	for (int32 Slot : {0, 4, 8, 2, 6, 1, 5, 9, 3, 7})
	{
		if (!WoodSlots.Contains(Slot)) { return Slot; }
	}
	return INDEX_NONE;
}

FTransform ADawnFirePit::GetBranchRest(UStaticMeshComponent& Mesh, const FQuat& InHand, const FVector& Approach, FVector& Outward) const
{
	const int32 Slot = NextWoodSlot();
	const FVector First = PlacedSticks.IsEmpty() ? -Approach : WoodDirection;
	Outward = First.RotateAngleAxis(Slot * 36., FVector::UpVector);
	const FVector Tangent = FVector::CrossProduct(FVector::UpVector, Outward);
	const FVector Scale = Mesh.GetComponentScale();

	// Choose the foot by the index-to-pinky direction in the actual fist. A
	// handoff or picking up the other end can reverse this on either side.
	// Stem centres from each branch mesh, in cm at carry scale. Each pair
	// spans the foot and the point where the trunk meets the other branches.
	struct FStem { FVector Start, FromStart, End, FromEnd; };
	static const FStem Stems[] = {
		{{-47.77, -7.18, 6.03}, {10.43, -2.52, 3.36}, {44.29, 6.97, 3.76}, {-14.98, 3.36, 0.77}},
		{{-37.86, 9.59, 5.15}, {20.67, -2.77, 4.31}, {44.29, -9.02, 3.76}, {-15.04, 1.81, 0.93}},
		{{-50.07, 6.01, 8.14}, {8.26, -2.78, 2.81}, {44.29, 2.63, 3.76}, {-14.9, 0.56, 0.98}},
		{{-30.87, -17.13, 6.8}, {27.4, -3.48, 4.28}, {44.29, -4.79, 3.76}, {-14.91, -2.08, 1.43}},
		{{-47.51, 13.84, 4.77}, {10.63, -2.52, 3.38}, {44.29, 2.83, 3.76}, {-14.96, 4.86, 0.63}},
		{{-45.71, 5.9, 8.19}, {12.72, -2.74, 3.52}, {44.29, 9.41, 3.76}, {-14.99, 6.81, 1.14}},
		{{-29.45, 16.16, 7.06}, {29.05, -2.99, 4.24}, {44.29, 7.96, 3.76}, {-15, 2.19, 1.61}},
		{{-31.17, -12.69, 6.1}, {27.13, -3.35, 4.12}, {44.29, 3.59, 3.76}, {-14.83, -1.74, 1.21}},
		{{-37.31, 8.74, 7.7}, {21.23, -2.58, 4.1}, {44.29, -2.43, 3.76}, {-15.04, -1.51, 1.44}},
		{{-37.57, 3.14, 6.73}, {21.07, -2.62, 4.02}, {44.29, 10.02, 3.76}, {-15.13, -1.39, 1.24}},
		{{-36.26, -14.81, 6.58}, {21.96, -2.7, 4.11}, {44.29, -9.51, 3.76}, {-14.9, -0.25, 1.21}},
		{{-47.25, -1.79, 6.72}, {11.01, -2.5, 3.43}, {44.29, 10.23, 3.76}, {-14.97, 0.25, 0.88}},
		{{-36.18, 6.76, 7.02}, {21.96, -2.7, 4.11}, {44.29, -6.32, 3.76}, {-14.88, 4.62, 1.31}},
		{{-40.34, -2.96, 5.39}, {18.14, -2.68, 4.32}, {44.29, 2.09, 3.76}, {-15.13, -0.58, 0.96}},
	};
	const FString Name = GetNameSafe(Mesh.GetStaticMesh());
	const int32 Id = Name.StartsWith(TEXT("SM_GatherBranch_")) ? FCString::Atoi(*Name.Right(2)) : INDEX_NONE;
	const FStem Plain = {{-40.,0.,3.}, {19.,0.,3.}, {44.,0.,3.}, {-15.,0.,3.}};
	const FStem& Stem = Id >= 0 && Id < UE_ARRAY_COUNT(Stems) ? Stems[Id] : Plain;
	const bool StartDown = InHand.GetForwardVector().Z > 0.;
	const FVector Ratio = Scale / FVector(.525, .4, .4);
	const FVector End = (StartDown ? Stem.Start : Stem.End) * Ratio;
	const FVector Crossing = (StartDown ? Stem.FromStart : Stem.FromEnd) * Ratio;
	const FVector Base = GetActorLocation() + Outward * (Slot % 2 ? 34. : 30.) - FVector::UpVector * 1.5;
	const FVector Crown = GetActorLocation() + FVector::UpVector * 50. + Tangent * 2.3 + Outward * 2.1;
	// Rotate around the two supports to let the wrist point forward and down.
	const FVector WristAxis = InHand.UnrotateVector(FVector::ForwardVector);
	const FQuat Rotation = FRotationMatrix::MakeFromXY(Crown - Base, -Outward - FVector::UpVector).ToQuat() *
		FRotationMatrix::MakeFromXY(Crossing - End, WristAxis).ToQuat().Inverse();
	return FTransform(Rotation, Base - Rotation.RotateVector(End), Scale);
}

bool ADawnFirePit::LayGrass(UStaticMeshComponent& Grass)
{
	if (!CanLayGrass() || !Grass.AttachToComponent(Root, FAttachmentTransformRules::KeepWorldTransform)) { return false; }
	GrassBed = &Grass;
	GrassBurnTime = 0.f;
	return true;
}

ADawnFirePit::ADawnFirePit()
{
	PrimaryActorTick.bCanEverTick = true;
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent = Root;

	static ConstructorHelpers::FObjectFinder<UStaticMesh> OakBranch(TEXT(
		"/Game/Fab/Megascans/3D/Oak_Branch_vfspfcjaw/Medium/vfspfcjaw_tier_2/StaticMeshes/vfspfcjaw_tier_2.vfspfcjaw_tier_2"));
	BranchMesh = OakBranch.Object;
	static ConstructorHelpers::FObjectFinder<UNiagaraSystem> Spark(TEXT("/Game/NiagaraExamples/FX_Sparks/NS_Spark_Burst.NS_Spark_Burst"));
	SparkEffect = Spark.Object;

	RoastSkewer = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("RoastSkewer"));
	RoastMeat = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("RoastMeat"));
	for (UStaticMeshComponent* Piece : {RoastSkewer.Get(), RoastMeat.Get()})
	{
		Piece->SetupAttachment(Root);
		Piece->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Piece->SetGenerateOverlapEvents(false);
		Piece->SetCanEverAffectNavigation(false);
		Piece->SetVisibility(false);
	}
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Stick(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> Wood(TEXT("/Game/StoneAge/Materials/M_Spear_Shaft.M_Spear_Shaft"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Meat(TEXT("/Game/StoneAge/Meshes/SM_CampfireRoast.SM_CampfireRoast"));
	RoastSkewer->SetStaticMesh(Stick.Object);
	RoastSkewer->SetMaterial(0, Wood.Object);
	RoastMeat->SetStaticMesh(Meat.Object);
}

void ADawnFirePit::GatherFireParts()
{
	TArray<AActor*> Tagged;
	UGameplayStatics::GetAllActorsWithTag(this, FireTag, Tagged);
	for (AActor* Actor : Tagged)
	{
		TInlineComponentArray<UActorComponent*> Comps(Actor);
		for (UActorComponent* Comp : Comps)
		{
			if (ULightComponent* Light = Cast<ULightComponent>(Comp))
			{
				Lights.Add(Light);
				LightBase.Add(Light->Intensity);
			}
			else if (UAudioComponent* Audio = Cast<UAudioComponent>(Comp))
			{
				Sounds.Add(Audio);
			}
			else if (UFXSystemComponent* Fx = Cast<UFXSystemComponent>(Comp))
			{
				Effects.Add(Fx);
				EffectBase.Add(Fx->GetRelativeScale3D());
			}
		}
	}
}

void ADawnFirePit::SetFireOn(bool bOn)
{
	for (const TWeakObjectPtr<ULightComponent>& L : Lights) { if (L.IsValid()) { L->SetVisibility(bOn); } }
	for (const TWeakObjectPtr<UAudioComponent>& A : Sounds)
	{
		if (A.IsValid()) { if (bOn) { A->Play(); } else { A->Stop(); } }
	}
	for (const TWeakObjectPtr<USceneComponent>& E : Effects)
	{
		if (UFXSystemComponent* Fx = Cast<UFXSystemComponent>(E.Get()))
		{
			if (bOn) { Fx->Activate(true); } else { Fx->Deactivate(); }
			Fx->SetVisibility(bOn);
		}
	}
}

float ADawnFirePit::FireStrength() const
{
	const float Catch = GrassBed ? FMath::Lerp(.08f, 1.f, FMath::SmoothStep(0.f, 3.8f, GrassBurnTime)) : 1.f;
	return Catch * FMath::Clamp(Fuel / FMath::Max(1.f, LowFuelSeconds), .15f, 1.f);
}

void ADawnFirePit::ApplyStrength()
{
	// Full strength while fuel is plentiful, shrinking toward embers as it runs out.
	const float Strength = FireStrength();
	for (int32 i = 0; i < Lights.Num(); ++i)
	{
		if (Lights[i].IsValid()) { Lights[i]->SetIntensity(LightBase[i] * Strength); }
	}
	for (int32 i = 0; i < Effects.Num(); ++i)
	{
		if (Effects[i].IsValid()) { Effects[i]->SetRelativeScale3D(EffectBase[i] * (0.35f + 0.65f * Strength)); }
	}
	for (const TWeakObjectPtr<UAudioComponent>& A : Sounds)
	{
		if (A.IsValid()) { A->SetVolumeMultiplier(FireVolume * (0.3f + 0.7f * Strength)); }
	}
}

bool ADawnFirePit::CanPlaceStick() const
{
	return (GrassBed || bLit) && NextWoodSlot() != INDEX_NONE && StickBurnSeconds > 0.f &&
		(bLit ? Fuel + StickBurnSeconds <= MaxFuelSeconds : PreparedSticks < SticksNeeded);
}

bool ADawnFirePit::GetFlameVolume(FVector& Center, float& Radius, float& Height) const
{
	if (!bLit || Fuel <= 0.f) { return false; }
	const float Strength = FireStrength();
	const float Scale = 0.35f + 0.65f * Strength;
	Center = GetActorLocation();
	Radius = FlameRadius * Scale;
	Height = FlameHeight * Scale;
	return true;
}

bool ADawnFirePit::PlaceStick(ADawnStick& Stick, const FVector& Outward)
{
	if (!CanPlaceStick()) { return false; }
	UStaticMeshComponent* Mesh = Stick.GetItemMesh();
	if (!Mesh || !Mesh->AttachToComponent(Root, FAttachmentTransformRules::KeepWorldTransform)) { return false; }

	if (PlacedSticks.IsEmpty()) { WoodDirection = Outward; }
	WoodSlots.Add(NextWoodSlot());
	PlacedSticks.Add(&Stick);
	if (bLit) { Fuel += StickBurnSeconds; }
	else { ++PreparedSticks; }
	return true;
}

FString ADawnFirePit::Clock(float Seconds)
{
	const int32 S = FMath::Max(0, FMath::CeilToInt(Seconds));
	return FString::Printf(TEXT("%d:%02d"), S / 60, S % 60);
}

void ADawnFirePit::StrikeSpark(const FVector& Point)
{
	if (SparkEffect)
	{
		UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, SparkEffect, Point, FRotator::ZeroRotator, FVector(0.08));
	}
}

void ADawnFirePit::AddTinderShaving(const FVector& Point)
{
	if (!BranchMesh || Tinder.Num() >= 12) { return; }
	const int32 Index = Tinder.Num();
	UStaticMeshComponent* Shaving = NewObject<UStaticMeshComponent>(this);
	Shaving->SetupAttachment(Root);
	Shaving->SetStaticMesh(BranchMesh);
	Shaving->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Shaving->RegisterComponent();
	const float Angle = Index * 2.4f;
	Shaving->SetWorldTransform(FTransform(FRotator(0., FMath::RadiansToDegrees(Angle), 12.),
		Point + FVector(3.*FMath::Cos(Angle), 3.*FMath::Sin(Angle), Index*0.15), FVector(0.10, 0.035, 0.025)));
	Tinder.Add(Shaving);
}
void ADawnFirePit::LightFire()
{
	if (!ReadyForSpark()) { return; }
	bLit = true;
	Fuel = FMath::Min(PreparedSticks * StickBurnSeconds, MaxFuelSeconds);
	PreparedSticks = 0;
	SetFireOn(true);
	ApplyStrength();
	if (UDawnGatherSubsystem* Gather = GetWorld()->GetSubsystem<UDawnGatherSubsystem>())
	{
		Gather->AddNote(TEXT("The fire is lit"), FLinearColor(1.f, 0.6f, 0.25f));
	}
}

void ADawnFirePit::StartRoast(UDawnGatherSubsystem& Gather)
{
	if (bLit && !HasRoast() && Gather.SpendMeat(1))
	{
		RoastRemaining = FMath::Max(0.1f, RoastSeconds);
	}
}

void ADawnFirePit::CollectRoast(UDawnGatherSubsystem& Gather)
{
	if (HasRoast() && GetRoastRemaining() <= 0.f)
	{
		RoastRemaining.Reset();
		SetRoastGrip({});
		Gather.AddCookedMeat();
		Gather.AddNote(TEXT("You pack the roasted meat"), FLinearColor(1.f, 0.8f, 0.55f));
	}
}

FVector ADawnFirePit::GetRoastPoint() const
{
	// Keep the meat above the embers and clear of the light at the center of the pit.
	return GetActorTransform().TransformPosition(FVector(26.f, -14.f, 68.f));
}

void ADawnFirePit::SetRoastGrip(TOptional<FVector> Grip, float Roll)
{
	RoastGrip = Grip;
	RoastRoll = Roll;
	UpdateRoastVisuals();
}

void ADawnFirePit::UpdateRoastVisuals()
{
	const bool bShow = HasRoast() && RoastMeat->GetStaticMesh();
	RoastSkewer->SetVisibility(bShow);
	RoastMeat->SetVisibility(bShow);
	if (!bShow)
	{
		return;
	}

	const FVector MeatPoint = RoastGrip.IsSet() ? GetRoastPoint() : GetActorTransform().TransformPosition(FVector(0.f, -24.f, 26.f));
	const FVector Rest = MeatPoint - GetActorForwardVector() * 69.f;
	const FVector Grip = RoastGrip.Get(Rest);
	const FVector Direction = (MeatPoint - Grip).GetSafeNormal(UE_SMALL_NUMBER, GetActorForwardVector());
	const FVector Handle = Grip - Direction * 13.f;
	const FVector Tip = MeatPoint + Direction * (RoastGrip.IsSet() ? 18.f : 69.f);
	RoastSkewer->SetWorldTransform(FTransform(FRotationMatrix::MakeFromZ(Direction).ToQuat(), (Handle + Tip) * 0.5f,
		FVector(0.025f, 0.025f, FVector::Distance(Handle, Tip) / 100.f)));
	const FQuat MeatRotation = FQuat(Direction, RoastRoll) * FRotationMatrix::MakeFromX(Direction).ToQuat();
	RoastMeat->SetWorldLocationAndRotation(MeatPoint, MeatRotation);
	if (!RoastMaterial)
	{
		RoastMaterial = RoastMeat->CreateDynamicMaterialInstance(0);
	}
	if (RoastMaterial)
	{
		const float Doneness = 1.f - GetRoastRemaining() / FMath::Max(0.1f, RoastSeconds);
		RoastMaterial->SetScalarParameterValue(TEXT("Doneness"), FMath::Clamp(Doneness, 0.f, 1.f));
	}
}

void ADawnFirePit::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	// Collect and switch the fire off on the first frame, after every sound and effect has auto-started.
	if (!bPrimed)
	{
		if (!bPlayerBuilt) { GatherFireParts(); }
		SetFireOn(bLit);
		bPrimed = true;
	}

	if (bLit)
	{
		if (GrassBed)
		{
			GrassBurnTime += DeltaSeconds;
			if (GrassBurnTime >= 12.f || Fuel <= DeltaSeconds)
			{
				GrassBed->DestroyComponent();
				GrassBed = nullptr;
				for (auto Shaving : Tinder) { Shaving->DestroyComponent(); }
				Tinder.Reset();
			}
			else
			{
				const float Fade = 1.f - FMath::SmoothStep(1.f, 12.f, GrassBurnTime);
				GrassBed->SetWorldScale3D(FVector(1.08, 1.08, .23) * Fade);
				GrassBed->SetWorldLocation(GetActorLocation() + FVector::UpVector * (2. * Fade));
			}
		}
		if (HasRoast())
		{
			RoastRemaining = FMath::Max(0.f, GetRoastRemaining() - FMath::Clamp(Fuel, 0.f, DeltaSeconds));
		}
		Fuel -= DeltaSeconds;
		if (Fuel <= 0.f)
		{
			Fuel = 0.f;
			bLit = false;
			SetFireOn(false);
			if (UDawnGatherSubsystem* G = GetWorld()->GetSubsystem<UDawnGatherSubsystem>())
			{
				G->AddNote(TEXT("The fire has burned out"), FLinearColor(0.7f, 0.78f, 0.9f));
			}
		}
		else
		{
			ApplyStrength();
		}
	}
	if (bLit && StickBurnSeconds > 0.f)
	{
		const int32 Remaining = FMath::CeilToInt(Fuel / StickBurnSeconds);
		while (PlacedSticks.Num() > Remaining)
		{
			if (ADawnStick* Stick = PlacedSticks[0].Get()) { Stick->Consume(); }
			PlacedSticks.RemoveAt(0);
			WoodSlots.RemoveAt(0);
		}
	}
	else if (!bLit && Fuel <= 0.f && PreparedSticks == 0)
	{
		for (const TWeakObjectPtr<ADawnStick>& Stick : PlacedSticks)
		{
			if (Stick.IsValid()) { Stick->Consume(); }
		}
		PlacedSticks.Reset();
		WoodSlots.Reset();
		for (auto Shaving : Tinder) { Shaving->DestroyComponent(); }
		Tinder.Reset();
	}
	if (!RoastGrip.IsSet())
	{
		UpdateRoastVisuals();
	}

	APlayerController* PC = UGameplayStatics::GetPlayerController(this, 0);
	APawn* Player = PC ? PC->GetPawn() : nullptr;
	PromptText.Empty();
	if (!Player || FVector::Dist2D(Player->GetActorLocation(), GetActorLocation()) > InteractRadius)
	{
		return;
	}

	FString Prompt;
	if (bLit)
	{
		// Make room for the whole stick so every feed adds its full burn time.
		const float FuelPerStick = FMath::Min(StickBurnSeconds, MaxFuelSeconds);
		if (FuelPerStick <= 0.f || Fuel > MaxFuelSeconds - FuelPerStick)
		{
			Prompt = FString::Printf(TEXT("Fire  %s     The woodpile is full"), *Clock(Fuel));
		}
		else
		{
			Prompt = FString::Printf(TEXT("Fire  %s     Place sticks in the fire to keep it going"), *Clock(Fuel));
		}
	}
	else if (!GrassBed)
	{
		Prompt = TEXT("Fire pit    Needs dry grass for tinder");
	}
	else if (PreparedSticks >= SticksNeeded)
	{
		Prompt = TEXT("Bring one stone and a spare branch to strike over the tinder");
	}
	else
	{
		Prompt = FString::Printf(TEXT("[B]  Lean branches over tinder    %d / %d"), PreparedSticks, SticksNeeded);
	}

	if (CanAddStone() && StonesPlaced > 0)
	{
		Prompt += FString::Printf(TEXT("    |    Optional rim %d/%d"), StonesPlaced, RingSize);
	}
	PromptText = Prompt;
}

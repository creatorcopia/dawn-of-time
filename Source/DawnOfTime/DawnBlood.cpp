// The Dawn of Time. Copyright (c) 2026 Joseph Sack.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "DawnBlood.h"
#include "DawnAnimal.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "EngineUtils.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	constexpr float DiscHeight = 0.018f;
	FQuat FlatOn(const FVector& Normal) { return FRotationMatrix::MakeFromZ(Normal).ToQuat(); }
}

ADawnBlood::ADawnBlood()
{
	PrimaryActorTick.bCanEverTick = true;
	USceneComponent* Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cylinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Sphere(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	Discs = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("BloodDiscs"));
	Drops = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("BloodDrops"));
	for (UInstancedStaticMeshComponent* Part : {Discs.Get(), Drops.Get()})
	{
		Part->SetupAttachment(Root);
		Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Part->SetCastShadow(false);
		Part->SetCanEverAffectNavigation(false);
	}
	if (Cylinder.Succeeded()) { Discs->SetStaticMesh(Cylinder.Object); }
	if (Sphere.Succeeded()) { Drops->SetStaticMesh(Sphere.Object); }
}

ADawnBlood* ADawnBlood::Get(UWorld* World)
{
	if (!World) { return nullptr; }
	for (TActorIterator<ADawnBlood> It(World); It; ++It) { return *It; }
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	return World->SpawnActor<ADawnBlood>(FVector::ZeroVector, FRotator::ZeroRotator, Params);
}

UMaterialInterface* ADawnBlood::BloodMaterial(UObject* Outer)
{
	static TWeakObjectPtr<UMaterialInterface> Cached;
	if (Cached.IsValid()) { return Cached.Get(); }
	UMaterialInterface* Result = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/StoneAge/Materials/M_Blood.M_Blood"), nullptr, LOAD_NoWarn);
	if (!Result)
	{
		UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
		if (Base)
		{
			UMaterialInstanceDynamic* Dynamic = UMaterialInstanceDynamic::Create(Base, Outer ? Outer : GetTransientPackage());
			Dynamic->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.2f, 0.004f, 0.004f));
			Result = Dynamic;
		}
	}
	Cached = Result;
	return Result;
}

bool ADawnBlood::Ground(const FVector& Near, FVector& Point, FVector& Normal, const AActor* Ignore) const
{
	FHitResult Hit;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(DawnBlood), false);
	Params.AddIgnoredActor(Ignore);
	if (const APawn* Player = GetWorld()->GetFirstPlayerController() ? GetWorld()->GetFirstPlayerController()->GetPawn() : nullptr) { Params.AddIgnoredActor(Player); }
	const FVector Below = Near - FVector::UpVector * 400.;
	// A charge may still be passing over this mark. Project player blood
	// onto terrain and rock, never onto a moving collision box.
	const bool bPlayerMark = Cast<APawn>(Ignore) != nullptr;
	if (bPlayerMark)
	{
		for (TActorIterator<ADawnAnimal> It(GetWorld()); It; ++It) { Params.AddIgnoredActor(*It); }
	}
	const bool bHit = GetWorld()->LineTraceSingleByChannel(Hit, Near, Below, bPlayerMark ? ECC_Visibility : ECC_WorldStatic, Params);
	if (!bHit) { return false; }
	Point = Hit.ImpactPoint;
	Normal = Hit.ImpactNormal.Z > 0.5 ? Hit.ImpactNormal : FVector::UpVector;
	return true;
}

void ADawnBlood::BeginPool(const AActor* Source, const FVector& Center, float Radius, float GrowSeconds)
{
	for (const FPool& Pool : Pools) { if (Pool.Owner.Get() == Source) { return; } }
	if (!Material) { Material = BloodMaterial(this); Discs->SetMaterial(0, Material); Drops->SetMaterial(0, Material); }
	UE_LOG(LogTemp, Display, TEXT("BLOODMAT %s"), Material ? *Material->GetPathName() : TEXT("none"));
	FPool Pool{Source, Center, Radius, FMath::Max(GrowSeconds, 1.f), 0.f, 0};
	Pools.Add(Pool);
	bDirty = true;
}

void ADawnBlood::AddDrip(const AActor* Source, const FVector& Start, const FVector& Velocity)
{
	if (Falling.Num() > 40) { return; }
	if (!Material) { Material = BloodMaterial(this); Discs->SetMaterial(0, Material); Drops->SetMaterial(0, Material); }
	Falling.Add({Source, Start, Velocity, 0});
}

void ADawnBlood::AddSpot(const AActor* Source, const FVector& At, float Radius)
{
	FVector Point, Normal;
	if (!Ground(At, Point, Normal, Source)) { return; }
	const FQuat Rotation = FlatOn(Normal) * FQuat(FVector::UpVector, FMath::FRandRange(0.f, TWO_PI));
	const float Stretch = FMath::FRandRange(0.7f, 1.3f);
	Spots.Add({Source, FTransform(Rotation, Point + Normal * 0.5, FVector(Radius * 2.f * Stretch / 100.f, Radius * 2.f / Stretch / 100.f, DiscHeight))});
	bDirty = true;
}

void ADawnBlood::ClearFor(const AActor* Source)
{
	Pools.RemoveAll([Source](const FPool& Pool) { return Pool.Owner.Get() == Source; });
	Falling.RemoveAll([Source](const FDrip& Drip) { return Drip.Owner.Get() == Source; });
	Spots.RemoveAll([Source](const TPair<TWeakObjectPtr<const AActor>, FTransform>& Spot) { return Spot.Key.Get() == Source; });
	bDirty = true;
}

void ADawnBlood::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	for (FPool& Pool : Pools)
	{
		if (Pool.Age < Pool.Grow) { Pool.Age += DeltaSeconds; bDirty = true; }
	}
	FCollisionQueryParams ImpactParams(SCENE_QUERY_STAT(DawnBloodImpact), false);
	bool bImpactQueryReady = false;
	for (int32 I = Falling.Num() - 1; I >= 0; --I)
	{
		FDrip& Drip = Falling[I];
		Drip.Velocity.Z -= 980.f * DeltaSeconds;
		const FVector Next = Drip.Position + Drip.Velocity * DeltaSeconds;
		FHitResult Hit;
		const FCollisionQueryParams Params(SCENE_QUERY_STAT(DawnBloodDrip), false);
		// The playable floor includes dynamic terrain. Use the same channel as
		// animal footing and explicitly skip the two participants.
		const bool bPlayerDrop = Cast<APawn>(Drip.Owner.Get()) != nullptr;
		if (bPlayerDrop && !bImpactQueryReady)
		{
			ImpactParams.AddIgnoredActor(Drip.Owner.Get());
			for (TActorIterator<ADawnAnimal> It(GetWorld()); It; ++It) { ImpactParams.AddIgnoredActor(*It); }
			bImpactQueryReady = true;
		}
		const bool bLanded = GetWorld()->LineTraceSingleByChannel(Hit, Drip.Position, Next,
			bPlayerDrop ? ECC_Visibility : ECC_WorldStatic, bPlayerDrop ? ImpactParams : Params);
		if (bLanded)
		{
			AddSpot(Drip.Owner.Get(), Hit.ImpactPoint, FMath::FRandRange(1.2f, 3.2f));
			Falling.RemoveAtSwap(I);
		}
		else if (Next.Z < -5000.f) { Falling.RemoveAtSwap(I); }
		else { Drip.Position = Next; }
	}
	Drops->ClearInstances();
	for (const FDrip& Drip : Falling)
	{
		const bool bImpact = Cast<APawn>(Drip.Owner.Get()) != nullptr;
		const FVector Size = bImpact ? FVector(.018f, .007f, .007f) : FVector(.018f, .018f, .03f);
		const FQuat Rotation = bImpact ? Drip.Velocity.ToOrientationQuat() : FQuat::Identity;
		Drops->AddInstance(FTransform(Rotation, Drip.Position, Size), true);
	}
	if (bDirty) { Rebuild(); bDirty = false; }
}

void ADawnBlood::Rebuild()
{
	Discs->ClearInstances();
	for (FPool& Pool : Pools)
	{
		const float Spread = FMath::InterpEaseOut(0.f, 1.f, FMath::Clamp(Pool.Age / Pool.Grow, 0.f, 1.f), 2.f);
		if (Spread <= 0.01f) { continue; }
		FVector Point, Normal;
		if (!Ground(Pool.Center, Point, Normal, Pool.Owner.Get())) { UE_LOG(LogTemp, Display, TEXT("BLOODGROUND miss at %s"), *Pool.Center.ToString()); continue; }
		const FRandomStream Shape(GetTypeHash(Pool.Owner.Get()) & 0x7fff);
		for (int32 Lobe = 0; Lobe < 5; ++Lobe)
		{
			const float Angle = Lobe * 1.2566f + Shape.FRandRange(-0.4f, 0.4f);
			const float Reach = Lobe == 0 ? 0.f : Shape.FRandRange(0.25f, 0.5f) * Pool.Radius * Spread;
			const float Size = (Lobe == 0 ? 1.f : Shape.FRandRange(0.45f, 0.7f)) * Pool.Radius * Spread;
			const FVector Offset(FMath::Cos(Angle) * Reach, FMath::Sin(Angle) * Reach, 0.f);
			const float Stretch = Shape.FRandRange(0.8f, 1.25f);
			Discs->AddInstance(FTransform(FlatOn(Normal) * FQuat(FVector::UpVector, Angle),
				Point + Normal * (0.35f + Lobe * 0.05f) + Offset, FVector(Size * 2.f * Stretch / 100.f, Size * 2.f / Stretch / 100.f, DiscHeight)), true);
		}
	}
	for (const TPair<TWeakObjectPtr<const AActor>, FTransform>& Spot : Spots) { Discs->AddInstance(Spot.Value, true); }
	static int32 Counter = 0;
	if ((++Counter % 120) == 1) { UE_LOG(LogTemp, Display, TEXT("BLOODDISCS %d pools %d spots %d"), Discs->GetInstanceCount(), Pools.Num(), Spots.Num()); }
}

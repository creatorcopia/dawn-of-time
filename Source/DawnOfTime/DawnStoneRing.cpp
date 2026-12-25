// The Dawn of Time. Copyright (c) 2026 Joseph Sack.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "DawnFirePit.h"
#include "DawnStick.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "Components/AudioComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "NiagaraComponent.h"
#include "NiagaraSystem.h"
#include "Sound/SoundWave.h"

ADawnFirePit* ADawnFirePit::StartSite(APawn& Builder, FString& Reason)
{
	UWorld* World = Builder.GetWorld();
	const FVector Forward = Builder.GetActorForwardVector().GetSafeNormal2D();
	const FVector Right = Builder.GetActorRightVector().GetSafeNormal2D();
	const FVector Aim = Builder.GetActorLocation() + Forward * 112.;
	const FCollisionQueryParams Query(SCENE_QUERY_STAT(DawnRingGround), false, &Builder);
	auto FindFloor = [&](const FVector& P, FVector& Floor)
	{
		FHitResult Hit;
		if (!World->LineTraceSingleByChannel(Hit, P + FVector::UpVector * 25.,
			P - FVector::UpVector * 155., ECC_Visibility, Query) || Hit.ImpactNormal.Z < 0.97 ||
			Cast<APawn>(Hit.GetActor())) { return false; }
		Floor = Hit.ImpactPoint;
		return true;
	};

	FVector Center, Points[RingSize];
	auto ClearSite = [&](const FVector& Site)
	{
		// Separate interaction areas and keep loose pickup stones out of the ring.
		for (TActorIterator<ADawnFirePit> It(World); It; ++It)
		{
			if (FVector::Dist2D(Site, It->GetActorLocation()) < 2. * It->InteractRadius)
			{
				Reason = TEXT("Move farther away from the other fire pit");
				return false;
			}
		}
		for (TActorIterator<ADawnStick> It(World); It; ++It)
		{
			if (It->ItemType == EDawnItem::Stone && It->IsAvailable() &&
				FVector::Dist2D(It->GetItemMesh()->Bounds.Origin, Site) < 63.) { return false; }
		}
		if (!FindFloor(Site, Center) || FMath::Abs(Site.Z - Center.Z - Builder.GetSimpleCollisionHalfHeight()) > 15. ||
			World->OverlapBlockingTestByChannel(Center + FVector::UpVector * 88., FQuat::Identity,
				ECC_Pawn, FCollisionShape::MakeCapsule(74.f, 77.f), Query)) { return false; }
		for (int32 I = 0; I < RingSize; ++I)
		{
			const FVector Out = (-Forward).RotateAngleAxis(360. * I / RingSize, FVector::UpVector);
			FVector Foot;
			if (!FindFloor(Site + Out * 46., Points[I]) || FMath::Abs(Points[I].Z - Center.Z) > 3. ||
				!FindFloor(Site + Out * 90., Foot) || FMath::Abs(Foot.Z - Center.Z) > 9. ||
				World->OverlapBlockingTestByChannel(Foot + FVector::UpVector * 95., FQuat::Identity,
					ECC_Pawn, FCollisionShape::MakeCapsule(36.f, 91.f), Query)) { return false; }
		}
		return true;
	};

	// If one kneeling position is obstructed, try a small adjustment ahead
	// of the player before asking them to move.
	Reason = TEXT("Find a clear, level patch of ground for the fire pit");
	for (const FVector& Site : {Aim, Aim + Right * 34., Aim - Right * 34., Aim + Forward * 45.,
		Aim + Forward * 55. + Right * 32., Aim + Forward * 55. - Right * 32.})
	{
		if (!ClearSite(Site)) { continue; }
		auto* Pit = World->SpawnActor<ADawnFirePit>(Center, FRotator::ZeroRotator);
		if (Pit)
		{
			Pit->bPlayerBuilt = true;
			Pit->CreateLocalFire();
			for (int32 I = 0; I < RingSize; ++I) { Pit->RingPoints[I] = Points[I]; }
		}
		return Pit;
	}
	return nullptr;
}

int32 ADawnFirePit::ChooseStoneSlot(const FVector& From) const
{
	int32 Best = INDEX_NONE;
	for (int32 I = 0; CanAddStone() && I < RingSize; ++I)
	{
		if (!Occupied[I] && (Best == INDEX_NONE ||
			FVector::DistSquared2D(From, RingPoints[I]) < FVector::DistSquared2D(From, RingPoints[Best]))) { Best = I; }
	}
	return Best;
}

bool ADawnFirePit::PlaceStone(int32 Slot, ADawnStick& Stone)
{
	if (!CanAddStone() || Slot < 0 || Slot >= RingSize || Occupied[Slot] || Stone.ItemType != EDawnItem::Stone) { return false; }
	UStaticMeshComponent* Held = Stone.GetItemMesh();
	if (!Held || !Held->GetStaticMesh() || FVector::Dist2D(Held->Bounds.Origin, RingPoints[Slot]) > 6.) { return false; }
	// Keep the exact mesh and release pose in the structure. This lets the
	// original resource return to its gathering spot on its normal timer.
	auto* Rock = NewObject<UStaticMeshComponent>(this, NAME_None, RF_Transient);
	Rock->SetupAttachment(Root);
	Rock->SetStaticMesh(Held->GetStaticMesh());
	for (int32 I = 0; I < Held->GetNumMaterials(); ++I) { Rock->SetMaterial(I, Held->GetMaterial(I)); }
	Rock->SetRelativeTransform(Held->GetComponentTransform().GetRelativeTransform(Root->GetComponentTransform()));
	Rock->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	Rock->SetCollisionResponseToAllChannels(ECR_Ignore);
	Rock->SetGenerateOverlapEvents(false);
	Rock->SetCanEverAffectNavigation(false);
	Rock->RegisterComponent();
	Rim.Add(Rock);
	Stone.Consume();
	Occupied[Slot] = true;
	++StonesPlaced;
	return true;
}

void ADawnFirePit::CreateLocalFire()
{
	auto* Flame = NewObject<UNiagaraComponent>(this);
	Flame->SetupAttachment(Root);
	Flame->SetAutoActivate(false);
	Flame->SetAsset(LoadObject<UNiagaraSystem>(nullptr, TEXT("/Game/NiagaraExamples/FX_Misc/NS_Fire.NS_Fire")));
	Flame->SetRelativeLocation(FVector(0., 0., 2.));
	Flame->SetRelativeScale3D(FVector(0.85, 0.85, 2.2));
	Flame->SetVisibility(false);
	Flame->RegisterComponent();
	Effects.Add(Flame);
	EffectBase.Add(Flame->GetRelativeScale3D());

	auto* Glow = NewObject<UPointLightComponent>(this);
	Glow->SetupAttachment(Root);
	Glow->SetRelativeLocation(FVector(0., 0., 45.));
	Glow->SetVisibility(false);
	Glow->SetIntensityUnits(ELightUnits::Candelas);
	Glow->SetIntensity(7.f);
	Glow->SetAttenuationRadius(800.f);
	Glow->SetLightColor(FLinearColor::FromSRGBColor(FColor(255, 173, 97)));
	Glow->RegisterComponent();
	Lights.Add(Glow);
	LightBase.Add(Glow->Intensity);

	auto* Sound = NewObject<UAudioComponent>(this);
	Sound->SetupAttachment(Root);
	Sound->SetRelativeLocation(FVector(0., 0., 30.));
	Sound->SetAutoActivate(false);
	Sound->SetSound(LoadObject<USoundWave>(nullptr, TEXT("/Game/StoneAge/Audio/SW_CampfireCrackle.SW_CampfireCrackle")));
	Sound->RegisterComponent();
	Sounds.Add(Sound);
}

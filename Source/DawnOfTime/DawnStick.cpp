// The Dawn of Time. Copyright (c) 2026 Joseph Sack.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "DawnStick.h"
#include "DawnGatherSubsystem.h"
#include "Components/SphereComponent.h"
#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "UObject/ConstructorHelpers.h"
#include "TimerManager.h"

ADawnStick::ADawnStick()
{
	PrimaryActorTick.bCanEverTick = false;

	PickupSphere = CreateDefaultSubobject<USphereComponent>(TEXT("PickupSphere"));
	PickupSphere->InitSphereRadius(90.f);
	PickupSphere->SetCollisionProfileName(TEXT("OverlapAllDynamic"));
	PickupSphere->SetGenerateOverlapEvents(true);
	RootComponent = PickupSphere;

	Mesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Mesh"));
	Mesh->SetupAttachment(PickupSphere);
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cylinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	if (Cylinder.Succeeded())
	{
		Mesh->SetStaticMesh(Cylinder.Object);
	}
	for (int32 I = 0; I < 14; ++I)
	{
		const FString Asset = FString::Printf(TEXT("/Game/StoneAge/Branches/SM_GatherBranch_%02d.SM_GatherBranch_%02d"), I, I);
		ConstructorHelpers::FObjectFinder<UStaticMesh> Shape(*Asset);
		if (Shape.Succeeded()) { BranchShapes.Add(Shape.Object); }
	}
	// The engine cylinder is 100 units tall along Z; lay it flat and make it stick-sized (about 70 cm x 4 cm).
	Mesh->SetRelativeRotation(FRotator(90.f, 0.f, 0.f));
	Mesh->SetRelativeScale3D(FVector(0.04f, 0.04f, 0.7f));
}

bool ADawnStick::HasOakHandholds() const
{
	return ItemType == EDawnItem::Stick && Mesh->GetStaticMesh() &&
		(Mesh->GetStaticMesh()->GetFName() == TEXT("vfspfcjaw_tier_2") || Mesh->GetStaticMesh()->GetName().StartsWith(TEXT("SM_GatherBranch_")));
}

void ADawnStick::BeginPlay()
{
	Super::BeginPlay();
	if (ItemType == EDawnItem::Stick && !BranchShapes.IsEmpty() && Mesh->GetStaticMesh() &&
		(HasOakHandholds() || Mesh->GetStaticMesh()->GetPathName() == TEXT("/Engine/BasicShapes/Cylinder.Cylinder")))
	{
		int32 Index = 0;
		for (TActorIterator<ADawnStick> It(GetWorld()); It; ++It)
		{
			if (It->ItemType == EDawnItem::Stick && It->GetFName().LexicalLess(GetFName())) { ++Index; }
		}
		if (!HasOakHandholds()) { Mesh->SetRelativeRotation(FRotator::ZeroRotator); }
		Mesh->SetStaticMesh(BranchShapes[Index % BranchShapes.Num()]);
		Mesh->SetMaterial(0, nullptr);
		Mesh->SetWorldScale3D(FVector(0.525, 0.40, 0.40));
	}
	// Size the gatherable branch on the ground, before the player reaches for it.
	if (HasOakHandholds())
	{
		const double WidthScale = Mesh->GetComponentScale().GetAbsMax();
		if (WidthScale > 0.84)
		{
			Mesh->SetWorldScale3D(Mesh->GetComponentScale() * (0.84 / WidthScale));
		}
	}
	// Keep the full length while limiting the diameter at the two handholds.
	const bool bStraight = ItemType == EDawnItem::Stick && Mesh->GetStaticMesh() &&
		Mesh->GetStaticMesh()->GetPathName() == TEXT("/Engine/BasicShapes/Cylinder.Cylinder");
	if (HasOakHandholds() || bStraight)
	{
		FVector Scale = Mesh->GetComponentScale();
		const int32 Width = bStraight ? 0 : 2;
		const double Limit = bStraight ? 0.019 : 0.40;
		const double Factor = Limit / FMath::Max(Limit, FMath::Max(FMath::Abs(Scale[Width]), FMath::Abs(Scale.Y)));
		Scale[Width] *= Factor;
		Scale.Y *= Factor;
		Mesh->SetWorldScale3D(Scale);
	}
	GroundTransform = Mesh->GetRelativeTransform();
	PickupSphere->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Mesh->SetMobility(EComponentMobility::Movable);
	Mesh->SetCollisionResponseToAllChannels(ECR_Ignore);
	Mesh->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
}

void ADawnStick::TakeIntoHand(USceneComponent* Body, FName Socket)
{
	bCollected = true;
	Mesh->SetHiddenInGame(false);
	Mesh->AttachToComponent(Body, FAttachmentTransformRules::KeepWorldTransform, Socket);
}

void ADawnStick::Consume()
{
	Mesh->SetHiddenInGame(true);
	SetActorHiddenInGame(true);
	Mesh->AttachToComponent(RootComponent, FAttachmentTransformRules::KeepWorldTransform);
	Mesh->SetRelativeTransform(GroundTransform);
	GetWorldTimerManager().SetTimer(RespawnTimer, this, &ADawnStick::Respawn, RespawnSeconds, false);
}

void ADawnStick::Toss(const FVector& Velocity, const FVector& Spin)
{
	const FBox Box = Mesh->GetStaticMesh()->GetBoundingBox();
	const FTransform Start = Mesh->GetComponentTransform();
	FlightBody = NewObject<UBoxComponent>(this);
	FlightBody->SetBoxExtent((Box.GetExtent() * Start.GetScale3D().GetAbs()).ComponentMax(FVector(1.)));
	FlightBody->SetWorldTransform(FTransform(Start.GetRotation(), Start.TransformPosition(Box.GetCenter())));
	FlightBody->SetCollisionObjectType(ECC_PhysicsBody);
	FlightBody->SetCollisionResponseToAllChannels(ECR_Ignore);
	FlightBody->SetCollisionResponseToChannel(ECC_WorldStatic, ECR_Block);
	FlightBody->SetCollisionResponseToChannel(ECC_WorldDynamic, ECR_Block);
	FlightBody->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	FlightBody->BodyInstance.bUseCCD = true;
	FlightBody->RegisterComponent();
	FlightBody->SetSimulatePhysics(true);
	Mesh->AttachToComponent(FlightBody, FAttachmentTransformRules::KeepWorldTransform);
	FlightBody->SetPhysicsLinearVelocity(Velocity);
	FlightBody->SetPhysicsAngularVelocityInRadians(Spin);
	GetWorldTimerManager().SetTimer(LandingTimer, this, &ADawnStick::CheckLanding, 0.1f, true);
}

void ADawnStick::CheckLanding()
{
	if (FlightBody->IsAnyRigidBodyAwake()) { return; }
	PlaceOnGround();
	FlightBody->DestroyComponent();
	FlightBody = nullptr;
	GetWorldTimerManager().ClearTimer(LandingTimer);
}

void ADawnStick::PlaceOnGround()
{
	Mesh->AttachToComponent(RootComponent, FAttachmentTransformRules::KeepWorldTransform);
	bCollected = false;
	SetActorHiddenInGame(false);
	Mesh->SetHiddenInGame(false);
}

void ADawnStick::Respawn()
{
	bCollected = false;
	SetActorHiddenInGame(false);
	Mesh->SetHiddenInGame(false);
}




// The Dawn of Time. Copyright (c) 2026 Joseph Sack.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "DawnSafetyNet.h"
#include "DawnGatherSubsystem.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/Pawn.h"
#include "Kismet/GameplayStatics.h"

namespace
{
	constexpr float SupportRadius = 4.f; // cm from the centre of the stance

	bool IsRock(const UPrimitiveComponent* Component)
	{
		const UStaticMeshComponent* Static = Cast<UStaticMeshComponent>(Component);
		const UStaticMesh* Mesh = Static ? Static->GetStaticMesh() : nullptr;
		if (!Mesh) { return false; }
		static const FName RockMeshes[] = {
			TEXT("pkeeM_tier_2"), TEXT("tcvscgada_tier_2"),
			TEXT("tjtsfbpfa_tier_2"), TEXT("xibsff1_tier_2")
		};
		for (FName Name : RockMeshes)
		{
			if (Mesh->GetFName() == Name) { return true; }
		}
		return false;
	}

	void ConfigureFooting(ACharacter& Character)
	{
		// The imported boulders' convex hulls bridge cavities and overhangs.
		// Both movement sweeps and floor queries use the capsule's trace mode.
		UCapsuleComponent* Capsule = Character.GetCapsuleComponent();
		Capsule->bTraceComplexOnMove = true;
		UCharacterMovementComponent* Move = Character.GetCharacterMovement();
		Move->PerchRadiusThreshold = FMath::Max(0.f, Capsule->GetScaledCapsuleRadius() - SupportRadius);
		Move->PerchAdditionalHeight = 0.f;

		// Fern leaves between rocks must not become footholds. Keep other
		// channels intact for visibility traces and non-character interactions.
		for (TActorIterator<AStaticMeshActor> It(Character.GetWorld()); It; ++It)
		{
			UStaticMeshComponent* Component = It->GetStaticMeshComponent();
			const UStaticMesh* Mesh = Component->GetStaticMesh();
			if (Mesh && Mesh->GetPathName().StartsWith(TEXT("/Game/PN_Fern/Meshes/fern_")))
			{
				Component->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
			}
		}
	}
}

void ADawnSafetyNet::CheckRockGap(ACharacter& Character, float DeltaSeconds)
{
	UCapsuleComponent* Capsule = Character.GetCapsuleComponent();
	UCharacterMovementComponent* Move = Character.GetCharacterMovement();
	if (!Capsule->IsQueryCollisionEnabled() || (!Move->IsWalking() && !Move->IsFalling()))
	{
		UnsupportedSeconds = 0.f;
		return;
	}

	const FVector Center = Capsule->GetComponentLocation();
	const float Half = Capsule->GetScaledCapsuleHalfHeight();
	const float Radius = Capsule->GetScaledCapsuleRadius();
	const float Scale = Capsule->GetShapeScale();
	const ECollisionChannel Channel = Capsule->GetCollisionObjectType();
	const FCollisionQueryParams Query(SCENE_QUERY_STAT(DawnRockGap), true, &Character);
	const FCollisionResponseParams Response(Capsule->GetCollisionResponseToChannels());
	auto SetRadius = [&](float NewRadius)
	{
		Capsule->SetCapsuleRadius(NewRadius);
		Move->PerchRadiusThreshold = FMath::Max(0.f, Capsule->GetScaledCapsuleRadius() - SupportRadius);
		Move->bForceNextFloorCheck = true;
	};

	if (NormalRadius > 0.f)
	{
		// Avoid expanding into a wall or pushing the character back up the seam.
		const FCollisionShape Full = FCollisionShape::MakeCapsule(NormalRadius * Scale, Half);
		if (!GetWorld()->OverlapBlockingTestByChannel(Center, FQuat::Identity, Channel, Full, Query, Response))
		{
			SetRadius(NormalRadius);
			NormalRadius = 0.f;
		}
		return;
	}

	// A normal jump crosses its apex quickly. Only inspect a sustained stall.
	constexpr float TightRadius = 23.f;
	if (Radius <= TightRadius || Move->Velocity.SizeSquared() > FMath::Square(20.f) ||
		(Move->IsWalking() && !IsRock(Move->CurrentFloor.HitResult.GetComponent())))
	{
		UnsupportedSeconds = 0.f;
		return;
	}
	UnsupportedSeconds += DeltaSeconds;
	if (UnsupportedSeconds < .2f) { return; }
	UnsupportedSeconds = 0.f;

	// Require room for the entire narrower body to descend. A seam between
	// two footholds or an ordinary slope must still support the character.
	const FCollisionShape Tight = FCollisionShape::MakeCapsule(TightRadius, Half);
	if (GetWorld()->SweepTestByChannel(Center, Center - FVector(0, 0, 14), FQuat::Identity,
		Channel, Tight, Query, Response)) { return; }

	TArray<FOverlapResult> Nearby;
	GetWorld()->OverlapMultiByObjectType(Nearby, Center, FQuat::Identity,
		FCollisionObjectQueryParams(ECC_WorldStatic), FCollisionShape::MakeCapsule(Radius + 6.f, Half), Query);
	const UPrimitiveComponent* FirstRock = nullptr;
	for (const FOverlapResult& Hit : Nearby)
	{
		const UPrimitiveComponent* Other = Hit.GetComponent();
		if (Other == FirstRock || !IsRock(Other) || Other->GetCollisionResponseToChannel(Channel) != ECR_Block) { continue; }
		if (!FirstRock) { FirstRock = Other; continue; }

		// Keep the feet and head at their present height. Let gravity handle
		// the descent rather than teleporting or disabling world collision.
		NormalRadius = Capsule->GetUnscaledCapsuleRadius();
		SetRadius(TightRadius / Scale);
		if (Move->IsWalking()) { Move->SetMovementMode(MOVE_Falling); }
		break;
	}
}

ADawnSafetyNet::ADawnSafetyNet()
{
	PrimaryActorTick.bCanEverTick = true;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
}

void ADawnSafetyNet::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	APawn* Player = UGameplayStatics::GetPlayerPawn(this, 0);
	if (!Player)
	{
		return;
	}
	if (!bHaveStart)
	{
		if (ACharacter* Character = Cast<ACharacter>(Player))
		{
			ConfigureFooting(*Character);
		}
		StartLocation = Player->GetActorLocation();
		StartRotation = Player->GetActorRotation();
		bHaveStart = true;
		return;
	}
	if (Player->GetActorLocation().Z >= KillHeight)
	{
		if (ACharacter* Character = Cast<ACharacter>(Player))
		{
			CheckRockGap(*Character, DeltaSeconds);
		}
		return;
	}

	if (ACharacter* Character = Cast<ACharacter>(Player))
	{
		if (UCharacterMovementComponent* Move = Character->GetCharacterMovement())
		{
			Move->StopMovementImmediately();
		}
	}
	Player->SetActorLocationAndRotation(StartLocation + FVector(0, 0, 30.f), StartRotation, false, nullptr, ETeleportType::TeleportPhysics);
	if (UDawnGatherSubsystem* G = GetWorld()->GetSubsystem<UDawnGatherSubsystem>())
	{
		G->AddNote(TEXT("You found your way back"), FLinearColor(0.78f, 0.86f, 1.f));
	}
}

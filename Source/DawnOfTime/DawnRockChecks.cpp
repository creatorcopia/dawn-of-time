// The Dawn of Time. Copyright (c) 2026 Joseph Sack.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#if WITH_EDITOR
#include "AssetCompilingManager.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Engine/StaticMeshActor.h"
#include "Components/StaticMeshComponent.h"
#include "HAL/IConsoleManager.h"
#include "GameFramework/Character.h"
#include "Components/CapsuleComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Physics/Experimental/PhysScene_Chaos.h"

namespace
{
	// The Python commandlet loads the map as data, without beginning play.
	void PrepareRockQueries(UWorld* World)
	{
		if (!IsRunningCommandlet() || !World || World->IsGameWorld()) { return; }
		FAssetCompilingManager::Get().FinishAllCompilation();
		if (!World->GetPhysicsScene())
		{
			World->ClearWorldComponents();
			World->CreatePhysicsScene();
			World->UpdateWorldComponents(true, true);
		}
		World->GetPhysicsScene()->ProcessDeferredCreatePhysicsState();
		int32 Total = 0, Active = 0;
		for (TActorIterator<AStaticMeshActor> It(World); It; ++It)
		{
			auto* Mesh = It->GetStaticMeshComponent();
			if (!Mesh || !Mesh->IsQueryCollisionEnabled()) { continue; }
			++Total;
			if (!Mesh->IsPhysicsStateCreated()) { Mesh->CreatePhysicsState(false); }
			if (Mesh->IsPhysicsStateCreated()) { ++Active; }
		}
		UE_LOG(LogTemp, Display, TEXT("Rock checks prepared %d/%d surfaces"), Active, Total);
	}

	FAutoConsoleCommandWithWorld RockQueries(TEXT("Dawn.PrepareRockQueries"),
		TEXT("Prepare static collision for offline map checks."), FConsoleCommandWithWorldDelegate::CreateStatic(&PrepareRockQueries));

	void TestDrop(const TArray<FString>& Args, UWorld* World)
	{
		if (!IsRunningCommandlet() || !World || World->IsGameWorld() || Args.Num() < 3) { return; }
		World->bForceUseMovementComponentInNonGameWorld = true;
		for (TActorIterator<ACharacter> It(World); It; ++It)
		{
			if (!It->GetActorLabel().Contains(TEXT("Caveman"))) { continue; }
			ACharacter* Hero = *It;
			UCapsuleComponent* Shape = Hero->GetCapsuleComponent();
			UCharacterMovementComponent* Move = Hero->GetCharacterMovement();
			Move->SetUpdatedComponent(Shape);
			Shape->bTraceComplexOnMove = true;
			Move->PerchRadiusThreshold = Shape->GetScaledCapsuleRadius() - 4.f;
			Move->PerchAdditionalHeight = 0.f;
			Move->bRunPhysicsWithNoController = true;
			Move->StopMovementImmediately();
			const FVector Center(FCString::Atod(*Args[0]), FCString::Atod(*Args[1]), FCString::Atod(*Args[2]));
			Hero->SetActorLocation(Center, false, nullptr, ETeleportType::TeleportPhysics);
			Move->SetMovementMode(MOVE_Falling);
			Move->bForceNextFloorCheck = true;
			const float Step = Args.Num() >= 4 ? 1.f / FMath::Clamp(FCString::Atof(*Args[3]), 20.f, 120.f) : .025f;
			const FVector Input = Args.Num() >= 6 ? FVector(FCString::Atod(*Args[4]), FCString::Atod(*Args[5]), 0) : FVector::ZeroVector;
			for (int32 Index = 0; Index < FMath::RoundToInt(4.f / Step); ++Index)
			{
				if (Index * Step >= 1.f && Index * Step < 2.5f && Move->IsWalking() && !Input.IsNearlyZero())
				{
					Move->Velocity = Input * 350.f;
				}
				Move->StartNewPhysics(Step, 0);
			}
			return;
		}
	}
	FAutoConsoleCommandWithWorldAndArgs RockDrop(TEXT("Dawn.TestRockDrop"),
		TEXT("Offline movement at X Y Z [FPS dx dy]"), FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&TestDrop));
}
#endif

// The Dawn of Time. Copyright (c) 2026 Joseph Sack.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "DawnCrafting.h"
#include "DawnCavemanAnimInstance.h"
#include "DawnFirePit.h"
#include "DawnGatherSubsystem.h"
#include "DawnStick.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"

void ADawnCrafting::SeedGrass(ACharacter& Character)
{
	bGrassSeeded = true;
	if (!GrassMesh) { return; }
	FRandomStream Random(4183);
	auto Plant = [&](FVector Position)
	{
		FHitResult Floor;
		if (!GetWorld()->LineTraceSingleByChannel(Floor, Position + FVector::UpVector * 125.,
			Position - FVector::UpVector * 220., ECC_Visibility, FCollisionQueryParams(NAME_None, false, &Character))
			|| Floor.ImpactNormal.Z < .93 || Cast<APawn>(Floor.GetActor()) || Cast<ADawnStick>(Floor.GetActor())) { return; }
		for (auto Patch : GrassPatches)
		{
			if (FVector::Dist2D(Patch->GetComponentLocation(), Floor.ImpactPoint) < 80.) { return; }
		}
		for (TActorIterator<ADawnFirePit> It(GetWorld()); It; ++It)
		{
			if (FVector::Dist2D(It->GetActorLocation(), Floor.ImpactPoint) < 135.) { return; }
		}
		auto* Patch = NewObject<UStaticMeshComponent>(this);
		Patch->SetStaticMesh(GrassMesh);
		Patch->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Patch->SetCanEverAffectNavigation(false);
		Patch->SetupAttachment(RootComponent);
		Patch->RegisterComponent();
		const float Width = Random.FRandRange(.84f, 1.16f);
		Patch->SetWorldTransform(FTransform(FRotator(0., Random.FRandRange(0.f, 360.f), 0.),
			Floor.ImpactPoint + FVector::UpVector * 7., FVector(Width, Width, 1.)));
		GrassPatches.Add(Patch);
	};
	Plant(Character.GetActorLocation() + FVector(72., -84., 0.));
	for (TActorIterator<ADawnFirePit> It(GetWorld()); It; ++It)
	{
		Plant(It->GetActorLocation() + FVector(-155., -90., 0.));
		Plant(It->GetActorLocation() + FVector(148., 85., 0.));
	}
	for (TActorIterator<ADawnStick> It(GetWorld()); It; ++It)
	{
		if (It->ItemType != EDawnItem::Stick) { continue; }
		const FVector Offset = FVector(116., 0., 0.).RotateAngleAxis(Random.FRandRange(0.f, 360.f), FVector::UpVector);
		Plant(It->GetActorLocation() + Offset);
	}
}

bool ADawnCrafting::UpdateGrass(APlayerController& PC, ACharacter& Character, UDawnGatherSubsystem& Gather,
	const FTransform (&Hands)[2], float DeltaSeconds)
{
	if (!bGrassSeeded) { SeedGrass(Character); }
	const FVector Player = Character.GetActorLocation();
	const bool Pressed = PC.WasInputKeyJustPressed(GrassKey);
	const FLinearColor HintColor(1.f, .86f, .54f);
	if (GrassAction == EGrassAction::None)
	{
		if (!CanStartFieldWork() || PackAction != EPackAction::None)
		{
			if (Pressed) { Gather.AddNote(TEXT("Finish this action before gathering grass"), HintColor); }
			return false;
		}
		bool Occupied[2] = {};
		for (const FHeldMaterial& Held : HeldMaterials)
		{
			if (Held.Item.IsValid()) { Occupied[Held.Side] = true; }
		}
		if (Gather.HasSpear() || (Occupied[0] && Occupied[1]))
		{
			GrassPrompt = FString::Printf(TEXT("[%s]  Dry grass    Free a hand first"), *GrassKey.GetDisplayName().ToString());
			if (Pressed)
			{
				Gather.AddNote(Gather.HasSpear() ? TEXT("Set down the carried tool before gathering grass") :
					TEXT("Both hands are full    [X]  Drop an item to gather grass"), HintColor);
			}
			return false;
		}
		UStaticMeshComponent* Closest = nullptr;
		double Range = TNumericLimits<double>::Max();
		for (auto Patch : GrassPatches)
		{
			if (!IsValid(Patch)) { continue; }
			const FVector D = Patch->GetComponentLocation() - Player;
			if (D.Size2D() < Range && FMath::Abs(D.Z + Character.GetSimpleCollisionHalfHeight()) < 75.)
			{
				Closest = Patch;
				Range = D.Size2D();
			}
		}
		const bool InRange = Closest && Range <= GrassWalkRadius;
		GrassPrompt = FString::Printf(TEXT("[%s]  %s"), *GrassKey.GetDisplayName().ToString(),
			InRange ? TEXT("Gather dry grass for tinder") : TEXT("Find dry grass"));
		if (!Pressed) { return false; }
		if (!Closest)
		{
			Gather.AddNote(TEXT("No dry grass here. Look for golden tufts near loose branches"), HintColor);
			return false;
		}
		if (!InRange)
		{
			const FVector Toward = Closest->GetComponentLocation() - Player;
			const double Yaw = FMath::FindDeltaAngleDegrees(double(PC.GetControlRotation().Yaw), Toward.Rotation().Yaw);
			const TCHAR* Direction = FMath::Abs(Yaw) < 30. ? TEXT("ahead") : FMath::Abs(Yaw) > 150. ?
				TEXT("behind you") : Yaw > 0. ? TEXT("to the right") : TEXT("to the left");
			Gather.AddNote(FString::Printf(TEXT("Dry grass   %.1f m %s    Move within %.0f m"), Range / 100., Direction,
				GrassWalkRadius / 100.f), HintColor);
			return false;
		}
		// A longer walk should never take the player across a burning campfire.
		for (TActorIterator<ADawnFirePit> It(GetWorld()); It; ++It)
		{
			if (!It->bLit) { continue; }
			FVector Center = It->GetActorLocation();
			Center.Z = Player.Z;
			FVector End = Closest->GetComponentLocation();
			End.Z = Player.Z;
			if (FMath::PointDistToSegment(Center, Player, End) < It->FlameRadius + 36.)
			{
				Gather.AddNote(TEXT("Step clear of the fire to reach the grass"), HintColor);
				return false;
			}
		}
		GrassPrompt.Reset();
		GrassSide = Occupied[0] ? 1 : 0;
		Sheaf = Closest;
		GrassTarget = Sheaf->GetComponentLocation();
		GrassAction = EGrassAction::ApproachPick;
		FireApproachTime = 0.f;
	}
	const FTransform& Hand = Hands[GrassSide];
	const double Sign = GrassSide == 0 ? 1. : -1.;
	auto* Anim = CastChecked<UDawnCavemanAnimInstance>(VisibleBody->GetAnimInstance());
	if (bGrassHeld)
	{
		Anim->SetMaterialGrip(GrassSide, true, false);
		Sheaf->SetWorldTransform(GrassInHand * Hand);
	}
	if (GrassAction == EGrassAction::Carry)
	{
		if (Pressed) { Gather.AddNote(TEXT("Already holding dry grass    [B]  Lay tinder    [X]  Set down"), HintColor); }
		ADawnFirePit* Site = nullptr;
		for (TActorIterator<ADawnFirePit> It(GetWorld()); It; ++It)
		{
			if (FVector::Dist2D(Player, It->GetActorLocation()) <= It->InteractRadius) { Site = *It; break; }
		}
		PromptText = Site ? TEXT("[B]  Lay grass in fire pit") : TEXT("[B]  Start a fire site ahead");
		PromptText += TEXT("     [X]  Set grass down");
		const bool Drop = PC.WasInputKeyJustPressed(EKeys::X);
		if (!Drop && !PC.WasInputKeyJustPressed(SetStickDownKey)) { return true; }
		if (Drop)
		{
			FHitResult Hit;
			const FVector Aim = Player + Character.GetActorForwardVector() * 45.;
			if (!GetWorld()->LineTraceSingleByChannel(Hit, Aim, Aim - FVector::UpVector * 155., ECC_Visibility,
				FCollisionQueryParams(NAME_None, false, &Character)) || Hit.ImpactNormal.Z < .9) { return true; }
			GrassTarget = Hit.ImpactPoint + FVector::UpVector * 7.;
		}
		else
		{
			FString Reason;
			if (!Site) { Site = ADawnFirePit::StartSite(Character, Reason); }
			if (!Site || !Site->CanLayGrass())
			{
				Gather.AddNote(Site ? TEXT("This fire already has tinder") : Reason, FLinearColor::White);
				return true;
			}
			PlacementFire = Site;
			GrassTarget = Site->GetActorLocation() + FVector::UpVector * 7.;
		}
		GrassAction = EGrassAction::ApproachLay;
		FireApproachTime = 0.f;
	}
	if (GrassAction == EGrassAction::ApproachPick || GrassAction == EGrassAction::ApproachLay)
	{
		FireApproachTime += DeltaSeconds;
		if (FireApproachTime > 6.f)
		{
			Gather.AddNote(TEXT("Move closer to a clear spot"), FLinearColor::White);
			ClearMaterialAction();
			return true;
		}
		if (FireApproachTime == DeltaSeconds) { PickupFacing = (GrassTarget - Player).Rotation().Yaw - 18. * Sign; }
		const FRotator Facing(0., PickupFacing, 0.);
		const FVector Step = GrassTarget - Facing.RotateVector(FVector(43., 14. * Sign, 0.)) - Player;
		PromptText = bGrassHeld ? TEXT("Moving into reach") : TEXT("Approaching dry grass");
		if (Step.Size2D() > 4.)
		{
			Character.AddMovementInput(Step.GetSafeNormal2D(), FMath::Clamp(Step.Size2D()/80., .15, .62), true);
			return true;
		}
		Character.GetCharacterMovement()->StopMovementImmediately();
		if (!Character.GetActorRotation().Equals(Facing, .5f))
		{
			Character.SetActorRotation(FMath::RInterpConstantTo(Character.GetActorRotation(), Facing, DeltaSeconds, 240.f));
			return true;
		}
		GrassAction = bGrassHeld ? EGrassAction::Lay : EGrassAction::Pull;
		PlacementStart = Hand;
		PlacementGrip = FTransform(FRotationMatrix::MakeFromZX(Facing.Vector(), -FVector::UpVector).ToQuat(), GrassTarget);
		PlacementRelative = Sheaf->GetComponentTransform();
		BeginSpearHandling(PC, Character);
		if (PlacementFire.IsValid())
		{
			PickupSide = GrassSide;
			bFramingFirePit = true;
			BeginFieldView(PC, Character);
		}
	}
	const bool Pull = GrassAction == EGrassAction::Pull;
	const float T = TransferTime;
	const float Lower = FMath::SmoothStep(0.f, 1.08f, T);
	const float Rise = FMath::SmoothStep(1.45f, 2.42f, T);
	const float Close = FMath::SmoothStep(1.06f, 1.32f, T);
	FDawnSpearTransferPose Pose;
	Pose.Side = GrassSide;
	Pose.bMaterial = true;
	Pose.bBraceFreeHand = HeldMaterials.IsEmpty();
	Pose.Bend = Lower * (1.f - Rise);
	Pose.Reach = FMath::SmoothStep(0.f, .22f, T) * (1.f - Rise);
	Pose.Fingers = Pull ? Close : 1.f - Close;
	Pose.GroundOffset = Character.GetActorTransform().InverseTransformPositionNoScale(GrassTarget);
	Pose.Grip.Blend(PlacementStart, PlacementGrip, Lower);
	Anim->SetSpearTransfer(Pose);
	PromptText = Pull ? TEXT("Gathering dry grass") : PlacementFire.IsValid() ? TEXT("Spreading the tinder") : TEXT("Setting down grass");
	if (Pull && !bGrassHeld)
	{
		Sheaf->SetWorldScale3D(FMath::Lerp(PlacementRelative.GetScale3D(), FVector(.35,.35,1.), Close));
	}
	if (T >= 1.2f && bGrassHeld != Pull)
	{
		if (FVector::Dist(Hand.GetLocation(), GrassTarget) > 5.)
		{
			if (Pull) { Sheaf->SetWorldTransform(PlacementRelative); }
			ClearMaterialAction();
			Gather.AddNote(TEXT("Try reaching from a clearer side"), FLinearColor::White);
			return true;
		}
		if (Pull)
		{
			Sheaf->AttachToComponent(VisibleBody.Get(), FAttachmentTransformRules::KeepWorldTransform,
				GrassSide == 0 ? TEXT("hand_r") : TEXT("hand_l"));
			GrassPatches.Remove(Sheaf);
			GrassInHand = Sheaf->GetComponentTransform().GetRelativeTransform(Hand);
			GrassInHand.SetScale3D(FVector(.35, .35, 1.));
		}
		else
		{
			PlacementRelative = Sheaf->GetComponentTransform();
			if (PlacementFire.IsValid())
			{
				if (!PlacementFire->LayGrass(*Sheaf)) { ClearMaterialAction(); return true; }
			}
			else
			{
				Sheaf->AttachToComponent(RootComponent, FAttachmentTransformRules::KeepWorldTransform);
				GrassPatches.Add(Sheaf);
			}
		}
		bGrassHeld = Pull;
	}
	if (!Pull && !bGrassHeld)
	{
		// Spread and flatten the sheaf only as the palm opens.
		const bool Bed = PlacementFire.IsValid();
		FTransform Rest(FRotator(0., PickupFacing, 0.), GrassTarget - FVector::UpVector * (Bed ? 5. : 0.),
			Bed ? FVector(1.08, 1.08, .23) : FVector::OneVector);
		FTransform Fan;
		Fan.Blend(PlacementRelative, Rest, FMath::SmoothStep(1.2f, 1.72f, T));
		Sheaf->SetWorldTransform(Fan);
	}
	TransferTime += FMath::Min(DeltaSeconds, 1.f/30.f);
	if (T >= 2.45f) { ClearMaterialAction(); }
	return true;
}

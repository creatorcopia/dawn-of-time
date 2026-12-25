// The Dawn of Time. Copyright (c) 2026 Joseph Sack.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "DawnCrafting.h"
#include "DawnAnimal.h"
#include "DawnBlood.h"
#include "DawnCavemanAnimInstance.h"
#include "DawnGatherSubsystem.h"
#include "DawnFirePit.h"
#include "DawnStick.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/RectLightComponent.h"
#include "Components/DirectionalLightComponent.h"
#include "Engine/DirectionalLight.h"
#include "EngineUtils.h"
#include "Components/StaticMeshComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"

namespace
{
	float Ease(float From, float To, float Time) { return FMath::SmoothStep(From, To, Time); }

	FTransform WorkGrip(FVector Position, FVector Axis, FVector Facing)
	{
		return FTransform(FRotationMatrix::MakeFromZX(Axis, Facing).ToQuat(), Position);
	}

	// The flake projects past the index knuckle, at an angle to the line across the fist.
	const FQuat KnifeInGrip(FVector::RightVector, FMath::DegreesToRadians(69.));
	const FVector CutScale(0.72, 0.46, 0.52);
	constexpr float CutAtRim = 6.35f;
	constexpr float CutRelease = 6.95f;
	constexpr float CutSettled = 7.16f;
	constexpr float StowFinished = 8.25f;
}

bool ADawnCrafting::InCloseup() const
{
	return bFramingFirePit || PackAction == EPackAction::Weave || FieldScene == EFieldScene::Hunt ||
		FieldScene == EFieldScene::MakeKnife || FieldScene == EFieldScene::Carve;
}

bool ADawnCrafting::CanStartFieldWork() const
{
	return GrassAction == EGrassAction::None && FieldScene == EFieldScene::None && !TransferController.IsValid() && !PickupItem.IsValid() &&
		!ApproachingFire.IsValid() && !StrikingFire.IsValid() && !HeldRoast.IsValid() && !bAssembling && !bTransferringSpear && !bSwitchingHands;
}

FString ADawnCrafting::HarvestPrompt(const UDawnGatherSubsystem& Gather) const
{
	if (FieldScene == EFieldScene::ApproachCarcass) { return TEXT("Walking to the buffalo"); }
	if (Gather.HasSpear()) { return FString::Printf(TEXT("[%s]  Set down spear to work"), *SpearTransferKey.GetDisplayName().ToString()); }
	if (!Gather.HasKnife())
	{
		return FString::Printf(TEXT("Hold two stones and press %s to craft a knife"), *KnifeKey.GetDisplayName().ToString());
	}
	if (!HeldMaterials.IsEmpty()) { return TEXT("Free both hands to harvest"); }
	if (!HasPack()) { return TEXT("Weave a carrying basket [P] with 4 sticks and a stone for the meat"); }
	if (PackCount() >= PackCapacity) { return TEXT("Make room in the basket to harvest"); }
	return {};
}

void ADawnCrafting::TryHarvest(ADawnAnimal& Animal)
{
	auto* PC = UGameplayStatics::GetPlayerController(this, 0);
	auto* Character = PC ? Cast<ACharacter>(PC->GetPawn()) : nullptr;
	auto* Gather = GetWorld()->GetSubsystem<UDawnGatherSubsystem>();
	if (!Character || !Gather || !Gather->HasKnife() || !CanStartFieldWork() || !Animal.CanHarvest() ||
		Gather->HasSpear() || !HeldMaterials.IsEmpty() || !HasPack() || PackCount() >= PackCapacity || ThrustMontageId != INDEX_NONE ||
		!Character->GetCharacterMovement()->IsMovingOnGround() || !VisibleBody.IsValid()) { return; }
	const FVector Torso = Animal.HarvestPoint(0.);
	ApproachSide = FVector::DotProduct(Character->GetActorLocation() - Torso, Animal.GetActorRightVector()) >= 0. ? 1.f : -1.f;
	WorkPoint = Animal.HarvestPoint(ApproachSide);
	SceneAnimal = &Animal;
	SceneController = PC;
	SceneTime = 0.f;
	FieldScene = EFieldScene::ApproachCarcass;
	PC->SetIgnoreMoveInput(true);
}

FTransform ADawnCrafting::KnifeAtBelt(const ACharacter& Character) const
{
	const FVector Hip = VisibleBody->GetSocketLocation(TEXT("pelvis"));
	const FVector Right = Character.GetActorRightVector(), Forward = Character.GetActorForwardVector();
	return WorkGrip(Hip + Right * 18. + Forward * 6. + FVector::UpVector * 2.,
		(-FVector::UpVector - Forward * 0.25).GetSafeNormal(), Right);
}

void ADawnCrafting::PlaceKnife(const FTransform& Grip)
{
	if (!FieldKnife->GetStaticMesh()) { return; }
	const FBox Box = FieldKnife->GetStaticMesh()->GetBoundingBox();
	const FVector Scale = FVector(5.8, 2.4, 18.) / Box.GetSize().ComponentMax(FVector(0.01));
	FVector Hold = Box.GetCenter();
	Hold.Z = FMath::Lerp(Box.Min.Z, Box.Max.Z, 0.25);
	FTransform Placed(Grip.GetRotation(), Grip.GetLocation(), Scale);
	Placed.AddToTranslation(-Placed.TransformVector(Hold));
	FieldKnife->SetWorldTransform(Placed);
	FieldKnife->SetVisibility(true);
}

void ADawnCrafting::BeginFieldView(APlayerController& PC, ACharacter& Character)
{
	SceneController = &PC;
	if (!IsValid(FieldCamera))
	{
		FActorSpawnParameters Params;
		Params.Owner = this;
		Params.ObjectFlags |= RF_Transient;
		FieldCamera = GetWorld()->SpawnActor<ACameraActor>(FVector::ZeroVector, FRotator::ZeroRotator, Params);
		if (FieldCamera)
		{
			FieldFill = NewObject<URectLightComponent>(FieldCamera);
			FieldFill->SetupAttachment(FieldCamera->GetRootComponent());
			FieldFill->SetMobility(EComponentMobility::Movable);
			FieldFill->SetSourceWidth(105.f);
			FieldFill->SetSourceHeight(80.f);
			FieldFill->SetAttenuationRadius(440.f);
			FieldFill->SetCastShadows(false);
			FieldFill->SetIntensityUnits(ELightUnits::Lumens);
			FieldFill->RegisterComponent();
		}
	}
	if (!FieldCamera) { return; }
	if (FieldFill)
	{
		// Broad daylight bounce keeps the stone edge and the lifted portion legible
		// under the hands. Scale it with the actual sun so the shot still works at night.
		float SunLux = 0.f;
		for (TActorIterator<ADirectionalLight> It(GetWorld()); It; ++It)
		{
			const auto* Light = It->GetLightComponent();
			if (Light && Light->IsVisible()) { SunLux = FMath::Max(SunLux, Light->Intensity); }
		}
		FieldFill->SetIntensity(SunLux * 4.f);
		FieldFill->SetVisibility(!bFramingFirePit && FieldScene != EFieldScene::Hunt && SunLux > 0.f);
	}
	PreviousView = PC.GetViewTarget();
	FrameFieldView(Character);
	PC.SetViewTargetWithBlend(FieldCamera, 0.32f, VTBlend_EaseInOut, 2.f, true);
}

void ADawnCrafting::FrameFieldView(ACharacter& Character)
{
	if (!FieldCamera) { return; }
	const FVector Forward = Character.GetActorForwardVector(), Right = Character.GetActorRightVector(), Up = FVector::UpVector;
	const FVector Player = Character.GetActorLocation();
	FVector Focus, Offset;
	float Fov = 45.f;
	if (bFramingFirePit && PlacementFire.IsValid())
	{
		// Look across the working hand so the player's back never covers the release.
		const FVector Pit = PlacementFire->GetActorLocation();
		const FVector Side = Right * (PickupSide == 0 ? 1. : -1.);
		Focus = Pit - Forward * 17. + Up * (GrassAction == EGrassAction::Lay ? 13. : 32.);
		Offset = Forward * 86. + Side * 139. + Up * 92.;
		Fov = 54.f;
		if (StrikingFire.IsValid())
		{
			Focus = Pit - Forward * 31. + Up * 29.;
			Offset = Forward * 26. + Side * 136. + Up * 83.;
			Fov = 51.f;
		}
		else if (RingSlot != INDEX_NONE)
		{
			Focus = Pit - Forward * 15. + Up * 14.;
			Offset = Forward * 108. + Side * 128. + Up * 177.;
		}
	}
	else if (PackAction == EPackAction::Weave)
	{
		// Stay on the working side as the right arm swings the load behind the hip.
		const float Lift = Ease(7.1f, 8.6f, TransferTime);
		const float Around = Ease(7.65f, 10.25f, TransferTime);
		const double Angle = FMath::DegreesToRadians(26. + 118. * Around);
		Focus = Player + Forward * (34. - 48. * Around) + Right * (22. * FMath::Sin(UE_PI * Around))
			+ Up * (20. + 8. * Lift - 8. * Around);
		Offset = (Forward * FMath::Cos(Angle) + Right * FMath::Sin(Angle)) * (161. + 69. * Lift)
			+ Up * (41. - 10. * Lift);
		Fov = 46.f + 5.f * Lift;
	}
	else if (FieldScene == EFieldScene::Hunt && SceneAnimal.IsValid())
	{
		// Frame the whole animal. The torso bone changes abruptly when the fall clip takes over.
		const FVector Buffalo = SceneAnimal->GetActorLocation();
		const FVector Across = (Buffalo - Player).GetSafeNormal2D();
		Focus = FMath::Lerp(Player, Buffalo, 0.62);
		Offset = (FVector::CrossProduct(Up, Across) * 0.92 - Across * 0.38) *
			FMath::Max(485., FVector::Dist2D(Player, Buffalo) + 265.) + Up * 108.;
		Fov = 59.f;
	}
	else if (FieldScene == EFieldScene::Carve)
	{
		const FVector Face = VisibleBody->GetSocketLocation(TEXT("head"));
		Focus = FMath::Lerp(WorkPoint, Face, 0.34);
		Offset = -Right * 143. + Forward * 86. + Up * 116.;
		// Follow the lifted cut around the character so his back does not obscure the opening.
		const float Follow = Ease(4.08f, CutAtRim, SceneTime);
		const FQuat Orbit(Up, FMath::DegreesToRadians(-79. * Follow));
		Offset = Orbit.RotateVector(Offset);
		const float LookInside = Ease(5.82f, CutSettled + 0.18f, SceneTime);
		Offset = FMath::Lerp(Offset, -Forward * 59. - Right * 80. + Up * 157., LookInside);
		Focus = FMath::Lerp(Focus, Pack->GetComponentTransform().TransformPosition(FVector(0., -4., 41. - 13. * LookInside)), 0.92 * Follow);
		Fov = 55.f;
	}
	else
	{
		Focus = Player + Forward * 22. + Up * 35.;
		Offset = Forward * 157. + Right * 77. + Up * 32.;
	}
	FCollisionQueryParams Query(SCENE_QUERY_STAT(DawnFieldCamera), false, &Character);
	Query.AddIgnoredActor(this);
	Query.AddIgnoredActor(SceneAnimal.Get());
	FHitResult Wall;
	FVector Eye = Focus + Offset;
	if (GetWorld()->SweepSingleByChannel(Wall, Focus, Eye, FQuat::Identity, ECC_Camera, FCollisionShape::MakeSphere(8.f), Query))
	{
		Eye = Wall.Location;
	}
	FieldCamera->SetActorLocationAndRotation(Eye, (Focus - Eye).Rotation());
	FieldCamera->GetCameraComponent()->SetFieldOfView(Fov);
}

void ADawnCrafting::EndFieldView()
{
	if (FieldFill) { FieldFill->SetVisibility(false); }
	if (APlayerController* PC = SceneController.Get())
	{
		if (FieldScene == EFieldScene::ApproachCarcass) { PC->SetIgnoreMoveInput(false); }
		if (PreviousView.IsValid()) { PC->SetViewTargetWithBlend(PreviousView.Get(), 0.38f, VTBlend_EaseInOut, 2.f, true); }
	}
	PreviousView.Reset();
	SceneController.Reset();
}

void ADawnCrafting::EndFieldScene()
{
	if (FieldScene == EFieldScene::None) { return; }
	EndFieldView();
	if (FieldScene == EFieldScene::MakeKnife || FieldScene == EFieldScene::Carve) { FinishSpearTransfer(); }
	HarvestPortion->SetVisibility(false);
	ReleasedCutInBasket.Reset();
	bCutStored = false;
	bKnifeDrawn = bPortionLifted = false;
	KnifeStone.Reset();
	SceneAnimal.Reset();
	FieldScene = EFieldScene::None;
}

void ADawnCrafting::ReleaseFieldCamera()
{
	if (IsValid(FieldCamera)) { FieldCamera->Destroy(); FieldCamera = nullptr; }
}

bool ADawnCrafting::UpdateFieldScene(APlayerController& PC, ACharacter& Character, UDawnGatherSubsystem& Gather, float Dt)
{
	if (!VisibleBody.IsValid()) { EndFieldScene(); return false; }
	if (Gather.HasKnife() && !bKnifeDrawn) { PlaceKnife(KnifeAtBelt(Character)); }
	if (FieldScene == EFieldScene::None) { return false; }
	// The carried cut uses the evaluated hand from the last pose. A hitch must
	// not advance from above the rim to release before that pose is displayed.
	SceneTime += FieldScene == EFieldScene::Carve ? FMath::Min(Dt, 1.f / 24.f) : Dt;
	ADawnAnimal* Animal = SceneAnimal.Get();
	if (FieldScene == EFieldScene::Hunt)
	{
		UpdateGrip();
		if (!Animal || Animal->CanHarvest() || (ThrustMontageId == INDEX_NONE && Animal->State != EDawnAnimalState::Dying &&
			Animal->State != EDawnAnimalState::Dead) || SceneTime > 10.f)
		{
			EndFieldScene();
		}
		else { FrameFieldView(Character); }
		return true;
	}
	if (FieldScene == EFieldScene::ApproachCarcass)
	{
		if (!Animal || !Animal->CanHarvest() || !Character.GetCharacterMovement()->IsMovingOnGround()) { EndFieldScene(); return true; }
		const FVector Out = Animal->GetActorRightVector() * ApproachSide;
		const FVector Stance = WorkPoint + Out * 49.;
		FVector Step = Stance - Character.GetActorLocation();
		if (Step.Size2D() > 7.)
		{
			// Get outside the flank before walking along it, including when starting at the head or tail.
			const double SideGap = FVector::DotProduct(Step, Out);
			if (SideGap > 8.) { Step = Out * SideGap; }
			Character.AddMovementInput(Step.GetSafeNormal2D(), FMath::Clamp(Step.Size2D() / 72., 0.15, 0.72), true);
		}
		else
		{
			const FRotator Facing = (-Out).Rotation();
			Character.GetCharacterMovement()->StopMovementImmediately();
			Character.SetActorRotation(FMath::RInterpConstantTo(Character.GetActorRotation(), Facing, Dt, 200.f));
			if (Character.GetActorRotation().Equals(Facing, 2.f))
			{
				PC.SetIgnoreMoveInput(false);
				FieldScene = EFieldScene::Carve;
				SceneTime = 0.f;
				BeginSpearHandling(PC, Character);
				BeginFieldView(PC, Character);
			}
		}
		if (SceneTime > 8.f)
		{
			Gather.AddNote(TEXT("The way is blocked. Try the other side of the buffalo."), FLinearColor::White);
			EndFieldScene();
		}
		return true;
	}
	if (FieldScene == EFieldScene::Carve && (!Animal || (!bCutStored && !Animal->CanHarvest()))) { EndFieldScene(); return true; }
	FrameFieldView(Character);
	AnimateFieldWork(Character, Gather);
	return true;
}

FTransform ADawnCrafting::CutSeat() const
{
	// Materials fill from the first slot, cuts from the last. Both share the six spaces.
	const int32 Slot = PackCapacity - 1 - PackedCuts.Num();
	const FVector Center = BasketSlotCenter(Slot, 0.);
	const FBox Bounds = HarvestPortion->GetStaticMesh()->GetBoundingBox();
	const FQuat Neutral = WorkGrip({}, FVector::RightVector, FVector(-0.6, 0.5, -1.)).GetRotation();
	FQuat Orientation = FQuat::Identity;
	double Best = -1.;
	for (double LongAxisSign : {-1., 1.})
	{
		for (double Face : {-1., 1.})
		{
			const FQuat Rotation = FRotationMatrix::MakeFromXZ(FVector::UpVector * LongAxisSign, FVector::ForwardVector * Face).ToQuat();
			const double Score = FMath::Abs((Rotation * PortionInHand.GetRotation().Inverse()) | Neutral);
			if (Score > Best) { Best = Score; Orientation = Rotation; }
		}
	}
	FTransform Seat(Orientation, Center, CutScale);
	const FBox Box = Bounds.TransformBy(Seat);
	Seat.AddToTranslation(FVector(Center.X - Box.GetCenter().X, Center.Y - Box.GetCenter().Y, 1.5 - Box.Min.Z));
	return Seat;
}

void ADawnCrafting::UpdateHarvestStow(FDawnSpearTransferPose& Support, const FVector& Lifted, float Time)
{
	const FTransform Basket = Pack->GetComponentTransform();
	const FTransform Seat = HarvestSeat * Basket;
	const FQuat SeatedHand = Seat.GetRotation() * PortionInHand.GetRotation().Inverse();
	const FVector Up = Pack->GetUpVector();
	// Work with the centre of the cut, including its offset from the mesh origin.
	const FVector MeshCenter = Seat.TransformPosition(HarvestPortion->GetStaticMesh()->GetBoundingBox().GetCenter());
	const FVector AtRim = Seat.GetLocation() + Up * (48. - Basket.InverseTransformPosition(MeshCenter).Z)
		- SeatedHand.RotateVector(PortionInHand.GetLocation());
	const FVector Outside = Basket.TransformPosition(FVector(20., -46., 46.));
	const float Around = Ease(4.42f, CutAtRim, Time);
	const FVector SideOfWaist = Basket.TransformPosition(FVector(45., -52., 48.));
	const FVector BehindHip = Basket.TransformPosition(FVector(-23., -49., 51.));
	const FVector A = FMath::Lerp(Lifted, SideOfWaist, Around), B = FMath::Lerp(SideOfWaist, BehindHip, Around);
	const FVector C = FMath::Lerp(BehindHip, AtRim, Around);
	FVector Grip = FMath::Lerp(FMath::Lerp(A, B, Around), FMath::Lerp(B, C, Around), Around);
	const float Insert = Ease(CutAtRim, CutRelease - 0.08f, Time);
	const float Withdraw = Ease(CutSettled, 7.58f, Time);
	Grip -= Up * 19. * Insert * (1.f - Withdraw);
	Grip = FMath::Lerp(Grip, Outside, Ease(7.55f, StowFinished, Time));
	Support.Grip.SetLocation(Grip);
	Support.Grip.SetRotation(FQuat::Slerp(Support.Grip.GetRotation(), SeatedHand, Around));
	Support.Reach = 1.f - Ease(7.62f, StowFinished, Time);
	Support.Fingers = 1.f - Ease(CutRelease - 0.03f, CutRelease + 0.16f, Time);
}

void ADawnCrafting::StoreCut(const FTransform& Seat, int32 Servings)
{
	auto* Cut = NewObject<UStaticMeshComponent>(this, NAME_None, RF_Transient);
	Cut->SetupAttachment(Pack);
	Cut->SetMobility(EComponentMobility::Movable);
	Cut->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Cut->SetCanEverAffectNavigation(false);
	Cut->SetStaticMesh(HarvestPortion->GetStaticMesh());
	Cut->SetMaterial(0, HarvestPortion->GetMaterial(0));
	Cut->SetRelativeTransform(Seat);
	Cut->RegisterComponent();
	PackedCuts.Add({Cut, Servings});
	HarvestPortion->SetVisibility(false);
	bCutStored = true;
}

void ADawnCrafting::UpdatePackedCuts(int32 RawMeat)
{
	// One visible cut provides the animal's configured number of cooking portions.
	// Keep it in its slot until the last portion is used.
	int32 Remaining = RawMeat;
	for (int32 Index = 0; Index < PackedCuts.Num();)
	{
		FPackedCut& Cut = PackedCuts[Index];
		Cut.Servings = FMath::Min(Cut.Servings, Remaining);
		Remaining -= Cut.Servings;
		if (Cut.Servings > 0) { ++Index; continue; }
		if (Cut.Mesh.IsValid()) { Cut.Mesh->DestroyComponent(); }
		PackedCuts.RemoveAt(Index);
	}
}

void ADawnCrafting::AnimateFieldWork(ACharacter& Character, UDawnGatherSubsystem& Gather)
{
	auto* Anim = Cast<UDawnCavemanAnimInstance>(VisibleBody->GetAnimInstance());
	if (!Anim) { EndFieldScene(); return; }
	const FVector F = Character.GetActorForwardVector(), R = Character.GetActorRightVector(), U = FVector::UpVector;
	const FTransform Belt = KnifeAtBelt(Character);
	const float T = SceneTime - (FieldScene == EFieldScene::MakeKnife && bSeparateStones ? 1.0f : 0.f);
	FDawnSpearHandoffPose Pose;
	auto& Tool = Pose.Hands[0];
	auto& Support = Pose.Hands[1];
	Tool.bMaterial = Support.bMaterial = true;
	Support.Side = 1;
	if (FieldScene == EFieldScene::MakeKnife)
	{
		const FVector Work = Character.GetActorLocation() + F * 35. + U * 19.;
		if (T < 0.f)
		{
			// Stones gathered with a spear can start in the same hand. The empty hand
			// takes one at the meeting point before the shaping strokes begin.
			const int32 Holding = HeldMaterials[0].Side;
			auto& Offer = Pose.Hands[Holding];
			auto& Take = Pose.Hands[1 - Holding];
			Offer.Grip = WorkGrip(Work + R * (Holding == 0 ? 4. : -4.), F, -U);
			Offer.Reach = Ease(0.f, 0.45f, SceneTime);
			Offer.Fingers = 1.f;
			Take.Grip = WorkGrip(Offer.Grip.GetLocation() + R * (Holding == 0 ? -4. : 4.), F, -U);
			Take.Reach = Ease(0.15f, 0.83f, SceneTime);
			Take.Fingers = Ease(0.74f, 0.98f, SceneTime);
			Anim->SetSpearHandoff(Pose);
			return;
		}
		SeatWorkingStones(T);
		const float TapPhase = FMath::Clamp((T - 0.8f) / 0.64f, 0.f, 3.f);
		const float Tap = FMath::Square(FMath::Sin(TapPhase * UE_PI));
		Tool.Grip = WorkGrip(Work + R * 3., F * 0.62 + U * 0.8, F - U * 0.6);
		Tool.Grip.Blend(Tool.Grip, Belt, Ease(3.3f, 4.4f, T));
		Support.Grip = WorkGrip(Work - R * (7. + Tap * 8.) + U * (5. + Tap * 15.), F, -U);
		const float Reach = bSeparateStones ? 1.f : Ease(0.f, 0.72f, T);
		Tool.Reach = Reach * (1.f - Ease(4.55f, 5.05f, T));
		Support.Reach = Reach * (1.f - Ease(3.f, 4.f, T));
		Tool.Fingers = 1.f - Ease(4.38f, 4.65f, T);
		Support.Fingers = 1.f;
		Anim->SetCraftFocus(Tool.Reach * 0.75f);
		if (!Gather.HasKnife())
		{
			ADawnStick* Blank = KnifeStone.Get();
			if (!Blank || !Blank->GetItemMesh() || Gather.GetStones() < 2) { EndFieldScene(); return; }
			if (T >= 2.72f && Gather.SpendStones(1))
			{
				Blank->Consume();
				HeldMaterials.RemoveAll([Blank](const FHeldMaterial& Entry) { return Entry.Item.Get() == Blank; });
				Gather.AddKnife();
				bKnifeDrawn = true;
			}
		}
		if (T >= 4.48f) { bKnifeDrawn = false; }
		if (T >= 5.05f)
		{
			Gather.AddNote(TEXT("Flake knife tucked into belt"), FLinearColor(0.94f, 0.82f, 0.57f));
			EndFieldScene();
			return;
		}
	}
	else
	{
		const float Lower = Ease(0.65f, 1.65f, T), Rise = Ease(4.f, 5.45f, T);
		const float Draw1 = Ease(1.62f, 2.13f, T), Reset1 = Ease(2.13f, 2.38f, T);
		const float Draw2 = Ease(2.38f, 2.94f, T), Reset2 = Ease(2.94f, 3.18f, T);
		const float Draw3 = Ease(3.18f, 3.75f, T);
		const float Travel = 14.f * Draw1 - 11.f * Reset1 + 13.f * Draw2 - 10.f * Reset2 + 11.f * Draw3;
		const float Clearance = 3.5f * (FMath::Sin(UE_PI * Reset1) + FMath::Sin(UE_PI * Reset2)) + 5.f * Ease(3.75f, 4.08f, T);
		const FVector Normal = SceneAnimal->CutSurface(ApproachSide).GetRotation().GetUpVector();
		const FVector OnHide = WorkPoint + R * (Travel - 5.) + Normal * Clearance;
		const FVector TowardKnuckles = F * 0.90 - R * (0.24 - Travel * 0.012) - U * (0.58 - Clearance * 0.025);
		const FVector TowardIndex = -R * 0.84 + U * 0.54;
		const FQuat Working = FRotationMatrix::MakeFromXZ(TowardKnuckles, TowardIndex).ToQuat();
		const FVector BladeAxis = (Working * KnifeInGrip).GetUpVector();
		const FTransform CutGrip(Working, OnHide - BladeAxis * 13.5);
		FTransform BeltGrip(Belt.GetRotation() * KnifeInGrip.Inverse(), Belt.GetLocation());
		const float AtWork = Lower * (1.f - Rise);
		Tool.Grip.Blend(BeltGrip, CutGrip, AtWork);
		Tool.Grip.AddToTranslation((R * 5. + U * 9.) * (4.f * AtWork * (1.f - AtWork)));
		Tool.bWorkGrip = Support.bWorkGrip = true;
		Tool.Reach = Ease(0.f, 0.50f, T) * (1.f - Ease(5.65f, 6.15f, T));
		Tool.Fingers = Ease(0.40f, 0.62f, T) * (1.f - Ease(5.48f, 5.76f, T));
		const FVector Lift = -F * 12. - R * 5. + U * 30.;
		const FVector Piece = WorkPoint - R * 13. + U * 5. + Lift * Ease(3.68f, 4.48f, T);
		Support.Grip = WorkGrip(Piece, R + U * 0.12, F - U * 0.30);
		Support.Reach = Ease(0.65f, 1.60f, T);
		Support.Fingers = 0.25f + 0.75f * Ease(3.30f, 3.70f, T);
		if (bPortionLifted && T >= 4.42f) { UpdateHarvestStow(Support, Piece, T); }
		Tool.Bend = Lower * (1.f - Rise) * 0.50f;
		Tool.GroundOffset = Character.GetActorTransform().InverseTransformPositionNoScale(WorkPoint);
		Anim->SetSpearTransfer(Tool);
		bKnifeDrawn = T >= 0.58f && T < 5.54f;
		const float OpenCut = Ease(1.70f, 3.60f, T);
		if (!bCutStored) { SceneAnimal->RevealCut(ApproachSide, OpenCut); }
		if (T >= 2.78f && !bCutStored)
		{
			const float Release = Ease(3.62f, 3.90f, T);
			FTransform Portion = SceneAnimal->CutSurface(ApproachSide);
			Portion.AddToTranslation(-R * 4. + Normal * (2. * Ease(2.78f, 3.6f, T)));
			Portion.SetScale3D(CutScale * FVector(1., 1., Ease(2.75f, 3.6f, T)));
			const FTransform Hand = FieldHand(1);
			if (!bPortionLifted && Release > 0.f)
			{
				PortionInHand = FTransform(Hand.GetRotation().Inverse() * Portion.GetRotation(),
					Hand.InverseTransformVectorNoScale(-U * 4.), CutScale);
				HarvestSeat = CutSeat();
				bPortionLifted = true;
			}
			if (bPortionLifted) { Portion.Blend(Portion, PortionInHand * Hand, Release); }
			const FTransform Basket = Pack->GetComponentTransform();
			if (T >= CutRelease && !ReleasedCutInBasket.IsSet())
			{
				const FTransform Local = Portion.GetRelativeTransform(Basket);
				const FVector Center = Local.TransformPosition(HarvestPortion->GetStaticMesh()->GetBoundingBox().GetCenter());
				if (FMath::Square(Center.X / 10.) + FMath::Square(Center.Y / 14.) > 1. || Center.Z > 34. || Center.Z < 0.)
				{
					Gather.AddNote(TEXT("Could not reach the basket opening"), FLinearColor::White);
					EndFieldScene();
					return;
				}
				ReleasedCutInBasket = Local;
			}
			if (ReleasedCutInBasket.IsSet())
			{
				const float Fall = FMath::Clamp((T - CutRelease) / (CutSettled - CutRelease), 0.f, 1.f);
				FTransform Local;
				Local.Blend(ReleasedCutInBasket.GetValue(), HarvestSeat, Fall * Fall);
				Portion = Local * Basket;
			}
			HarvestPortion->SetWorldTransform(Portion);
			HarvestPortion->SetVisibility(true);
			const float Step = GetWorld()->GetDeltaSeconds();
			if (T <= 4.55f && Release > 0.5f && FMath::FloorToInt(T * 9.f) != FMath::FloorToInt((T - Step) * 9.f))
			{
				if (ADawnBlood* Blood = ADawnBlood::Get(GetWorld()))
				{
					Blood->AddDrip(SceneAnimal.Get(), Portion.GetLocation() + FVector(FMath::FRandRange(-4., 4.), FMath::FRandRange(-4., 4.), -3.), FVector(FMath::FRandRange(-12., 12.), FMath::FRandRange(-12., 12.), 0.));
				}
			}
			if (T >= CutSettled)
			{
				if (PackCount() >= PackCapacity || !SceneAnimal->CompleteHarvest()) { EndFieldScene(); return; }
				StoreCut(HarvestSeat, SceneAnimal->MeatYield);
			}
		}
		else { HarvestPortion->SetVisibility(false); }
		if (T >= StowFinished)
		{
			EndFieldScene();
			return;
		}
	}
	Anim->SetSpearHandoff(Pose);
	if (FieldKnife)
	{
		const bool bBloody = FieldScene == EFieldScene::Carve && SceneTime > 2.2f;
		FieldKnife->SetOverlayMaterial(bBloody ? ADawnBlood::BloodMaterial(this) : nullptr);
	}
	if (Gather.HasKnife())
	{
		FTransform Knife = bKnifeDrawn ? FieldHand(0) : Belt;
		if (bKnifeDrawn && FieldScene == EFieldScene::Carve)
		{
			Knife.SetRotation(Knife.GetRotation() * KnifeInGrip);
		}
		PlaceKnife(Knife);
	}
}

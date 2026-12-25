// The Dawn of Time. Copyright (c) 2026 Joseph Sack.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "DawnCrafting.h"
#include "DawnStick.h"
#include "DawnCarryGrip.h"
#include "DawnAnimal.h"
#include "DawnCavemanAnimInstance.h"
#include "DawnGatherSubsystem.h"
#include "DawnFirePit.h"
#include "DawnSurvival.h"
#include "EngineUtils.h"
#include "Components/StaticMeshComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundWave.h"
#include "Materials/MaterialInterface.h"
#include "UObject/ConstructorHelpers.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimSequence.h"
#include "Components/SkeletalMeshComponent.h"

#include "HAL/IConsoleManager.h"

class ADawnFirePit;

namespace
{
	TAutoConsoleVariable<float> CVarCarryHollow(TEXT("dawn.carry.hollow"), 1.1f, TEXT("Slide the carried shaft from the finger joints toward the palm (cm)."));
	TAutoConsoleVariable<float> CVarCarryArm(TEXT("dawn.carry.arm"), 1.f, TEXT("1 = hold the carried spear with the arm bent and the fist around the shaft."));
	TAutoConsoleVariable<float> CVarCarryFwd(TEXT("dawn.carry.fwd"), 20.f, TEXT("Carry wrist forward of the body centre (cm)."));
	TAutoConsoleVariable<float> CVarCarryRight(TEXT("dawn.carry.right"), 20.f, TEXT("Carry wrist right of the body centre (cm)."));
	TAutoConsoleVariable<float> CVarCarryUp(TEXT("dawn.carry.up"), -8.f, TEXT("Carry wrist height relative to the body centre (cm)."));
	TAutoConsoleVariable<float> CVarCarryRoll(TEXT("dawn.carry.roll"), 0.f, TEXT("Roll of the carrying hand around the shaft (radians)."));
	const FName RightHand(TEXT("hand_r"));
	const FName LeftHand(TEXT("hand_l"));
	constexpr float TransferDuration = 2.20f;
	constexpr float PlacementContact = 0.98f;
	constexpr float PickupContact = 1.20f;
	constexpr float HandoffGrasp = 0.86f;
	constexpr float HandoffDuration = 1.76f;
	FVector CarryShaftDirection(const ACharacter& Character)
	{
		return (Character.GetActorForwardVector() + FVector::UpVector * 0.62f).GetSafeNormal();
	}

	constexpr float ThrustStart = 0.28f;
	constexpr float ThrustRecovery = 2.02f;
	constexpr float ContactWindow = 0.16f;
	// The spear runs alongside the lead shoulder during the jab.
	constexpr float ThrustStanceYaw = -6.f;

	FVector GetPalm(const USkeletalMeshComponent& Body, FName Hand, FName MiddleFinger)
	{
		return FMath::Lerp(Body.GetSocketLocation(Hand), Body.GetSocketLocation(MiddleFinger), 0.45f);
	}

	TOptional<FTransform> GetGripFrame(const USkeletalMeshComponent& Body, const FName (&Bones)[UE_ARRAY_COUNT(DawnCarryGrip::Bones)])
	{
		FVector Points[UE_ARRAY_COUNT(DawnCarryGrip::Bones)];
		for (int32 Index = 0; Index < UE_ARRAY_COUNT(DawnCarryGrip::Bones); ++Index)
		{
			if (!Body.DoesSocketExist(Bones[Index]))
			{
				return {};
			}
			Points[Index] = Body.GetSocketLocation(Bones[Index]);
		}
		return DawnCarryGrip::Frame(Points);
	}

	FTransform GetCarriedSpear(const FTransform& Frame, const USkeletalMeshComponent& Body, int32 Side)
	{
		const FVector Axis = -Frame.GetRotation().GetRightVector();
		const FVector TowardPalm = FVector::VectorPlaneProject(
			Body.GetSocketLocation(DawnCarryGrip::ForSide(Side)[4]) - Frame.GetLocation(), Axis).GetSafeNormal();
		return FTransform(FRotationMatrix::MakeFromZX(Axis, Frame.GetRotation().GetForwardVector()).ToQuat(),
			Frame.GetLocation() + TowardPalm * (CVarCarryHollow.GetValueOnGameThread() - 1.1f) - Axis * DawnCarryGrip::AlongShaft(Side));
	}

	FTransform RestingCarryTarget(const ACharacter& Character, int32 Side)
	{
		const double Sign = Side == 0 ? 1. : -1.;
		const FVector Axis = CarryShaftDirection(Character);
		const FVector Grip = Character.GetActorLocation() + Character.GetActorForwardVector() * 31. +
			Character.GetActorRightVector() * (Sign * 17.) - FVector::UpVector * 2.;
		return FTransform(FRotationMatrix::MakeFromZX(Axis, -FVector::UpVector).ToQuat(),
			Grip - Axis * DawnCarryGrip::AlongShaft(Side));
	}

	FVector GetRightGrip(const USkeletalMeshComponent& Body, const FVector& Axis)
	{
		// Fit the shaft inside the curled fingers and adjust its depth across the palm.
		static const FName FingerJoints[] = {TEXT("index_02_r"), TEXT("middle_01_r"), TEXT("middle_02_r"),
			TEXT("middle_03_r"), TEXT("ring_02_r"), TEXT("pinky_02_r")};
		static const FName Knuckles[] = {TEXT("index_01_r"), TEXT("middle_01_r"), TEXT("ring_01_r"), TEXT("pinky_01_r")};
		FVector Hollow = FVector::ZeroVector;
		for (FName Joint : FingerJoints)
		{
			if (!Body.DoesSocketExist(Joint))
			{
				return GetPalm(Body, RightHand, TEXT("middle_01_r"));
			}
			Hollow += Body.GetSocketLocation(Joint);
		}
		Hollow /= UE_ARRAY_COUNT(FingerJoints);
		FVector Palm = FVector::ZeroVector;
		for (FName Knuckle : Knuckles)
		{
			Palm += Body.GetSocketLocation(Knuckle);
		}
		Palm /= UE_ARRAY_COUNT(Knuckles);
		const FVector ToPalm = FVector::VectorPlaneProject(Palm - Hollow, Axis).GetSafeNormal();
		return Hollow + ToPalm * CVarCarryHollow.GetValueOnGameThread();
	}
}

ADawnCrafting::ADawnCrafting()
{
	PrimaryActorTick.bCanEverTick = true;
	static ConstructorHelpers::FObjectFinder<USoundWave> Scrape1(TEXT("/Game/StoneAge/Audio/SW_BarkScrape1"));
	static ConstructorHelpers::FObjectFinder<USoundWave> Scrape2(TEXT("/Game/StoneAge/Audio/SW_BarkScrape2"));
	static ConstructorHelpers::FObjectFinder<USoundWave> Scrape3(TEXT("/Game/StoneAge/Audio/SW_BarkScrape3"));
	static ConstructorHelpers::FObjectFinder<USoundWave> Strike1(TEXT("/Game/StoneAge/Audio/SW_StoneStrike1"));
	static ConstructorHelpers::FObjectFinder<USoundWave> Strike2(TEXT("/Game/StoneAge/Audio/SW_StoneStrike2"));
	FireStrokeSounds[0] = Scrape1.Object;
	FireStrokeSounds[1] = Scrape2.Object;
	FireStrokeSounds[2] = Scrape3.Object;
	FireStrokeSounds[3] = Strike1.Object;
	FireStrokeSounds[4] = Strike2.Object;
	// After animation has posed the hands, so the two-hand grip lines up this frame.
	PrimaryActorTick.TickGroup = TG_PostUpdateWork;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Grass(TEXT("/Game/StoneAge/Meshes/SM_DryGrass.SM_DryGrass"));
	GrassMesh = Grass.Object;
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cylinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	if (Cylinder.Succeeded()) { ShaftMesh = Cylinder.Object; }
	Pack = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("WovenBranchPack"));
	Pack->SetupAttachment(RootComponent);
	Pack->SetStaticMesh(Cylinder.Object);
	Pack->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Pack->SetCanEverAffectNavigation(false);
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> Bark(TEXT("/Game/StoneAge/Materials/M_Spear_Shaft.M_Spear_Shaft"));
	Pack->SetMaterial(0, Bark.Object);
	Pack->SetVisibility(false);
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cone(TEXT("/Engine/BasicShapes/Cone.Cone"));
	if (Cone.Succeeded()) { TipMesh = Cone.Object; }
	FieldKnife = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("FlakeKnife"));
	HarvestPortion = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("HarvestPortion"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Blade(TEXT("/Game/StoneAge/Meshes/SM_FlakeKnife.SM_FlakeKnife"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Portion(TEXT("/Game/StoneAge/Meshes/SM_CampfireRoast.SM_CampfireRoast"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> FreshCut(TEXT("/Game/StoneAge/Materials/M_FreshCut.M_FreshCut"));
	FieldKnife->SetStaticMesh(Blade.Object);
	HarvestPortion->SetStaticMesh(Portion.Object);
	HarvestPortion->SetMaterial(0, FreshCut.Object);
	for (UStaticMeshComponent* Prop : {FieldKnife.Get(), HarvestPortion.Get()})
	{
		Prop->SetupAttachment(RootComponent);
		Prop->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Prop->SetCanEverAffectNavigation(false);
		Prop->SetVisibility(false);
	}
}

namespace
{
	void TickDroppedMaterials(float DeltaSeconds);
	void ResetDroppedMaterials();
}

void ADawnCrafting::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	PromptText.Reset();
	RingPrompt.Reset();
	GrassPrompt.Reset();
	TickDroppedMaterials(DeltaSeconds);
	APlayerController* PC = UGameplayStatics::GetPlayerController(this, 0);
	APawn* Player = PC ? PC->GetPawn() : nullptr;
	UDawnGatherSubsystem* Gather = GetWorld()->GetSubsystem<UDawnGatherSubsystem>();
	if (!Player || !Gather)
	{
		EndFieldScene();
		if (PackAction == EPackAction::Weave || bFramingFirePit || GrassAction != EGrassAction::None) { ClearMaterialAction(); }
		FinishThrust();
		FinishSpearTransfer();
		UpdateRoastPose(nullptr, nullptr, DeltaSeconds);
		return;
	}
	ACharacter* Character = Cast<ACharacter>(Player);
	if (Character)
	{
		PrepareCharacter(*Character);
		if (bWearingPack && VisibleBody.IsValid()) { UpdateWornStraps(); }
		UpdatePackedCuts(Gather->GetMeat());
		if (UpdateFieldScene(*PC, *Character, *Gather, DeltaSeconds)) { return; }
		if (UpdateMaterials(*PC, *Character, *Gather, DeltaSeconds)) { return; }
	}
	// Respawned pawn: hand the spear back.
	if (Gather->HasSpear() && SpearOwner.Get() != Player)
	{
		AttachSpear(Player);
	}
	UpdateGrip();
	if (!bTransferringSpear && !bSwitchingHands && (!PickupItem.IsValid() || PickupApproachController.IsValid()) && !bAssembling && !TransferController.IsValid())
	{
		UpdateFood(*PC, *Player, *Gather, DeltaSeconds);
	}
	if (Character && UpdateSpearHandoff(*PC, *Character, *Gather, DeltaSeconds))
	{
		return;
	}
	if (Character && UpdateSpearTransfer(*PC, *Character, *Gather, DeltaSeconds))
	{
		return;
	}
}

void ADawnCrafting::UpdateFood(APlayerController& PC, APawn& Player, UDawnGatherSubsystem& Gather, float DeltaSeconds)
{
	if (Gather.GetCookedMeat() > 0 && PC.WasInputKeyJustPressed(EatKey))
	{
		for (TActorIterator<ADawnSurvival> It(GetWorld()); It; ++It)
		{
			if (Gather.SpendCookedMeat())
			{
				It->Health = FMath::Min(100.f, It->Health + MeatHeal);
				It->Warmth = FMath::Min(It->MaxWarmth, It->Warmth + MeatWarmth);
				Gather.AddNote(TEXT("You eat roasted meat. Strength returns."), FLinearColor(1.f, 0.8f, 0.55f));
			}
			break;
		}
	}

	ADawnFirePit* NearbyFire = nullptr;
	double NearestDistance = TNumericLimits<double>::Max();
	for (TActorIterator<ADawnFirePit> It(GetWorld()); It; ++It)
	{
		const double Distance = FVector::DistSquared(Player.GetActorLocation(), It->GetActorLocation());
		if (Distance <= FMath::Square(It->InteractRadius) && Distance < NearestDistance)
		{
			NearbyFire = *It;
			NearestDistance = Distance;
		}
	}
	if (NearbyFire)
	{
		const FString Key = RoastKey.GetDisplayName().ToString();
		const bool bPressed = PC.WasInputKeyJustPressed(RoastKey);
		if (NearbyFire->HasRoast())
		{
			const float Remaining = NearbyFire->GetRoastRemaining();
			if (Remaining <= 0.f)
			{
				PromptText = FString::Printf(TEXT("[%s]  Collect roasted meat"), *Key);
				if (bPressed) { NearbyFire->CollectRoast(Gather); }
			}
			else if (NearbyFire->bLit)
			{
				PromptText = FString::Printf(TEXT("Roasting meat   %ds"), FMath::CeilToInt(Remaining));
			}
			else
			{
				PromptText = TEXT("Relight the fire to finish roasting");
			}
		}
		else if (NearbyFire->bLit && Gather.GetMeat() > 0)
		{
			PromptText = FString::Printf(TEXT("[%s]  Roast one piece of meat"), *Key);
			if (bPressed) { NearbyFire->StartRoast(Gather); }
		}
	}
	if (Gather.GetCookedMeat() > 0)
	{
		if (!PromptText.IsEmpty()) { PromptText += TEXT("     "); }
		PromptText += FString::Printf(TEXT("[%s]  Eat roasted meat"), *EatKey.GetDisplayName().ToString());
	}
	UpdateRoastPose(Cast<ACharacter>(&Player), NearbyFire, DeltaSeconds);
}

void ADawnCrafting::UpdateRoastPose(ACharacter* Character, ADawnFirePit* Fire, float DeltaSeconds)
{
	USkeletalMeshComponent* Body = VisibleBody.Get();
	UDawnCavemanAnimInstance* BodyAnim = Body ? Cast<UDawnCavemanAnimInstance>(Body->GetAnimInstance()) : nullptr;
	const bool bHolding = Character && BodyAnim && Fire && Fire->bLit && Fire->GetRoastRemaining() > 0.f &&
		ThrustMontageId == INDEX_NONE && Character->GetVelocity().IsNearlyZero(22.f) &&
		Character->GetCharacterMovement()->IsMovingOnGround();
	ADawnFirePit* NewHolder = bHolding ? Fire : nullptr;
	if (bHolding) { BodyAnim->SetTwoHandedCarry(false); }
	if (ADawnFirePit* Previous = HeldRoast.Get(); Previous && Previous != NewHolder)
	{
		Previous->SetRoastGrip({});
	}
	HeldRoast = NewHolder;
	if (IsValid(SpearRoot))
	{
		SpearRoot->SetVisibility(bSpearOnGround || !bHolding, true);
	}
	if (!bHolding)
	{
		const bool bCarryArm = BodyAnim && Character && SpearRoot && !bSpearOnGround && SpearOwner.Get() == Character &&
			CVarCarryArm.GetValueOnGameThread() > 0.5f &&
			(bTransferringSpear || bSwitchingHands || Character->GetCharacterMovement()->IsMovingOnGround());
		if (bCarryArm)
		{
			const FVector Wrist = Character->GetActorLocation() + Character->GetActorForwardVector() * CVarCarryFwd.GetValueOnGameThread() +
				Character->GetActorRightVector() * ((CarrySide == 0 ? 1.f : -1.f) * CVarCarryRight.GetValueOnGameThread()) +
				FVector(0.f, 0.f, CVarCarryUp.GetValueOnGameThread());
			// The index-to-pinky direction points toward the butt of the carried shaft.
			BodyAnim->SetRoastPose(Wrist, Wrist - CarryShaftDirection(*Character) * 100.f, CVarCarryRoll.GetValueOnGameThread(), true);
		}
		else if (BodyAnim)
		{
			BodyAnim->SetRoastPose({});
		}
		return;
	}

	const FVector Point = Fire->GetRoastPoint();
	const FVector ToFire = Point - Character->GetActorLocation();
	if (ToFire.SizeSquared2D() > FMath::Square(20.f))
	{
		const FRotator Facing(0.f, ToFire.Rotation().Yaw, 0.f);
		Character->SetActorRotation(FMath::RInterpTo(Character->GetActorRotation(), Facing, DeltaSeconds, 9.f));
	}
	const float Time = GetWorld()->GetTimeSeconds();
	const float Roll = 0.46f * FMath::Sin(Time * 2.1f);
	const FVector Wrist = Character->GetActorLocation() + Character->GetActorForwardVector() * 39.f +
		Character->GetActorRightVector() * 28.f + FVector(0.f, 0.f, 25.f + 2.5f * FMath::Sin(Time * 2.1f));
	BodyAnim->SetRoastPose(Wrist, Point, Roll);
	const FVector ShaftAxis = (Point - Body->GetSocketLocation(RightHand)).GetSafeNormal();
	Fire->SetRoastGrip(GetRightGrip(*Body, ShaftAxis), Roll);
}

void ADawnCrafting::GiveSpear()
{
	if (bSpearOnGround || bTransferringSpear || bSwitchingHands || PickupItem.IsValid())
	{
		return;
	}
	if (UDawnGatherSubsystem* Gather = GetWorld()->GetSubsystem<UDawnGatherSubsystem>())
	{
		Gather->SetHasSpear(true);
	}
	APlayerController* PC = UGameplayStatics::GetPlayerController(this, 0);
	if (APawn* Player = PC ? PC->GetPawn() : nullptr)
	{
		AttachSpear(Player);
	}
}

void ADawnCrafting::AttachSpear(APawn* Pawn)
{
	ACharacter* Char = Cast<ACharacter>(Pawn);
	if (!Char || !Char->GetMesh())
	{
		UE_LOG(LogTemp, Warning, TEXT("DawnSpear: no character or mesh"));
		return;
	}
	PrepareCharacter(*Char);
	USkeletalMeshComponent* Body = VisibleBody.Get();
	if (!Body)
	{
		UE_LOG(LogTemp, Warning, TEXT("DawnSpear: no visible body"));
		return;
	}
	UE_LOG(LogTemp, Warning, TEXT("DawnSpear: attaching to %s"), *Body->GetName());

	if (Tip) { Tip->DestroyComponent(); }
	if (Shaft) { Shaft->DestroyComponent(); }
	if (SpearRoot) { SpearRoot->DestroyComponent(); }

	SpearRoot = NewObject<USceneComponent>(this, TEXT("DawnSpear"));
	const FName GripBone = GetSpearHandSocket(*Body);
	AttachedGrip = FTransform(GripRotation, GripOffset);
	if (CarrySide == 0 && GripBone != HandSocket && Char->GetMesh()->DoesSocketExist(HandSocket))
	{
		const FTransform QuinnGrip = Char->GetMesh()->GetSocketTransform(HandSocket);
		const FTransform QuinnHand = Char->GetMesh()->GetSocketTransform(RightHand);
		AttachedGrip *= QuinnGrip.GetRelativeTransform(QuinnHand);
	}
	SpearRoot->SetupAttachment(Body, GripBone);
	SpearRoot->SetRelativeTransform(AttachedGrip);
	SpearRoot->RegisterComponent();

	// The engine cylinder and cone are 100 units tall along Z, centred on their pivot.
	// Shaft runs along the spear's +Z, held about a third of the way up.
	const float Grip = SpearLength * 0.35f;
	Shaft = NewObject<UStaticMeshComponent>(this, TEXT("DawnSpearShaft"));
	Shaft->SetStaticMesh(ShaftMesh);
	if (ShaftMaterial) { Shaft->SetMaterial(0, ShaftMaterial); }
	Shaft->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Shaft->SetCastShadow(true);
	Shaft->RegisterComponent();
	Shaft->AttachToComponent(SpearRoot, FAttachmentTransformRules::KeepRelativeTransform);
	Shaft->SetRelativeScale3D(FVector(0.03f, 0.03f, SpearLength / 100.f));
	Shaft->SetRelativeLocation(FVector(0.f, 0.f, SpearLength * 0.5f - Grip));

	Tip = NewObject<UStaticMeshComponent>(this, TEXT("DawnSpearTip"));
	Tip->SetStaticMesh(TipMesh);
	if (TipMaterial) { Tip->SetMaterial(0, TipMaterial); }
	Tip->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Tip->RegisterComponent();
	Tip->AttachToComponent(SpearRoot, FAttachmentTransformRules::KeepRelativeTransform);
	Tip->SetRelativeScale3D(TipScale);
	Tip->SetRelativeLocation(FVector(0.f, 0.f, SpearLength - Grip + TipScale.Z * 40.f));
	SpearOwner = Pawn;
	if (UDawnCavemanAnimInstance* BodyAnim = Cast<UDawnCavemanAnimInstance>(Body->GetAnimInstance()))
	{
		BodyAnim->SetCarryingSpear(true);
		BodyAnim->SetCarrySide(CarrySide);
	}
}

float ADawnCrafting::PlayThrust()
{
	APlayerController* PC = UGameplayStatics::GetPlayerController(this, 0);
	ACharacter* Char = PC ? Cast<ACharacter>(PC->GetPawn()) : nullptr;
	if (!CanStartFieldWork() || bSpearOnGround || ThrustMontageId != INDEX_NONE || !Char || !Char->GetMesh() || !ThrustAnim || ThrustPlayRate <= 0.f ||
		!Char->GetCharacterMovement()->IsMovingOnGround())
	{
		return 0.f;
	}
	if (UAnimInstance* Anim = Char->GetMesh()->GetAnimInstance())
	{
		const float Length = ThrustAnim->GetPlayLength();
		const float ContactTime = Length * ThrustImpactFraction;
		const float StartTime = FMath::Min(ThrustStart, 0.5f * ContactTime);
		const float RecoveryTime = FMath::Max(ThrustRecovery, ContactTime + ContactWindow);
		const UAnimMontage* Montage = Anim->PlaySlotAnimationAsDynamicMontage(ThrustAnim, TEXT("DefaultSlot"),
			0.18f, 0.27f, ThrustPlayRate, 1, FMath::Max(0.f, Length - RecoveryTime), StartTime);
		const FAnimMontageInstance* Instance = Montage ? Anim->GetActiveInstanceForMontage(Montage) : nullptr;
		if (Instance)
		{
			Char->GetCharacterMovement()->StopMovementImmediately();
			PC->SetIgnoreMoveInput(true);
			ThrustMontageId = Instance->GetInstanceID();
			ThrustController = PC;
			if (VisibleBody.IsValid())
			{
				if (UDawnCavemanAnimInstance* BodyAnim = Cast<UDawnCavemanAnimInstance>(VisibleBody->GetAnimInstance()))
				{
					BodyAnim->SetSpearThrust(ThrustMontageId, ContactTime);
				}
			}
			return FMath::Max(KINDA_SMALL_NUMBER, (ContactTime - StartTime) / ThrustPlayRate);
		}
	}
	return 0.f;
}

bool ADawnCrafting::TryThrust(ADawnAnimal& Animal)
{
	ACharacter* Character = Cast<ACharacter>(SpearOwner.Get());
	if (!Character || Character != UGameplayStatics::GetPlayerPawn(this, 0) || !SpearRoot || PlayThrust() <= 0.f)
	{
		return false;
	}

	const FVector ToAnimal = Animal.GetActorLocation() - Character->GetActorLocation();
	ThrustStartYaw = Character->GetActorRotation().Yaw;
	ThrustAimYaw = ToAnimal.Rotation().Yaw + (CarrySide == 0 ? ThrustStanceYaw : -ThrustStanceYaw);
	ThrustTarget = &Animal;
	if (Animal.IsFinalHit())
	{
		FieldScene = EFieldScene::Hunt;
		SceneAnimal = &Animal;
		SceneTime = 0.f;
		BeginFieldView(*ThrustController.Get(), *Character);
	}
	return true;
}

void ADawnCrafting::PrepareCharacter(ACharacter& Character)
{
	if (PreparedCharacter.Get() != &Character || !VisibleBody.IsValid())
	{
		EndFieldScene();
		FinishThrust();
		FinishSpearTransfer();
		if (USkeletalMeshComponent* Body = VisibleBody.Get())
		{
			if (UDawnCavemanAnimInstance* BodyAnim = Cast<UDawnCavemanAnimInstance>(Body->GetAnimInstance()))
			{
				BodyAnim->SetCarryingSpear(false);
				BodyAnim->SetRoastPose({});
			}
		}
		ClearMaterialAction();
		VisibleBody = UDawnCavemanAnimInstance::ConfigureCharacter(Character);
		PreparedCharacter = &Character;
		if (bWearingPack && VisibleBody.IsValid()) { WearPack(Character, *VisibleBody); }
	}
}

void ADawnCrafting::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	EndFieldScene();
	ReleaseFieldCamera();
	FinishThrust();
	FinishSpearTransfer();
	UpdateRoastPose(nullptr, nullptr, 0.f);
	ClearMaterialAction();
	ResetDroppedMaterials();
	Super::EndPlay(EndPlayReason);
}

void ADawnCrafting::FinishThrust()
{
	if (APlayerController* PC = ThrustController.Get())
	{
		PC->SetIgnoreMoveInput(false);
	}
	ThrustController.Reset();
	if (VisibleBody.IsValid())
	{
		if (UDawnCavemanAnimInstance* BodyAnim = Cast<UDawnCavemanAnimInstance>(VisibleBody->GetAnimInstance()))
		{
			BodyAnim->SetSpearThrust(INDEX_NONE, 0.f);
		}
	}
	ThrustMontageId = INDEX_NONE;
	ThrustTarget.Reset();
	PreviousTipPosition.Reset();
	ThrustAimYaw.Reset();
}

TOptional<FTransform> ADawnCrafting::FindSpearRest(const ACharacter& Character) const
{
	const FVector Forward = Character.GetActorForwardVector();
	const FVector Up = FVector::UpVector;
	const FVector Center = Character.GetActorLocation() + Forward * 42.f + Character.GetActorRightVector() * (CarrySide == 0 ? 39. : -39.);
	const double Rear = -SpearLength * 0.35 - DawnCarryGrip::AlongShaft(CarrySide);
	const double Front = SpearLength * 0.65 + TipScale.Z * 90. - DawnCarryGrip::AlongShaft(CarrySide);
	const FCollisionQueryParams Params(SCENE_QUERY_STAT(DawnSpearGround), false, &Character);
	FVector Supports[9];
	for (int32 Index = 0; Index < UE_ARRAY_COUNT(Supports); ++Index)
	{
		const double Along = FMath::Lerp(Rear, Front, Index / 8.);
		const FVector Sample = Center + Forward * Along;
		FHitResult Floor;
		if (!GetWorld()->LineTraceSingleByChannel(Floor, Sample + Up * 18., Sample - Up * 155., ECC_WorldStatic, Params) ||
			Floor.ImpactNormal.Z < 0.62)
		{
			return {};
		}
		Supports[Index] = Floor.ImpactPoint;
	}
	const FVector First = Supports[0];
	const FVector Last = Supports[UE_ARRAY_COUNT(Supports) - 1];
	const FVector Axis = (Last - First).GetSafeNormal();
	if (FMath::Abs(Axis.Z) > 0.44)
	{
		return {};
	}
	FVector Grip = FMath::Lerp(First, Last, -Rear / (Front - Rear));
	double Lift = 0.;
	for (const FVector& Support : Supports)
	{
		const double Along = FVector::DotProduct(Support - Grip, Forward);
		Lift = FMath::Max(Lift, Support.Z - Grip.Z - Along * Axis.Z / FVector::DotProduct(Axis, Forward));
	}
	if (Lift > 15.)
	{
		return {};
	}
	Grip.Z += Lift + 3.2;
	const double ReachHeight = Grip.Z - Character.GetActorLocation().Z;
	if (ReachHeight < -101. || ReachHeight > -48.)
	{
		return {};
	}
	return FTransform(FRotationMatrix::MakeFromZX(Axis, -Up).ToQuat(), Grip - Axis * DawnCarryGrip::AlongShaft(CarrySide));
}

FName ADawnCrafting::GetSpearHandSocket(const USkeletalMeshComponent& Body) const
{
	return CarrySide == 1 ? LeftHand : (Body.DoesSocketExist(HandSocket) ? HandSocket : RightHand);
}

void ADawnCrafting::BeginSpearHandling(APlayerController& PC, ACharacter& Character)
{
	if (VisibleBody.IsValid())
	{
		if (auto* Anim = Cast<UDawnCavemanAnimInstance>(VisibleBody->GetAnimInstance())) { Anim->SetTwoHandedCarry(false); }
	}
	UCharacterMovementComponent* Movement = Character.GetCharacterMovement();
	Movement->StopMovementImmediately();
	TransferMovementMode = Movement->MovementMode;
	Movement->DisableMovement();
	PC.SetIgnoreMoveInput(true);
	TransferController = &PC;
	TransferTime = 0.f;
	LastTransferStep = 0.f;
	bTransferContactFailed = false;
}

bool ADawnCrafting::UpdateSpearHandoff(APlayerController& PC, ACharacter& Character, UDawnGatherSubsystem& Gather, float DeltaSeconds)
{
	USkeletalMeshComponent* Body = VisibleBody.Get();
	UDawnCavemanAnimInstance* Anim = Body ? Cast<UDawnCavemanAnimInstance>(Body->GetAnimInstance()) : nullptr;
	if (!SpearRoot || !Anim || bTransferringSpear || !Gather.HasSpear() || ThrustMontageId != INDEX_NONE)
	{
		return false;
	}

	const FVector Forward = Character.GetActorForwardVector();
	const FVector Right = Character.GetActorRightVector();
	const FVector Up = FVector::UpVector;
	if (!bSwitchingHands)
	{
		if (!Character.GetCharacterMovement()->IsMovingOnGround() || HeldRoast.IsValid())
		{
			return false;
		}
		if (!PromptText.IsEmpty())
		{
			PromptText += TEXT("     ");
		}
		PromptText += FString::Printf(TEXT("[%s]  Switch hands"), *SpearSwitchKey.GetDisplayName().ToString());
		if (HeldMaterials.IsEmpty())
		{
			PromptText += FString::Printf(TEXT("     [%s]  %s"), *SpearGripKey.GetDisplayName().ToString(),
				Anim->IsTwoHandedCarry() ? TEXT("Hold with one hand") : TEXT("Hold with both hands"));
			if (PC.WasInputKeyJustPressed(SpearGripKey))
			{
				Anim->SetTwoHandedCarry(!Anim->IsTwoHandedCarry());
				return true;
			}
		}
		else if (PC.WasInputKeyJustPressed(SpearGripKey))
		{
			Gather.AddNote(TEXT("Free your other hand to grip the spear"), FLinearColor::White);
			return true;
		}
		if (!PC.WasInputKeyJustPressed(SpearSwitchKey))
		{
			return false;
		}
		if (!Character.GetVelocity().IsNearlyZero(22.f))
		{
			Gather.AddNote(TEXT("Stand still to switch hands"), FLinearColor(1.f, 0.85f, 0.65f));
			return true;
		}
		HandoffFrom = CarrySide;
		TransferCarry = SpearRoot->GetComponentTransform();
		const FVector Axis = (Forward * 0.45 - Right * 0.86 + Up * 0.19).GetSafeNormal();
		const FVector Center = Character.GetActorLocation() + Forward * 42. + Right * 10. + Up * 14.;
		HandoffCenter = FTransform(FRotationMatrix::MakeFromZX(Axis, -Up).ToQuat(), Center);
		BeginSpearHandling(PC, Character);
		bSwitchingHands = true;
	}

	const int32 Receiving = 1 - HandoffFrom;
	const float Time = TransferTime;
	const float Evaluated = FMath::Max(0.f, Time - LastTransferStep);
	const TOptional<FTransform> Held = GetGripFrame(*Body, DawnCarryGrip::ForSide(CarrySide));
	if (Held.IsSet())
	{
		const FTransform HeldSpear = GetCarriedSpear(Held.GetValue(), *Body, CarrySide);
		FTransform Visible = HeldSpear;
		if (CarrySide == Receiving)
		{
			Visible.Blend(HandoffContact, HeldSpear, FMath::SmoothStep(HandoffGrasp, HandoffGrasp + 0.16f, Evaluated));
		}
		SpearRoot->SetWorldTransform(Visible);
		if (CarrySide == HandoffFrom && Evaluated >= HandoffGrasp && !bTransferContactFailed)
		{
			const TOptional<FTransform> Arrived = GetGripFrame(*Body, DawnCarryGrip::ForSide(Receiving));
			const FTransform ReceiveSpear = Arrived.IsSet() ? GetCarriedSpear(Arrived.GetValue(), *Body, Receiving) : FTransform::Identity;
			if (Arrived.IsSet() && FVector::DistSquared(ReceiveSpear.GetLocation(), HeldSpear.GetLocation()) < FMath::Square(2.5) &&
				FVector::DotProduct(ReceiveSpear.GetRotation().GetUpVector(), HeldSpear.GetRotation().GetUpVector()) > 0.98)
			{
				HandoffContact = Visible;
				CarrySide = Receiving;
				Anim->SetCarrySide(CarrySide);
				SpearRoot->AttachToComponent(Body, FAttachmentTransformRules::KeepWorldTransform, GetSpearHandSocket(*Body));
			}
			else
			{
				bTransferContactFailed = true;
				Gather.AddNote(TEXT("Could not reach the shaft. Try switching hands again"), FLinearColor(1.f, 0.85f, 0.65f));
			}
		}
	}

	FDawnSpearHandoffPose Pose;
	const float Offer = FMath::SmoothStep(0.f, 0.52f, Time);
	const float Approach = FMath::SmoothStep(0.16f, 0.64f, Time);
	const float Return = FMath::SmoothStep(0.99f, HandoffDuration, Time);
	const float Release = FMath::SmoothStep(0.90f, 1.10f, Time);
	FTransform Offered;
	Offered.Blend(TransferCarry, HandoffCenter, Offer);
	if (bTransferContactFailed)
	{
		Offered.Blend(HandoffCenter, TransferCarry, Return);
	}

	FDawnSpearTransferPose& Giving = Pose.Hands[HandoffFrom];
	Giving.Grip = DawnCarryGrip::AtHand(Offered, HandoffFrom);
	Giving.Fingers = bTransferContactFailed ? 1.f : 1.f - Release;
	Giving.Reach = FMath::SmoothStep(0.f, 0.18f, Time) *
		(1.f - (bTransferContactFailed ? Return : FMath::SmoothStep(1.05f, 1.46f, Time)));
	if (!bTransferContactFailed)
	{
		Giving.Grip.AddToTranslation((Right * (HandoffFrom == 0 ? 14. : -14.) + Up * 4.) * Release);
	}

	FDawnSpearTransferPose& Taking = Pose.Hands[Receiving];
	FTransform ReceivingSpear;
	ReceivingSpear.Blend(HandoffCenter, RestingCarryTarget(Character, Receiving), Return);
	Taking.Grip = DawnCarryGrip::AtHand(ReceivingSpear, Receiving);
	Taking.Grip.AddToTranslation((Right * (Receiving == 0 ? 12. : -12.) - Up * 5.) * (1. - Approach));
	Taking.Reach = Approach * (1.f - FMath::SmoothStep(1.27f, HandoffDuration, Time));
	Taking.Fingers = FMath::SmoothStep(0.62f, HandoffGrasp, Time);
	if (bTransferContactFailed)
	{
		Taking.Fingers *= 1.f - Release;
		Taking.Reach *= 1.f - Release;
	}
	UpdateRoastPose(&Character, nullptr, DeltaSeconds);
	Anim->SetSpearHandoff(Pose);
	PromptText.Reset();
	if (Evaluated >= HandoffDuration)
	{
		FinishSpearTransfer();
	}
	else
	{
		LastTransferStep = FMath::Min(DeltaSeconds, 1.f / 30.f);
		TransferTime += LastTransferStep;
	}
	return true;
}

bool ADawnCrafting::UpdateSpearTransfer(APlayerController& PC, ACharacter& Character, UDawnGatherSubsystem& Gather, float DeltaSeconds)
{
	USkeletalMeshComponent* Body = VisibleBody.Get();
	UDawnCavemanAnimInstance* Anim = Body ? Cast<UDawnCavemanAnimInstance>(Body->GetAnimInstance()) : nullptr;
	if (!SpearRoot || !Anim || ThrustMontageId != INDEX_NONE)
	{
		return false;
	}
	UCharacterMovementComponent* Movement = Character.GetCharacterMovement();
	if (!bTransferringSpear)
	{
		if (!Movement->IsMovingOnGround() || HeldRoast.IsValid())
		{
			return false;
		}
		const FVector ToSpear = DawnCarryGrip::AtHand(SpearRest, CarrySide).GetLocation() - Character.GetActorLocation();
		const bool bNear = ToSpear.SizeSquared2D() <= FMath::Square(84.f);
		const FVector Forward = Character.GetActorForwardVector();
		const FVector Right = Character.GetActorRightVector();
		if (bSpearOnGround)
		{
			if (!bNear)
			{
				return false;
			}
			const double Ahead = FVector::DotProduct(ToSpear, Forward);
			const double Beside = FVector::DotProduct(ToSpear, Right) * (CarrySide == 0 ? 1. : -1.);
			if (Ahead < 23. || Ahead > 58. || Beside < -8. || Beside > 60. || ToSpear.Z < -101. || ToSpear.Z > -48.)
			{
				PromptText = TEXT("Stand facing the spear within reach");
				return true;
			}
		}
		else if (!Gather.HasSpear())
		{
			return false;
		}
		const FString Key = SpearTransferKey.GetDisplayName().ToString();
		if (!PromptText.IsEmpty())
		{
			PromptText += TEXT("     ");
		}
		PromptText += bSpearOnGround ? FString::Printf(TEXT("[%s]  Pick up spear"), *Key)
			: FString::Printf(TEXT("[%s]  Set spear down"), *Key);
		if (!PC.WasInputKeyJustPressed(SpearTransferKey))
		{
			return bSpearOnGround;
		}
		if (!Character.GetVelocity().IsNearlyZero(22.f))
		{
			Gather.AddNote(TEXT("Stand still to handle the spear"), FLinearColor(1.f, 0.85f, 0.65f));
			return true;
		}
		bPickingUpSpear = bSpearOnGround;
		if (!bPickingUpSpear)
		{
			const TOptional<FTransform> Rest = FindSpearRest(Character);
			if (!Rest.IsSet())
			{
				Gather.AddNote(TEXT("Find a clear spot for the spear"), FLinearColor(1.f, 0.85f, 0.65f));
				return true;
			}
			SpearRest = Rest.GetValue();
			TransferCarry = SpearRoot->GetComponentTransform();
		}
		else
		{
			// Keep the same end of the spear facing the same way until it leaves the ground.
			TransferCarry = RestingCarryTarget(Character, CarrySide);
		}
		BeginSpearHandling(PC, Character);
		bTransferringSpear = true;
	}

	const float Time = TransferTime;
	const float EvaluatedTime = FMath::Max(0.f, Time - LastTransferStep);
	const TOptional<FTransform> HandFrame = GetGripFrame(*Body, DawnCarryGrip::ForSide(CarrySide));
	const FTransform InHand = HandFrame.IsSet() ? GetCarriedSpear(HandFrame.GetValue(), *Body, CarrySide) : SpearRoot->GetComponentTransform();
	const bool bAtContact = EvaluatedTime >= (bPickingUpSpear ? PickupContact : PlacementContact);
	const bool bHandAtGround = HandFrame.IsSet() && FVector::DistSquared(InHand.GetLocation(), SpearRest.GetLocation()) <= FMath::Square(2.5) &&
		FVector::DotProduct(InHand.GetRotation().GetUpVector(), SpearRest.GetRotation().GetUpVector()) > 0.98;
	if (bAtContact && bSpearOnGround == bPickingUpSpear && !bHandAtGround && !bTransferContactFailed)
	{
		bTransferContactFailed = true;
		TransferRecoveryGrip = InHand;
		Gather.AddNote(TEXT("Reposition to reach the spear comfortably"), FLinearColor(1.f, 0.85f, 0.65f));
	}

	const float Lower = FMath::SmoothStep(0.f, PlacementContact, Time);
	const float Rise = FMath::SmoothStep(bPickingUpSpear ? PickupContact : 1.26f, TransferDuration, Time);
	FDawnSpearTransferPose Pose;
	Pose.Side = CarrySide;
	Pose.GroundOffset = Character.GetActorTransform().InverseTransformPositionNoScale(DawnCarryGrip::AtHand(SpearRest, CarrySide).GetLocation());
	Pose.Bend = Lower * (1.f - Rise);
	if (bPickingUpSpear)
	{
		Pose.Fingers = FMath::SmoothStep(0.92f, PickupContact, Time);
		Pose.Reach = Lower * (1.f - FMath::SmoothStep(1.72f, TransferDuration, Time));
		Pose.Grip.Blend(SpearRest, TransferCarry, Rise);
		Pose.Grip.AddToTranslation(FVector::UpVector * (17.f * FMath::Sin(UE_PI * Rise)));
	}
	else
	{
		Pose.Fingers = 1.f - FMath::SmoothStep(PlacementContact, 1.24f, Time);
		Pose.Reach = FMath::SmoothStep(0.f, 0.18f, Time) * (1.f - Rise);
		Pose.Grip.Blend(TransferCarry, SpearRest, Lower);
		Pose.Grip.AddToTranslation(FVector::UpVector * (17.f * FMath::Sin(UE_PI * Lower)));
	}
	if (bTransferContactFailed)
	{
		Pose.Fingers = bPickingUpSpear ? 0.f : 1.f;
		if (bPickingUpSpear)
		{
			Pose.Grip = SpearRest;
		}
		else
		{
			Pose.Grip.Blend(TransferRecoveryGrip, TransferCarry, Rise);
			Pose.Reach *= 1.f - FMath::SmoothStep(0.45f, 1.f, Rise);
		}
	}
	Pose.Grip = DawnCarryGrip::AtHand(Pose.Grip, CarrySide);

	// Read the already evaluated hand pose before queueing the next one. The spear stays
	// world-locked while the fingers open or close, then follows that same grip on the ascent.
	if (bPickingUpSpear && bAtContact && bSpearOnGround && !bTransferContactFailed)
	{
		bSpearOnGround = false;
		Gather.SetHasSpear(true);
		Anim->SetCarryingSpear(true);
		SpearRoot->AttachToComponent(Body, FAttachmentTransformRules::KeepWorldTransform, GetSpearHandSocket(*Body));
		SpearOwner = &Character;
	}
	else if (!bPickingUpSpear && bAtContact && !bSpearOnGround && !bTransferContactFailed)
	{
		bSpearOnGround = true;
		Gather.SetHasSpear(false);
		Anim->SetCarryingSpear(false);
		SpearRoot->DetachFromComponent(FDetachmentTransformRules::KeepWorldTransform);
	}
	if (bSpearOnGround)
	{
		SpearRoot->SetWorldTransform(SpearRest);
	}
	else if (HandFrame.IsSet())
	{
		float HandWeight = 1.f;
		if (bPickingUpSpear)
		{
			HandWeight = FMath::SmoothStep(PickupContact, PickupContact + 0.16f, EvaluatedTime);
		}
		else if (bHandAtGround && !bTransferContactFailed)
		{
			HandWeight = 1.f - FMath::SmoothStep(PlacementContact - 0.14f, PlacementContact, EvaluatedTime);
		}
		FTransform VisibleSpear;
		VisibleSpear.Blend(SpearRest, InHand, HandWeight);
		SpearRoot->SetWorldTransform(VisibleSpear);
	}
	UpdateRoastPose(&Character, nullptr, DeltaSeconds);
	Anim->SetSpearTransfer(Pose);
	PromptText.Reset();
	if (EvaluatedTime >= TransferDuration)
	{
		FinishSpearTransfer();
	}
	else
	{
		// Even a slow frame must display the contact and release poses in order.
		LastTransferStep = FMath::Min(DeltaSeconds, 1.f / 30.f);
		TransferTime += LastTransferStep;
	}
	return true;
}

void ADawnCrafting::FinishSpearTransfer()
{
	if (!bTransferringSpear && !bSwitchingHands && !PickupItem.IsValid() && !bAssembling && !TransferController.IsValid())
	{
		return;
	}
	bTransferringSpear = false;
	bSwitchingHands = false;
	if (APlayerController* PC = TransferController.Get())
	{
		PC->SetIgnoreMoveInput(false);
	}
	TransferController.Reset();
	if (ACharacter* Character = PreparedCharacter.Get())
	{
		Character->GetCharacterMovement()->SetMovementMode(static_cast<EMovementMode>(TransferMovementMode));
	}
	if (USkeletalMeshComponent* Body = VisibleBody.Get())
	{
		if (UDawnCavemanAnimInstance* Anim = Cast<UDawnCavemanAnimInstance>(Body->GetAnimInstance()))
		{
			Anim->SetSpearTransfer({});
			Anim->SetSpearHandoff({});
			Anim->SetCraftFocus(0.f);
		}
	}
}

void ADawnCrafting::UpdateGrip()
{
	ACharacter* Char = PreparedCharacter.Get();
	UAnimInstance* Anim = Char && Char->GetMesh() ? Char->GetMesh()->GetAnimInstance() : nullptr;
	const FAnimMontageInstance* Instance = Anim && ThrustMontageId != INDEX_NONE
		? Anim->GetMontageInstanceForID(ThrustMontageId) : nullptr;
	if (ThrustMontageId != INDEX_NONE && (!Instance || !Instance->IsValid()))
	{
		FinishThrust();
		Instance = nullptr;
	}
	USkeletalMeshComponent* Body = VisibleBody.Get();
	if (bTransferringSpear || bSwitchingHands || bSpearOnGround || !Body || !SpearRoot || !Tip || SpearOwner.Get() != Char)
	{
		return;
	}
	if (Instance && ThrustAimYaw.IsSet())
	{
		const float Turn = FMath::GetMappedRangeValueClamped(FVector2D(ThrustStart, 0.60f), FVector2D(0.f, 1.f), Instance->GetPosition());
		const float TurnYaw = FMath::FindDeltaAngleDegrees(ThrustStartYaw, ThrustAimYaw.GetValue());
		Char->SetActorRotation(FRotator(0.f, ThrustStartYaw + FMath::InterpEaseInOut(0.f, TurnYaw, Turn, 2.f), 0.f));
		if (Turn >= 1.f)
		{
			ThrustAimYaw.Reset();
		}
	}

	const FTransform HandTransform = Body->GetSocketTransform(SpearRoot->GetAttachSocketName());
	FTransform Grip = AttachedGrip * HandTransform;
	const TOptional<FTransform> HeldGrip = GetGripFrame(*Body, DawnCarryGrip::ForSide(CarrySide));
	if (HeldGrip.IsSet())
	{
		Grip = GetCarriedSpear(HeldGrip.GetValue(), *Body, CarrySide);
		if (Instance)
		{
			const TOptional<FTransform> GuideGrip = GetGripFrame(*Body, DawnCarryGrip::ForSide(1 - CarrySide));
			if (GuideGrip.IsSet())
			{
				const FVector Axis = Grip.GetRotation().GetUpVector();
				const FVector ToGuide = (GuideGrip.GetValue().GetLocation() - HeldGrip.GetValue().GetLocation()).GetSafeNormal();
				const double Alignment = FMath::Clamp(FVector::DotProduct(Axis, ToGuide), 0.0, 1.0);
				const FVector ShaftAxis = FMath::Lerp(Axis, ToGuide, Instance->GetWeight() * Alignment).GetSafeNormal();
				Grip.AddToTranslation((Axis - ShaftAxis) * DawnCarryGrip::AlongShaft(CarrySide));
				Grip.SetRotation(FRotationMatrix::MakeFromZX(ShaftAxis, Grip.GetRotation().GetForwardVector()).ToQuat());
			}
		}
	}
	else if (Instance)
	{
		const FVector RightPalm = GetPalm(*Body, RightHand, TEXT("middle_01_r"));
		const FVector LeftPalm = GetPalm(*Body, LeftHand, TEXT("middle_01_l"));
		const FVector ShaftDirection = LeftPalm - RightPalm;
		if (ShaftDirection.SizeSquared() > 25.f)
		{
			const FTransform TwoHandGrip(FRotationMatrix::MakeFromZ(ShaftDirection).ToQuat(), RightPalm);
			Grip.Blend(Grip, TwoHandGrip, Instance->GetWeight());
		}
	}
	SpearRoot->SetWorldLocationAndRotation(Grip.GetLocation(), Grip.GetRotation());

	ADawnAnimal* Animal = ThrustTarget.Get();
	if (Animal && Instance && Tip->GetStaticMesh())
	{
		const FVector Point = Tip->GetComponentTransform().TransformPosition(
			FVector(0.f, 0.f, Tip->GetStaticMesh()->GetBoundingBox().Max.Z));
		const float Position = Instance->GetPosition();
		const float Impact = ThrustAnim->GetPlayLength() * ThrustImpactFraction;
		const FVector From = PreviousTipPosition.Get(Point);
		PreviousTipPosition = Point;
		if (Position >= Impact - ContactWindow && Position <= Impact + ContactWindow &&
			Animal->IntersectsSpear(From, Point))
		{
			Animal->TakeSpearHit();
			ThrustTarget.Reset();
		}
		else if (Position > Impact + ContactWindow)
		{
			if (UDawnGatherSubsystem* Gather = GetWorld()->GetSubsystem<UDawnGatherSubsystem>())
			{
				Gather->AddNote(TEXT("The spear missed"), FLinearColor(0.9f, 0.82f, 0.7f));
			}
			ThrustTarget.Reset();
		}
	}
}

namespace
{
	FTransform MaterialHand(const USkeletalMeshComponent& Body, int32 Side, bool bStick = false)
	{
		const TOptional<FTransform> Frame = GetGripFrame(Body, DawnCarryGrip::ForSide(Side));
		if (bStick && Frame.IsSet())
		{
			const FTransform Fit = DawnCarryGrip::StickFrame(*Frame, Side);
			return FTransform(FRotationMatrix::MakeFromZX(-Fit.GetRotation().GetRightVector(),
				Fit.GetRotation().GetForwardVector()).ToQuat(), Fit.GetLocation());
		}
		return Frame.IsSet() ? DawnCarryGrip::AtHand(GetCarriedSpear(*Frame, Body, Side), Side)
			: Body.GetSocketTransform(Side == 0 ? RightHand : LeftHand);
	}

	int32 MaterialLongAxis(const UStaticMeshComponent& Mesh)
	{
		const FVector Size = Mesh.GetStaticMesh()->GetBoundingBox().GetSize() * Mesh.GetComponentScale().GetAbs();
		return Size.X > Size.Z && Size.X >= Size.Y ? 0 : (Size.Y > Size.Z ? 1 : 2);
	}

	FVector LocalAxis(int32 Index)
	{
		return Index == 0 ? FVector::ForwardVector : (Index == 1 ? FVector::RightVector : FVector::UpVector);
	}
	FTransform CenteredMaterial(const UStaticMeshComponent& Mesh, const FTransform& Frame, FVector Offset, FVector Scale)
	{
		const FQuat Align = FQuat::FindBetweenNormals(LocalAxis(MaterialLongAxis(Mesh)), FVector::UpVector);
		FTransform Result(Frame.GetRotation() * Align, Frame.TransformPosition(Offset), Scale);
		Result.AddToTranslation(-Result.TransformVector(Mesh.GetStaticMesh()->GetBoundingBox().GetCenter()));
		return Result;
	}

	// Quick drop: the held stick or stone is let go and falls to the ground (the careful set-down is separate).
	FKey DropKey() { return EKeys::X; }
	constexpr float DropSeconds = 0.4f;
	struct FDroppedMaterial
	{
		TWeakObjectPtr<ADawnStick> Item;
		FTransform Start;
		FTransform End;
		float Age = 0.f;
	};
	TArray<FDroppedMaterial> DroppedMaterials;

	bool MakeDropEnd(UWorld& World, const ACharacter& Character, const UStaticMeshComponent& Mesh, bool bStone, FTransform& End)
	{
		const FTransform Start = Mesh.GetComponentTransform();
		FQuat Rotation = Start.GetRotation();
		if (!bStone)
		{
			// Lay the branch flat along its own direction instead of letting it land on end.
			const FVector Current = Rotation.RotateVector(LocalAxis(MaterialLongAxis(Mesh)));
			FVector Flat = FVector::VectorPlaneProject(Current, FVector::UpVector);
			if (Flat.SizeSquared() < 0.05) { Flat = Character.GetActorForwardVector(); }
			Rotation = FQuat::FindBetweenNormals(Current, Flat.GetSafeNormal()) * Rotation;
		}
		const FVector Origin = Mesh.Bounds.Origin + Character.GetActorForwardVector() * 8.;
		FHitResult Floor;
		const FCollisionQueryParams Params(SCENE_QUERY_STAT(DawnMaterialDrop), false, &Character);
		if (!World.LineTraceSingleByChannel(Floor, Origin + FVector::UpVector * 30., Origin - FVector::UpVector * 260., ECC_WorldStatic, Params) ||
			Floor.ImpactNormal.Z < 0.5)
		{
			return false;
		}
		const double Half = bStone ? Mesh.Bounds.BoxExtent.Z : FMath::Clamp(Mesh.Bounds.BoxExtent.GetMin(), 1.5, 8.);
		const FVector Center = Floor.ImpactPoint + FVector::UpVector * (Half + 0.5);
		const FVector LocalCenter = Start.InverseTransformPosition(Mesh.Bounds.Origin);
		const FTransform Oriented(Rotation, FVector::ZeroVector, Start.GetScale3D());
		End = FTransform(Rotation, Center - Oriented.TransformPosition(LocalCenter), Start.GetScale3D());
		return true;
	}

	void ResetDroppedMaterials() { DroppedMaterials.Reset(); }

	void TickDroppedMaterials(float DeltaSeconds)
	{
		for (int32 I = 0; I < DroppedMaterials.Num();)
		{
			FDroppedMaterial& Drop = DroppedMaterials[I];
			ADawnStick* Item = Drop.Item.Get();
			if (!Item) { DroppedMaterials.RemoveAtSwap(I); continue; }
			Drop.Age += DeltaSeconds;
			const float Alpha = FMath::Clamp(Drop.Age / DropSeconds, 0.f, 1.f);
			FVector Location = FMath::Lerp(Drop.Start.GetLocation(), Drop.End.GetLocation(), FMath::SmoothStep(0.f, 1.f, Alpha));
			Location.Z = FMath::Lerp(Drop.Start.GetLocation().Z, Drop.End.GetLocation().Z, Alpha * Alpha);
			const FQuat Rotation = FQuat::Slerp(Drop.Start.GetRotation(), Drop.End.GetRotation(), FMath::SmoothStep(0.f, 1.f, Alpha));
			Item->GetItemMesh()->SetWorldTransform(FTransform(Rotation, Location, Drop.End.GetScale3D()));
			if (Alpha >= 1.f)
			{
				Item->PlaceOnGround();
				DroppedMaterials.RemoveAtSwap(I);
				continue;
			}
			++I;
		}
	}
}

FTransform ADawnCrafting::FieldHand(int32 Side) const
{
	return MaterialHand(*VisibleBody.Get(), Side);
}

void ADawnCrafting::SeatWorkingStones(float Time)
{
	for (FHeldMaterial& Held : HeldMaterials)
	{
		ADawnStick* Item = Held.Item.Get();
		if (!Item) { continue; }
		const int32 Side = Item == KnifeStone.Get() ? 0 : 1;
		if (Held.Side != Side)
		{
			const FTransform Hand = FieldHand(Side);
			StoneStart[Side] = Item->GetItemMesh()->GetComponentTransform().GetRelativeTransform(Hand);
			Item->TakeIntoHand(VisibleBody.Get(), Side == 0 ? RightHand : LeftHand);
			Held.Side = Side;
		}
		const FTransform Hand = FieldHand(Side);
		auto& Mesh = *Item->GetItemMesh();
		FTransform Carry = StoneStart[Side] * Hand;
		const FTransform Working = CenteredMaterial(Mesh, Hand, FVector(0., 0., Side == 0 ? 3. : 2.6), Carry.GetScale3D());
		const float Grip = FMath::SmoothStep(0.f, 0.72f, Time) * (1.f - FMath::SmoothStep(3.15f, 4.20f, Time));
		Carry.Blend(Carry, Working, Grip);
		Mesh.SetWorldTransform(Carry);
	}
}

void ADawnCrafting::ClearMaterialAction()
{
	if (bFramingFirePit)
	{
		EndFieldView();
		bFramingFirePit = false;
	}
	if (APlayerController* PC = PickupApproachController.Get())
	{
		PC->SetIgnoreMoveInput(false);
		PickupApproachController.Reset();
		PickupItem.Reset();
	}
	if (bAssembling)
	{
		if (Shaft) { Shaft->DestroyComponent(); Shaft = nullptr; }
		if (Tip) { Tip->DestroyComponent(); Tip = nullptr; }
		if (SpearRoot) { SpearRoot->DestroyComponent(); SpearRoot = nullptr; }
		SpearOwner.Reset();
		for (int32 I = 0; I < Ingredients.Num(); ++I)
		{
			if (ADawnStick* Item = Ingredients[I].Get())
			{
				Item->GetItemMesh()->SetWorldScale3D(AssemblyStart[I].GetScale3D());
			}
		}
		if (VisibleBody.IsValid())
		{
			if (auto* Anim = Cast<UDawnCavemanAnimInstance>(VisibleBody->GetAnimInstance())) { Anim->SetCarryingSpear(false); }
		}
		if (UDawnGatherSubsystem* Gather = GetWorld()->GetSubsystem<UDawnGatherSubsystem>())
		{
			Gather->AddSticks(SpearSticks);
			Gather->AddStones(SpearStones);
		}
	}
	if (PackAction != EPackAction::None)
	{
		if (PackAction == EPackAction::Weave) { FinishBasketWeave(); }
		// Inventory changes only at completion. Restore attachment if interrupted after contact.
		if (PackAction == EPackAction::Retrieve && !PackedMaterials.IsEmpty())
		{
			if (ADawnStick* Item = PackedMaterials.Last().Item.Get(); Item && Item->ItemType == EDawnItem::Stick)
			{
				UStaticMeshComponent* Mesh = Item->GetItemMesh();
				Mesh->AttachToComponent(Pack, FAttachmentTransformRules::KeepWorldTransform);
				Mesh->SetRelativeTransform(PackStickSeat);
			}
		}
		FinishSpearTransfer();
		PackAction = EPackAction::None;
	}
	if (bAssembling || PickupItem.IsValid()) { FinishSpearTransfer(); }
	if (SwitchingStick.IsValid()) { FinishSpearTransfer(); }
	SwitchingStick.Reset();
	bAssembling = false;
	PickupItem.Reset();
	bThrowingMaterial = false;
	if (GrassAction != EGrassAction::None)
	{
		FinishSpearTransfer();
		GrassAction = bGrassHeld ? EGrassAction::Carry : EGrassAction::None;
		if (!bGrassHeld) { Sheaf = nullptr; }
	}
	if (PlacementFire.IsValid() && PlacementFire->IsUnusedSite())
	{
		PlacementFire->Destroy();
	}
	RingSlot = INDEX_NONE;
	bPlacingMaterial = false;
	PlacementFire.Reset();
	if (StrikingFire.IsValid()) { FinishSpearTransfer(); StrikingFire.Reset(); }
	ApproachingFire.Reset();
	FireBranch.Reset();
	FireRest.Reset();
	Ingredients.Reset();
	AssemblyStart.Reset();
	AssemblyFinish.Reset();
}

namespace
{
	constexpr int32 RibCount = 16;
	constexpr int32 WallRows = 25;
	constexpr int32 HarnessStart = RibCount * (2 + WallRows);
	constexpr float BasketFinished = 11.6f;

	FTransform StrandBetween(FVector A, FVector B, double Diameter)
	{
		const FVector Delta = B - A;
		return FTransform(FRotationMatrix::MakeFromZ(Delta).ToQuat(), (A + B) * 0.5,
			FVector(Diameter, Diameter, Delta.Size() + 0.35) / 100.);
	}

	FVector BasketEdge(double Angle, double H, double Wave = 0.)
	{
		return FVector((8. + 3.*H + Wave)*FMath::Cos(Angle),
			(12. + 4.*H + Wave)*FMath::Sin(Angle), 32.*H);
	}

	FTransform WornBasket(const ACharacter& Character, const USkeletalMeshComponent& Body)
	{
		return FTransform(Character.GetActorQuat(), Body.GetSocketLocation(TEXT("pelvis"))
			- Character.GetActorForwardVector()*26. - FVector::UpVector*22.);
	}

	// The pack rides at the pelvis. Its straps must follow the shoulders independently
	// as the spine turns, or they cut through the tunic when he lowers his arms.
	void FitBasketStrap(UInstancedStaticMeshComponent& Mesh, USkeletalMeshComponent& Body,
		int32 Side, FVector Grip, float Shoulder, float LetGo, float Width)
	{
		const double Sign = Side == 0 ? 1. : -1.;
		const FTransform& PackSpace = Mesh.GetComponentTransform();
		const FVector Right = PackSpace.InverseTransformPosition(Body.GetSocketLocation(TEXT("upperarm_r")));
		const FVector Left = PackSpace.InverseTransformPosition(Body.GetSocketLocation(TEXT("upperarm_l")));
		const FVector Across = (Right - Left).GetSafeNormal();
		const FVector Up = PackSpace.InverseTransformVectorNoScale(
			(Body.GetSocketLocation(TEXT("neck_01")) - Body.GetSocketLocation(TEXT("spine_02"))).GetSafeNormal());
		const FVector Front = FVector::CrossProduct(Across, Up).GetSafeNormal();
		const FVector Seam = (Right + Left) * 0.5 + Across * (Sign * 13.);
		const FVector Anchor(9., Sign * 9., 30.);
		const FVector Top = FMath::Lerp(Grip - Front * 3. + Up * 3., Seam + Up * 13., Shoulder);
		const FVector Chest = FMath::Lerp(Grip, Seam + Front * 16. - Up * 8., LetGo);
		const FVector Path[] = {Anchor,
			FMath::Lerp((Anchor + Top) * 0.5 - Front * 3., Seam - Front * 14. - Up * 9., Shoulder),
			FMath::Lerp((Anchor + Top * 3.) * 0.25, Seam - Front * 11. + Up * 9., Shoulder),
			Top, FMath::Lerp((Top + Chest) * 0.5, Seam + Front * 10. + Up * 9., Shoulder),
			Chest, FMath::Lerp(FVector(12., Sign * 11., 27.), FVector(39., Sign * 15., 36.), Shoulder),
			FVector(9., Sign * 10., 22.)};
		constexpr int32 Segments = UE_ARRAY_COUNT(Path) - 1;
		for (int32 I = 0; I < Segments; ++I)
		{
			const int32 Index = HarnessStart + Segments * Side + I;
			const FTransform Part = StrandBetween(Path[I], Path[I + 1], Width);
			if (Mesh.GetInstanceCount() == Index) { Mesh.AddInstance(Part); }
			else { Mesh.UpdateInstanceTransform(Index, Part, false, Side == 1 && I == Segments - 1); }
		}
	}

	// Lay each band from the working hands out around the two sides of the form.
	void WeaveWall(UInstancedStaticMeshComponent& Mesh, float Fold, float Passes)
	{
		if (Fold <= 0.f) { return; }
		auto Strand = [&Mesh](int32 Index, const FTransform& Part)
		{
			if (Index == Mesh.GetInstanceCount()) { Mesh.AddInstance(Part); }
			else { Mesh.UpdateInstanceTransform(Index, Part, false, Index == RibCount * 2 - 1); }
		};
		if (Fold < 1.f || Mesh.GetInstanceCount() <= 2 * RibCount)
		{
			for (int32 Rib = 0; Rib < RibCount; ++Rib)
			{
				const double Angle = UE_TWO_PI * Rib / RibCount;
				const FVector Base = BasketEdge(Angle, 0.);
				const FVector Tip = Base + FVector(FMath::Cos(Angle), FMath::Sin(Angle), 0.) *
					(10. * (1. - Fold)) + (BasketEdge(Angle, 1.) - Base) * Fold;
				Strand(2 * Rib, StrandBetween(FVector::ZeroVector, Base, 1.2));
				Strand(2 * Rib + 1, StrandBetween(Base, Tip, 1.25));
			}
		}
		constexpr int32 RowsPerPass = 5;
		const int32 Count = FMath::FloorToInt(Passes * RibCount) * RowsPerPass;
		for (int32 Index = Mesh.GetInstanceCount() - RibCount * 2; Index < Count; ++Index)
		{
			const int32 Step = Index / RowsPerPass;
			const int32 Band = Step / RibCount;
			const int32 Pair = (Step % RibCount) / 2;
			const int32 Arc = Band % 2 ? RibCount / 2 - 1 - Pair : Pair;
			const int32 Rib = Step % 2 ? RibCount - 1 - Arc : Arc;
			const int32 Row = Band * RowsPerPass + Index % RowsPerPass;
			const double Height = double(Row) / (WallRows - 1);
			const double Wave = (Rib + Row) % 2 ? 0.65 : -0.65;
			Mesh.AddInstance(StrandBetween(BasketEdge(UE_TWO_PI * Rib / RibCount, Height, Wave),
				BasketEdge(UE_TWO_PI * (Rib + 1) / RibCount, Height, -Wave), 1.35));
		}
	}
}

void ADawnCrafting::UpdateWornStraps()
{
	for (int32 Side = 0; Side < 2; ++Side)
	{
		FitBasketStrap(*Pack, *VisibleBody.Get(), Side, FVector::ZeroVector, 1.f, 1.f, 2.3f);
	}
}

void ADawnCrafting::UpdateBasketWeave(ACharacter& Character, float T)
{
	USkeletalMeshComponent& Body = *VisibleBody.Get();
	auto* Anim = CastChecked<UDawnCavemanAnimInstance>(Body.GetAnimInstance());
	auto Phase = [T](float Start, float End) { return FMath::SmoothStep(Start, End, T); };
	const float Fold = Phase(2.75f, 3.65f);
	const float Passes = FMath::Clamp((T - 3.65f) / 0.77f, 0.f, 5.f);
	const float Lift = Phase(7.5f, 8.32f);
	const float Swing = Phase(8.22f, 9.94f);
	const float Settle = Phase(9.72f, 10.62f);
	const FTransform Player = Character.GetActorTransform();
	const FTransform Seat = WornBasket(Character, Body);
	const FVector Back = Player.InverseTransformPosition(Seat.GetLocation());
	const double Sweep = FMath::Cos(Passes * UE_PI);
	// Lower the base as the wall grows. The working edge stays between the hands.
	FVector Base(36., 0., 9. - 4.5 * Passes);
	Base = FMath::Lerp(Base, FVector(33., 9., 0.), Lift);
	Base = FMath::Lerp(Base, Back + FVector(0., 0., 10. * (1. - Settle)), Swing);
	Base.Y += 37. * FMath::Sin(UE_PI * Swing);
	const double Tilt = 9. * FMath::Sin(UE_PI * Swing);
	const FTransform Form(FRotator(0., -12. * FMath::Sin(UE_PI * Swing), Tilt), Base);
	Pack->SetWorldTransform(Form * Player);
	WeaveWall(*Pack, Fold, Passes);
	Pack->SetVisibility(Fold > 0.f);

	FDawnSpearHandoffPose Pose;
	const float Scrape = FMath::Clamp((T - 0.62f) / 0.55f, 0.f, 3.f);
	const double Stroke = FMath::Square(FMath::Sin(Scrape * UE_PI));
	const FVector Belt(14., -17., 4.);
	const float Tuck = Phase(2.25f, 2.84f);
	const float Retrieve = Phase(10.55f, 11.12f);
	const float RaiseLoops = Phase(7.42f, 8.24f);
	for (int32 Side = 0; Side < 2; ++Side)
	{
		const double Sign = Side == 0 ? 1. : -1.;
		const FVector Strip = Side == 0 ? FVector(35., 11., 14.) : FVector(35., -15. + Stroke * 14., 18.);
		const FVector Ready = Side == 0 ? FVector(36., 10., 9.) : Belt;
		FVector Point = FMath::Lerp(Strip, Ready, Tuck);
		const double Height = FMath::Clamp((Passes + 0.28) / 5., 0., 1.);
		const double Angle = (UE_HALF_PI - 1.19 * Sweep) * Sign;
		const FVector Feed = Form.TransformPosition(BasketEdge(Angle, Height, 1.6));
		Point = FMath::Lerp(Point, Feed, Phase(2.84f, 3.65f));
		const FVector Handle = Form.TransformPosition(FVector(1., Sign * 14., 36. + 11. * RaiseLoops));
		Point = FMath::Lerp(Point, Handle, Phase(7.32f, 7.91f));
		const FVector Chest = Back + FVector(43., Sign * 14., 63.);
		const float Shoulder = Side == 0 ? Phase(9.25f, 9.94f) : Phase(9.78f, 10.38f);
		if (Side == 0)
		{
			const float Hoist = Phase(8.22f, 9.53f);
			Point = FMath::Lerp(Point, Chest, Hoist);
			Point.Z += 14. * FMath::Sin(UE_PI * Hoist);
		}
		else
		{
			// Release the near rim before the load passes the right elbow. Reach back
			// independently for the other loop once it clears the left shoulder.
			const FVector Waiting(23., -26., 19.);
			Point = FMath::Lerp(Point, Waiting, Phase(8.02f, 8.41f));
			Point = FMath::Lerp(Point, FVector(-15., -23., 32.), Phase(9.14f, 9.75f));
			Point = FMath::Lerp(Point, Chest, Shoulder);
			Point.Z += 12. * FMath::Sin(UE_PI * Shoulder);
			Point = FMath::Lerp(Point, Belt, Retrieve);
		}
		auto& Hand = Pose.Hands[Side];
		Hand.Side = Side;
		Hand.bMaterial = true;
		Hand.bWorkGrip = true;
		Hand.Reach = Phase(0.f, 0.62f) * (1.f - Phase(11.1f, BasketFinished));
		Hand.Fingers = FMath::Lerp(1.f, 0.52f + 0.14f * float(Sweep * Sign), Fold);
		Hand.Fingers = FMath::Lerp(Hand.Fingers, 0.94f, RaiseLoops);
		if (Side == 1)
		{
			Hand.Fingers *= 1.f - 0.78f * Phase(8.f, 8.3f) * (1.f - Phase(9.46f, 9.7f));
			Hand.Fingers *= 1.f - 0.74f * Phase(10.42f, 10.65f) * (1.f - Retrieve);
		}
		else { Hand.Fingers *= 1.f - Phase(10.5f, 11.12f); }
		const FVector Axis = FMath::Lerp(FVector(0., -Sign, 0.25), FVector::UpVector, Fold);
		const FVector Facing = FVector(1., -Sign * 0.36, 0.15 + Shoulder * 1.4);
		Hand.Grip = FTransform(FRotationMatrix::MakeFromZX(Axis, Facing).ToQuat(), Point) * Player;

		if (T >= 7.42f && Pack->GetInstanceCount() >= HarnessStart)
		{
			const FVector Clasp = Pack->GetComponentTransform().InverseTransformPosition(FieldHand(Side).GetLocation());
			const FVector Loose(5., Sign * 16., 33.);
			const float Release = Side == 0 ? 0.f : Phase(8.02f, 8.39f) * (1.f - Phase(9.53f, 9.82f));
			const FVector Grip = FMath::Lerp(Clasp, Loose, Release);
			const float LetGo = Side == 0 ? Phase(10.29f, 10.56f) : Phase(10.36f, 10.55f);
			FitBasketStrap(*Pack, Body, Side, Grip, Shoulder, LetGo, 0.1f + 2.2f * Phase(7.42f, 7.82f));
		}
	}
	Anim->SetSpearHandoff(Pose);
	Anim->SetCraftFocus(Phase(0.f, 0.55f) * (1.f - Phase(7.55f, 8.7f)));

	// The gathered meshes are still owned by inventory until the recipe commits.
	// Ease the stock into the base and park the reusable stone at the belt.
	int32 Stock = 0;
	for (const FHeldMaterial& Held : HeldMaterials)
	{
		ADawnStick* Item = Held.Item.Get();
		if (!Item) { continue; }
		UStaticMeshComponent& Mesh = *Item->GetItemMesh();
		const bool Stone = Item->ItemType == EDawnItem::Stone;
		FVector WorkingScale = Mesh.GetComponentScale();
		FTransform Target = FieldHand(Stone ? 1 : 0);
		if (Stone)
		{
			Target.SetLocation(FMath::Lerp(Target.GetLocation(), Player.TransformPosition(Belt), Phase(2.75f, 2.89f) * (1.f - Phase(11.06f, 11.18f))));
		}
		else
		{
			const FVector* OriginalScale = WeaveStockScales.Find(Held.Item);
			if (!OriginalScale) { continue; }
			// Strip down each branch in turn, then fold the short pieces into the base.
			const float StripStart = 1.48f + 0.26f * Stock;
			const float Trim = Phase(StripStart, StripStart + 0.86f);
			WorkingScale = *OriginalScale * (1. - 0.73 * Trim) * (1. - 0.94 * Phase(2.94f, 3.62f));
			const FVector Bundle = Target.GetLocation() + Player.TransformVectorNoScale(FVector(2.1 * (Stock % 2), -10., 2.1 * (Stock / 2)));
			Target.SetRotation(Player.GetRotation() * FQuat(FVector::UpVector, Fold * Stock * UE_PI / 4.) * FQuat(FVector::ForwardVector, UE_HALF_PI));
			Target.SetLocation(FMath::Lerp(Bundle, Pack->GetComponentLocation(), Fold));
			++Stock;
			Mesh.SetHiddenInGame(Fold >= 1.f);
		}
		FTransform Working = CenteredMaterial(Mesh, Target, FVector::ZeroVector, WorkingScale);
		FTransform Display;
		Display.Blend(Mesh.GetComponentTransform(), Working, Phase(0.f, 0.64f) * (1.f - Phase(11.1f, BasketFinished)));
		Mesh.SetWorldTransform(Display);
	}
	FrameFieldView(Character);
}

void ADawnCrafting::FinishBasketWeave()
{
	EndFieldView();
	if (!bWearingPack)
	{
		Pack->SetVisibility(false);
		Pack->ClearInstances();
	}
	for (const FHeldMaterial& Held : HeldMaterials)
	{
		if (const FVector* Scale = WeaveStockScales.Find(Held.Item); Scale && Held.Item.IsValid())
		{
			Held.Item->GetItemMesh()->SetWorldScale3D(*Scale);
			Held.Item->GetItemMesh()->SetHiddenInGame(false);
		}
	}
	WeaveStockScales.Reset();
}

void ADawnCrafting::WearPack(ACharacter& Character, USkeletalMeshComponent& Body)
{
	Pack->AttachToComponent(&Body, FAttachmentTransformRules::KeepWorldTransform, TEXT("pelvis"));
	Pack->SetWorldTransform(WornBasket(Character, Body));
	Pack->SetVisibility(true);
}

FVector ADawnCrafting::BasketSlotCenter(int32 Slot, double Height)
{
	const int32 Row = Slot / 3;
	return FVector(Row * 5. - 2.5, (Slot % 3 - 1) * (Row == 0 ? 6. : -6.), Height);
}

FTransform ADawnCrafting::PackSlot(const FHeldMaterial& Entry, int32 Slot) const
{
	const bool Stone = Entry.Item->ItemType == EDawnItem::Stone;
	const UStaticMeshComponent& Mesh = *Entry.Item->GetItemMesh();
	const FVector Scale = Mesh.GetComponentScale();
	// CenteredMaterial turns the longest scaled axis upright in basket space.
	const FVector HalfSize = Mesh.GetStaticMesh()->GetBoundingBox().GetExtent() * Scale.GetAbs();
	const double Height = Stone ? 5. + Slot*2. : HalfSize.GetMax() + 1.;
	const FVector Position = BasketSlotCenter(Slot, Height);
	return CenteredMaterial(Mesh, Pack->GetComponentTransform(), Position, Scale);
}

static FVector StickCarryClearance(const UStaticMeshComponent& Mesh, const FTransform& Carry,
	const ACharacter& Character, const USceneComponent* Pack)
{
	// Keep held sticks out of the body and the basket: sample along the stick and slide it clear of both.
	const FBoxSphereBounds Local = Mesh.GetStaticMesh()->GetBounds();
	const FVector Scale = Carry.GetScale3D();
	const FVector Extent = Local.BoxExtent * Scale;
	const int32 LongAxis = (Extent.Z >= Extent.X && Extent.Z >= Extent.Y) ? 2 : (Extent.X >= Extent.Y ? 0 : 1);
	const FVector Center2D = Character.GetActorLocation();
	const float BodyRadius = 27.f;
	const float BasketRadius = 16.f;
	FVector Push = FVector::ZeroVector;
	for (int32 Sample = 0; Sample <= 4; ++Sample)
	{
		FVector LocalPoint = Local.Origin;
		LocalPoint[LongAxis] += Local.BoxExtent[LongAxis] * (Sample / 2.f - 1.f);
		const FVector Point = Carry.TransformPosition(LocalPoint);
		FVector Out = Point - Center2D; Out.Z = 0.;
		const float BodyDistance = Out.Size();
		if (Point.Z > Center2D.Z - 90. && Point.Z < Center2D.Z + 80. && BodyDistance < BodyRadius)
		{
			const FVector Direction = BodyDistance > 1.f ? Out / BodyDistance : Character.GetActorForwardVector();
			const FVector Needed = Direction * (BodyRadius - BodyDistance);
			if (Needed.SizeSquared() > Push.SizeSquared()) { Push = Needed; }
		}
		if (Pack)
		{
			FVector FromBasket = Point - Pack->GetComponentLocation(); FromBasket.Z = 0.;
			const float BasketDistance = FromBasket.Size();
			const float Height = Point.Z - Pack->GetComponentLocation().Z;
			if (Height > -10. && Height < 45. && BasketDistance < BasketRadius)
			{
				const FVector Direction = BasketDistance > 1.f ? FromBasket / BasketDistance : -Character.GetActorForwardVector();
				const FVector Needed = Direction * (BasketRadius - BasketDistance);
				if (Needed.SizeSquared() > Push.SizeSquared()) { Push = Needed; }
			}
		}
	}
	return Push;
}

/** Rotation about the grip that swings a held stick clear of the body and basket while the fist stays closed on it. */
static FQuat StickClearanceTilt(const UStaticMeshComponent& Mesh, const FTransform& Carry, const FVector& Pivot,
	const ACharacter& Character, const USceneComponent* Pack)
{
	const FBoxSphereBounds Local = Mesh.GetStaticMesh()->GetBounds();
	const FVector Extent = Local.BoxExtent * Carry.GetScale3D();
	const int32 LongAxis = (Extent.Z >= Extent.X && Extent.Z >= Extent.Y) ? 2 : (Extent.X >= Extent.Y ? 0 : 1);
	const FVector Center2D = Character.GetActorLocation();
	const float BodyRadius = 27.f;
	const float BasketRadius = 16.f;
	float BestAngle = 0.f;
	FVector BestAxis = FVector::UpVector;
	auto Consider = [&](const FVector& Point, const FVector& Direction, float Needed)
	{
		const FVector Along = Point - Pivot;
		const float Reach = Along.Size();
		if (Reach < 8.f) { return; }
		const FVector Axis = FVector::CrossProduct(Along / Reach, Direction);
		if (Axis.SizeSquared() < 1e-6f) { return; }
		const float Angle = FMath::Min(Needed / Reach, 0.6f);
		if (Angle > BestAngle) { BestAngle = Angle; BestAxis = Axis.GetSafeNormal(); }
	};
	for (int32 Sample = 0; Sample <= 4; ++Sample)
	{
		FVector LocalPoint = Local.Origin;
		LocalPoint[LongAxis] += Local.BoxExtent[LongAxis] * (Sample / 2.f - 1.f);
		const FVector Point = Carry.TransformPosition(LocalPoint);
		FVector Out = Point - Center2D; Out.Z = 0.;
		const float BodyDistance = Out.Size();
		if (Point.Z > Center2D.Z - 90. && Point.Z < Center2D.Z + 80. && BodyDistance < BodyRadius)
		{
			const FVector Direction = BodyDistance > 1.f ? Out / BodyDistance : Character.GetActorForwardVector();
			Consider(Point, Direction, BodyRadius - BodyDistance);
		}
		if (Pack)
		{
			FVector FromBasket = Point - Pack->GetComponentLocation(); FromBasket.Z = 0.;
			const float BasketDistance = FromBasket.Size();
			const float Height = Point.Z - Pack->GetComponentLocation().Z;
			if (Height > -10. && Height < 45. && BasketDistance < BasketRadius)
			{
				const FVector Direction = BasketDistance > 1.f ? FromBasket / BasketDistance : -Character.GetActorForwardVector();
				Consider(Point, Direction, BasketRadius - BasketDistance);
			}
		}
	}
	return BestAngle > 0.f ? FQuat(BestAxis, BestAngle) : FQuat::Identity;
}

void ADawnCrafting::UpdatePackStickGrip(const FHeldMaterial& Entry, float Time)
{
	USkeletalMeshComponent& Body = *VisibleBody.Get();
	auto* Anim = CastChecked<UDawnCavemanAnimInstance>(Body.GetAnimInstance());
	UStaticMeshComponent& Mesh = *Entry.Item->GetItemMesh();
	const bool Stow = PackAction == EPackAction::Stow;
	const FTransform Basket = Pack->GetComponentTransform();
	const FTransform Seat = PackStickSeat * Basket;
	// Time along the loaded path runs from the normal carry pose to the seated grip.
	// The pause at the slot gives the fingers time to close before lifting, or open after seating.
	constexpr float Duration = 3.f;
	const float Phase = Stow ? Time : Duration - Time;
	const FQuat SeatRotation = Seat.GetRotation() * PackStickInHand.GetRotation().Inverse();
	const FVector SeatedGrip = Seat.GetLocation() - SeatRotation.RotateVector(PackStickInHand.GetLocation());
	const FVector Up = Basket.GetRotation().GetUpVector();
	const FVector Outward = Basket.GetRotation().GetRightVector() * (Entry.Side == 0 ? 1. : -1.);
	const FVector HighGrip = SeatedGrip + Up * 34.;
	auto Swing = [&](const FVector& End, float Progress, double Clearance)
	{
		const FVector Middle = (PackHandStart.GetLocation() + End) * 0.5 + Outward * Clearance + Up * 9.;
		return FMath::Lerp(FMath::Lerp(PackHandStart.GetLocation(), Middle, Progress),
			FMath::Lerp(Middle, End, Progress), Progress);
	};
	const float Lift = FMath::SmoothStep(0.f, 1.05f, Phase);
	const float Insert = FMath::SmoothStep(1.05f, 1.77f, Phase);
	const float Withdraw = FMath::SmoothStep(2.18f, Duration, Phase);
	FVector Grip = FMath::Lerp(Swing(HighGrip, Lift, 31.), SeatedGrip, Insert);
	if (Phase > 2.18f) { Grip = Swing(SeatedGrip, 1.f - Withdraw, 30.); }
	FDawnSpearTransferPose Pose;
	Pose.Side = Entry.Side;
	Pose.bMaterial = Pose.bStick = true;
	Pose.bFollowForearm = true;
	Pose.Fingers = 1.f - FMath::SmoothStep(1.87f, 2.17f, Phase);
	Pose.Reach = FMath::SmoothStep(0.f, 0.18f, Phase) * (1.f - FMath::SmoothStep(2.76f, Duration, Phase));
	Pose.Grip = FTransform(FQuat::Slerp(PackHandStart.GetRotation(), SeatRotation, Lift*(1.f-Withdraw)), Grip);
	Anim->SetSpearTransfer(Pose);

	const FTransform Hand = MaterialHand(Body, Entry.Side, true);
	if (!Stow && !bPackStickInHand && Phase <= 1.86f)
	{
		// Bind at the evaluated grip without changing the branch's world transform.
		PackStickGrasp = Mesh.GetComponentTransform().GetRelativeTransform(Hand);
		Entry.Item->TakeIntoHand(&Body, Entry.Side == 0 ? RightHand : LeftHand);
		bPackStickInHand = true;
	}
	// Bring the underlying carry pose in before the reach IK fades out.
	if (!Stow && bPackStickInHand) { Anim->SetMaterialGrip(Entry.Side, true, true); }
	if (Stow && !bPackStickInHand)
	{
		bool HasMaterial = false, HasStick = false;
		for (const FHeldMaterial& Other : HeldMaterials)
		{
			if (&Other == &Entry || Other.Side != Entry.Side || !Other.Item.IsValid()) { continue; }
			HasMaterial = true;
			HasStick |= Other.Item->ItemType == EDawnItem::Stick;
		}
		Anim->SetMaterialGrip(Entry.Side, HasMaterial, HasStick);
	}
	if (bPackStickInHand)
	{
		FTransform Held = PackStickGrasp * Hand;
		if (Stow)
		{
			Held.Blend(PackStickInHand * Hand, Seat, FMath::SmoothStep(1.73f, 1.87f, Phase));
		}
		else if (Phase < 0.55f)
		{
			FTransform Carry = PackStickInHand * Hand;
			Carry.AddToTranslation(StickCarryClearance(Mesh, Carry, *PreparedCharacter.Get(), Pack.Get()));
			Held.Blend(PackStickGrasp * Hand, Carry, 1.f - FMath::SmoothStep(0.f, 0.55f, Phase));
		}
		Mesh.SetWorldTransform(Held);
		if (Stow && Phase >= 1.87f)
		{
			Mesh.AttachToComponent(Pack, FAttachmentTransformRules::KeepWorldTransform);
			bPackStickInHand = false;
		}
	}
}

bool ADawnCrafting::UpdatePack(APlayerController& PC, ACharacter& Character, UDawnGatherSubsystem& Gather, float DeltaSeconds)
{
	USkeletalMeshComponent* Body = VisibleBody.Get();
	auto* Anim = Cast<UDawnCavemanAnimInstance>(Body->GetAnimInstance());
	if (bWearingPack && Pack->GetAttachSocketName() != FName(TEXT("pelvis"))) { WearPack(Character, *Body); }
	if (PackAction == EPackAction::None)
	{
		if (Character.GetVelocity().Size2D()>22. || !Character.GetCharacterMovement()->IsMovingOnGround()) { return false; }
		if (!bWearingPack)
		{
			if (Gather.HasSpear() || Gather.GetSticks()<2) { return false; }
			if (Gather.GetSticks()<4 || Gather.GetStones()<1)
			{
				PromptText += TEXT("A basket needs 4 sticks and 1 stone to strip the bark     ");
				return false;
			}
			PromptText += TEXT("[P]  Strip bark and weave carrying basket (4 sticks, 1 stone)     ");
			if (!PC.WasInputKeyJustPressed(EKeys::P)) { return false; }
			for (int32 I = HeldMaterials.Num() - 1; I >= 0 && WeaveStockScales.Num() < 4; --I)
			{
				const auto& Entry = HeldMaterials[I];
				if (Entry.Item->ItemType == EDawnItem::Stick)
				{
					WeaveStockScales.Add(Entry.Item, Entry.Item->GetItemMesh()->GetComponentScale());
				}
			}
			PackAction = EPackAction::Weave;
		}
		else
		{
			const bool CanStow = !HeldMaterials.IsEmpty() && PackCount()<PackCapacity;
			const bool CanRetrieve = !PackedMaterials.IsEmpty() && HeldMaterials.Num() < (Gather.HasSpear()?1:2);
			if (CanStow) { PromptText += TEXT("[P]  Stow item     "); }
			if (CanRetrieve) { PromptText += TEXT("[U]  Unpack item     "); }
			if (CanStow && PC.WasInputKeyJustPressed(EKeys::P)) { PackAction=EPackAction::Stow; }
			else if (CanRetrieve && PC.WasInputKeyJustPressed(EKeys::U)) { PackAction=EPackAction::Retrieve; }
			else { return false; }
			auto& Entry = PackAction==EPackAction::Stow ? HeldMaterials.Last() : PackedMaterials.Last();
			if (PackAction==EPackAction::Retrieve)
			{
				if (Gather.HasSpear()) { Entry.Side=1-CarrySide; }
				else if (!HeldMaterials.IsEmpty()) { Entry.Side=1-HeldMaterials.Last().Side; }
				Entry.ReceivedHold.Reset();
			}
			PackHandStart = MaterialHand(*Body, Entry.Side, Entry.Item->ItemType == EDawnItem::Stick);
			PackMoveStart=Entry.Item->GetItemMesh()->GetComponentTransform();
			if (Entry.Item->ItemType == EDawnItem::Stick)
			{
				const bool Stow = PackAction == EPackAction::Stow;
				UStaticMeshComponent& Mesh = *Entry.Item->GetItemMesh();
				FTransform Carry = PackMoveStart;
				FTransform Seat = PackMoveStart;
				if (Stow)
				{
					Seat = PackSlot(Entry, PackedMaterials.Num());
					const FVector Center = Mesh.GetStaticMesh()->GetBoundingBox().GetCenter();
					const FVector SeatedCenter = Seat.TransformPosition(Center);
					const FVector Axis = Carry.GetRotation().RotateVector(LocalAxis(MaterialLongAxis(Mesh)));
					const FVector Up = Pack->GetUpVector();
					const FVector Vertical = FVector::DotProduct(Axis, Up) < 0. ? -Up : Up;
					Seat.SetRotation(FQuat::FindBetweenNormals(Axis, Vertical) * Carry.GetRotation());
					Seat.SetLocation(SeatedCenter - Seat.TransformVector(Center));
				}
				else
				{
					const FVector Axis = ((Entry.OtherGrip - Entry.LocalGrip) * Carry.GetScale3D()).GetSafeNormal();
					Carry.SetRotation(PackHandStart.GetRotation() * FQuat::FindBetweenNormals(Axis, FVector::UpVector));
					Carry.SetLocation(PackHandStart.GetLocation() - Carry.TransformVector(Entry.LocalGrip));
				}
				PackStickInHand = Carry.GetRelativeTransform(PackHandStart);
				PackStickGrasp = PackStickInHand;
				PackStickSeat = Seat.GetRelativeTransform(Pack->GetComponentTransform());
				bPackStickInHand = Stow;
			}
		}
		BeginSpearHandling(PC,Character);
		if (PackAction == EPackAction::Weave) { BeginFieldView(PC, Character); }
	}
	const float T=TransferTime;
	TransferTime+=FMath::Min(DeltaSeconds,1.f/30.f);
	if (PackAction==EPackAction::Weave)
	{
		UpdateBasketWeave(Character, T);
		if (T < BasketFinished) { return true; }
		if (Gather.SpendSticks(4))
		{
			int32 Needed=4;
			for (int32 I=HeldMaterials.Num()-1; I>=0 && Needed>0; --I)
			{
				if (HeldMaterials[I].Item->ItemType != EDawnItem::Stick) { continue; }
				HeldMaterials[I].Item->Consume(); HeldMaterials.RemoveAt(I); --Needed;
			}
			bWearingPack=true; WearPack(Character,*Body);
			Gather.AddNote(TEXT("Carrying basket woven"), FLinearColor::White);
		}
		FinishBasketWeave();
	}
	else
	{
		const bool Stow=PackAction==EPackAction::Stow;
		auto& Entry=Stow?HeldMaterials.Last():PackedMaterials.Last();
		const bool Stone=Entry.Item->ItemType==EDawnItem::Stone;
		auto* Mesh=Entry.Item->GetItemMesh();
		PromptText=Stow?TEXT("Stowing item in basket"):TEXT("Taking item from basket");
		if (!Stone)
		{
			UpdatePackStickGrip(Entry,T);
			if (T<3.f) { return true; }
		}
		else
		{
			// Use the unsolved hand frame for the whole action. Feeding last frame's
			// solved wrist rotation back into IK causes the forearm to oscillate.
			const FTransform Basket = Pack->GetComponentTransform();
			const FTransform Slot = PackSlot(Entry, Stow ? PackedMaterials.Num() : PackedMaterials.Num()-1);
			FTransform Carry = PackMoveStart;
			if (!Stow)
			{
				Carry = CenteredMaterial(*Mesh, PackHandStart, FVector::ZeroVector, Mesh->GetComponentScale());
				Carry.SetLocation(PackHandStart.GetLocation() - Carry.TransformVector(Entry.LocalGrip));
			}
	
			const FVector Seat = Basket.InverseTransformPosition(Slot.TransformPosition(Mesh->GetStaticMesh()->GetBoundingBox().GetCenter()));
			const FVector HandHome = Basket.InverseTransformPosition(PackHandStart.GetLocation());
			const double SideSign = HandHome.Y < 0. ? -1. : 1.;
			const FVector BesideHip(Seat.X + 20., SideSign * 23., 37.);
			const FVector OverRim(Seat.X + 4., SideSign * 9., 35.);
			constexpr float Duration = 2.4f;
			const float Phase = FMath::Clamp(Stow ? T/Duration : 1.f-T/Duration, 0.f, 1.f);
			constexpr float CarryEnd = 0.5f, DropEnd = 0.64f;
			auto HandAlong = [&](float U)
			{
				// Catmull-Rom through home, beside the hip and over the rim, eased at both ends.
				const FVector Points[] = {HandHome, BesideHip, OverRim};
				const float Scaled = FMath::SmoothStep(0.f, 1.f, U) * 2.f;
				const int32 Segment = FMath::Clamp(FMath::FloorToInt(Scaled), 0, 1);
				const float Alpha = Scaled - Segment;
				const FVector P0 = Points[FMath::Max(Segment - 1, 0)], P1 = Points[Segment], P2 = Points[Segment + 1], P3 = Points[FMath::Min(Segment + 2, 2)];
				FVector Out;
				for (int32 Axis = 0; Axis < 3; ++Axis)
				{
					const double M1 = 0.5 * (P2[Axis] - P0[Axis]), M2 = 0.5 * (P3[Axis] - P1[Axis]);
					const double A2 = Alpha * Alpha, A3 = A2 * Alpha;
					Out[Axis] = (2*A3 - 3*A2 + 1) * P1[Axis] + (A3 - 2*A2 + Alpha) * M1 + (-2*A3 + 3*A2) * P2[Axis] + (A3 - A2) * M2;
				}
				return Basket.TransformPosition(Out);
			};
			const float Out = FMath::Clamp(Phase / CarryEnd, 0.f, 1.f);
			const float Back = FMath::Clamp((Phase - DropEnd) / (1.f - DropEnd), 0.f, 1.f);
			const FVector HandPoint = Phase < DropEnd ? HandAlong(Out) : HandAlong(1.f - Back);
			// While held, the item rides in the hand. After release it settles into its slot.
			FTransform Held = Carry;
			Held.AddToTranslation(HandAlong(FMath::Min(Out, 1.f)) - PackHandStart.GetLocation());
			const float Settle = FMath::SmoothStep(CarryEnd, DropEnd, Phase);
			FTransform Travel = Held;
			Travel.SetRotation(FQuat::Slerp(Held.GetRotation(), Slot.GetRotation(), Settle));
			Travel.SetLocation(FMath::Lerp(Held.GetLocation(), Slot.GetLocation(), Settle * Settle));
	
			FDawnSpearTransferPose ReachPose;
			ReachPose.Side = Entry.Side;
			ReachPose.bMaterial = true;
			ReachPose.bStick = false;
			ReachPose.Fingers = 1.f - FMath::SmoothStep(CarryEnd - 0.04f, CarryEnd + 0.04f, Phase);
			ReachPose.Reach = FMath::SmoothStep(0.f, 0.08f, Phase) * (1.f - FMath::SmoothStep(0.94f, 1.f, Phase));
			ReachPose.Grip = FTransform(PackHandStart.GetRotation(), HandPoint);
			Anim->SetSpearTransfer(ReachPose);
			Mesh->SetWorldTransform(Travel);
			if (T<Duration) { return true; }
		}
		if (Stow)
		{
			Mesh->AttachToComponent(Pack,FAttachmentTransformRules::KeepWorldTransform);
			if (Stone) { Gather.SpendStones(1); } else { Gather.SpendSticks(1); }
			PackedMaterials.Add(Entry); HeldMaterials.Pop();
		}
		else
		{
			Entry.Item->TakeIntoHand(Body,Entry.Side==0?RightHand:LeftHand);
			if (Stone) { Gather.AddStones(1); } else { Gather.AddSticks(1); }
			HeldMaterials.Add(Entry); PackedMaterials.Pop();
		}
	}
	PackAction=EPackAction::None;
	FinishSpearTransfer();
	return true;
}
bool ADawnCrafting::ApproachStoneSlot(APlayerController& PC, ACharacter& Character, UDawnGatherSubsystem& Gather,
	const FTransform& Hand, float DeltaSeconds)
{
	ADawnFirePit* Pit = PlacementFire.Get();
	ADawnStick* Stone = PickupItem.Get();
	FireApproachTime += DeltaSeconds;
	if (!Pit || !Pit->CanAddStone() || !Stone || FireApproachTime > 7.f)
	{
		Gather.AddNote(TEXT("Move closer to a clear side of the ring"), FLinearColor::White);
		ClearMaterialAction();
		return true;
	}
	const FVector Center = Pit->GetActorLocation();
	const FVector Point = Pit->StonePoint(RingSlot);
	const FRotator Facing = (Center - Point).GetSafeNormal2D().Rotation();
	const FVector Stance = Point - Facing.RotateVector(FVector(40., PickupSide == 0 ? 14. : -14., 0.));
	const FVector Player = Character.GetActorLocation();
	const FVector Radial = Player - Center;
	const FVector Goal = Stance - Center;
	const double Delta = FMath::FindDeltaAngleDegrees(Radial.Rotation().Yaw, Goal.Rotation().Yaw);
	FVector Step = Stance - Player;
	// Use a moving waypoint on the outside of the circle for the far slots.
	if (Radial.Size2D() > 20. && FMath::Abs(Delta) > 36.)
	{
		Step = Center + Radial.GetSafeNormal2D().RotateAngleAxis(FMath::Clamp(Delta, -35., 35.), FVector::UpVector) * 100. - Player;
	}
	if (Step.Size2D() > 4.)
	{
		Character.AddMovementInput(Step.GetSafeNormal2D(), FMath::Clamp(Step.Size2D() / 80., 0.15, 0.63), true);
		PromptText = TEXT("Stepping around the stone ring");
		return true;
	}
	Character.GetCharacterMovement()->StopMovementImmediately();
	if (!Character.GetActorRotation().Equals(Facing, 0.5f))
	{
		Character.SetActorRotation(FMath::RInterpConstantTo(Character.GetActorRotation(), Facing, DeltaSeconds, 240.f));
		PromptText = TEXT("Turning toward the ring");
		return true;
	}

	// Reverse the stone pickup grip. Fit the underside to the sampled surface
	// while the fingers are still closed and keep the hand-relative pose until release.
	const auto* Mesh = Stone->GetItemMesh();
	PlacementStart = Hand;
	PlacementRelative = Mesh->GetComponentTransform().GetRelativeTransform(Hand);
	PlacementGrip = FTransform(FRotationMatrix::MakeFromZX(Facing.Vector(), -FVector::UpVector).ToQuat());
	const FTransform AtOrigin = PlacementRelative * PlacementGrip;
	const FBox Bounds = Mesh->GetStaticMesh()->GetBoundingBox().TransformBy(AtOrigin);
	FVector Offset = Bounds.GetCenter();
	Offset.Z = Bounds.Min.Z + 0.45;
	PlacementGrip.SetLocation(Point - Offset);
	bPlacingMaterial = true;
	BeginSpearHandling(PC, Character);
	bFramingFirePit = true;
	BeginFieldView(PC, Character);
	return true;
}

bool ADawnCrafting::UpdateMaterials(APlayerController& PC, ACharacter& Character, UDawnGatherSubsystem& Gather, float DeltaSeconds)
{
	USkeletalMeshComponent* Body = VisibleBody.Get();
	UDawnCavemanAnimInstance* Anim = Body ? Cast<UDawnCavemanAnimInstance>(Body->GetAnimInstance()) : nullptr;
	if (!Anim) { return false; }
	if (bAssembling)
	{
		UpdateAssembly(Character, Gather, DeltaSeconds);
		return true;
	}

	int32 Counts[2] = {};
	int32 HandCount[2] = {};
	int32 SlotCount[2] = {};
	bool HasStick[2] = {};
	struct FBundled { UStaticMeshComponent* Mesh; FTransform Carry; int32 Side; FVector Grip; };
	TArray<FBundled, TInlineAllocator<12>> Bundle;
	const FTransform Hands[] = {MaterialHand(*Body, 0), MaterialHand(*Body, 1)};
	const FTransform StickHands[] = {MaterialHand(*Body, 0, true), MaterialHand(*Body, 1, true)};
	for (int32 I = 0; I < HeldMaterials.Num();)
	{
		const FHeldMaterial Entry = HeldMaterials[I];
		ADawnStick* Item = Entry.Item.Get();
		if (!Item) { HeldMaterials.RemoveAt(I); continue; }
		const bool Stone = Item->ItemType == EDawnItem::Stone;
		if (Counts[Stone] >= (Stone ? Gather.GetStones() : Gather.GetSticks()))
		{
			Item->Consume();
			HeldMaterials.RemoveAt(I);
			continue;
		}
		++Counts[Stone];
		HasStick[Entry.Side] |= !Stone;
		const bool bBeingPlaced = bPlacingMaterial && Item == PickupItem.Get();
		// The stick being set down leaves the fist, so the others keep the slots they will have afterwards and do not shuffle when it goes.
		const int32 Slot = bBeingPlaced ? 0 : SlotCount[Entry.Side]++;
		++HandCount[Entry.Side];
		UStaticMeshComponent* Mesh = Item->GetItemMesh();
		if (PackAction == EPackAction::Stow && I == HeldMaterials.Num()-1) { ++I; continue; }
		const FName Socket = Entry.Side == 0 ? RightHand : LeftHand;
		if (Mesh->GetAttachParent() != Body) { Item->TakeIntoHand(Body, Socket); }
		const FTransform& Hand = Stone ? Hands[Entry.Side] : StickHands[Entry.Side];
		const FVector Offset((Slot % 2) * 3.2, (Slot / 2) * 3., Slot * 1.8);
		FTransform Carry = CenteredMaterial(*Mesh, Hand, Offset, Mesh->GetComponentScale());
		Carry.AddToTranslation(Hand.TransformPosition(Offset) - Carry.TransformPosition(Entry.LocalGrip));
		if (!Stone)
		{
			const FVector ToOther = (Entry.OtherGrip - Entry.LocalGrip) * Mesh->GetComponentScale();
			const FQuat Rotation = Hand.GetRotation() *
				FQuat::FindBetweenNormals(ToOther.GetSafeNormal(), FVector::UpVector);
			Carry.SetRotation(Rotation);
			Carry.SetLocation(Hand.TransformPosition(Offset) - Carry.TransformVector(Entry.LocalGrip));
			if (Entry.ReceivedHold.IsSet()) { Carry = Entry.ReceivedHold.GetValue() * Hand; }
		}
		if (!bThrowingMaterial && Item == PickupItem.Get())
		{
			const FTransform Contact = PickupRelative * Hand;
			Carry.Blend(Contact, Carry, FMath::SmoothStep(1.35f, 2.35f, TransferTime));
		}
		if (bPlacingMaterial && Item == PickupItem.Get())
		{
			Carry = PlacementRelative * Hand;
		}
		if (Item == SwitchingStick.Get())
		{
			Carry = StickHandRelative * Hand;
		}
		if (!Stone && Item != PickupItem.Get() && Item != SwitchingStick.Get() && PackAction == EPackAction::None && Mesh->GetStaticMesh())
		{
			// Sticks in one fist move as a single bundle, so the clearance is settled after the loop.
			Bundle.Add({Mesh, Carry, Entry.Side, Hand.TransformPosition(Offset)});
			++I;
			continue;
		}
		Mesh->SetWorldTransform(Carry);
		++I;
	}
	for (int32 Side = 0; Side < 2; ++Side)
	{
		FQuat Tilt = FQuat::Identity;
		float TiltAngle = 0.f;
		FVector Pivot = FVector::ZeroVector;
		for (const FBundled& Stick : Bundle)
		{
			if (Stick.Side != Side) { continue; }
			const FQuat Candidate = StickClearanceTilt(*Stick.Mesh, Stick.Carry, Stick.Grip, Character, bWearingPack ? Pack.Get() : nullptr);
			if (Candidate.GetAngle() > TiltAngle) { TiltAngle = Candidate.GetAngle(); Tilt = Candidate; }
			Pivot = Stick.Grip;
		}
		// Ease the tilt so the bundle does not snap when the hand bends down or a stick leaves it.
		static FQuat SmoothTilt[2] = {FQuat::Identity, FQuat::Identity};
		SmoothTilt[Side] = FQuat::Slerp(SmoothTilt[Side], Tilt, FMath::Clamp(DeltaSeconds * 7.f, 0.f, 1.f)).GetNormalized();
		Tilt = SmoothTilt[Side];
		for (const FBundled& Stick : Bundle)
		{
			if (Stick.Side != Side) { continue; }
			FTransform Carry = Stick.Carry;
			Carry.SetLocation(Pivot + Tilt.RotateVector(Carry.GetLocation() - Pivot));
			Carry.SetRotation(Tilt * Carry.GetRotation());
			Stick.Mesh->SetWorldTransform(Carry);
		}
	}
	for (int32 Side = 0; Side < 2; ++Side) { Anim->SetMaterialGrip(Side, HandCount[Side] > 0, HasStick[Side]); }
	if (UpdateGrass(PC, Character, Gather, Hands, DeltaSeconds)) { return true; }
	if (ADawnStick* Item = SwitchingStick.Get())
	{
		const int32 Receiving = 1 - StickFrom;
		FHeldMaterial* Entry = HeldMaterials.FindByPredicate([Item](const FHeldMaterial& Held) { return Held.Item.Get() == Item; });
		if (!Entry) { ClearMaterialAction(); return true; }
		const float T = TransferTime;
		const float Evaluated = FMath::Max(0.f, T - LastTransferStep);
		const FVector Right = Character.GetActorRightVector();
		const FVector Up = FVector::UpVector;
		const FTransform PresentedMesh = StickHandRelative * StickHands[Entry->Side];
		const FVector ContactPoint = PresentedMesh.TransformPosition(bStickTransferred ? Entry->LocalGrip : Entry->OtherGrip);
		const FVector Axis = StickHandoffCenter.GetRotation().GetUpVector();
		FDawnSpearHandoffPose Pose;
		const float Offer = FMath::SmoothStep(0.f, 0.52f, T);
		const float Approach = FMath::SmoothStep(0.16f, 0.64f, T);
		const float Return = FMath::SmoothStep(1.12f, 1.9f, T);
		FTransform Offered;
		Offered.Blend(StickHandoffStart, StickHandoffCenter, Offer);
		Pose.Hands[StickFrom].bStick = Pose.Hands[Receiving].bStick = true;
		Pose.Hands[StickFrom].bMaterial = Pose.Hands[Receiving].bMaterial = true;
		Pose.Hands[StickFrom].Grip = Offered;
		Pose.Hands[StickFrom].Reach = FMath::SmoothStep(0.f, 0.18f, T) * (1.f - FMath::SmoothStep(1.05f, 1.5f, T));
		const bool HoldingBundle = FireBranch.IsValid();
		Pose.Hands[StickFrom].Fingers = HoldingBundle ? 1.f : 1.f - FMath::SmoothStep(0.96f, 1.18f, T);
		Pose.Hands[Receiving].Grip = FTransform(FRotationMatrix::MakeFromZX(Axis, Character.GetActorForwardVector()).ToQuat(),
			bStickTransferred ? StickCatchPoint : ContactPoint);
		Pose.Hands[Receiving].Grip.AddToTranslation((Right * (Receiving == 0 ? 12. : -12.) - Up * 5.) * (1. - Approach));
		Pose.Hands[Receiving].Reach = Approach * (1.f - Return);
		Pose.Hands[Receiving].Fingers = FMath::SmoothStep(0.62f, 0.9f, T);
		if (!bStickTransferred && Evaluated >= 0.94f)
		{
			const FVector Expected = ContactPoint;
			if (FVector::Dist(Expected, StickHands[Receiving].GetLocation()) > 0.45)
			{
				Gather.AddNote(TEXT("Could not reach the stick. Try again"), FLinearColor::White);
				ClearMaterialAction();
				return true;
			}
			StickCatchPoint = ContactPoint;
			StickHandRelative = Item->GetItemMesh()->GetComponentTransform().GetRelativeTransform(StickHands[Receiving]);
			Item->TakeIntoHand(Body, Receiving == 0 ? RightHand : LeftHand);
			Entry->Side = Receiving;
			Swap(Entry->LocalGrip, Entry->OtherGrip);
			Entry->ReceivedHold = StickHandRelative;
			bStickTransferred = true;
		}
		Anim->SetSpearHandoff(Pose);
		PromptText = TEXT("Switching stick hands");
		LastTransferStep = FMath::Min(DeltaSeconds, 1.f / 30.f);
		TransferTime += LastTransferStep;
		if (Evaluated >= 1.9f)
		{
			if (HoldingBundle)
			{
				FinishSpearTransfer();
				SwitchingStick.Reset();
			}
			else { ClearMaterialAction(); }
		}
		return true;
	}
	if (ThrustMontageId != INDEX_NONE || bTransferringSpear || bSwitchingHands || HeldRoast.IsValid()) { return false; }

	if (RingSlot != INDEX_NONE && !bPlacingMaterial)
	{
		return ApproachStoneSlot(PC, Character, Gather, Hands[PickupSide], DeltaSeconds);
	}
	if (PickupApproachController.IsValid())
	{
		ADawnStick* Target = PickupItem.Get();
		if (!Target || !Target->IsAvailable() || !Character.GetCharacterMovement()->IsMovingOnGround())
		{
			ClearMaterialAction();
			return true;
		}
		const FVector Step = PickupStance - Character.GetActorLocation();
		const double ReachDistance = FVector::Dist2D(PickupGrip.GetLocation(), Character.GetActorLocation());
		if (ReachDistance < 28. || ReachDistance > 46.)
		{
			PickupApproachSeconds += DeltaSeconds;
			if (PickupApproachSeconds > 2.f + PickupRadius / 55.f)
			{
				Gather.AddNote(TEXT("The way to the item is blocked"), FLinearColor::White);
				ClearMaterialAction();
				return true;
			}
			Character.AddMovementInput(Step.GetSafeNormal2D(), FMath::Clamp(Step.Size2D() / 65., 0.2, 0.8), true);
			PromptText = Target->ItemType == EDawnItem::Stone ? TEXT("Moving to stone") : TEXT("Moving to stick");
			return true;
		}
		PickupApproachController->SetIgnoreMoveInput(false);
		PickupApproachController.Reset();
		PickupStartYaw = Character.GetActorRotation().Yaw;
		PickupFacing = (PickupGrip.GetLocation() - Character.GetActorLocation()).Rotation().Yaw - (PickupSide == 0 ? 19.f : -19.f);
		const FVector Facing = FRotator(0.f, PickupFacing, 0.f).Vector();
		FVector Axis = Facing;
		if (Target->ItemType == EDawnItem::Stick)
		{
			Axis = PickupGrip.GetRotation().GetUpVector();
			if (FVector::DotProduct(Axis, Facing) < 0.) { Axis = -Axis; }
		}
		PickupGrip.SetRotation(FRotationMatrix::MakeFromZX(Axis, -FVector::UpVector).ToQuat());
		BeginSpearHandling(PC, Character);
	}
	if (ADawnStick* Item = PickupItem.Get())
	{
		if (bThrowingMaterial)
		{
			const bool Stone = Item->ItemType == EDawnItem::Stone;
			const float T = TransferTime;
			const FVector Forward = Character.GetActorForwardVector();
			const FVector Right = Character.GetActorRightVector();
			const FVector Back = PickupGrip.GetLocation() - Forward * 14. + FVector::UpVector * 4.;
			const FVector Follow = Character.GetActorLocation() + Forward * 47. +
				Right * (PickupSide == 0 ? 18. : -18.) + FVector::UpVector * 12.;
			FDawnSpearTransferPose Pose;
			Pose.Side = PickupSide;
			Pose.bMaterial = true;
			Pose.bStick = !Stone;
			Pose.Grip = PickupGrip;
			Pose.Grip.SetLocation(FMath::Lerp(FMath::Lerp(PickupGrip.GetLocation(), Back, FMath::SmoothStep(0.f, 0.28f, T)),
				Follow, FMath::SmoothStep(0.28f, 0.62f, T)));
			Pose.Reach = FMath::SmoothStep(0.f, 0.16f, T) * (1.f - FMath::SmoothStep(0.65f, 1.f, T));
			Pose.Fingers = 1.f - FMath::SmoothStep(0.48f, 0.58f, T);
			Anim->SetSpearTransfer(Pose);
			if (!bPickupContact && T - LastTransferStep >= 0.51f)
			{
				Item->Toss(Forward * 470. + FVector::UpVector * 235., Right * (Stone ? 5. : 3.));
				HeldMaterials.RemoveAll([Item](const FHeldMaterial& Held) { return Held.Item.Get() == Item; });
				if (Stone) { Gather.SpendStones(1); } else { Gather.SpendSticks(1); }
				bPickupContact = true;
			}
			PromptText = Stone ? TEXT("Throwing stone") : TEXT("Throwing stick");
			LastTransferStep = FMath::Min(DeltaSeconds, 1.f / 30.f);
			TransferTime += LastTransferStep;
			if (T >= 1.f) { ClearMaterialAction(); }
			return true;
		}
		if (bPlacingMaterial)
		{
			const bool Stone = RingSlot != INDEX_NONE;
			UpdateGrip();
			const float T = TransferTime;
			const float Lower = FMath::SmoothStep(0.f, 1.12f, T);
			const float Rise = FMath::SmoothStep(1.47f, 2.45f, T);
			FDawnSpearTransferPose Pose;
			Pose.bMaterial = true;
			Pose.bStick = !Stone;
			Pose.bFirewood = !Stone && PlacementFire.IsValid();
			Pose.Side = PickupSide;
			Pose.bBraceFreeHand = PlacementFire.IsValid() && HandCount[1 - PickupSide] == 0 && !Gather.HasSpear();
			Pose.GroundOffset = Character.GetActorTransform().InverseTransformPositionNoScale(PlacementGrip.GetLocation());
			Pose.Bend = Lower * (1.f - Rise);
			Pose.Reach = FMath::SmoothStep(0.f, 0.2f, T) * (1.f - Rise);
			const bool StillHolding = HandCount[PickupSide] > (bPickupContact ? 0 : 1);
			Pose.Fingers = StillHolding ? 1.f : 1.f - FMath::SmoothStep(1.15f, 1.4f, T);
			// Let the palm travel back with the rising body after the fingers open.
			Pose.Grip.Blend(PlacementStart, PlacementGrip, Pose.bFirewood ? Pose.Bend : Lower);
			if (Pose.bFirewood)
			{
				Pose.Reach = FMath::SmoothStep(0.f, .2f, T) * (1.f - FMath::SmoothStep(1.88f, 2.45f, T));
			}
			Anim->SetSpearTransfer(Pose);
			if (!bPickupContact && T >= 1.15f)
			{
				const FTransform& ActiveHand = Stone ? Hands[PickupSide] : StickHands[PickupSide];
				UE_LOG(LogTemp, Display, TEXT("Placement gap %.2f, goal %s, actual %s, axis %s"),
					FVector::Dist(ActiveHand.GetLocation(), PlacementGrip.GetLocation()), *PlacementGrip.GetLocation().ToString(),
					*ActiveHand.GetLocation().ToString(), *PlacementGrip.GetRotation().GetForwardVector().ToString());
				if (FVector::Dist(ActiveHand.GetLocation(), PlacementGrip.GetLocation()) > 5.)
				{
					Gather.AddNote(TEXT("Find a clear place within reach"), FLinearColor::White);
					ClearMaterialAction();
					return true;
				}
				if (Stone)
				{
					if (!PlacementFire.IsValid() || !PlacementFire->PlaceStone(RingSlot, *Item))
					{
						Gather.AddNote(TEXT("Could not seat the stone. Try again"), FLinearColor::White);
						ClearMaterialAction();
						return true;
					}
					Gather.SpendStones(1);
					if (!PlacementFire->CanAddStone())
					{
						Gather.AddNote(TEXT("Stone ring complete"), FLinearColor(1.f, 0.8f, 0.45f));
					}
				}
				else if (PlacementFire.IsValid())
				{
					if (!PlacementFire->PlaceStick(*Item, WoodOutward))
					{
						Gather.AddNote(TEXT("The fire pit is full"), FLinearColor::White);
						ClearMaterialAction();
						return true;
					}
				}
				else
				{
					Item->GetItemMesh()->SetWorldTransform(PlacementRelative * PlacementGrip);
					Item->PlaceOnGround();
				}
				if (!Stone) { Gather.SpendSticks(1); }
				HeldMaterials.RemoveAll([Item](const FHeldMaterial& Held) { return Held.Item.Get() == Item; });
				bPickupContact = true;
			}
			PromptText = Stone ? TEXT("Placing a stone in the ring") :
				(PlacementFire.IsValid() ? TEXT("Placing sticks in fire pit") : TEXT("Setting down stick"));
			TransferTime += FMath::Min(DeltaSeconds, 1.f / 30.f);
			if (T >= 2.48f)
			{
				ADawnFirePit* Pit = PlacementFire.Get();
				const FHeldMaterial* Next = nullptr;
				if (!Stone && Pit && Pit->CanPlaceStick())
				{
					Next = HeldMaterials.FindByPredicate([](const FHeldMaterial& Entry)
					{
						return Entry.Item.IsValid() && Entry.Item->ItemType == EDawnItem::Stick;
					});
				}
				if (Next)
				{
					// Reframe after stepping around the teepee for the next branch.
					EndFieldView();
					bFramingFirePit = false;
					FinishSpearTransfer();
					PickupItem.Reset();
					bPlacingMaterial = false;
					PlacementFire.Reset();
					ApproachingFire = Pit;
					FireBranch.Reset();
					FireRest.Reset();
					FireApproachTime = 0.f;
				}
				else { ClearMaterialAction(); }
			}
			return true;
		}
		const float T = TransferTime;
		const float Rise = FMath::SmoothStep(1.37f, 2.42f, T);
		const float Turn = FMath::SmoothStep(0.f, 0.4f, T);
		Character.SetActorRotation(FRotator(0., PickupStartYaw + FMath::FindDeltaAngleDegrees(PickupStartYaw, PickupFacing) * Turn, 0.));
		FDawnSpearTransferPose Pose;
		Pose.bMaterial = true;
		Pose.bStick = Item->ItemType == EDawnItem::Stick;
		Pose.Side = PickupSide;
		Pose.GroundOffset = Character.GetActorTransform().InverseTransformPositionNoScale(PickupGrip.GetLocation());
		Pose.Bend = FMath::SmoothStep(0.16f, 1.06f, T) * (1.f - Rise);
		Pose.Reach = FMath::SmoothStep(0.20f, 1.03f, T) * (1.f - FMath::SmoothStep(1.88f, 2.42f, T));
		Pose.Fingers = FMath::SmoothStep(1.03f, 1.30f, T);
		Pose.Grip.Blend(PickupGrip, DawnCarryGrip::AtHand(RestingCarryTarget(Character, PickupSide), PickupSide), Rise);
		Anim->SetSpearTransfer(Pose);
		if (!bPickupContact && T >= 1.32f)
		{
			const FTransform& PickupHand = Pose.bStick ? StickHands[PickupSide] : Hands[PickupSide];
			if (FVector::Dist(PickupHand.GetLocation(), PickupGrip.GetLocation()) > 5.)
			{
				UE_LOG(LogTemp, Verbose, TEXT("Pickup reach missed. Hand %s, grip %s, axis %s"), *PickupHand.GetLocation().ToString(), *PickupGrip.GetLocation().ToString(), *PickupGrip.GetRotation().GetUpVector().ToString());
				Gather.AddNote(TEXT("Move a little closer to reach it"), FLinearColor::White);
				ClearMaterialAction();
				return true;
			}
			PickupRelative = Item->GetItemMesh()->GetComponentTransform().GetRelativeTransform(PickupHand);
			Item->TakeIntoHand(Body, PickupSide == 0 ? RightHand : LeftHand);
			HeldMaterials.Add({Item, PickupSide, Item->GetItemMesh()->GetComponentTransform().InverseTransformPosition(PickupGrip.GetLocation()), PickupOtherGrip, {}});
			if (Pose.bStick)
			{
				FHeldMaterial& Held = HeldMaterials.Last();
				const FVector AlongBranch = Item->GetItemMesh()->GetComponentTransform().TransformVector(Held.OtherGrip - Held.LocalGrip);
				// Keep the grasp made from this side rather than turning the branch end-for-end as he rises.
				if (FVector::DotProduct(AlongBranch, PickupGrip.GetRotation().GetUpVector()) < 0.)
				{
					Held.ReceivedHold = PickupRelative;
				}
			}
			if (Item->ItemType == EDawnItem::Stone) { Gather.AddStones(1); } else { Gather.AddSticks(1); }
			if (!Gather.HasSpear() && !bSpearOnGround && (Gather.GetSticks() < SpearSticks || Gather.GetStones() < SpearStones))
			{
				Gather.AddNote(FString::Printf(TEXT("Stone spear needs %d sticks and %d stone"), SpearSticks, SpearStones), FLinearColor::White);
			}
			bPickupContact = true;
		}
		PromptText = Item->ItemType == EDawnItem::Stone ? TEXT("Picking up stone") : TEXT("Picking up stick");
		TransferTime += FMath::Min(DeltaSeconds, 1.f / 30.f);
		if (T >= 2.45f) { ClearMaterialAction(); }
		return true;
	}

	if (!StrikingFire.IsValid() && !ApproachingFire.IsValid() && UpdatePack(PC, Character, Gather, DeltaSeconds)) { return true; }
	if (!StrikingFire.IsValid() && !Character.GetCharacterMovement()->IsMovingOnGround()) { return false; }
	const bool bStill = Character.GetVelocity().Size2D() < 22.;
	if (!Gather.HasKnife() && !Gather.HasSpear() && Counts[1] == 2 && HeldMaterials.Num() == 2 && CanStartFieldWork())
	{
		PromptText += FString::Printf(TEXT("[%s]  Craft flake knife     "), *KnifeKey.GetDisplayName().ToString());
		if (PC.WasInputKeyJustPressed(KnifeKey))
		{
			const int32 Blank = HeldMaterials[0].Side == 0 ? 0 : 1;
			KnifeStone = HeldMaterials[Blank].Item;
			bSeparateStones = HeldMaterials[0].Side == HeldMaterials[1].Side;
			for (int32 Index = 0; Index < 2; ++Index)
			{
				const int32 Side = Index == Blank ? 0 : 1;
				StoneStart[Side] = HeldMaterials[Index].Item->GetItemMesh()->GetComponentTransform()
					.GetRelativeTransform(Hands[HeldMaterials[Index].Side]);
			}
			FieldScene = EFieldScene::MakeKnife;
			SceneTime = 0.f;
			BeginSpearHandling(PC, Character);
			BeginFieldView(PC, Character);
			return true;
		}
	}
	const FHeldMaterial* Stick = HeldMaterials.FindByPredicate([](const FHeldMaterial& Entry)
	{
		return Entry.Item.IsValid() && Entry.Item->ItemType == EDawnItem::Stick;
	});
	if (FireBranch.IsValid())
	{
		Stick = HeldMaterials.FindByPredicate([this](const FHeldMaterial& Entry) { return Entry.Item == FireBranch; });
	}
	if (StrikingFire.IsValid())
	{
		ADawnFirePit* Fire = StrikingFire.Get();
		if (!TransferController.IsValid())
		{
			// Close the distance before striking so the stroke ends at the grass,
			// even when the action was started from the far edge of interaction range.
			const FRotator Facing(0., PickupFacing, 0.);
			const FVector Step = Fire->GetActorLocation() - Facing.Vector() * 72. - Character.GetActorLocation();
			FireApproachTime += DeltaSeconds;
			if (!Fire->ReadyForSpark() || FireApproachTime > 6.f)
			{
				ClearMaterialAction();
				Gather.AddNote(TEXT("Try a clearer side of the fire"), FLinearColor::White);
				return true;
			}
			PromptText = TEXT("Approaching the tinder");
			if (Step.Size2D() > 3.)
			{
				Character.AddMovementInput(Step.GetSafeNormal2D(), FMath::Clamp(Step.Size2D()/80., .15, .6), true);
				return true;
			}
			Character.GetCharacterMovement()->StopMovementImmediately();
			if (!Character.GetActorRotation().Equals(Facing, .5f))
			{
				Character.SetActorRotation(FMath::RInterpConstantTo(Character.GetActorRotation(), Facing, DeltaSeconds, 240.f));
				return true;
			}
			PlacementFire = Fire;
			PickupSide = HasStick[0] ? 1 : 0;
			bFramingFirePit = true;
			TinderPoint = Fire->GetActorLocation() - Facing.Vector() * 29. + FVector::UpVector * 7.;
			BeginSpearHandling(PC, Character);
			BeginFieldView(PC, Character);
		}
		const float T = TransferTime;
		const float Reach = FMath::SmoothStep(0.f, 0.8f, T) * (1.f - FMath::SmoothStep(4.1f, 5.f, T));
		constexpr float StrokePeriod = .65f;
		constexpr float StrokeStart = .8f;
		const float Stroke = FMath::Frac(FMath::Max(0.f, T - StrokeStart) / StrokePeriod);
		const float Lift = 1.f - FMath::SmoothStep(0.15f, 0.65f, Stroke) + FMath::SmoothStep(0.72f, 1.f, Stroke);
		const bool Scraping = T < 2.75f;
		FDawnSpearHandoffPose Pose;
		for (int32 Side = 0; Side < 2; ++Side)
		{
			auto& Hand = Pose.Hands[Side];
			Hand.Side = Side;
			Hand.bMaterial = true;
			Hand.bStick = HasStick[Side];
			Hand.Fingers = 1.f;
			Hand.Reach = Reach;
			Hand.Bend = Reach;
			Hand.GroundOffset = Character.GetActorTransform().InverseTransformPositionNoScale(TinderPoint);
			const FVector Lateral = Character.GetActorRightVector() * (Side == 0 ? 1. : -1.);
			// The stick lies across the body, so the stone strokes back and forth along its length
			// (sideways) instead of chopping down onto it.
			const double Slide = Hand.bStick ? 0. : (Lift - 0.5) * 26.;
			const double Height = Hand.bStick ? 9. : (Scraping ? 11. : 8.) + 2.5 * Lift;
			const FVector Point = TinderPoint + Lateral * ((Hand.bStick ? 12. : 3.) + Slide) + FVector::UpVector * Height;
			Hand.Grip = FTransform(FRotationMatrix::MakeFromZX(Character.GetActorRightVector(), -FVector::UpVector).ToQuat(), Point);
		}
		Anim->SetSpearTransfer(Pose.Hands[HasStick[0] ? 1 : 0]);
		Anim->SetSpearHandoff(Pose);
		const FVector NestEdge = Fire->GetActorLocation() - Character.GetActorForwardVector() * 15. + FVector::UpVector * 4.;
		const FVector Contact = TinderPoint + FVector::UpVector * 8.;
		auto PlayStroke = [&](int32 Index)
		{
			if (USoundWave* Sound = FireStrokeSounds[Index])
			{
				constexpr float Gains[] = {.76f, .49f, .63f, .86f, .92f};
				UGameplayStatics::PlaySoundAtLocation(this, Sound, Contact, Gains[Index]);
			}
		};
		// The rasp runs along the cutting stroke and finishes as the shaving falls.
		if (NextScrapeSound < 3 && T >= StrokeStart + (NextScrapeSound + .15f) * StrokePeriod)
		{
			PlayStroke(NextScrapeSound++);
		}
		const int32 StrokeCount = FMath::Clamp(FMath::FloorToInt((T - 1.2f) / StrokePeriod) + 1, 0, 3);
		while (Scrapes < StrokeCount)
		{
			Fire->AddTinderShaving(NestEdge);
			++Scrapes;
		}
		if (Scrapes >= 3 && Scrapes < 5 && T >= 3.2f + (Scrapes - 3) * StrokePeriod)
		{
			Fire->StrikeSpark(Contact);
			PlayStroke(Scrapes++);
		}
		if (T >= 4.f && Fire->ReadyForSpark()) { Fire->LightFire(); }
		PromptText = Scraping ? TEXT("Scraping dry bark into tinder") : TEXT("Striking sparks over the tinder");
		TransferTime += FMath::Min(DeltaSeconds, 1.f/30.f);
		if (T >= 5.f) { ClearMaterialAction(); }
		return true;
	}
	if (Stick && HandCount[0] == 1 && HandCount[1] == 1 && Counts[1] == 1 && !Gather.HasSpear())
	{
		for (TActorIterator<ADawnFirePit> It(GetWorld()); It; ++It)
		{
			const FVector Toward = It->GetActorLocation() - Character.GetActorLocation();
			if (!It->ReadyForSpark() || Toward.Size2D() > It->InteractRadius) { continue; }
			PromptText = FString::Printf(TEXT("[%s]  Scrape tinder and strike stone"), *It->LightKey.GetDisplayName().ToString());
			if (PC.WasInputKeyJustPressed(It->LightKey))
			{
				StrikingFire = *It;
				Scrapes = 0;
				NextScrapeSound = 0;
				PickupFacing = Toward.Size2D() > 1. ? Toward.Rotation().Yaw : Character.GetActorRotation().Yaw;
				FireApproachTime = 0.f;
				return true;
			}
			break;
		}
	}
	if (Counts[1] > 0 && !ApproachingFire.IsValid())
	{
		ADawnFirePit* Ring = nullptr;
		bool bAtPit = false;
		for (TActorIterator<ADawnFirePit> It(GetWorld()); It; ++It)
		{
			if (FVector::Dist2D(It->GetActorLocation(), Character.GetActorLocation()) > It->InteractRadius) { continue; }
			bAtPit = true;
			if (It->CanAddStone()) { Ring = *It; break; }
		}
		if (Ring || !bAtPit)
		{
			RingPrompt = FString::Printf(TEXT("[%s]  %s"), *RingStoneKey.GetDisplayName().ToString(),
				Ring ? TEXT("Add stone to ring") : TEXT("Start optional stone ring"));
		}
		if ((Ring || !bAtPit) && PC.WasInputKeyJustPressed(RingStoneKey))
		{
			FString Reason;
			if (!Ring) { Ring = ADawnFirePit::StartSite(Character, Reason); }
			if (!Ring)
			{
				Gather.AddNote(Reason, FLinearColor::White);
				return true;
			}
			const int32 Index = HeldMaterials.FindLastByPredicate([](const FHeldMaterial& Held)
			{
				return Held.Item.IsValid() && Held.Item->ItemType == EDawnItem::Stone;
			});
			check(Index != INDEX_NONE);
			PickupItem = HeldMaterials[Index].Item;
			PickupSide = HeldMaterials[Index].Side;
			PlacementFire = Ring;
			RingSlot = Ring->ChooseStoneSlot(Character.GetActorLocation());
			FireApproachTime = 0.f;
			bPickupContact = false;
			return true;
		}
	}
	if (Stick)
	{
		ADawnFirePit* NearbyPit = nullptr;
		for (TActorIterator<ADawnFirePit> It(GetWorld()); It; ++It)
		{
			const float Distance = FVector::Dist2D(It->GetActorLocation(), Character.GetActorLocation());
			if (It->CanPlaceStick() && Distance <= It->InteractRadius &&
				(!NearbyPit || Distance < FVector::Dist2D(NearbyPit->GetActorLocation(), Character.GetActorLocation())))
			{
				NearbyPit = *It;
			}
		}
		if (!PromptText.IsEmpty()) { PromptText += TEXT("     "); }
		PromptText += FString::Printf(TEXT("[%s]  %s"), *SetStickDownKey.GetDisplayName().ToString(),
			NearbyPit ? TEXT("Place sticks in fire pit") : TEXT("Set down stick"));
		if (ApproachingFire.IsValid() && ApproachingFire.Get() != NearbyPit)
		{
			ClearMaterialAction();
			return true;
		}
		if (NearbyPit && !FireBranch.IsValid())
		{
			// Use the outside branch first so the remaining branches keep their grip slots.
			for (const FHeldMaterial& Entry : HeldMaterials)
			{
				if (Entry.Side == Stick->Side && Entry.Item.IsValid() && Entry.Item->ItemType == EDawnItem::Stick) { Stick = &Entry; }
			}
		}
		const bool FreeHand = !Gather.HasSpear() && HandCount[1 - Stick->Side] == 0;
		const bool SeparateBranch = NearbyPit && FreeHand && HandCount[Stick->Side] > 1 &&
			(ApproachingFire.IsValid() || PC.WasInputKeyJustPressed(SetStickDownKey));
		if (FreeHand && (HandCount[Stick->Side] == 1 || SeparateBranch))
		{
			if (!SeparateBranch) { PromptText += FString::Printf(TEXT("     [%s]  Switch stick hand"), *SwitchStickKey.GetDisplayName().ToString()); }
			if (SeparateBranch || (bStill && PC.WasInputKeyJustPressed(SwitchStickKey)))
			{
				if (SeparateBranch)
				{
					FireBranch = Stick->Item;
					ApproachingFire = NearbyPit;
					if (!bFramingFirePit)
					{
						PickupFacing = (NearbyPit->GetActorLocation() - Character.GetActorLocation()).Rotation().Yaw;
					}
					FireApproachTime = 0.f;
				}
				StickFrom = Stick->Side;
				SwitchingStick = Stick->Item;
				StickHandRelative = Stick->Item->GetItemMesh()->GetComponentTransform().GetRelativeTransform(StickHands[StickFrom]);
				StickHandoffStart = StickHands[StickFrom];
				const double Sign = StickFrom == 0 ? 1. : -1.;
				// Offer the branch upright so both thumbs can point along it and the palms face inward.
				const FVector Axis = (FVector::UpVector + Character.GetActorRightVector() * (0.12 * Sign)).GetSafeNormal();
				const FVector Other = StickHandRelative.TransformPosition(Stick->OtherGrip);
				const FVector Center = Character.GetActorLocation() + Character.GetActorForwardVector() * 37. +
					Character.GetActorRightVector() * (3. * Sign) + FVector::UpVector * 28. - Axis * (0.5 * Other.Z);
				StickHandoffCenter = FTransform(FRotationMatrix::MakeFromZX(Axis, Character.GetActorForwardVector()).ToQuat(), Center);
				bStickTransferred = false;
				BeginSpearHandling(PC, Character);
				return true;
			}
		}
		if ((NearbyPit && ApproachingFire.IsValid()) || ((NearbyPit || bStill) && PC.WasInputKeyJustPressed(SetStickDownKey)))
		{
			if (NearbyPit)
			{
				if (!ApproachingFire.IsValid())
				{
					ApproachingFire = NearbyPit;
					FireApproachTime = 0.f;
					const FVector Direction = (NearbyPit->GetActorLocation() - Character.GetActorLocation()).GetSafeNormal2D();
					PickupFacing = Direction.IsNearlyZero() ? Character.GetActorRotation().Yaw : Direction.Rotation().Yaw;
				}
				auto& Branch = *Stick->Item->GetItemMesh();
				const FTransform InHand = Branch.GetComponentTransform().GetRelativeTransform(StickHands[Stick->Side]);
				if (!FireRest.IsSet())
				{
					FireRest = NearbyPit->GetBranchRest(Branch, InHand.GetRotation(), FRotator(0., PickupFacing, 0.).Vector(), WoodOutward);
				}
				const FRotator Facing = (-WoodOutward).Rotation();
				const FTransform& Rest = FireRest.GetValue();
				const FQuat Rotation = Rest.GetRotation() * InHand.GetRotation().Inverse();
				const FTransform Grip(Rotation, Rest.GetLocation() - Rotation.RotateVector(InHand.GetLocation()));
				// Work beside the planted knee and leave space for the tips above the stack.
				const FVector Stance = Grip.GetLocation() - Facing.RotateVector(FVector(56., Stick->Side == 0 ? 31. : -31., 0.));
				const FVector Player = Character.GetActorLocation();
				const FVector PitCenter = NearbyPit->GetActorLocation();
				const FVector Radial = Player - PitCenter;
				const double Turn = FMath::FindDeltaAngleDegrees(Radial.Rotation().Yaw, (Stance - PitCenter).Rotation().Yaw);
				FVector Step = Stance - Player;
				if (Radial.Size2D() > 15. && FMath::Abs(Turn) > 36.)
				{
					Step = PitCenter + Radial.GetSafeNormal2D().RotateAngleAxis(FMath::Clamp(Turn, -35., 35.), FVector::UpVector) * 94. - Player;
				}
				if (Step.Size2D() > 5.f)
				{
					FireApproachTime += DeltaSeconds;
					if (FireApproachTime > 8.f)
					{
						ClearMaterialAction();
						Gather.AddNote(TEXT("Approach the fire pit from a clear side"), FLinearColor::White);
						return true;
					}
					Character.AddMovementInput(Step.GetSafeNormal2D(), FMath::Clamp(Step.Size2D() / 75., 0.18, 0.65), true);
					PromptText = TEXT("Stepping up to the fire pit");
					return true;
				}
				if (!Character.GetActorRotation().Equals(Facing, 0.5f))
				{
					Character.GetCharacterMovement()->StopMovementImmediately();
					Character.SetActorRotation(FMath::RInterpConstantTo(Character.GetActorRotation(), Facing, DeltaSeconds, 240.f));
					PromptText = TEXT("Turning toward the fire pit");
					return true;
				}
				ApproachingFire.Reset();
				PickupSide = Stick->Side;
				PickupItem = Stick->Item;
				PlacementRelative = InHand;
				PlacementStart = StickHands[PickupSide];
				PlacementGrip = Grip;
				PlacementFire = NearbyPit;
				bPickupContact = false;
				bPlacingMaterial = true;
				BeginSpearHandling(PC, Character);
				// Frame the working hand from this side of the fire.
				if (!bFramingFirePit)
				{
					bFramingFirePit = true;
					BeginFieldView(PC, Character);
				}
				return true;
			}
			const double Sign = Stick->Side == 0 ? 1. : -1.;
			const FVector Point = Character.GetActorLocation() + Character.GetActorForwardVector() * 42. + Character.GetActorRightVector() * (Sign * 32.);
			FHitResult Floor;
			const FCollisionQueryParams Params(SCENE_QUERY_STAT(DawnStickPlacement), false, &Character);
			if (!GetWorld()->LineTraceSingleByChannel(Floor, Point + FVector::UpVector * 15., Point - FVector::UpVector * 140., ECC_WorldStatic, Params) ||
				Floor.ImpactNormal.Z < 0.75)
			{
				Gather.AddNote(TEXT("Find clear level ground for the stick"), FLinearColor::White);
				return true;
			}
			PickupSide = Stick->Side;
			PickupItem = Stick->Item;
			PlacementRelative = Stick->Item->GetItemMesh()->GetComponentTransform().GetRelativeTransform(StickHands[PickupSide]);
			PlacementStart = StickHands[PickupSide];
			const FVector Axis = FVector::VectorPlaneProject(Character.GetActorForwardVector(), Floor.ImpactNormal).GetSafeNormal();
			PlacementGrip = FTransform(FRotationMatrix::MakeFromZX(Axis, -FVector::UpVector).ToQuat(), Floor.ImpactPoint + Floor.ImpactNormal * 4.);
			bPickupContact = false;
			bPlacingMaterial = true;
			BeginSpearHandling(PC, Character);
			return true;
		}
	}
	ADawnStick* Dropping = nullptr;
	for (int32 I = HeldMaterials.Num() - 1; I >= 0 && !Dropping; --I)
	{
		Dropping = HeldMaterials[I].Item.Get();
	}
	if (Dropping)
	{
		if (!PromptText.IsEmpty()) { PromptText += TEXT("     "); }
		PromptText += FString::Printf(TEXT("[%s]  Drop %s"), *DropKey().GetDisplayName().ToString(),
			Dropping->ItemType == EDawnItem::Stone ? TEXT("stone") : TEXT("stick"));
		if (bStill)
		{
			PromptText += FString::Printf(TEXT("     [%s]  Throw %s"), *ThrowKey.GetDisplayName().ToString(),
				Dropping->ItemType == EDawnItem::Stone ? TEXT("stone") : TEXT("stick"));
			if (PC.WasInputKeyJustPressed(ThrowKey))
			{
				PickupItem = Dropping;
				PickupSide = HeldMaterials.Last().Side;
				PickupGrip = Dropping->ItemType == EDawnItem::Stone ? Hands[PickupSide] : StickHands[PickupSide];
				bThrowingMaterial = true;
				bPickupContact = false;
				BeginSpearHandling(PC, Character);
				return true;
			}
		}
		if (PC.WasInputKeyJustPressed(DropKey()))
		{
			const bool bStone = Dropping->ItemType == EDawnItem::Stone;
			FDroppedMaterial Drop;
			Drop.Item = Dropping;
			Drop.Start = Dropping->GetItemMesh()->GetComponentTransform();
			if (MakeDropEnd(*GetWorld(), Character, *Dropping->GetItemMesh(), bStone, Drop.End))
			{
				Dropping->GetItemMesh()->DetachFromComponent(FDetachmentTransformRules::KeepWorldTransform);
				HeldMaterials.RemoveAll([Dropping](const FHeldMaterial& Held) { return Held.Item.Get() == Dropping; });
				if (bStone) { Gather.SpendStones(1); } else { Gather.SpendSticks(1); }
				DroppedMaterials.Add(Drop);
			}
			else
			{
				Gather.AddNote(TEXT("No clear ground to drop it on"), FLinearColor::White);
			}
		}
	}
	ADawnStick* Nearest = nullptr;
	FVector BestPoint = FVector::ZeroVector;
	double BestDistance = PickupRadius;
	for (TActorIterator<ADawnStick> It(GetWorld()); It; ++It)
	{
		if (!It->IsAvailable()) { continue; }
		UStaticMeshComponent* Mesh = It->GetItemMesh();
		if (!Mesh || !Mesh->GetStaticMesh()) { continue; }
		const FVector Center = Mesh->Bounds.Origin;
		FVector Point = Center;
		if (It->ItemType == EDawnItem::Stick)
		{
			const FVector Aim = Character.GetActorLocation();
			const int32 Long = MaterialLongAxis(*Mesh);
			const FVector Axis = Mesh->GetComponentQuat().RotateVector(LocalAxis(Long));
			const double Half = Mesh->GetStaticMesh()->GetBoundingBox().GetExtent()[Long] * Mesh->GetComponentScale()[Long] * 0.78;
			Point += Axis * FMath::Clamp(FVector::DotProduct(Aim - Center, Axis), -Half, Half);
		}
		// Two cross-section centers on the uninterrupted trunk of the oak mesh (local cm).
		if (It->HasOakHandholds()) { Point = Mesh->GetComponentTransform().TransformPosition(FVector(12., -6.95, 7.35)); }
		const double Dist = FVector::Dist2D(Point, Character.GetActorLocation());
		const double Height = Point.Z - Character.GetActorLocation().Z;
		if (Dist <= BestDistance && Height >= -155. && Height < -24.)
		{
			Nearest = *It;
			BestPoint = Point;
			BestDistance = Dist;
		}
	}
	if (Nearest)
	{
		const bool Stone = Nearest->ItemType == EDawnItem::Stone;
		if (!PromptText.IsEmpty()) { PromptText += TEXT("     "); }
		PromptText += FString::Printf(TEXT("[%s]  Pick up %s"), *GatherKey.GetDisplayName().ToString(), Stone ? TEXT("stone") : TEXT("stick"));
		if (PC.WasInputKeyJustPressed(GatherKey))
		{
			PickupSide = Gather.HasSpear() ? 1 - CarrySide : (Stone ? 1 : 0);
			if (Stone && !Gather.HasSpear() && HandCount[PickupSide] > 0 && HandCount[1 - PickupSide] == 0)
			{
				PickupSide = 1 - PickupSide;
			}
			FVector Axis = Stone ? Character.GetActorForwardVector() : Nearest->GetItemMesh()->GetComponentQuat().RotateVector(LocalAxis(MaterialLongAxis(*Nearest->GetItemMesh())));
			const FTransform MeshWorld = Nearest->GetItemMesh()->GetComponentTransform();
			if (Nearest->HasOakHandholds())
			{
				PickupOtherGrip = FVector(38., -6.65, 10.);
				Axis = (MeshWorld.TransformPosition(PickupOtherGrip) - BestPoint).GetSafeNormal();
			}
			else if (!Stone)
			{
				// A forked branch can have empty space at the centre of its bounding box.
				const FVector Across = FVector::CrossProduct(FVector::UpVector, Axis).GetSafeNormal();
				const FVector Vertical = FVector::UpVector * 34.;
				const FCollisionQueryParams Trace(SCENE_QUERY_STAT(DawnMaterialGrip), true);
				for (double Offset : {0., 3., -3., 6., -6., 10., -10., 15., -15.})
				{
					const FVector Sample = BestPoint + Across * Offset;
					FHitResult Top, Bottom;
					if (Nearest->GetItemMesh()->LineTraceComponent(Top, Sample + Vertical, Sample - Vertical, Trace))
					{
						BestPoint = Nearest->GetItemMesh()->LineTraceComponent(Bottom, Sample - Vertical, Sample + Vertical, Trace)
							? (Top.ImpactPoint + Bottom.ImpactPoint) * 0.5 : Top.ImpactPoint - FVector::UpVector;
						break;
					}
				}
				const FVector Center = Nearest->GetItemMesh()->Bounds.Origin;
				if (FVector::DotProduct(Center - BestPoint, Axis) < 0.) { Axis *= -1.; }
				PickupOtherGrip = MeshWorld.InverseTransformPosition(BestPoint + Axis * 14.);
			}
			else { PickupOtherGrip = FVector::ZeroVector; }
			PickupGrip = FTransform(FRotationMatrix::MakeFromZX(Axis, -FVector::UpVector).ToQuat(), BestPoint);
			PickupItem = Nearest;
			bPickupContact = false;
			FVector Toward = (BestPoint - Character.GetActorLocation()).GetSafeNormal2D();
			if (Toward.IsNearlyZero()) { Toward = Character.GetActorForwardVector().GetSafeNormal2D(); }
			PickupStance = BestPoint - Toward * 41.;
			PickupApproachSeconds = 0.f;
			PickupApproachController = &PC;
			PC.SetIgnoreMoveInput(true);
			return true;
		}
	}

	if (!Gather.HasSpear() && !bSpearOnGround && SpearSticks > 0 && SpearStones > 0 &&
		Counts[0] >= SpearSticks && Counts[1] >= SpearStones)
	{
		if (!PromptText.IsEmpty()) { PromptText += TEXT("     "); }
		PromptText += FString::Printf(TEXT("[%s]  Craft stone spear  (%d sticks, %d stone)"), *CraftKey.GetDisplayName().ToString(), SpearSticks, SpearStones);
		if (bStill && PC.WasInputKeyJustPressed(CraftKey))
		{
			int32 Used[2] = {};
			for (const FHeldMaterial& Entry : HeldMaterials)
			{
				ADawnStick* Item = Entry.Item.Get();
				const bool Stone = Item->ItemType == EDawnItem::Stone;
				const int32 Count = Stone ? SpearStones : SpearSticks;
				if (Used[Stone] >= Count) { continue; }
				UStaticMeshComponent* Mesh = Item->GetItemMesh();
				const int32 Part = Used[Stone]++;
				Ingredients.Add(Item);
				AssemblyStart.Add(Mesh->GetComponentTransform().GetRelativeTransform(Hands[Entry.Side]));
				const double Length = Stone ? 100. * TipScale.Z : SpearLength / Count;
				const double Z = Stone ? SpearLength * 0.65 + Length * 0.4 : SpearLength * 0.65 - Length * (Part + 0.5);
				const FVector Size = Mesh->GetStaticMesh()->GetBoundingBox().GetSize().ComponentMax(FVector(0.01));
				const int32 Long = MaterialLongAxis(*Mesh);
				FVector Scale = FVector(Stone ? 3. : 2.5) / Size;
				Scale[Long] = Length / Size[Long];
				AssemblyFinish.Add(CenteredMaterial(*Mesh, FTransform::Identity, FVector(Stone ? Part * 1.5 : 0., 0., Z), Scale));
			}
			CarrySide = 0;
			AttachSpear(&Character);
			if (!Shaft || !Tip) { Ingredients.Reset(); AssemblyStart.Reset(); AssemblyFinish.Reset(); return false; }
			Shaft->SetVisibility(false);
			Tip->SetVisibility(false);
			Gather.SpendSticks(SpearSticks);
			Gather.SpendStones(SpearStones);
			bAssembling = true;
			BeginSpearHandling(PC, Character);
			return true;
		}
	}
	return false;
}

void ADawnCrafting::UpdateAssembly(ACharacter& Character, UDawnGatherSubsystem& Gather, float DeltaSeconds)
{
	USkeletalMeshComponent* Body = VisibleBody.Get();
	UDawnCavemanAnimInstance* Anim = Body ? Cast<UDawnCavemanAnimInstance>(Body->GetAnimInstance()) : nullptr;
	if (!Anim || Ingredients.ContainsByPredicate([](const auto& Item) { return !Item.IsValid(); }))
	{
		ClearMaterialAction();
		return;
	}

	const float T = TransferTime;
	const FVector Right = Character.GetActorRightVector();
	const FVector Forward = Character.GetActorForwardVector();
	const FVector Up = FVector::UpVector;
	const FVector Axis = (-Right + Forward * 0.08 + Up * 0.12).GetSafeNormal();
	const FTransform Bench(FRotationMatrix::MakeFromZX(Axis, Forward).ToQuat(),
		Character.GetActorLocation() + Forward * 30. + Right * 46. + Up * 7.);
	const float Raise = FMath::SmoothStep(0.f, 0.86f, T);
	const float ChangeGrip = FMath::SmoothStep(3.25f, 4.12f, T);
	const float Lower = FMath::SmoothStep(4.2f, 5.3f, T);
	const float Hold = 52.f * (1.f - ChangeGrip);
	Anim->SetCraftFocus(Raise * (1.f - Lower));
	FDawnSpearHandoffPose Pose;
	for (int32 Side = 0; Side < 2; ++Side)
	{
		FDawnSpearTransferPose& Hand = Pose.Hands[Side];
		Hand.Side = Side;
		Hand.Grip = Bench;
		const float Guide = FMath::Lerp(34.f, SpearLength * 0.65f, FMath::SmoothStep(1.85f, 2.86f, T));
		Hand.Grip.AddToTranslation(Axis * (Side == 0 ? Hold : Guide));
		if (Side == 1)
		{
			Hand.Grip.AddToTranslation(Up * (7. * (1. - FMath::SmoothStep(2.4f, 3.1f, T)) + 1.4 * FMath::Sin(T * 9.) * Raise * (1. - ChangeGrip)));
			const double Press = FMath::SmoothStep(0.85f, 1.1f, T) * (1. - FMath::SmoothStep(3.0f, 3.25f, T));
			Hand.Grip.AddToTranslation(Forward * (3.5 * FMath::Sin(T * 8.) * Press));
			Hand.Grip.ConcatenateRotation(FQuat(FVector::UpVector, 0.22 * FMath::Sin(T * 8.) * Press));
		}
		Hand.Reach = Raise * (1.f - Lower);
		Hand.Fingers = Side == 0 ? 1.f - 0.45f * FMath::Sin(UE_PI * ChangeGrip) : 1.f - Lower;
	}
	Anim->SetSpearHandoff(Pose);

	const FTransform Hands[] = {MaterialHand(*Body, 0), MaterialHand(*Body, 1)};
	FTransform Work = Bench;
	Work.SetLocation(Hands[0].GetLocation() - Axis * Hold);
	FTransform FinishedGrip;
	FinishedGrip.Blend(Work, Hands[0], Lower);
	SpearRoot->SetWorldTransform(FinishedGrip);
	const float WoodFinish = FMath::SmoothStep(2.18f, 2.76f, T);
	const float StoneFinish = FMath::SmoothStep(2.89f, 3.25f, T);
	Shaft->SetVisibility(WoodFinish > 0.f);
	Shaft->SetRelativeScale3D(FVector(0.03 * WoodFinish, 0.03 * WoodFinish, SpearLength / 100.f));
	Tip->SetVisibility(StoneFinish > 0.f);
	Tip->SetRelativeScale3D(TipScale * StoneFinish);
	for (int32 I = 0; I < Ingredients.Num(); ++I)
	{
		ADawnStick* Item = Ingredients[I].Get();
		const FHeldMaterial* Entry = HeldMaterials.FindByPredicate([Item](const auto& Held) { return Held.Item.Get() == Item; });
		if (!Entry) { ClearMaterialAction(); return; }
		FTransform Start = AssemblyStart[I] * Hands[Entry->Side];
		FTransform Target = AssemblyFinish[I] * FinishedGrip;
		const bool Stone = Item->ItemType == EDawnItem::Stone;
		const float Progress = Stone ? FMath::SmoothStep(2.48f, 3.17f, T) : FMath::SmoothStep(0.76f, 2.58f, T);
		FTransform Visible;
		Visible.Blend(Start, Target, Progress);
		const float Finish = Stone ? StoneFinish : WoodFinish;
		const FVector Center = Item->GetItemMesh()->GetStaticMesh()->GetBoundingBox().GetCenter();
		const FVector Pivot = Visible.TransformPosition(Center);
		Visible.SetScale3D(Visible.GetScale3D() * FMath::Max(0.001f, 1.f - Finish));
		Visible.AddToTranslation(Pivot - Visible.TransformPosition(Center));
		Item->GetItemMesh()->SetWorldTransform(Visible);
	}
	PromptText = T < 0.85f ? TEXT("Gathering the materials in his hands") :
		(T < 2.58f ? TEXT("Fitting the wooden pieces") : (T < 3.25f ? TEXT("Setting the stone point") : TEXT("Taking hold of the finished spear")));
	if (T < 5.35f)
	{
		TransferTime += FMath::Min(DeltaSeconds, 1.f / 30.f);
		return;
	}

	for (const auto& Ingredient : Ingredients)
	{
		ADawnStick* Item = Ingredient.Get();
		HeldMaterials.RemoveAll([Item](const auto& Held) { return Held.Item.Get() == Item; });
		Item->Consume();
	}
	Gather.SetHasSpear(true);
	Gather.AddNote(TEXT("Stone spear crafted"), FLinearColor(0.95f, 0.9f, 0.75f));
	FinishSpearTransfer();
	bAssembling = false;
	ClearMaterialAction();
}




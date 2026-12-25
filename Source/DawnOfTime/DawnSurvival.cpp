// The Dawn of Time. Copyright (c) 2026 Joseph Sack.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "DawnSurvival.h"
#include "DawnCavemanAnimInstance.h"
#include "DawnBlood.h"
#include "Curves/CurveFloat.h"
#include "GameFramework/RootMotionSource.h"
#include "DawnDayNight.h"
#include "DawnFirePit.h"
#include "DawnGatherSubsystem.h"
#include "Engine/Engine.h"
#include "EngineUtils.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/Pawn.h"
#include "Components/SkeletalMeshComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundBase.h"
#include "Sound/SoundWave.h"
#include "Components/AudioComponent.h"
#include "UObject/ConstructorHelpers.h"
#include "Misc/PackageName.h"
#include "AnimationRuntime.h"
#include "Engine/SkeletalMesh.h"
#include "Components/CapsuleComponent.h"
#include "PhysicsEngine/ConstraintInstance.h"
#include "GameFramework/PlayerController.h"
#include "Camera/PlayerCameraManager.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"

namespace
{
	// Death sequence state (there is only ever one survival actor).
	bool GDeathFire = false;
	bool GFadeStarted = false;
	float GDeathStart = 0.f;
	FTransform GBodyRelative;
	FName GBodyProfile;
	TWeakObjectPtr<USceneComponent> GBodyParent;
	ECollisionEnabled::Type GCapsuleCollision = ECollisionEnabled::QueryAndPhysics;
	constexpr float GFallSeconds = 2.6f;   // he drops and lies still before the screen fades
	constexpr float GFadeSeconds = 1.3f;
	constexpr float GDeathSeconds = 4.4f;  // total time before he wakes at the start

	/** A patch of the body that can touch a flame. Position is between bone A and (if set) bone B. */
	struct FBurnSpot
	{
		const TCHAR* A;
		const TCHAR* B;
		float Weight;   // health lost per second at BurnDamage 1
		bool bGarment;  // cloth can char and ignite here
		bool bBoot;     // boot leather can scorch here
		bool bHead;
	};

	// Left side first, then right, so index i and i + 4 / i + 1 mirror each other where it matters.
	const FBurnSpot GBurnSpots[ADawnSurvival::NumSpots] =
	{
		{TEXT("foot_l"), nullptr, 2.5f, false, true, false},        // 0 ankle
		{TEXT("foot_l"), TEXT("calf_l"), 2.5f, false, true, false}, // 1 shin
		{TEXT("calf_l"), nullptr, 2.5f, true, true, false},         // 2 knee
		{TEXT("calf_l"), TEXT("thigh_l"), 2.5f, true, false, false},// 3 thigh
		{TEXT("foot_r"), nullptr, 2.5f, false, true, false},        // 4
		{TEXT("foot_r"), TEXT("calf_r"), 2.5f, false, true, false}, // 5
		{TEXT("calf_r"), nullptr, 2.5f, true, true, false},         // 6
		{TEXT("calf_r"), TEXT("thigh_r"), 2.5f, true, false, false},// 7
		{TEXT("hand_l"), nullptr, 2.5f, false, false, false},       // 8 hand
		{TEXT("hand_r"), nullptr, 2.5f, false, false, false},       // 9
		{TEXT("hand_l"), TEXT("lowerarm_l"), 2.5f, false, false, false}, // 10 forearm
		{TEXT("hand_r"), TEXT("lowerarm_r"), 2.5f, false, false, false}, // 11
		{TEXT("lowerarm_l"), TEXT("upperarm_l"), 2.5f, true, false, false}, // 12 upper arm
		{TEXT("lowerarm_r"), TEXT("upperarm_r"), 2.5f, true, false, false}, // 13
		{TEXT("pelvis"), nullptr, 4.f, true, false, false},         // 14
		{TEXT("spine_02"), nullptr, 4.f, true, false, false},       // 15 belly
		{TEXT("spine_04"), nullptr, 4.f, true, false, false},       // 16 chest
		{TEXT("head"), nullptr, 5.f, false, false, true},           // 17
	};

	void CallFloat(UObject* Object, const TCHAR* Function, float Value)
	{
		if (UFunction* Fn = Object->FindFunction(Function))
		{
			struct { float Value; } Params{Value};
			Object->ProcessEvent(Fn, &Params);
		}
	}

	void CallBool(UObject* Object, const TCHAR* Function, bool bValue)
	{
		if (UFunction* Fn = Object->FindFunction(Function))
		{
			struct { bool bValue; } Params{bValue};
			Object->ProcessEvent(Fn, &Params);
		}
	}
}

ADawnSurvival::ADawnSurvival()
{
	PrimaryActorTick.bCanEverTick = true;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	ReactionVoice = CreateDefaultSubobject<UAudioComponent>(TEXT("PlayerReaction"));
	ReactionVoice->SetupAttachment(RootComponent);
	ReactionVoice->SetAutoActivate(false);
	ReactionVoice->bStopWhenOwnerDestroyed = true;
	for (int32 i = 1; i <= 6; ++i)
	{
		const FString Path = FString::Printf(TEXT("/Game/StoneAge/Audio/SW_HitVoice%d"), i);
		ConstructorHelpers::FObjectFinder<USoundWave> Clip(*Path);
		HitVoices.Add(Clip.Object);
	}
	// The voice take is optional. Pick it up on startup once imported.
	if (FPackageName::DoesPackageExist(TEXT("/Game/StoneAge/Audio/SW_IgnitionCry")))
	{
		IgnitionCry = LoadObject<USoundBase>(nullptr, TEXT("/Game/StoneAge/Audio/SW_IgnitionCry.SW_IgnitionCry"));
	}
}

void ADawnSurvival::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (!DayNight)
	{
		for (TActorIterator<ADawnDayNight> It(GetWorld()); It; ++It) { DayNight = *It; break; }
	}
	APawn* Player = UGameplayStatics::GetPlayerPawn(this, 0);
	if (!Player)
	{
		return;
	}
	ACharacter* Character = Cast<ACharacter>(Player);
	UCharacterMovementComponent* Move = Character ? Character->GetCharacterMovement() : nullptr;
	if (!bHaveStart)
	{
		StartLocation = Player->GetActorLocation();
		StartRotation = Player->GetActorRotation();
		bHaveStart = true;
	}

	if (bDying)
	{
		TickDeath(*Player, DeltaSeconds);
		return;
	}

	bNearFire = false;
	for (TActorIterator<ADawnFirePit> It(GetWorld()); It; ++It)
	{
		if (It->bLit && FVector::Dist2D(It->GetActorLocation(), Player->GetActorLocation()) < FireRadius)
		{
			bNearFire = true;
			break;
		}
	}

	const bool bNight = DayNight && DayNight->IsNight();
	const float Rate = bNearFire ? FireGain : -(bNight ? NightDrain : DayDrain);
	Warmth = FMath::Clamp(Warmth + Rate * DeltaSeconds, 0.f, MaxWarmth);

	const bool bFreezing = Warmth <= 0.f;
	const float Burned = UpdateBurns(*Player, DeltaSeconds);
	const float Now = GetWorld()->GetTimeSeconds();
	// An active burn, or one from the last few seconds, holds back the slow passive healing.
	const bool bMayHeal = !bBurning && Now - LastBurnTime > HealDelayAfterBurn && Now - LastImpactTime > 5.f;
	Health = FMath::Clamp(Health + (bFreezing ? -FreezeDamage : (bMayHeal ? HealRate : 0.f)) * DeltaSeconds - Burned, 0.f, 100.f);

	// Freezing slows you down.
	if (Move && bFreezing != bSlowed)
	{
		if (bFreezing)
		{
			BaseWalkSpeed = Move->MaxWalkSpeed;
		}
		Move->MaxWalkSpeed = bFreezing ? BaseWalkSpeed * FrozenSpeedScale : BaseWalkSpeed;
		bSlowed = bFreezing;
	}

	// Collapse: he falls, the screen fades, then he wakes at the start.
	if (Health <= 0.f)
	{
		StartDeath(*Player);
	}
}

void ADawnSurvival::MarkHornStrike(ACharacter& Player, const FVector& Incoming, float Side)
{
	USkeletalMeshComponent* Body = BodyMesh.Get();
	if (!Body || !OutfitMesh.IsValid() || !bSpotsReady) { return; }
	// Keep the stain fixed in the garment's unposed coordinates as it deforms.
	const FVector Normal = Body->GetComponentTransform().InverseTransformVectorNoScale(-Incoming).GetSafeNormal2D();
	const FVector TraceSide = FVector::CrossProduct(FVector::UpVector, Normal);
	const FVector Patch = Normal * 16. + TraceSide * (2.5 * Side);
	const FVector Chest(0., 0., SpotRef[16].Z + 8.);
	Stains[NextStain] = {Chest + Patch, float(GetWorld()->GetTimeSeconds())};
	NextStain = 1 - NextStain;
	bHasStains = true;
	bMarksDirty = true;
	if (ADawnBlood* Blood = ADawnBlood::Get(GetWorld()))
	{
		Blood->ClearFor(&Player);
		const FVector Origin = Body->GetSocketLocation(TEXT("spine_04")) +
			Body->GetComponentTransform().TransformVectorNoScale(Patch) + FVector::UpVector * 8.;
		const FVector Out = FVector::CrossProduct(FVector::UpVector, Incoming) * Side;
		for (int32 i = 0; i < 5; ++i)
		{
			const FVector Velocity = Out * FMath::FRandRange(45.f, 125.f) + Incoming * FMath::FRandRange(-35.f, 48.f)
				+ FVector::UpVector * FMath::FRandRange(15.f, 115.f);
			Blood->AddDrip(&Player, Origin, Velocity);
		}
	}
}

void ADawnSurvival::PlayReaction(USkeletalMeshComponent& Body, USoundBase* Sound, float Volume, int32 Take)
{
	// Fire and impact reactions share one mouth and one non-looping voice.
	ReactionVoice->Stop();
	ReactionVoice->AttachToComponent(&Body, FAttachmentTransformRules::SnapToTargetNotIncludingScale, TEXT("head"));
	ReactionVoice->SetSound(Sound);
	ReactionVoice->SetVolumeMultiplier(Volume);
	ReactionVoice->Play();
	if (auto* Anim = Cast<UDawnCavemanAnimInstance>(Body.GetAnimInstance()))
	{
		Anim->BeginReaction(Take, GetWorld()->GetAudioTimeSeconds());
	}
}

void ADawnSurvival::PlayImpactVoice(bool bHorn, float Strength)
{
	USkeletalMeshComponent* Body = BodyMesh.Get();
	if (!Body || HitVoices.Num() != 6) { return; }
	if (Health > 0.f && ReactionVoice->IsPlaying() && ReactionVoice->Sound == IgnitionCry) { return; }
	// Pairs in asset order: blunt shove, horn strike, fatal blow.
	const int32 Group = Health <= 0.f ? 2 : (bHorn ? 1 : 0);
	int32& Last = LastReaction[Group];
	Last = Last == INDEX_NONE ? FMath::RandHelper(2) : 1 - Last;
	const int32 Take = Group * 2 + Last;
	if (!HitVoices[Take]) { return; }
	const float Volume = (Group == 0 ? .85f : 1.f) * FMath::Lerp(.62f, 1.f, FMath::Clamp(Strength, 0.f, 1.f));
	PlayReaction(*Body, HitVoices[Take], Volume, Take);
}

void ADawnSurvival::ApplyBuffaloImpact(ACharacter& Player, FVector Heading, float Speed, float Offset, float Damage)
{
	const float Now = GetWorld()->GetTimeSeconds();
	if (bDying || Damage <= 0.f || Now - LastImpactTime < 1.f) { return; }
	LastImpactTime = Now;
	FindMeshes(Player);
	if (!bSpotsReady) { BuildSpots(); }
	const float Glance = FMath::SmoothStep(12.f, 78.f, FMath::Abs(Offset));
	const float Side = FMath::Sign(Offset);
	const FVector Direction = Heading.RotateAngleAxis(Side * Glance * 53.f, FVector::UpVector);
	UCharacterMovementComponent* Movement = Player.GetCharacterMovement();
	const float Closing = Speed - Movement->Velocity.Dot(Heading);
	const float Strength = FMath::Clamp(Closing / 720.f, .35f, 1.1f) * (1.f - .35f * Glance);
	// The model has no horn sockets. Use the two curved sections beside the
	// forehead as contact bands. A centered muzzle shove is a blunt impact.
	const bool bHorn = FMath::Abs(Offset) >= 23.f && FMath::Abs(Offset) <= 54.f && Closing > 370.f && Movement->IsMovingOnGround();
	if (bHorn)
	{
		MarkHornStrike(Player, Direction, Side);
	}
	Health = FMath::Max(0.f, Health - Damage);
	PlayImpactVoice(bHorn, Strength);
	if (Health <= 0.f)
	{
		StartDeath(Player, Direction * (320.f * Strength));
		return;
	}
	// Let CharacterMovement sweep the stumble against scenery, including on slopes.
	// A single impulse gets swallowed by the character's strong stopping friction.
	if (Movement->IsMovingOnGround())
	{
		auto Push = MakeShared<FRootMotionSource_ConstantForce>();
		Push->InstanceName = TEXT("BuffaloStagger");
		Push->Priority = 500;
		Push->AccumulateMode = ERootMotionAccumulateMode::Override;
		Push->Duration = .33f;
		Push->Force = Direction * (290.f * Strength);
		Push->Settings.SetFlag(ERootMotionSourceSettingsFlags::IgnoreZAccumulate);
		UCurveFloat* Ease = NewObject<UCurveFloat>(this);
		Ease->FloatCurve.AddKey(0.f, 1.f);
		Ease->FloatCurve.AddKey(.30f, .82f);
		Ease->FloatCurve.AddKey(.74f, .29f);
		Ease->FloatCurve.AddKey(1.f, 0.f);
		Push->StrengthOverTime = Ease;
		Push->FinishVelocityParams.Mode = ERootMotionFinishVelocityMode::ClampVelocity;
		Push->FinishVelocityParams.ClampVelocity = 0.f;
		Movement->ApplyRootMotionSource(Push);
	}
	else { Movement->AddImpulse(Direction * (260.f * Strength), true); }
	if (USkeletalMeshComponent* Body = BodyMesh.Get())
	{
		if (auto* Anim = Cast<UDawnCavemanAnimInstance>(Body->GetAnimInstance()))
		{
			Anim->ReactToImpact(Direction, Now, Strength, Side * Glance, Player.GetActorLocation());
		}
	}
	if (auto* Gather = GetWorld()->GetSubsystem<UDawnGatherSubsystem>())
	{
		Gather->AddNote(TEXT("The buffalo knocked you back"), FLinearColor(1.f, 0.45f, 0.24f));
	}
}

void ADawnSurvival::StartDeath(APawn& Player, FVector Impact)
{
	const float Now = GetWorld()->GetTimeSeconds();
	bDying = true;
	bBuffaloDeath = !Impact.IsNearlyZero();
	GFadeStarted = false;
	GDeathStart = Now;
	GDeathFire = Now - LastBurnTime < 1.5f;
	const FVector EntryVelocity = Player.GetVelocity();
	ACharacter* Character = Cast<ACharacter>(&Player);
	const bool bGrounded = Character && Character->GetCharacterMovement()->IsMovingOnGround();
	if (Character)
	{
		Character->GetCharacterMovement()->StopMovementImmediately();
		Character->GetCharacterMovement()->DisableMovement();
		GCapsuleCollision = Character->GetCapsuleComponent()->GetCollisionEnabled();
		Character->GetCapsuleComponent()->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	}
	if (APlayerController* PC = Cast<APlayerController>(Player.GetController())) { Player.DisableInput(PC); }
	if (USkeletalMeshComponent* Body = BodyMesh.Get())
	{
		GBodyRelative = Body->GetRelativeTransform();
		GBodyParent = Body->GetAttachParent();
		GBodyProfile = Body->GetCollisionProfileName();
		Body->SetCollisionProfileName(TEXT("Ragdoll"));
		Body->SetAllBodiesSimulatePhysics(true);
		Body->SetSimulatePhysics(true);
		Body->WakeAllRigidBodies();

		// Restore these per-instance settings before handing control back to animation.
		SavedFallDrives.Reset();
		auto Soften = [this, Body](FName Joint, float SpringCap, float Drag)
		{
			if (FConstraintInstance* Constraint = Body->FindConstraintInstance(Joint))
			{
				FFallDrive& Drive = SavedFallDrives.AddDefaulted_GetRef();
				Drive.Joint = Joint;
				Constraint->GetAngularDriveParams(Drive.Spring, Drive.Damping, Drive.MaxForce);
				const float Spring = bBuffaloDeath ? Drive.Spring * .008f : FMath::Min(SpringCap, Drive.Spring);
				Constraint->SetAngularDriveParams(Spring, Drag, Drive.MaxForce);
			}
		};

		// A charge needs extra resistance at the shoulder. In an unforced
		// collapse the arms should swing freely, without seeking a target pose.
		static const struct { FName Left, Right; float HitDrag, FallDrag; } Arms[] = {
			{TEXT("clavicle_l"), TEXT("clavicle_r"), 12.f, 5.f},
			{TEXT("upperarm_l"), TEXT("upperarm_r"), 15.f, 5.f},
			{TEXT("lowerarm_l"), TEXT("lowerarm_r"), 10.f, 8.f},
			{TEXT("hand_l"), TEXT("hand_r"), 6.f, 5.f}
		};
		for (const auto& Arm : Arms)
		{
			const float Drag = bBuffaloDeath ? Arm.HitDrag : Arm.FallDrag;
			Soften(Arm.Left, 0.f, Drag);
			Soften(Arm.Right, 0.f, Drag);
		}

		if (bBuffaloDeath)
		{
			// Only spine_02 and spine_04 have physics bodies on this skeleton.
			// The chest leads the fall. Let the arms follow through on their own.
			Body->AddImpulse(Impact + FVector::UpVector * 48.f, TEXT("spine_04"), true);
			Body->AddImpulse(Impact * .45f, TEXT("spine_02"), true);
		}
		else
		{
			// The upright hip and spine motors can rock the chest back and
			// carry both hands up with it. Let the knees buckle under weight.
			Soften(TEXT("spine_02"), 35.f, 8.f);
			Soften(TEXT("spine_04"), 35.f, 8.f);
			static const FName Legs[] = {
				TEXT("thigh_l"), TEXT("thigh_r"), TEXT("calf_l"), TEXT("calf_r"),
				TEXT("foot_l"), TEXT("foot_r")
			};
			for (FName Joint : Legs) { Soften(Joint, 65.f, 8.f); }

			if (!EntryVelocity.IsNearlyZero()) { Body->SetAllPhysicsLinearVelocity(EntryVelocity); }
			// At rest, tip over the supporting leg. Fade the weight shift out
			// as stride momentum takes over. Never steer an airborne fall.
			const float Slump = 1.f - FMath::SmoothStep(0.f, 120.f, float(EntryVelocity.Size2D()));
			if (bGrounded && Slump > 0.f)
			{
				const FVector Feet = Body->GetSocketLocation(TEXT("foot_r")) - Body->GetSocketLocation(TEXT("foot_l"));
				const float Side = Feet.Z > 0.f ? -1.f : 1.f;
				const FVector Lean = Player.GetActorForwardVector() * 80.f + Player.GetActorRightVector() * (Side * 50.f);
				Body->AddImpulse(Lean * Slump, TEXT("spine_04"), true);
			}
		}
	}
}

void ADawnSurvival::TickDeath(APawn& Player, float DeltaSeconds)
{
	const float Elapsed = GetWorld()->GetTimeSeconds() - GDeathStart;
	UpdateBurns(Player, DeltaSeconds); // keeps any flames riding the falling body; damage no longer matters
	APlayerController* PC = Cast<APlayerController>(Player.GetController());

	if (!GFadeStarted && Elapsed >= GFallSeconds)
	{
		GFadeStarted = true;
		if (PC && PC->PlayerCameraManager) { PC->PlayerCameraManager->StartCameraFade(0.f, 1.f, GFadeSeconds, FLinearColor::Black, false, true); }
	}
	if (Elapsed < GDeathSeconds) { return; }

	// Wake at the start with everything restored.
	if (bHasStains)
	{
		for (FStain& Stain : Stains) { Stain = {}; }
		bHasStains = false;
		if (ADawnBlood* Blood = ADawnBlood::Get(GetWorld())) { Blood->ClearFor(&Player); }
	}
	ClearBurns();
	if (USkeletalMeshComponent* Body = BodyMesh.Get())
	{
		for (const FFallDrive& Drive : SavedFallDrives)
		{
			if (FConstraintInstance* Constraint = Body->FindConstraintInstance(Drive.Joint))
			{
				Constraint->SetAngularDriveParams(Drive.Spring, Drive.Damping, Drive.MaxForce);
			}
		}
		SavedFallDrives.Reset();
		Body->SetAllBodiesSimulatePhysics(false);
		Body->SetSimulatePhysics(false);
		Body->SetCollisionProfileName(GBodyProfile);
		if (USceneComponent* Parent = GBodyParent.Get())
		{
			Body->AttachToComponent(Parent, FAttachmentTransformRules::SnapToTargetNotIncludingScale);
			Body->SetRelativeTransform(GBodyRelative);
		}
	}
	ACharacter* Character = Cast<ACharacter>(&Player);
	if (Character)
	{
		Character->GetCapsuleComponent()->SetCollisionEnabled(GCapsuleCollision);
		Character->GetCharacterMovement()->SetMovementMode(MOVE_Walking);
		Character->GetCharacterMovement()->StopMovementImmediately();
	}
	Player.SetActorLocationAndRotation(StartLocation + FVector(0, 0, 30.f), StartRotation, false, nullptr, ETeleportType::TeleportPhysics);
	if (PC)
	{
		Player.EnableInput(PC);
		if (PC->PlayerCameraManager) { PC->PlayerCameraManager->StartCameraFade(1.f, 0.f, 1.2f, FLinearColor::Black, false, true); }
	}
	Health = 100.f;
	Warmth = RespawnWarmth;
	bDying = false;
	LastImpactTime = -100.f;
	if (UDawnGatherSubsystem* G = GetWorld()->GetSubsystem<UDawnGatherSubsystem>())
	{
		if (bBuffaloDeath) { G->AddNote(TEXT("The buffalo knocked you out... and you woke again"), FLinearColor(1.f, 0.7f, 0.45f)); }
		else if (GDeathFire) { G->AddNote(TEXT("The fire burned you down... and you woke again"), FLinearColor(1.f, 0.55f, 0.25f)); }
		else { G->AddNote(TEXT("You collapsed from the cold... and woke again"), FLinearColor(0.6f, 0.75f, 1.f)); }
	}
}

void ADawnSurvival::FindMeshes(APawn& Player)
{
	if (BodyMesh.IsValid()) { return; }
	TInlineComponentArray<USkeletalMeshComponent*> Meshes(&Player);
	for (USkeletalMeshComponent* Mesh : Meshes)
	{
		if (!Mesh) { continue; }
		const FString Name = Mesh->GetName();
		if (Name == TEXT("Body")) { BodyMesh = Mesh; }
		else if (Name == TEXT("Face")) { FaceMesh = Mesh; }
		else if (Name == TEXT("HideOutfit")) { OutfitMesh = Mesh; }
		else if (Name == TEXT("Moccasins")) { BootMesh = Mesh; }
	}
	TInlineComponentArray<UPrimitiveComponent*> Prims(&Player);
	for (UPrimitiveComponent* Prim : Prims)
	{
		const FString ClassName = Prim->GetClass()->GetName();
		const FString Name = Prim->GetName();
		if (ClassName == TEXT("GroomComponent") && (Name == TEXT("Hair") || Name == TEXT("Beard") || Name == TEXT("Mustache")))
		{
			HairParts.Add(Prim);
		}
	}
}

void ADawnSurvival::BuildSpots()
{
	USkeletalMeshComponent* Body = BodyMesh.Get();
	if (!Body || !Body->GetSkeletalMeshAsset()) { return; }
	const FReferenceSkeleton& Ref = Body->GetSkeletalMeshAsset()->GetRefSkeleton();
	auto RefLocation = [&Ref](const TCHAR* Bone, FVector& Out)
	{
		const int32 Index = Ref.FindBoneIndex(Bone);
		if (Index == INDEX_NONE) { return false; }
		Out = FAnimationRuntime::GetComponentSpaceTransformRefPose(Ref, Index).GetLocation();
		return true;
	};
	for (int32 i = 0; i < NumSpots; ++i)
	{
		FVector A = FVector::ZeroVector, B = FVector::ZeroVector;
		if (!RefLocation(GBurnSpots[i].A, A)) { UE_LOG(LogTemp, Warning, TEXT("Burn spot bone missing: %s"), GBurnSpots[i].A); }
		SpotRef[i] = A;
		if (GBurnSpots[i].B && RefLocation(GBurnSpots[i].B, B)) { SpotRef[i] = (A + B) * 0.5f; }
	}
	bSpotsReady = true;
}

float ADawnSurvival::UpdateBurns(APawn& Player, float DeltaSeconds)
{
	FindMeshes(Player);
	USkeletalMeshComponent* Body = BodyMesh.Get();
	if (!Body) { bBurning = false; return 0.f; }
	if (!bSpotsReady) { BuildSpots(); }

	const float Now = GetWorld()->GetTimeSeconds();

	struct FVolume { FVector Center; float Radius; float Height; };
	TArray<FVolume, TInlineAllocator<4>> Flames;
	for (TActorIterator<ADawnFirePit> It(GetWorld()); It; ++It)
	{
		FVolume Volume;
		if (It->GetFlameVolume(Volume.Center, Volume.Radius, Volume.Height)) { Flames.Add(Volume); }
	}

	float Damage = 0.f;
	bool bAnyHot = false;
	bool bIgnite = false;
	bool bHeadNear = false;
	bool bHot[NumSpots] = {};
	float Heat[NumSpots] = {};  // 0 at the flame's edge, 1 in the heart of the fire
	if (!Flames.IsEmpty())
	{
		for (int32 i = 0; i < NumSpots; ++i)
		{
			const FBurnSpot& Spot = GBurnSpots[i];
			FVector P = Body->GetBoneLocation(Spot.A, EBoneSpaces::WorldSpace);
			if (Spot.B) { P = (P + Body->GetBoneLocation(Spot.B, EBoneSpaces::WorldSpace)) * 0.5f; }
			for (const FVolume& Flame : Flames)
			{
				const float Dist = FVector::Dist2D(P, Flame.Center);
				const float Up = P.Z - Flame.Center.Z;
				// Hair is loose and dry: it singes from heat just above and around the flames.
				if (Spot.bHead && Dist < Flame.Radius * 1.4f && Up > -8.f && Up < Flame.Height + 30.f) { bHeadNear = true; }
				if (Dist < Flame.Radius && Up > -8.f && Up < Flame.Height)
				{
					bHot[i] = true;
					const float Across = 1.f - Dist / Flame.Radius;
					const float Along = 1.f - FMath::Clamp(Up / Flame.Height, 0.f, 1.f) * 0.5f; // hottest low in the fire
					Heat[i] = FMath::Max(Heat[i], FMath::Clamp(Across * 1.4f, 0.f, 1.f) * Along);
				}
			}
		}
	}

	for (int32 i = 0; i < NumSpots; ++i)
	{
		const FBurnSpot& Spot = GBurnSpots[i];
		if (!bHot[i])
		{
			// Brief contact cools off again if he gets clear in time.
			Ignite[i] = FMath::Max(0.f, Ignite[i] - DeltaSeconds);
			continue;
		}
		bAnyHot = true;
		Burn[i] = FMath::Min(1.f, Burn[i] + BurnBuildRate * (0.6f + 0.8f * Heat[i]) * DeltaSeconds);
		Damage += Spot.Weight * BurnDamage * (0.6f + 0.8f * Heat[i]) * DeltaSeconds;
		if (Spot.bGarment || Spot.bBoot)
		{
			Cloth[i] = FMath::Min(1.f, Cloth[i] + ClothCharRate * (0.6f + 0.8f * Heat[i]) * DeltaSeconds);
		}
		if (Spot.bGarment)
		{
			// About 1.75 s at the edge, 0.5 s in the heart; already scorched hide catches up to twice as fast.
			Ignite[i] += (IgniteEdgeRate + (IgniteCoreRate - IgniteEdgeRate) * Heat[i]) * (1.f + Cloth[i]) * DeltaSeconds;
			if (Ignite[i] >= 1.f) { bIgnite = true; }
		}
	}

	if (bHeadNear) { HairSinge = FMath::Min(1.f, HairSinge + 1.2f * DeltaSeconds); }

	if (bIgnite)
	{
		if (!bOnFire)
		{
			SetFlames(true);
			if (IgnitionCry && Health > 0.f && !bDying)
			{
				PlayReaction(*Body, IgnitionCry, .8f);
			}
		}
		bOnFire = true;
		FireLeft = OnFireSeconds;
	}
	if (bOnFire)
	{
		if (!bAnyHot) { FireLeft -= DeltaSeconds; }
		// The burning cloth chars further and cooks the skin under it.
		for (int32 i = 0; i < NumSpots; ++i)
		{
			if (GBurnSpots[i].bGarment)
			{
				Cloth[i] = FMath::Min(1.f, Cloth[i] + 0.08f * DeltaSeconds);
				if (Cloth[i] > 0.3f) { Burn[i] = FMath::Min(1.f, Burn[i] + 0.12f * DeltaSeconds); }
			}
		}
		HairSinge = FMath::Min(1.f, HairSinge + 0.06f * DeltaSeconds);
		Damage += OnFireDamage * DeltaSeconds;
		if (FireLeft <= 0.f)
		{
			bOnFire = false;
			SetFlames(false);
		}
	}

	if (bOnFire)
	{
		static const TCHAR* FlameBones[] = {TEXT("spine_03"), TEXT("pelvis"), TEXT("thigh_l"), TEXT("thigh_r")};
		for (int32 f = 0; f < BodyFlames.Num() && f < UE_ARRAY_COUNT(FlameBones); ++f)
		{
			if (BodyFlames[f]) { BodyFlames[f]->SetWorldLocation(Body->GetBoneLocation(FlameBones[f], EBoneSpaces::WorldSpace)); }
		}
	}

	bBurning = bAnyHot || bOnFire;
	if (bBurning)
	{
		LastBurnTime = Now;
	}
	else if (Now - LastBurnTime > HealDelayAfterBurn)
	{
		// Skin slowly recovers; cloth char and singed hair stay.
		for (int32 i = 0; i < NumSpots; ++i)
		{
			if (Burn[i] > 0.f) { Burn[i] = FMath::Max(0.f, Burn[i] - DeltaSeconds / SkinHealSeconds); bMarksDirty = true; }
		}
	}

	if (bHasStains)
	{
		bool bActive = false;
		for (const FStain& Stain : Stains)
		{
			const float Age = Now - Stain.Start;
			bActive |= Age < 45.f;
			bMarksDirty |= Age < .8f || (Age >= 40.f && Age < 45.2f);
		}
		if (!bActive)
		{
			bHasStains = false;
			bMarksDirty = true;
			if (ADawnBlood* Blood = ADawnBlood::Get(GetWorld())) { Blood->ClearFor(&Player); }
		}
	}
	if (bAnyHot || bOnFire || bHeadNear || bMarksDirty)
	{
		if (Now - LastApplyTime > 0.1f)
		{
			ApplyBurnMarks();
			ApplyHair();
			LastApplyTime = Now;
			bMarksDirty = false;
		}
		else { bMarksDirty = true; }
	}
	return Damage;
}

void ADawnSurvival::ApplyBurnMarks()
{
	USkeletalMeshComponent* Body = BodyMesh.Get();
	if (!Body) { return; }
	static TArray<FName> Names;
	if (Names.IsEmpty())
	{
		for (int32 i = 0; i < NumSpots; ++i) { Names.Add(*FString::Printf(TEXT("Spot%02d"), i)); }
	}
	if (!SkinMaterial)
	{
		if (UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/StoneAge/Materials/M_CampfireBurns.M_CampfireBurns")))
		{
			SkinMaterial = UMaterialInstanceDynamic::Create(Base, this);
		}
	}
	if (!ClothMaterial)
	{
		UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/StoneAge/Materials/M_HideInjuries.M_HideInjuries"));
		if (!Base) { Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/StoneAge/Materials/M_CampfireChar.M_CampfireChar")); }
		if (Base)
		{
			ClothMaterial = UMaterialInstanceDynamic::Create(Base, this);
		}
	}
	bool bAnySkin = false, bAnyCloth = false;
	for (int32 i = 0; i < NumSpots; ++i)
	{
		bAnySkin |= Burn[i] > 0.001f;
		bAnyCloth |= Cloth[i] > 0.001f;
		if (SkinMaterial) { SkinMaterial->SetVectorParameterValue(Names[i], FLinearColor(SpotRef[i].X, SpotRef[i].Y, SpotRef[i].Z, Burn[i])); }
		if (ClothMaterial) { ClothMaterial->SetVectorParameterValue(Names[i], FLinearColor(SpotRef[i].X, SpotRef[i].Y, SpotRef[i].Z, Cloth[i])); }
	}
	if (ClothMaterial)
	{
		for (int32 i = 0; i < 2; ++i)
		{
			const float Age = GetWorld()->GetTimeSeconds() - Stains[i].Start;
			const float Wet = (.58f + .42f * FMath::SmoothStep(0.f, .6f, Age)) * (1.f - FMath::SmoothStep(40.f, 45.f, Age));
			const FVector& P = Stains[i].Position;
			ClothMaterial->SetVectorParameterValue(i ? TEXT("Horn9") : TEXT("Horn8"), FLinearColor(P.X, P.Y, P.Z, Wet));
		}
	}
	UMaterialInterface* Skin = bAnySkin ? SkinMaterial.Get() : nullptr;
	UMaterialInterface* Char = bAnyCloth ? ClothMaterial.Get() : nullptr;
	Body->SetOverlayMaterial(Skin);
	if (USkeletalMeshComponent* Face = FaceMesh.Get()) { Face->SetOverlayMaterial(Skin); }
	if (USkeletalMeshComponent* Outfit = OutfitMesh.Get()) { Outfit->SetOverlayMaterial(bHasStains ? ClothMaterial.Get() : Char); }
	if (USkeletalMeshComponent* Boots = BootMesh.Get()) { Boots->SetOverlayMaterial(Char); }
}

void ADawnSurvival::ApplyHair()
{
	for (const TWeakObjectPtr<UPrimitiveComponent>& Part : HairParts)
	{
		if (UPrimitiveComponent* Groom = Part.Get())
		{
			CallBool(Groom, TEXT("SetHairLengthScaleEnable"), HairSinge > 0.f);
			CallFloat(Groom, TEXT("SetHairLengthScale"), 1.f - 0.6f * HairSinge);
		}
	}
}

void ADawnSurvival::SetFlames(bool bOn)
{
	for (UNiagaraComponent* Flame : BodyFlames)
	{
		if (Flame) { Flame->DestroyComponent(); }
	}
	BodyFlames.Reset();
	USkeletalMeshComponent* Body = BodyMesh.Get();
	if (!bOn || !Body) { return; }
	UNiagaraSystem* Fire = LoadObject<UNiagaraSystem>(nullptr, TEXT("/Game/NiagaraExamples/FX_Misc/NS_Fire.NS_Fire"));
	if (!Fire) { return; }
	static const TCHAR* Bones[] = {TEXT("spine_03"), TEXT("pelvis"), TEXT("thigh_l"), TEXT("thigh_r")};
	for (const TCHAR* Bone : Bones)
	{
		// Free-standing effects that follow the bone each tick (UpdateBurns), like the pit's own flame.
		if (UNiagaraComponent* Flame = UNiagaraFunctionLibrary::SpawnSystemAtLocation(GetWorld(), Fire, Body->GetBoneLocation(Bone, EBoneSpaces::WorldSpace), FRotator::ZeroRotator, FVector(0.5f, 0.5f, 1.1f), true, true, ENCPoolMethod::None, true))
		{
			BodyFlames.Add(Flame);
		}
	}
}

void ADawnSurvival::ClearBurns()
{
	FMemory::Memzero(Burn);
	FMemory::Memzero(Cloth);
	FMemory::Memzero(Ignite);
	HairSinge = 0.f;
	bBurning = false;
	bOnFire = false;
	FireLeft = 0.f;
	LastBurnTime = -100.f;
	SetFlames(false);
	ApplyBurnMarks();
	ApplyHair();
}

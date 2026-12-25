// The Dawn of Time. Copyright (c) 2026 Joseph Sack.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "DawnAnimal.h"
#include "DawnBuffaloAnimInstance.h"
#include "DawnBlood.h"
#include "DawnGatherSubsystem.h"
#include "DawnSurvival.h"
#include "DawnCrafting.h"
#include "EngineUtils.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimSingleNodeInstance.h"
#include "Components/AudioComponent.h"
#include "Sound/SoundWave.h"
#include "Sound/SoundAttenuation.h"
#include "Components/BoxComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"
#include "UObject/ConstructorHelpers.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/Pawn.h"
#include "Kismet/GameplayStatics.h"
#include "TimerManager.h"
#include "Engine/World.h"
#include "CollisionQueryParams.h"

namespace
{
	// Keep the quieter breaths available when lying down. Chewing is for grazing only.
	enum EBuffaloIdleClip { Grunt1, Grunt2, Grunt3, Breath1, Breath2, Chew1, Chew2, IdleClipCount };
	constexpr float FullVolumeRadius = 300.f;
	constexpr float AudibleRadius = 2600.f;
	// Contact phases measured at the hoof tips in A_Buffalo_Walk and A_Buffalo_Run.
	// In the run, the front and opposite rear foot land in close pairs.
	struct FHoofContact { FName Bone; float Walk; float Run; };
	const FHoofContact Hooves[] = {
		{TEXT("bip01_l_hand_end"), .263f, .622f},
		{TEXT("bip01_r_hand_end"), .753f, .126f},
		{TEXT("bip01_l_foot_end"), .500f, .995f},
		{TEXT("bip01_r_foot_end"), .995f, .498f}
	};

	bool IsCalm(EDawnAnimalState State)
	{
		return State == EDawnAnimalState::Grazing || State == EDawnAnimalState::Resting;
	}

	// Times in the unpitched recordings. Close the muzzle on each audible bite.
	float MuzzleDegrees(int32 Clip, float T)
	{
		auto Open = [T](float Begin, float Peak, float End)
		{
			return FMath::SmoothStep(Begin, Peak, T) * (1.f - FMath::SmoothStep(Peak, End, T));
		};
		switch (Clip)
		{
		case Grunt1: return 3.5f * Open(0.f, .24f, .55f) + 2.8f * Open(.40f, .66f, .92f);
		case Grunt2: return 4.f * Open(.09f, .64f, 1.5f);
		case Grunt3: return 3.2f * Open(.02f, .28f, .62f);
		case Chew1: return 5.f * (Open(0.f, .16f, .35f) + Open(.37f, .69f, .99f) + Open(1.f, 1.14f, 1.39f));
		case Chew2: return 5.f * (Open(.02f, .22f, .45f) + Open(.49f, .72f, .97f) + Open(1.f, 1.16f, 1.36f));
		default: return 0.f; // nasal breathing
		}
	}

	FCollisionShape ChargeFront(const FVector& Extent)
	{
		// The player's capsule already accounts for their radius. Include
		// just the overhang of the lowered muzzle beyond the body box.
		return FCollisionShape::MakeBox(FVector(9., Extent.Y * 0.88, Extent.Z * 0.62));
	}
}

ADawnAnimal::ADawnAnimal()
{
	PrimaryActorTick.bCanEverTick = true;
	Body = CreateDefaultSubobject<UBoxComponent>(TEXT("Body"));
	Body->InitBoxExtent(FVector(140.f, 55.f, 80.f));
	Body->SetCollisionProfileName(TEXT("BlockAllDynamic"));
	RootComponent = Body;
	FallenBody = CreateDefaultSubobject<UBoxComponent>(TEXT("FallenBody"));
	FallenBody->SetupAttachment(Body);
	FallenBody->InitBoxExtent(FVector(112.f, 40.f, 35.f));
	FallenBody->SetCollisionResponseToAllChannels(ECR_Ignore);
	FallenBody->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
	FallenBody->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	CutMark = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("HarvestCut"));
	CutMark->SetupAttachment(Body);
	CutMark->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	CutMark->SetCanEverAffectNavigation(false);
	CutMark->SetVisibility(false);
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cut(TEXT("/Game/StoneAge/Meshes/SM_CampfireRoast.SM_CampfireRoast"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> Fresh(TEXT("/Game/StoneAge/Materials/M_FreshCut.M_FreshCut"));
	CutMark->SetStaticMesh(Cut.Object);
	CutMark->SetMaterial(0, Fresh.Object);

	Mesh = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("Mesh"));
	Mesh->SetupAttachment(Body);
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Mesh->SetRelativeLocation(FVector(0.f, 0.f, -80.f));
	Mesh->SetAnimationMode(EAnimationMode::AnimationSingleNode);
	Mesh->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPose;

	IdleVoice = CreateDefaultSubobject<UAudioComponent>(TEXT("BuffaloIdleVoice"));
	WarningVoice = CreateDefaultSubobject<UAudioComponent>(TEXT("BuffaloWarningVoice"));
	ChargeVoice = CreateDefaultSubobject<UAudioComponent>(TEXT("BuffaloChargeVoice"));
	InjuryVoice = CreateDefaultSubobject<UAudioComponent>(TEXT("BuffaloInjuryVoice"));
	DeathVoice = CreateDefaultSubobject<UAudioComponent>(TEXT("BuffaloDeathVoice"));
	LandingAudio = CreateDefaultSubobject<UAudioComponent>(TEXT("BuffaloLanding"));
	FSoundAttenuationSettings Range;
	Range.bSpatialize = true;
	Range.bAttenuate = true;
	Range.AttenuationShapeExtents = FVector(FullVolumeRadius, 0.f, 0.f);
	Range.FalloffDistance = AudibleRadius - FullVolumeRadius;
	for (UAudioComponent* Voice : {IdleVoice.Get(), WarningVoice.Get(), ChargeVoice.Get(), InjuryVoice.Get(), DeathVoice.Get(), LandingAudio.Get()})
	{
		Voice->SetupAttachment(Mesh, Voice == LandingAudio.Get() ? TEXT("bip01_spine1") : TEXT("bone02_end"));
		Voice->SetAutoActivate(false);
		Voice->bStopWhenOwnerDestroyed = true;
		Voice->AdjustAttenuation(Range);
	}
	static ConstructorHelpers::FObjectFinder<USoundWave> Landing(TEXT("/Game/StoneAge/Audio/SW_BuffaloLanding"));
	LandingAudio->SetSound(Landing.Object);
	for (int32 Foot = 0; Foot < UE_ARRAY_COUNT(Hooves); ++Foot)
	{
		const FName Name(*FString::Printf(TEXT("BuffaloHoof%d"), Foot));
		UAudioComponent* Impact = CreateDefaultSubobject<UAudioComponent>(Name);
		Impact->SetupAttachment(Body);
		Impact->SetUsingAbsoluteLocation(true);
		Impact->SetAutoActivate(false);
		Impact->bStopWhenOwnerDestroyed = true;
		Impact->AdjustAttenuation(Range);
		HoofVoices.Add(Impact);
	}
	for (int32 Take = 1; Take <= 6; ++Take)
	{
		const FString RunPath = FString::Printf(TEXT("/Game/StoneAge/Audio/SW_BuffaloHoofRun%d"), Take);
		ConstructorHelpers::FObjectFinder<USoundWave> RunSound(*RunPath);
		RunImpacts.Add(RunSound.Object);
		if (Take <= 4)
		{
			const FString WalkPath = FString::Printf(TEXT("/Game/StoneAge/Audio/SW_BuffaloHoofWalk%d"), Take);
			ConstructorHelpers::FObjectFinder<USoundWave> WalkSound(*WalkPath);
			WalkImpacts.Add(WalkSound.Object);
		}
	}
	for (int32 Take = 1; Take <= 3; ++Take)
	{
		const FString Path = FString::Printf(TEXT("/Game/StoneAge/Audio/SW_BuffaloAlert%d"), Take);
		ConstructorHelpers::FObjectFinder<USoundWave> Sound(*Path);
		WarningSounds.Add(Sound.Object);
		const FString InjuryPath = FString::Printf(TEXT("/Game/StoneAge/Audio/SW_BuffaloInjury%d"), Take);
		ConstructorHelpers::FObjectFinder<USoundWave> Injury(*InjuryPath);
		InjurySounds.Add(Injury.Object);
		const FString GroanPath = FString::Printf(TEXT("/Game/StoneAge/Audio/SW_BuffaloDying%d"), Take);
		ConstructorHelpers::FObjectFinder<USoundWave> Groan(*GroanPath);
		DyingSounds.Add(Groan.Object);
		if (Take <= 2)
		{
			const FString BreathPath = FString::Printf(TEXT("/Game/StoneAge/Audio/SW_BuffaloLastBreath%d"), Take);
			ConstructorHelpers::FObjectFinder<USoundWave> Breath(*BreathPath);
			LastBreaths.Add(Breath.Object);
		}
	}
	for (const TCHAR* Name : {TEXT("Charge1"), TEXT("Charge2"), TEXT("Exert1"), TEXT("Exert2")})
	{
		const FString Path = FString::Printf(TEXT("/Game/StoneAge/Audio/SW_Buffalo%s"), Name);
		ConstructorHelpers::FObjectFinder<USoundWave> Sound(*Path);
		ChargeSounds.Add(Sound.Object);
	}

	static const TCHAR* Names[] = { TEXT("Grunt1"), TEXT("Grunt2"), TEXT("Grunt3"),
		TEXT("Breath1"), TEXT("Breath2"), TEXT("Chew1"), TEXT("Chew2") };
	static_assert(UE_ARRAY_COUNT(Names) == IdleClipCount);
	for (const TCHAR* Name : Names)
	{
		const FString Path = FString::Printf(TEXT("/Game/StoneAge/Audio/SW_Buffalo%s"), Name);
		ConstructorHelpers::FObjectFinder<USoundWave> Sound(*Path);
		IdleSounds.Add(Sound.Object);
	}
}

void ADawnAnimal::BeginPlay()
{
	Super::BeginPlay();
	Mesh->SetAnimInstanceClass(UDawnBuffaloAnimInstance::StaticClass());
	Mesh->SetRelativeRotation(FRotator(0.f, MeshYawOffset, 0.f));
	HomeRotation = GetActorRotation();
	HomeLocation = GetActorLocation();
	NormalBodyExtent = Body->GetUnscaledBoxExtent();
	for (TActorIterator<ADawnSurvival> It(GetWorld()); It; ++It) { Survival = *It; break; }
	StateTimer = FMath::FRandRange(8.f, 25.f);
	SetState(FMath::RandBool() ? EDawnAnimalState::Resting : EDawnAnimalState::Grazing);
}

void ADawnAnimal::PlayClip(UAnimSequence* Anim, bool bLooping)
{
	if (Anim && Anim != CurrentAnim)
	{
		PreviousHoofPhase = 0.f;
		CurrentAnim = Anim;
		if (UAnimSingleNodeInstance* Playback = Mesh->GetSingleNodeInstance())
		{
			Playback->SetAnimationAsset(Anim, bLooping);
			Playback->SetReverse(false);
			Playback->PlayAnim(bLooping);
		}
	}
}

void ADawnAnimal::SetState(EDawnAnimalState NewState)
{
	if (NewState == EDawnAnimalState::Stunned || NewState == EDawnAnimalState::Dying)
	{
		if (NewState == EDawnAnimalState::Dying && InjuryVoice->IsPlaying()) { InjuryVoice->FadeOut(.08f, 0.f); }
		if (WarningVoice->IsPlaying()) { WarningVoice->FadeOut(.08f, 0.f); }
		if (ChargeVoice->IsPlaying()) { ChargeVoice->FadeOut(.08f, 0.f); }
	}
	if (IsCalm(NewState))
	{
		IdleDelay = FMath::FRandRange(1.1f, 4.2f);
	}
	else if (IsCalm(State))
	{
		if (IdleVoice->IsPlaying()) { IdleVoice->FadeOut(.12f, 0.f); }
		if (auto* Anim = Cast<UDawnBuffaloAnimInstance>(Mesh->GetAnimInstance())) { Anim->MuzzlePitch = 0.f; }
	}
	State = NewState;
	switch (State)
	{
	case EDawnAnimalState::Grazing: PlayClip(IdleAnim, true); break;
	case EDawnAnimalState::Resting: PlayClip(LyingAnim ? LyingAnim.Get() : IdleAnim.Get(), true); break;
	case EDawnAnimalState::Alert: PlayClip(IdleAnim, true); break;
	case EDawnAnimalState::Dead: PlayClip(DieAnim, false); break;
	default: break;
	}
}

void ADawnAnimal::PlayChargeVoice(bool bImpact)
{
	if (!AnimalName.Equals(TEXT("buffalo"), ESearchCase::IgnoreCase)) { return; }
	// Each pair alternates independently. A missed charge has no contact grunt.
	int32& Last = bImpact ? LastImpact : LastBrace;
	const int32 Variant = Last == INDEX_NONE ? FMath::RandHelper(2) : 1 - Last;
	const int32 Clip = (bImpact ? 2 : 0) + Variant;
	if (!ChargeSounds.IsValidIndex(Clip) || !ChargeSounds[Clip]) { return; }
	Last = Variant;
	bImpactVoice = bImpact;
	ChargeVoiceTime = 0.f;
	ChargeVoicePitch = FMath::FRandRange(.97f, 1.025f);
	if (WarningVoice->IsPlaying()) { WarningVoice->FadeOut(.08f, 0.f); }
	ChargeVoice->SetSound(ChargeSounds[Clip]);
	ChargeVoice->SetPitchMultiplier(ChargeVoicePitch);
	ChargeVoice->SetVolumeMultiplier(bImpact ? 1.f : 1.18f);
	ChargeVoice->Play();
}

void ADawnAnimal::TickWarning(float Distance, float DeltaSeconds)
{
	if (!AnimalName.Equals(TEXT("buffalo"), ESearchCase::IgnoreCase)) { return; }

	// React at first detection, even when getting up or bolting skips Alert.
	// A quick step back across the boundary is still the same encounter.
	const bool bCanNotice = IsCalm(State) || State == EDawnAnimalState::Rising || State == EDawnAnimalState::Settling;
	if (Distance < AlertRadius && bCanNotice && !bThreatNoticed)
	{
		bThreatNoticed = true;
		TimeClear = 0.f;
		TArray<int32, TInlineAllocator<3>> Choices;
		for (int32 i = 0; i < WarningSounds.Num(); ++i)
		{
			if (WarningSounds[i] && i != LastWarning) { Choices.Add(i); }
		}
		if (!Choices.IsEmpty())
		{
			LastWarning = Choices[FMath::RandHelper(Choices.Num())];
			WarningPitch = FMath::FRandRange(.96f, 1.025f);
			WarningTime = 0.f;
			WarningVoice->SetSound(WarningSounds[LastWarning]);
			WarningVoice->SetPitchMultiplier(WarningPitch);
			WarningVoice->SetVolumeMultiplier(1.12f);
			WarningVoice->Play();
		}
	}
	else if (bThreatNoticed)
	{
		TimeClear = IsCalm(State) && Distance > AlertRadius + 100.f ? TimeClear + DeltaSeconds : 0.f;
		if (TimeClear >= 3.f) { bThreatNoticed = false; }
	}

	WarningTime += DeltaSeconds * WarningPitch;
	if (auto* Anim = Cast<UDawnBuffaloAnimInstance>(Mesh->GetAnimInstance()))
	{
		float Pulse = 0.f;
		if (WarningVoice->IsPlaying())
		{
			auto Puff = [T = WarningTime](float Start, float Peak, float End)
			{
				return FMath::SmoothStep(Start, Peak, T) * (1.f - FMath::SmoothStep(Peak, End, T));
			};
			// Snort, short grunt, and the two-part warning, in source clip time.
			if (LastWarning == 0) { Pulse = Puff(.05f, .28f, 1.12f); }
			if (LastWarning == 1) { Pulse = Puff(.02f, .21f, .64f); }
			if (LastWarning == 2) { Pulse = Puff(.04f, .27f, .91f) + .8f * Puff(1.27f, 1.61f, 1.97f); }
		}
		Anim->WarningPulse = Pulse;
		if (!IsCalm(State))
		{
			// Keep the head lowered during the rush. Only the muzzle moves.
			ChargeVoiceTime += DeltaSeconds * ChargeVoicePitch;
			const float Peak = bImpactVoice ? .28f : .64f;
			const float End = bImpactVoice ? .64f : 1.08f;
			Anim->MuzzlePitch = ChargeVoice->IsPlaying()
				? (bImpactVoice ? 3.f : 6.f) * FMath::SmoothStep(.04f, Peak, ChargeVoiceTime) *
					(1.f - FMath::SmoothStep(Peak, End, ChargeVoiceTime)) : 0.f;
		}
	}
}

void ADawnAnimal::TickIdleVoice(float DeltaSeconds)
{
	if (!IsCalm(State) || !AnimalName.Equals(TEXT("buffalo"), ESearchCase::IgnoreCase)) { return; }
	const bool bResting = State == EDawnAnimalState::Resting;
	IdleDelay -= DeltaSeconds;
	VoiceTime += DeltaSeconds * VoicePitch;
	if (IdleDelay <= 0.f && !IdleVoice->IsPlaying() && !WarningVoice->IsPlaying())
	{
		// Avoid repeating the last call or echoing a nearby animal's current take.
		const int32 Count = bResting ? Chew1 : IdleClipCount;
		TArray<int32, TInlineAllocator<IdleClipCount>> Choices;
		for (int32 Index = 0; Index < Count; ++Index)
		{
			if (Index != LastIdleSound && IdleSounds.IsValidIndex(Index) && IdleSounds[Index]) { Choices.Add(Index); }
		}
		for (TActorIterator<ADawnAnimal> Other(GetWorld()); Other; ++Other)
		{
			if (*Other != this && Other->IdleVoice->IsPlaying() && GetSquaredDistanceTo(*Other) < FMath::Square(2.f * AudibleRadius))
			{
				Choices.RemoveSingleSwap(Other->LastIdleSound);
			}
		}
		IdleDelay = bResting ? FMath::FRandRange(5.5f, 10.f) : FMath::FRandRange(3.f, 7.f);
		if (!Choices.IsEmpty())
		{
			const int32 Clip = Choices[FMath::RandHelper(Choices.Num())];
			LastIdleSound = Clip;
			VoiceTime = 0.f;
			VoicePitch = FMath::FRandRange(.96f, 1.035f);
			IdleVoice->SetSound(IdleSounds[Clip]);
			IdleVoice->SetPitchMultiplier(VoicePitch);
			IdleVoice->SetVolumeMultiplier((bResting ? .8f : 1.f) * FMath::FRandRange(.87f, 1.f));
			IdleVoice->Play();
			IdleDelay += IdleSounds[Clip]->GetDuration() / VoicePitch;
		}
	}
	if (auto* Anim = Cast<UDawnBuffaloAnimInstance>(Mesh->GetAnimInstance()))
	{
		Anim->MuzzlePitch = IdleVoice->IsPlaying() ? MuzzleDegrees(LastIdleSound, VoiceTime) : 0.f;
	}
}

void ADawnAnimal::StartPostureChange(bool bStandUp)
{
	if (!RiseAnim || RiseAnim->GetPlayLength() <= 0.f || !IdleAnim || !LyingAnim)
	{
		SetState(bStandUp ? EDawnAnimalState::Grazing : EDawnAnimalState::Resting);
		return;
	}

	const float End = RiseAnim->GetPlayLength();
	const bool bInterruptingSettle = State == EDawnAnimalState::Settling && CurrentAnim == RiseAnim;
	const float Start = bInterruptingSettle ? Mesh->GetPosition() : (bStandUp ? 0.f : End);
	PlayClip(RiseAnim, false);
	if (UAnimSingleNodeInstance* Playback = Mesh->GetSingleNodeInstance())
	{
		Playback->SetLooping(false);
		Playback->SetPlayRate(bStandUp ? 1.f : 0.78f);
		Playback->SetReverse(!bStandUp);
		Playback->SetPosition(Start, false);
		Playback->SetPlaying(true);
		SetState(bStandUp ? EDawnAnimalState::Rising : EDawnAnimalState::Settling);
	}
	else
	{
		SetState(bStandUp ? EDawnAnimalState::Grazing : EDawnAnimalState::Resting);
	}
}

bool ADawnAnimal::UpdatePosture(bool bAlert)
{
	if (State == EDawnAnimalState::Settling && bAlert)
	{
		StartPostureChange(true);
	}
	if (State == EDawnAnimalState::Rising || State == EDawnAnimalState::Settling)
	{
		if (Mesh->IsPlaying())
		{
			return true;
		}
		SetState(State == EDawnAnimalState::Rising ? EDawnAnimalState::Grazing : EDawnAnimalState::Resting);
	}
	if (bAlert && State == EDawnAnimalState::Resting)
	{
		StartPostureChange(true);
		return State == EDawnAnimalState::Rising;
	}
	return false;
}

void ADawnAnimal::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!bSteered) { YawVelocity = 0.f; }
	bSteered = false;
	if (auto* Anim = Cast<UDawnBuffaloAnimInstance>(Mesh->GetAnimInstance()))
	{
		Anim->TurnVelocity = Anim->GroundSpeed = Anim->LookYaw = 0.f;
		bWasPivoting = Anim->bPivot;
		Anim->bPivot = false;
		Anim->Brace = 0.f;
	}
	PromptText.Reset();
	if (State == EDawnAnimalState::Gone)
	{
		return;
	}
	APlayerController* PC = UGameplayStatics::GetPlayerController(this, 0);
	APawn* Player = PC ? PC->GetPawn() : nullptr;
	UDawnGatherSubsystem* Gather = GetWorld()->GetSubsystem<UDawnGatherSubsystem>();
	if (!Player || !Gather)
	{
		return;
	}
	const FVector ToPlayer = Player->GetActorLocation() - GetActorLocation();
	const float Dist = ToPlayer.Size2D();
	if (bShortBody && State != EDawnAnimalState::Charging)
	{
		// Never expand the broad collision box into a player pinned against scenery.
		const FVector Local = Body->GetComponentTransform().InverseTransformPosition(Player->GetActorLocation()).GetAbs();
		if (Local.X > NormalBodyExtent.X + Player->GetSimpleCollisionRadius() ||
			Local.Y > NormalBodyExtent.Y + Player->GetSimpleCollisionRadius())
		{
			Body->SetBoxExtent(NormalBodyExtent);
			bShortBody = false;
		}
	}
	TickWarning(Dist, DeltaSeconds);

	if (State != EDawnAnimalState::Dead && State != EDawnAnimalState::Dying &&
		State != EDawnAnimalState::Charging && State != EDawnAnimalState::Bracing &&
		(!Survival.IsValid() || !Survival->IsDying()))
	{
		// When the animal swings round or rises, its long body can sweep through the player. Ease them clear of the body.
		const FTransform BodyXf = Body->GetComponentTransform();
		const FVector Local = BodyXf.InverseTransformPositionNoScale(Player->GetActorLocation());
		const FVector Limit = Body->GetScaledBoxExtent() + FVector(State == EDawnAnimalState::Winded ? 45.f : 85.f, 30.f, 0.f);
		const bool bFinishingHit = State == EDawnAnimalState::Winded && FollowThrough > 0.f && StateClock < .4f;
		if (!bFinishingHit && FMath::Abs(Local.X) < Limit.X && FMath::Abs(Local.Y) < Limit.Y && FMath::Abs(Local.Z) < Limit.Z)
		{
			const float PushX = Limit.X - FMath::Abs(Local.X);
			const float PushY = Limit.Y - FMath::Abs(Local.Y);
			const FVector Out = PushY < PushX ? FVector(0.f, FMath::Sign(Local.Y) * PushY, 0.f) : FVector(FMath::Sign(Local.X) * PushX, 0.f, 0.f);
			Player->AddActorWorldOffset(BodyXf.TransformVectorNoScale(Out) * FMath::Min(1.f, 8.f * DeltaSeconds), true);
		}
	}

	if (State == EDawnAnimalState::Dead)
	{
		TickCollapse();
		if (ADawnBlood* Blood = ADawnBlood::Get(GetWorld()))
		{
			Blood->BeginPool(this, HarvestPoint(0.) - FVector::UpVector * 30., 78.f, 40.f);
		}
		if (CanHarvest())
		{
			if (FallenBody->GetCollisionEnabled() == ECollisionEnabled::NoCollision)
			{
				FallenBody->SetWorldLocation(HarvestPoint(0.) - FVector::UpVector * 12.);
				FallenBody->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
			}
			if (Dist < StrikeRadius + 60.f)
			{
				for (TActorIterator<ADawnCrafting> It(GetWorld()); It; ++It)
				{
					PromptText = It->HarvestPrompt(*Gather);
					if (PromptText.IsEmpty() && !It->InCloseup())
					{
						PromptText = FString::Printf(TEXT("[%s]  Harvest %s with knife"), *ActionKey.GetDisplayName().ToString(), *AnimalName);
						if (PC->WasInputKeyJustPressed(ActionKey)) { It->TryHarvest(*this); }
					}
					break;
				}
			}
		}
		return;
	}

	if (State == EDawnAnimalState::Dying)
	{
		TickDying(DeltaSeconds);
		return;
	}
	const bool bDefending = State == EDawnAnimalState::FacingThreat || State == EDawnAnimalState::Chasing || State == EDawnAnimalState::Bracing ||
		State == EDawnAnimalState::Charging;
	const ACharacter* Character = Cast<ACharacter>(Player);
	const bool bAvailable = Character && Character->GetCharacterMovement()->MovementMode != MOVE_None &&
		Survival.IsValid() && !Survival->IsDying();
	if (bDefending)
	{
		if (!bAvailable) { StartWinded(); return; }
		TickDefense(*Player, DeltaSeconds);
		if (Gather->HasSpear()) { UpdateStrikePrompt(PC, Player, Gather, Dist); }
		if (State == EDawnAnimalState::Bracing || State == EDawnAnimalState::Charging)
		{
			if (PromptText.IsEmpty()) { PromptText = TEXT("Buffalo charging!   Dodge sideways"); }
			else { PromptText = TEXT("Buffalo charging!    ") + PromptText; }
		}
		else if (State == EDawnAnimalState::Chasing || State == EDawnAnimalState::FacingThreat)
		{
			PromptText = TEXT("Buffalo pursuing you!   ") + PromptText;
		}
		return;
	}

	// Give ground on first approach, but turn on someone crowding or pursuing us.
	const bool bReachableHeight = FMath::Abs(ToPlayer.Z) < 170.f;
	const bool bInRange = Dist < FleeTriggerRadius && bReachableHeight;
	const bool bCrowded = Dist < ProvokeRadius && bReachableHeight;
	const bool bCanTurn = State == EDawnAnimalState::Alert || State == EDawnAnimalState::Winded ||
		(State == EDawnAnimalState::Fleeing && FleeTimer >= FleeRunSeconds + 0.65f);
	const bool bFollowed = bCanTurn && bInRange && GetWorld()->GetTimeSeconds() < DefendUntil;
	const bool bCornered = bCrowded && State == EDawnAnimalState::Fleeing && FleeTimer > .2f;
	if ((bFollowed || bCornered) && bAvailable && CanSeePlayer(*Player))
	{
		if (State == EDawnAnimalState::Fleeing && FleeSpeed > 45.f)
		{
			TickFlee(DeltaSeconds, true);
			UpdateStrikePrompt(PC, Player, Gather, Dist);
			return;
		}
		StartPursuit(*Player);
		return;
	}
	if (State == EDawnAnimalState::Fleeing || State == EDawnAnimalState::Stunned || State == EDawnAnimalState::Winded)
	{
		if (State == EDawnAnimalState::Fleeing) { TickFlee(DeltaSeconds); }
		else if (State == EDawnAnimalState::Stunned) { TickStun(DeltaSeconds); }
		else { TickWinded(DeltaSeconds); }
		UpdateStrikePrompt(PC, Player, Gather, Dist);
		return;
	}
	const bool bAlert = Dist < AlertRadius;
	const bool bGettingUp = State == EDawnAnimalState::Rising || State == EDawnAnimalState::Resting || State == EDawnAnimalState::Settling;
	if (UpdatePosture(bAlert))
	{
		return;
	}

	const float ClosingSpeed = -FVector::DotProduct(Player->GetVelocity(), ToPlayer.GetSafeNormal2D());
	if (bCrowded && bAvailable && CanSeePlayer(*Player))
	{
		StartPursuit(*Player);
		return;
	}
	if (bInRange && bAvailable && (bGettingUp || ClosingSpeed > 45.f || Dist < StrikeRadius || Hits > 0) && CanSeePlayer(*Player))
	{
		StartFlee(Player->GetActorLocation());
		return;
	}

	// Living: rest and graze by turns until someone comes near.
	if (bAlert)
	{
		if (State != EDawnAnimalState::Alert)
		{
			SetState(EDawnAnimalState::Alert);
		}
		// Look first. Small changes in bearing only require a head turn.
		const float TargetYaw = ToPlayer.Rotation().Yaw;
		const float Delta = FMath::FindDeltaAngleDegrees(GetActorRotation().Yaw, TargetYaw);
		const bool bTurn = FMath::Abs(Delta) > (bWasPivoting ? 3.f : 19.f);
		Steer(Delta, bTurn ? TurnRate : 0.f, DeltaSeconds);
		if (bTurn || FMath::Abs(YawVelocity) > 5.f)
		{
			PlayTurn(DeltaSeconds);
		}
		else
		{
			PlayClip(IdleAnim, true);
		}
	}
	else
	{
		if (State == EDawnAnimalState::Alert)
		{
			SetState(EDawnAnimalState::Grazing);
			StateTimer = FMath::FRandRange(10.f, 20.f);
		}
		StateTimer -= DeltaSeconds;
		if (StateTimer <= 0.f)
		{
			StartPostureChange(State == EDawnAnimalState::Resting);
			StateTimer = FMath::FRandRange(15.f, 40.f);
		}
	}

	UpdateStrikePrompt(PC, Player, Gather, Dist);
	TickIdleVoice(DeltaSeconds);
}

void ADawnAnimal::UpdateStrikePrompt(APlayerController* PC, APawn* Player, UDawnGatherSubsystem* Gather, float Dist)
{
	if (Dist < StrikeRadius)
	{
		if (!Gather->HasSpear())
		{
			PromptText = FString::Printf(TEXT("You need a spear to hunt the %s"), *AnimalName);
		}
		else if (!CanThrustFrom(Player->GetActorLocation()))
		{
			PromptText = FString::Printf(TEXT("Move closer to the %s"), *AnimalName);
		}
		else
		{
			PromptText = FString::Printf(TEXT("[%s]  Thrust the spear"), *ActionKey.GetDisplayName().ToString());
			if (PC->WasInputKeyJustPressed(ActionKey))
			{
				for (TActorIterator<ADawnCrafting> It(GetWorld()); It; ++It)
				{
					if (It->TryThrust(*this))
					{
						break;
					}
				}
			}
		}
	}
}

bool ADawnAnimal::CanThrustFrom(const FVector& PlayerLocation) const
{
	const FVector Local = Body->GetComponentTransform().InverseTransformPositionNoScale(PlayerLocation);
	const FVector Extent = Body->GetScaledBoxExtent();
	const FVector2D Gap(FMath::Max(0., FMath::Abs(Local.X) - Extent.X),
		FMath::Max(0., FMath::Abs(Local.Y) - Extent.Y));
	return Gap.SizeSquared() <= FMath::Square(ThrustReach) && FMath::Abs(Local.Z) <= Extent.Z;
}

bool ADawnAnimal::IntersectsSpear(const FVector& From, const FVector& To) const
{
	if (State == EDawnAnimalState::Dead || State == EDawnAnimalState::Gone || State == EDawnAnimalState::Dying)
	{
		return false;
	}
	const FTransform& Transform = Body->GetComponentTransform();
	const FVector Start = Transform.InverseTransformPositionNoScale(From);
	const FVector End = Transform.InverseTransformPositionNoScale(To);
	const FVector Extent = Body->GetScaledBoxExtent() + FVector(5.f);
	return FMath::LineBoxIntersection(FBox(-Extent, Extent), Start, End, End - Start);
}

void ADawnAnimal::TakeSpearHit()
{
	if (State == EDawnAnimalState::Dead || State == EDawnAnimalState::Gone || State == EDawnAnimalState::Dying)
	{
		return;
	}
	UDawnGatherSubsystem* Gather = GetWorld()->GetSubsystem<UDawnGatherSubsystem>();
	++Hits;
	if (Hits >= HitsToKill)
	{
		StartDying();
		if (Gather) { Gather->AddNote(FString::Printf(TEXT("The %s staggers and falls"), *AnimalName), FLinearColor(1.f, 0.75f, 0.5f)); }
	}
	else
	{
		if (Gather)
		{
			Gather->AddNote(FString::Printf(TEXT("The %s is stunned. Strike again!"), *AnimalName), FLinearColor(1.f, 0.55f, 0.4f));
		}
		StartStun();
	}
}

void ADawnAnimal::StartFlee(const FVector& AwayFrom)
{
	FVector Away = GetActorLocation() - AwayFrom;
	Away.Z = 0.f;
	if (Away.IsNearlyZero())
	{
		Away = -GetActorForwardVector();
	}
	// Choose a clear escape lane for the whole burst. Leave space for the shoulders
	// and for the curved first few steps when starting across the direction of travel.
	const FVector Preferred = Away.GetSafeNormal().RotateAngleAxis(FMath::FRandRange(-10.f, 10.f), FVector::UpVector);
	const FVector Start = GetActorLocation();
	const float LookAhead = RunSpeed * (FleeRunSeconds + 0.55f) + WalkSpeed * FleeWalkSeconds;
	FCollisionQueryParams Query(NAME_None, false, this);
	Query.AddIgnoredActor(UGameplayStatics::GetPlayerPawn(this, 0));
	const FCollisionShape Lane = FCollisionShape::MakeBox(FVector(25., Body->GetScaledBoxExtent().Y + 65., 52.));
	FleeDirection = Preferred;
	float BestScore = -1.f;
	for (const float Angle : {0.f, -25.f, 25.f, -50.f, 50.f, -75.f, 75.f, -100.f, 100.f})
	{
		const FVector Direction = Preferred.RotateAngleAxis(Angle, FVector::UpVector);
		const FVector End = Start + Direction * LookAhead;
		FHitResult Wall;
		GetWorld()->SweepSingleByChannel(Wall, Start, End, Direction.ToOrientationQuat(), ECC_Pawn, Lane, Query);
		const float Clearance = HasGroundAhead(Start + Direction * (LookAhead * Wall.Time)) ? Wall.Time : 0.f;
		const float Score = Clearance - FMath::Abs(Angle) * 0.003f;
		if (Score > BestScore)
		{
			FleeDirection = Direction;
			BestScore = Score;
		}
		if (Clearance >= 1.f) { break; }
	}
	DefendUntil = GetWorld()->GetTimeSeconds() + FleeRunSeconds + FleeWalkSeconds + 7.f;
	FleeTimer = FleeSpeed = 0.f;
	SetHeadPitch(0.f);
	ApplyTilt(0.f, 0.f);
	SetState(EDawnAnimalState::Fleeing);
	CurrentAnim = nullptr;
}

void ADawnAnimal::TickFlee(float DeltaSeconds, bool bBraking)
{
	FleeTimer += DeltaSeconds;
	if (FleeTimer >= FleeRunSeconds + FleeWalkSeconds || GetActorLocation().Size2D() > MaxRoamRadius)
	{
		StartWinded();
		return;
	}

	// Stateless speed profile: ease into the bolt, then ease down to a walk instead of snapping between them.
	const float RampUp = FMath::SmoothStep(0.f, 1.f, FleeTimer / 0.45f);
	const float RampDown = FMath::SmoothStep(0.f, 1.f, (FleeTimer - FleeRunSeconds) / 0.8f);
	const float Settle = FMath::SmoothStep(0.f, .38f, FleeRunSeconds + FleeWalkSeconds - FleeTimer);
	const float Target = FMath::Lerp(RunSpeed, WalkSpeed, RampDown) * FMath::Max(RampUp, 0.08f) * Settle;
	// Swing round to the escape heading, then move along the facing so the feet never skate sideways.
	const float Delta = FMath::FindDeltaAngleDegrees(GetActorRotation().Yaw, FleeDirection.Rotation().Yaw);
	const float TurnLeft = FMath::Abs(Delta);
	const float Cruise = Target * FMath::Clamp(1.f - TurnLeft / 120.f, 0.25f, 1.f);
	const float Speed = FMath::FInterpConstantTo(FleeSpeed, bBraking ? 0.f : Cruise, DeltaSeconds, 1450.f);
	FleeSpeed = 0.f;
	Steer(Delta, 132.f, DeltaSeconds);
	if (TurnLeft > 48.f)
	{
		PlayTurn(DeltaSeconds);
		// Reserve time for the first turn without restarting the burst after a swerve.
		if (FleeTimer <= DeltaSeconds) { FleeTimer = 0.f; }
		return;
	}
	{
		// Probe ahead with a sphere at chest height (clear of the ground) so trunks and rocks stop it
		// without the body box dragging on the terrain. If the way is blocked, swerve to a clear side.
		const FVector From = GetActorLocation();
		FCollisionQueryParams Probe(NAME_None, false, this);
		// The pursuer at the hindquarters isn't an obstacle in the escape lane.
		if (APawn* Pursuer = UGameplayStatics::GetPlayerPawn(this, 0);
			Pursuer && FVector::DotProduct(Pursuer->GetActorLocation() - From, GetActorForwardVector()) <= 0.)
		{
			Probe.AddIgnoredActor(Pursuer);
		}
		const auto IsBlocked = [&](const FVector& Direction)
		{
			FHitResult Blocked;
			const FVector Ahead = From + Direction * (Speed * DeltaSeconds + Body->GetScaledBoxExtent().X);
			return !HasGroundAhead(Ahead) || (GetWorld()->SweepSingleByChannel(Blocked, From, Ahead, FQuat::Identity,
				ECC_Pawn, FCollisionShape::MakeSphere(55.f), Probe) && Blocked.ImpactNormal.Z < 0.6f);
		};
		FVector Heading = GetActorForwardVector();
		if (IsBlocked(Heading))
		{
			bool bFound = false;
			for (const float Angle : {35.f, -35.f, 70.f, -70.f})
			{
				const FVector Option = FleeDirection.RotateAngleAxis(Angle, FVector::UpVector);
				if (!IsBlocked(Option))
				{
					FleeDirection = Option;
					bFound = true;
					break;
				}
			}
			if (!bFound)
			{
				StartWinded();
			}
			return;
		}
		FleeSpeed = Speed;
		PlayGait(Speed);
		SetActorLocation(From + Heading * Speed * DeltaSeconds);
	}

	FollowGround(DeltaSeconds);
}

bool ADawnAnimal::CanSeePlayer(const APawn& Player) const
{
	FCollisionQueryParams Query(NAME_None, false, this);
	Query.AddIgnoredActor(&Player);
	return !GetWorld()->LineTraceTestByChannel(GetActorLocation() + FVector::UpVector * 40.,
		Player.GetActorLocation(), ECC_Visibility, Query);
}

bool ADawnAnimal::HasChargeLane(const APawn& Player) const
{
	const FVector Extent = Body->GetScaledBoxExtent();
	const FVector Heading = GetActorForwardVector();
	const FVector Start = GetActorLocation() + Heading * Extent.X;
	const double Distance = FMath::Max(0., FVector::DotProduct(Player.GetActorLocation() - Start, Heading)
		- Player.GetSimpleCollisionRadius());
	FCollisionQueryParams Query(NAME_None, false, this);
	Query.AddIgnoredActor(&Player);
	if (GetWorld()->SweepTestByChannel(Start, Start + Heading * Distance, GetActorQuat(),
		ECC_Pawn, ChargeFront(Extent), Query))
	{
		return false;
	}
	for (double Travel = 0.; Travel < Distance; Travel += 80.)
	{
		if (!HasGroundAhead(Start + Heading * Travel)) { return false; }
	}
	return HasGroundAhead(Start + Heading * Distance);
}

bool ADawnAnimal::HasGroundAhead(const FVector& Point) const
{
	if (Point.Size2D() > MaxRoamRadius) { return false; }
	FCollisionQueryParams Query(NAME_None, false, this);
	Query.AddIgnoredActor(UGameplayStatics::GetPlayerPawn(this, 0));
	FHitResult Floor;
	return GetWorld()->LineTraceSingleByChannel(Floor, Point + FVector::UpVector * 40.,
		Point - FVector::UpVector * 165., ECC_Visibility, Query) && Floor.ImpactNormal.Z > 0.6f;
}

float ADawnAnimal::Steer(float Error, float MaxRate, float DeltaSeconds)
{
	// Keep the committed shoulder leading as the target crosses directly behind.
	if (FMath::Abs(Error) > 165.f && FMath::Abs(YawVelocity) > 25.f && Error * YawVelocity < 0.f)
	{
		Error -= FMath::Sign(Error) * 360.f;
	}
	constexpr float TurnAcceleration = 500.f;
	const float Limit = FMath::Min(MaxRate, FMath::Sqrt(2.f * TurnAcceleration * FMath::Abs(Error)));
	const float Desired = FMath::Clamp(Error * 6.f, -Limit, Limit);
	YawVelocity = FMath::FInterpConstantTo(YawVelocity, Desired, DeltaSeconds, TurnAcceleration);
	bSteered = true;
	const float Step = FMath::Clamp(YawVelocity * DeltaSeconds, -FMath::Abs(Error), FMath::Abs(Error));
	const float Yaw = GetActorRotation().Yaw + Step;
	SetActorRotation(FRotator(0., Yaw, 0.));
	if (auto* Anim = Cast<UDawnBuffaloAnimInstance>(Mesh->GetAnimInstance()))
	{
		Anim->LookYaw = FMath::Clamp(Error * .8f, -26.f, 26.f);
		Anim->TurnVelocity = Step / FMath::Max(.001f, DeltaSeconds);
	}
	return Yaw;
}

void ADawnAnimal::PlayTurn(float DeltaSeconds)
{
	// The turn-left asset twists left even when played backwards. Layer both
	// directions on the neutral, breathing stance to keep the gaze symmetric.
	PlayClip(IdleAnim ? IdleAnim.Get() : TurnAnim.Get(), true);
	const float DegreesPerSecond = FMath::Abs(YawVelocity);
	if (auto* Anim = Cast<UDawnBuffaloAnimInstance>(Mesh->GetAnimInstance()))
	{
		Anim->bPivot = true;
		// Share the step clock with the sound events, including at low frame rates.
		const float Cadence = FMath::Clamp(FMath::Abs(Anim->TurnVelocity) / 51.f, 1.14f, 2.45f);
		if (!bWasPivoting) { PreviousHoofPhase = Anim->PivotPhase = 0.f; }
		Anim->PivotPhase = FMath::Frac(Anim->PivotPhase + Cadence * DeltaSeconds);
		Anim->PivotSweep = Anim->TurnVelocity / Cadence;
		TickHooves(Anim->PivotPhase, DegreesPerSecond, false, true);
	}
}

void ADawnAnimal::SetHeadPitch(float Degrees)
{
	if (auto* Anim = Cast<UDawnBuffaloAnimInstance>(Mesh->GetAnimInstance()))
	{
		Anim->HeadPitch = Degrees;
	}
}

void ADawnAnimal::PlayGait(float Speed)
{
	if (auto* Anim = Cast<UDawnBuffaloAnimInstance>(Mesh->GetAnimInstance()))
	{
		Anim->GroundSpeed = Speed;
	}
	// Push off with a walking step. Avoid holding the airborne part of the run
	// at a fraction of its authored speed, or toggling clips at the crossover.
	const bool bRunning = Speed > (CurrentAnim == RunAnim ? 230.f : 290.f);
	const bool bChangeGait = bRunning ? CurrentAnim == WalkAnim : CurrentAnim == RunAnim;
	const float OldPhase = bChangeGait && CurrentAnim ? Mesh->GetPosition() / FMath::Max(.01f, CurrentAnim->GetPlayLength()) : 0.f;
	PlayClip(bRunning ? RunAnim.Get() : WalkAnim.Get(), true);
	if (UAnimSingleNodeInstance* Playback = Mesh->GetSingleNodeInstance())
	{
		if (bChangeGait && CurrentAnim)
		{
			// Match the leading forehoof across the walk/gallop change.
			const float Offset = Hooves[0].Run - Hooves[0].Walk;
			PreviousHoofPhase = FMath::Frac(1.f + OldPhase + (bRunning ? Offset : -Offset));
			Playback->SetPosition(PreviousHoofPhase * CurrentAnim->GetPlayLength(), false);
		}
		const float ClipSpeed = bRunning ? RunAnimSpeed : WalkAnimSpeed;
		Playback->SetPlayRate(FMath::Clamp(Speed / FMath::Max(1.f, ClipSpeed), 0.08f, 2.6f));
		if (CurrentAnim && CurrentAnim == (bRunning ? RunAnim.Get() : WalkAnim.Get()))
		{
			TickHooves(Mesh->GetPosition() / FMath::Max(.01f, CurrentAnim->GetPlayLength()), Speed, bRunning);
		}
	}
}

void ADawnAnimal::TickHooves(float Phase, float Speed, bool bRunning, bool bPivot)
{
	const float Previous = PreviousHoofPhase;
	PreviousHoofPhase = Phase;
	if (Phase == Previous || Speed < 10.f || !AnimalName.Equals(TEXT("buffalo"), ESearchCase::IgnoreCase)) { return; }
	const auto& Sounds = bRunning ? RunImpacts : WalkImpacts;
	if (Sounds.IsEmpty()) { return; }
	int32& Last = bRunning ? LastRunImpact : LastWalkImpact;
	for (int32 Foot = 0; Foot < UE_ARRAY_COUNT(Hooves); ++Foot)
	{
		// A single soft scuff per diagonal pair as the front hoof comes down.
		if (bPivot && Foot >= 2) { break; }
		const float Contact = bPivot ? (Foot == 0 ? .5f : 0.f) : (bRunning ? Hooves[Foot].Run : Hooves[Foot].Walk);
		const bool bCrossed = Phase > Previous ? Previous < Contact && Phase >= Contact
			: Previous < Contact || Phase >= Contact;
		if (!bCrossed) { continue; }
		const int32 Count = Sounds.Num();
		Last = Last == INDEX_NONE || Count == 1 ? FMath::RandHelper(Count)
			: (Last + 1 + FMath::RandHelper(Count - 1)) % Count;
		if (!Sounds[Last]) { continue; }
		// Leave the short tail at the contact point as the animal moves away.
		UAudioComponent* Voice = HoofVoices[Foot];
		Voice->SetWorldLocation(Mesh->GetSocketLocation(Hooves[Foot].Bone));
		Voice->SetSound(Sounds[Last]);
		const float Effort = FMath::Clamp(Speed / FMath::Max(1.f, RunSpeed), 0.f, 1.2f);
		const float Weight = (Foot < 2 ? 1.f : .89f) * FMath::FRandRange(.92f, 1.04f);
		Voice->SetVolumeMultiplier((bPivot ? .36f : .60f + .36f * Effort) * Weight);
		Voice->SetPitchMultiplier(FMath::FRandRange(.94f, 1.045f));
		Voice->Play();
	}
}

void ADawnAnimal::StartPursuit(const APawn& Player)
{
	DefendUntil = -1.f;
	SetHeadPitch(0.f);
	SetState(EDawnAnimalState::FacingThreat);
	LastSeenPlayer = Player.GetActorLocation();
	StateClock = LostSightSeconds = BlockedSeconds = PursuitSpeed = DetourSide = 0.f;
	PlayClip(IdleAnim, true);
}

void ADawnAnimal::TickPursuit(APawn& Player, float DeltaSeconds)
{
	const FVector Start = GetActorLocation();
	const FVector ToPlayer = Player.GetActorLocation() - Start;
	const bool bVisible = CanSeePlayer(Player);
	if (bVisible)
	{
		LastSeenPlayer = Player.GetActorLocation();
		LostSightSeconds = 0.f;
	}
	else { LostSightSeconds += DeltaSeconds; }

	const FVector Target = LastSeenPlayer - Start;
	const float Distance = Target.Size2D();
	if (StateClock >= ChaseSeconds || ToPlayer.Size2D() > ChaseEscapeRadius ||
		LostSightSeconds > 1.5f || (!bVisible && Distance < 160.f) || Start.Size2D() > MaxRoamRadius)
	{
		StartWinded();
		return;
	}

	const float Yaw = GetActorRotation().Yaw;
	const float TargetYaw = Target.Rotation().Yaw;
	const float Error = FMath::FindDeltaAngleDegrees(Yaw, TargetYaw);
	if (State == EDawnAnimalState::FacingThreat)
	{
		Steer(Error, 126.f, DeltaSeconds);
		if (FMath::Abs(Error) > 4.f) { PlayTurn(DeltaSeconds); }
		else { PlayClip(IdleAnim, true); }
		if (StateClock >= .45f && FMath::Abs(Error) < 30.f) { State = EDawnAnimalState::Chasing; }
		return;
	}

	// Track a moving target until close enough to plant the feet. Only the
	// final attack commits to a fixed heading, so a sideways dodge still works.
	constexpr float BraceRange = 420.f;
	const bool bClose = Distance <= BraceRange && FMath::Abs(Target.Z) < 170.f;
	if (bVisible && bClose && PursuitSpeed <= 65.f && FMath::Abs(Error) < 4.f && HasChargeLane(Player))
	{
		ChargeDistance = Distance + 320.f;
		ChargeTravel = 0.f;
		State = EDawnAnimalState::Bracing;
		PlayChargeVoice(false);
		StateClock = 0.f;
		PlayClip(IdleAnim, true);
		return;
	}

	const FVector Extent = Body->GetScaledBoxExtent();
	FCollisionQueryParams Probe(NAME_None, false, this);
	Probe.AddIgnoredActor(&Player);
	const FCollisionShape Shoulder = FCollisionShape::MakeSphere(Extent.Y);
	auto Clear = [&](float Angle, float Travel)
	{
		const FVector Heading = FRotator(0., Angle, 0.).Vector();
		const FVector Nose = Start + Heading * (Extent.X + Travel);
		if (!HasGroundAhead(Nose)) { return false; }
		const FVector End = Nose - Heading * Extent.Y;
		FHitResult Obstacle;
		if (!GetWorld()->SweepSingleByChannel(Obstacle, Start, End, FQuat::Identity, ECC_Pawn, Shoulder, Probe))
		{
			return true;
		}
		// A low rock already under the belly must not block every exit. Check
		// the leading edge separately so moving off it cannot bypass a wall.
		if (!Obstacle.bStartPenetrating || (Obstacle.Normal.Z < .6f && Obstacle.Normal.Dot(Heading) <= 0.))
		{
			return false;
		}
		return !GetWorld()->SweepTestByChannel(Start + Heading * Extent.X, Nose,
			Heading.ToOrientationQuat(), ECC_Pawn, ChargeFront(Extent), Probe);
	};

	// Test both sides of an obstacle. Keep the chosen side until the direct path opens.
	const float LookAhead = FMath::Clamp(Distance - Extent.X, 0.f, 100.f + PursuitSpeed * .32f);
	float Aim = TargetYaw;
	bool bClear = Clear(Aim, LookAhead);
	if (bClear) { DetourSide = 0.f; }
	else
	{
		const float Preferred = DetourSide != 0.f ? DetourSide : (Error < 0.f ? -1.f : 1.f);
		for (float Side : {Preferred, -Preferred})
		{
			for (float Offset : {25.f, 50.f, 75.f, 95.f})
			{
				if (Clear(TargetYaw + Offset * Side, LookAhead))
				{
					Aim = TargetYaw + Offset * Side;
					DetourSide = Side;
					bClear = true;
					break;
				}
			}
			if (bClear) { break; }
		}
	}

	const float Turn = FMath::FindDeltaAngleDegrees(Yaw, Aim);
	const float Rate = FMath::Lerp(130.f, 90.f, FMath::Clamp(PursuitSpeed / FMath::Max(1.f, RunSpeed), 0.f, 1.f));
	const float NewYaw = Steer(Turn, Rate, DeltaSeconds);
	const float Bend = 1.f - FMath::SmoothStep(15.f, 78.f, FMath::Abs(Turn));
	const float Away = bVisible ? FMath::Max(0.f, float(Player.GetVelocity().Dot(Target.GetSafeNormal2D()))) : 0.f;
	const float Approach = FMath::Sqrt(2.f * 850.f * FMath::Max(0.f, Distance - BraceRange));
	const float Desired = FMath::Min(RunSpeed, FMath::Max(WalkSpeed * .48f, Approach + (bClose ? 0.f : Away))) * Bend;
	PursuitSpeed = FMath::FInterpConstantTo(PursuitSpeed, Desired, DeltaSeconds, Desired > PursuitSpeed ? 890.f : 1150.f);
	const float Travel = FMath::Min(PursuitSpeed * DeltaSeconds, FMath::Max(0.f, Distance - Extent.X - 85.f));
	if (!bClear || !Clear(NewYaw, Travel))
	{
		BlockedSeconds += DeltaSeconds;
		PursuitSpeed = 0.f;
		if (BlockedSeconds > 1.25f) { StartWinded(); }
		else if (FMath::Abs(Turn) > 5.f) { PlayTurn(DeltaSeconds); }
		else { PlayClip(IdleAnim, true); }
		return;
	}
	BlockedSeconds = 0.f;
	if (Travel < .01f || PursuitSpeed < 38.f)
	{
		if (FMath::Abs(Turn) > 5.f) { PlayTurn(DeltaSeconds); }
		else { PlayClip(IdleAnim, true); }
		return;
	}
	PlayGait(PursuitSpeed);
	SetHeadPitch(10.f * Bend);
	SetActorLocation(Start + GetActorForwardVector() * Travel);
	FollowGround(DeltaSeconds);
}

void ADawnAnimal::TickDefense(APawn& Player, float DeltaSeconds)
{
	StateClock += DeltaSeconds;
	if (State == EDawnAnimalState::FacingThreat || State == EDawnAnimalState::Chasing)
	{
		TickPursuit(Player, DeltaSeconds);
		return;
	}
	if (State == EDawnAnimalState::Bracing)
	{
		if (auto* Anim = Cast<UDawnBuffaloAnimInstance>(Mesh->GetAnimInstance()))
		{
			Anim->Brace = FMath::SmoothStep(0.f, ChargeWarningSeconds * .85f, StateClock);
		}
		SetHeadPitch(FMath::Lerp(10.f, 26.f, FMath::SmoothStep(0.f, 0.55f, StateClock)));
		if (StateClock >= ChargeWarningSeconds)
		{
			// The horns curl back behind the muzzle. Let the swept head test
			// handle contact in front of the shoulders during the run.
			FVector ShoulderExtent = NormalBodyExtent;
			ShoulderExtent.X = FMath::Max(1., ShoulderExtent.X - 40.);
			Body->SetBoxExtent(ShoulderExtent);
			bShortBody = true;
			State = EDawnAnimalState::Charging;
			StateClock = 0.f;
		}
		return;
	}

	const float Remaining = ChargeDistance - ChargeTravel;
	if (Remaining <= 1.f || StateClock > 3.f)
	{
		StartWinded();
		return;
	}
	const float Acceleration = FMath::SmoothStep(0.f, 0.42f, StateClock);
	const float Brake = FMath::SmoothStep(0.f, 210.f, Remaining);
	const float Speed = FMath::Min(FMath::Lerp(38.f, RunSpeed * 1.18f, Acceleration),
		FMath::Sqrt(2.f * 1250.f * Remaining));
	const float Step = FMath::Min(Remaining, Speed * DeltaSeconds);
	const FVector Heading = GetActorForwardVector();
	const FVector Start = GetActorLocation();
	const FVector End = Start + Heading * Step;
	const FVector Extent = NormalBodyExtent * Body->GetComponentScale().GetAbs();
	const float Offset = (Player.GetActorLocation() - Start).Dot(GetActorRightVector());
	const float Dip = FMath::SmoothStep(10.f, 36.f, FMath::Abs(Offset)) * FMath::SmoothStep(0.f, .34f, StateClock);
	if (auto* Anim = Cast<UDawnBuffaloAnimInstance>(Mesh->GetAnimInstance()))
	{
		// Present the near horn without steering the committed charge at a dodging player.
		Anim->LookYaw = -FMath::Sign(Offset) * Dip * 15.f;
	}
	if (!HasGroundAhead(End + Heading * Extent.X))
	{
		StartWinded();
		return;
	}

	// Sweep the front of the moving animal, including the head beyond the body box.
	// A blocking trunk or another animal stops the run before any damage is dealt.
	const FVector Nose = Heading * Extent.X;
	const FCollisionShape Front = ChargeFront(Extent);
	FHitResult Hit;
	FCollisionQueryParams Query(NAME_None, false, this);
	Query.AddIgnoredActor(&Player);
	const bool bObstacle = GetWorld()->SweepSingleByChannel(Hit, Start + Nose, End + Nose, GetActorQuat(), ECC_Pawn, Front, Query);
	const FVector Contact = Nose - Heading * (36. * Dip);
	FHitResult PlayerHit;
	FCollisionQueryParams PlayerQuery(NAME_None, false, this);
	const bool bPlayerHit = GetWorld()->SweepSingleByChannel(PlayerHit, Start + Contact, End + Contact,
		GetActorQuat(), ECC_Pawn, Front, PlayerQuery) && PlayerHit.GetActor() == &Player &&
		(!bObstacle || PlayerHit.Time < Hit.Time);
	if (bObstacle || bPlayerHit)
	{
		if (bPlayerHit) { Hit = PlayerHit; }
		SetActorLocation(Start + Heading * (Step * Hit.Time));
		FollowGround(DeltaSeconds);
		if (Hit.GetActor() == &Player && CanSeePlayer(Player))
		{
			Survival->ApplyBuffaloImpact(*CastChecked<ACharacter>(&Player), Heading, Speed, Offset, ChargeDamage);
			PlayChargeVoice(true);
			StartWinded(true);
			ContactSide = Dip * FMath::Sign(Offset);
			FollowThrough = FMath::Clamp(Speed * .035f, 4.f, 26.f);
			SetHeadPitch(24.f + Dip * 20.f);
			return;
		}
		StartWinded();
		return;
	}
	ChargeTravel += Step;
	PlayGait(Speed);
	SetHeadPitch((FMath::Lerp(26.f, 20.f, Acceleration) + 21.f * Dip) * Brake);
	SetActorLocation(End);
	FollowGround(DeltaSeconds);
}

FVector ADawnAnimal::HarvestPoint(double Side) const
{
	const FName Spine(TEXT("bip01_spine1"));
	const FVector Torso = Mesh->DoesSocketExist(Spine) ? Mesh->GetSocketLocation(Spine) : GetActorLocation() - FVector::UpVector * 32.;
	// The fall rolls the buffalo onto its side. These two surface offsets are measured
	// from the animated rib cage on the finished pose, in mesh-centimetres.
	const double Lateral = Side > 0. ? 52. : (Side < 0. ? -34. : 0.);
	const double Height = Side > 0. ? 35. : (Side < 0. ? 27. : 13.);
	const FVector Scale = Mesh->GetComponentScale().GetAbs();
	return Torso + GetActorRightVector() * (Lateral * Scale.X) + FVector::UpVector * (Height * Scale.Z);
}

bool ADawnAnimal::CanHarvest() const
{
	return State == EDawnAnimalState::Dead && (!DieAnim || !Mesh->IsPlaying());
}

FTransform ADawnAnimal::CutSurface(double Side) const
{
	const FVector Normal = (GetActorRightVector() * Side + FVector::UpVector).GetSafeNormal();
	return FTransform(FRotationMatrix::MakeFromZX(Normal, GetActorForwardVector()).ToQuat(), HarvestPoint(Side));
}

void ADawnAnimal::RevealCut(double Side, float Amount)
{
	FTransform Cut = CutSurface(Side);
	Cut.SetScale3D(FVector(0.84 * Amount, 0.48 * Amount, 0.16));
	CutMark->SetWorldTransform(Cut);
	CutMark->SetVisibility(Amount > 0.04f);
	CutMark->SetOverlayMaterial(ADawnBlood::BloodMaterial(this));
	if (Amount > 0.35f && Amount < 0.999f && FMath::FRand() < 0.12f)
	{
		if (ADawnBlood* Blood = ADawnBlood::Get(GetWorld()))
		{
			const FVector Spread = Cut.GetRotation().GetRightVector() * FMath::FRandRange(-14., 14.) + Cut.GetRotation().GetForwardVector() * FMath::FRandRange(-8., 8.);
			Blood->AddDrip(this, Cut.GetLocation() + Spread, GetActorRightVector() * Side * FMath::FRandRange(8., 30.));
		}
	}
}

bool ADawnAnimal::CompleteHarvest()
{
	UDawnGatherSubsystem* Gather = GetWorld()->GetSubsystem<UDawnGatherSubsystem>();
	if (!Gather || !Gather->HasKnife() || !CanHarvest()) { return false; }
	State = EDawnAnimalState::Gone;
	Gather->AddMeat(MeatYield);
	Gather->AddNote(FString::Printf(TEXT("Harvested %d pieces of raw meat"), MeatYield), FLinearColor(1.f, 0.78f, 0.65f));
	GetWorldTimerManager().SetTimer(RespawnTimer, this, &ADawnAnimal::Respawn, RespawnSeconds, false);
	return true;
}

void ADawnAnimal::Respawn()
{
	bLandingPending = false;
	DeathVoice->Stop();
	LandingAudio->Stop();
	Hits = 0;
	bThreatNoticed = false;
	TimeClear = 0.f;
	DefendUntil = -1.f;
	CutMark->SetOverlayMaterial(nullptr);
	if (ADawnBlood* Blood = ADawnBlood::Get(GetWorld())) { Blood->ClearFor(this); }
	CutMark->SetVisibility(false);
	FallenBody->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Body->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	CurrentAnim = nullptr;
	SetActorLocation(HomeLocation);
	SetActorRotation(HomeRotation);
	SetActorHiddenInGame(false);
	SetActorEnableCollision(true);
	SetState(EDawnAnimalState::Resting);
	StateTimer = FMath::FRandRange(15.f, 40.f);
}

void ADawnAnimal::ApplyTilt(float Nose, float Lean)
{
	// The mesh is yawed by MeshYawOffset, so its local X axis is the actor's side-to-side axis (roll = nose up/down)
	// and its local Y axis is the actor's forward axis (pitch = lean left/right).
	Mesh->SetRelativeRotation(FRotator(Lean, MeshYawOffset, Nose * NoseTiltSign));
}

void ADawnAnimal::FollowGround(float DeltaSeconds)
{
	const FVector Location = GetActorLocation();
	FCollisionQueryParams Params(NAME_None, false, this);
	Params.AddIgnoredActor(UGameplayStatics::GetPlayerPawn(this, 0));
	// Sample the support area under the four legs. A stone under the belly
	// or a single hoof must not lift the other three feet into the air.
	const FVector Front = GetActorForwardVector() * (Body->GetScaledBoxExtent().X * 0.6);
	const FVector Side = GetActorRightVector() * (Body->GetScaledBoxExtent().Y * 0.6);
	TArray<double, TInlineAllocator<5>> Heights;
	double MinFloor = TNumericLimits<double>::Max();
	double MaxFloor = TNumericLimits<double>::Lowest();
	for (const FVector& Offset : {Front + Side, Front - Side, -Front + Side, -Front - Side, FVector::ZeroVector})
	{
		FHitResult Hit;
		const FVector Point = Location + Offset;
		if (GetWorld()->LineTraceSingleByChannel(Hit, Point + FVector::UpVector * 40., Point - FVector::UpVector * 165.,
			ECC_Visibility, Params) && Hit.ImpactNormal.Z > 0.6f)
		{
			// Project each footprint's surface back to the body centre. On a
			// hillside this accounts for the slope between front and hind feet.
			const FVector Normal = Hit.ImpactNormal;
			MinFloor = FMath::Min(MinFloor, Hit.ImpactPoint.Z);
			MaxFloor = FMath::Max(MaxFloor, Hit.ImpactPoint.Z);
			const double Slope = FVector::DotProduct(Offset, Normal) / Normal.Z;
			Heights.Add(Hit.ImpactPoint.Z + FMath::Clamp(Slope, -25., 25.));
		}
	}
	if (Heights.Num() < 3) { LastGroundTarget.Reset(); return; }
	Heights.Sort();
	// A rock may span the centre and both hind feet. Prefer the lower pair
	// when they agree on a separate patch of ground beneath the animal.
	const double Median = Heights[(Heights.Num() - 1) / 2];
	const bool bLowPair = Heights[1] - Heights[0] < 5. && Median - Heights[1] > 6.;
	// A rock face can project below the actual floor on the far side.
	const double TargetZ = FMath::Clamp(bLowPair ? Heights[1] : Median, MinFloor, MaxFloor) + 80.;
	// When the feet straddle different surfaces, require support for a rise
	// on two consecutive frames. Continuous slopes still track immediately.
	const double SupportedZ = Heights.Last() - Heights[0] > 5. && TargetZ > Location.Z
		? FMath::Clamp(LastGroundTarget.Get(Location.Z), Location.Z, TargetZ) : TargetZ;
	LastGroundTarget = TargetZ;
	const double Rise = FMath::Clamp(SupportedZ - Location.Z, -150. * DeltaSeconds, 150. * DeltaSeconds);
	SetActorLocation(Location + FVector::UpVector * Rise);
}

void ADawnAnimal::PlayInjuryVoice()
{
	if (!AnimalName.Equals(TEXT("buffalo"), ESearchCase::IgnoreCase)) { return; }
	// Use every available cry once before reshuffling, even in longer hunts.
	if (RemainingInjuries.IsEmpty())
	{
		for (int32 Index = 0; Index < InjurySounds.Num(); ++Index)
		{
			if (InjurySounds[Index]) { RemainingInjuries.Add(Index); }
		}
		if (RemainingInjuries.IsEmpty()) { return; }
	}
	int32 Pick = FMath::RandHelper(RemainingInjuries.Num());
	if (RemainingInjuries.Num() > 1 && RemainingInjuries[Pick] == LastInjury)
	{
		Pick = (Pick + 1) % RemainingInjuries.Num();
	}
	LastInjury = RemainingInjuries[Pick];
	RemainingInjuries.RemoveAtSwap(Pick);
	InjuryPitch = FMath::FRandRange(.98f, 1.025f);
	InjuryVoice->SetSound(InjurySounds[LastInjury]);
	InjuryVoice->SetPitchMultiplier(InjuryPitch);
	InjuryVoice->SetVolumeMultiplier(1.06f);
	InjuryVoice->Play();
}

void ADawnAnimal::StartStun()
{
	SetHeadPitch(0.f);
	SetState(EDawnAnimalState::Stunned);
	StateClock = 0.f;
	PlayInjuryVoice();
	PlayClip(IdleAnim, true);
}

void ADawnAnimal::TickStun(float DeltaSeconds)
{
	StateClock += DeltaSeconds;
	if (InjuryVoice->IsPlaying() && InjurySounds.IsValidIndex(LastInjury))
	{
		// The short grunt peaks early. The deeper bellow swells near its end.
		const float T = StateClock * InjuryPitch;
		const float Peak = LastInjury == 0 ? .46f : (LastInjury == 1 ? 1.14f : .73f);
		const float End = InjurySounds[LastInjury]->GetDuration() - .05f;
		const float Open = FMath::SmoothStep(.02f, .19f, T) * (.6f + .4f * FMath::SmoothStep(.19f, Peak, T)) *
			(1.f - FMath::SmoothStep(Peak, End, T));
		if (auto* Anim = Cast<UDawnBuffaloAnimInstance>(Mesh->GetAnimInstance())) { Anim->MuzzlePitch = 8.f * Open; }
	}
	// Head thrown up by the blow, then a swaying daze that fades.
	const float Fade = FMath::Clamp(1.f - StateClock / StunSeconds, 0.f, 1.f);
	const float Kick = FMath::Clamp(1.f - StateClock / 0.35f, 0.f, 1.f);
	ApplyTilt(-9.f * Kick + 3.f * Fade, 7.f * Fade * FMath::Sin(StateClock * 9.f));
	if (StateClock >= StunSeconds)
	{
		const APlayerController* PC = UGameplayStatics::GetPlayerController(this, 0);
		if (PC && PC->GetPawn())
		{
			APawn& Player = *PC->GetPawn();
			ApplyTilt(0.f, 0.f);
			if (FVector::Dist2D(GetActorLocation(), Player.GetActorLocation()) < ChaseEscapeRadius && CanSeePlayer(Player))
			{
				StartPursuit(Player);
			}
			else { StartFlee(Player.GetActorLocation()); }
		}
		else
		{
			StartWinded();
		}
	}
}

void ADawnAnimal::StartWinded(bool bContact)
{
	FollowThrough = ContactSide = 0.f;
	ApplyTilt(0.f, 0.f);
	SetHeadPitch(9.f);
	State = EDawnAnimalState::Winded;
	StateClock = 0.f;
	if (bContact) { return; }
	CurrentAnim = nullptr;
	PlayClip(IdleAnim, true);
}

void ADawnAnimal::TickWinded(float DeltaSeconds)
{
	const float Previous = StateClock;
	StateClock += DeltaSeconds;
	if (FollowThrough > 0.f && Previous < .66f)
	{
		// One short checked step after contact. Do not drive the player into a wall
		// or re-enter the charge/damage path while finishing the movement.
		const auto Advance = [](float T) { return 1.f - FMath::Square(1.f - FMath::Clamp(T / .23f, 0.f, 1.f)); };
		const float Travel = FollowThrough * (Advance(StateClock) - Advance(Previous));
		if (Travel > 0.f)
		{
			const FVector Extent = NormalBodyExtent * Body->GetComponentScale().GetAbs();
			const FVector Front = GetActorLocation() + GetActorForwardVector() * Extent.X;
			const FVector Contact = Front - GetActorForwardVector() * (36. * FMath::Abs(ContactSide));
			const FVector Delta = GetActorForwardVector() * Travel;
			FCollisionQueryParams Query(NAME_None, false, this);
			FHitResult Hit;
			FCollisionQueryParams Scenery(NAME_None, false, this);
			Scenery.AddIgnoredActor(UGameplayStatics::GetPlayerPawn(this, 0));
			if (HasGroundAhead(Front + Delta) && !GetWorld()->SweepTestByChannel(Front, Front + Delta,
				GetActorQuat(), ECC_Pawn, ChargeFront(Extent), Scenery))
			{
				GetWorld()->SweepSingleByChannel(Hit, Contact, Contact + Delta, GetActorQuat(), ECC_Pawn, ChargeFront(Extent), Query);
				SetActorLocation(GetActorLocation() + Delta * Hit.Time);
				PlayGait(Travel * Hit.Time / FMath::Max(.001f, DeltaSeconds));
				FollowGround(DeltaSeconds);
			}
		}
		if (StateClock >= .23f) { PlayClip(IdleAnim, true); }
		const float Lift = FMath::SmoothStep(.035f, .23f, StateClock);
		const float Settle = FMath::SmoothStep(.23f, .64f, StateClock);
		SetHeadPitch(FMath::Lerp(FMath::Lerp(24.f + 20.f * FMath::Abs(ContactSide), -8.f, Lift), 10.f, Settle));
		if (auto* Anim = Cast<UDawnBuffaloAnimInstance>(Mesh->GetAnimInstance()))
		{
			Anim->LookYaw = ContactSide * FMath::Lerp(-15.f, 10.f, Lift) * (1.f - Settle);
			Anim->Brace = .88f * (1.f - FMath::SmoothStep(.07f, .4f, StateClock));
		}
		return;
	}
	SetHeadPitch((10.f + 2.5f * FMath::Sin(StateClock * 5.f)) *
		(1.f - FMath::SmoothStep(WindedSeconds - 0.6f, WindedSeconds, StateClock)));
	if (StateClock >= WindedSeconds)
	{
		ApplyTilt(0.f, 0.f);
		SetState(EDawnAnimalState::Alert);
	}
}

void ADawnAnimal::StartDying()
{
	SetHeadPitch(0.f);
	DyingSpeed = State == EDawnAnimalState::Chasing ? PursuitSpeed * .6f :
		(State == EDawnAnimalState::Fleeing || State == EDawnAnimalState::Charging) ? RunSpeed * 0.6f : 150.f;
	SetState(EDawnAnimalState::Dying);
	bLandingPending = AnimalName.Equals(TEXT("buffalo"), ESearchCase::IgnoreCase);
	if (bLandingPending && !DyingSounds.IsEmpty())
	{
		const int32 Count = DyingSounds.Num();
		LastGroan = LastGroan == INDEX_NONE || Count == 1 ? FMath::RandHelper(Count)
			: (LastGroan + 1 + FMath::RandHelper(Count - 1)) % Count;
		DeathVoice->SetSound(DyingSounds[LastGroan]);
		DeathVoice->SetPitchMultiplier(FMath::FRandRange(.99f, 1.03f));
		DeathVoice->Play();
	}
	StateClock = 0.f;
	CurrentAnim = nullptr;
	PlayClip(WalkAnim ? WalkAnim.Get() : IdleAnim.Get(), true);
}

void ADawnAnimal::TickDying(float DeltaSeconds)
{
	StateClock += DeltaSeconds;
	const float T = FMath::Clamp(StateClock / DyingStumbleSeconds, 0.f, 1.f);
	// Momentum carries it forward while the legs give way: slowing, head drooping, swaying harder.
	const float Speed = DyingSpeed * (1.f - T) * (1.f - T);
	if (UAnimSingleNodeInstance* Playback = Mesh->GetSingleNodeInstance())
	{
		Playback->SetPlayRate(FMath::Clamp(Speed / FMath::Max(1.f, WalkAnimSpeed), 0.15f, 2.5f));
	}
	// Carry the head droop through the transition instead of resetting a tilted body.
	if (bLandingPending)
	{
		const float Balance = 1.f - FMath::SmoothStep(.48f, 1.f, T);
		ApplyTilt((-4.f + 13.f * T * T) * Balance, 7.f * T * FMath::Sin(StateClock * 11.f) * Balance);
		SetHeadPitch(25.f * FMath::SmoothStep(.13f, .96f, T));
		if (auto* Anim = Cast<UDawnBuffaloAnimInstance>(Mesh->GetAnimInstance()))
		{
			Anim->MuzzlePitch = 6.f * FMath::SmoothStep(0.f, .16f, T) * (1.f - FMath::SmoothStep(.55f, 1.f, T));
		}
	}
	else { ApplyTilt(-4.f + 22.f * T * T, 9.f * T * FMath::Sin(StateClock * 11.f)); }
	const FVector From = GetActorLocation();
	FCollisionQueryParams Probe(NAME_None, false, this);
	FHitResult Blocked;
	const FVector Step = GetActorForwardVector() * Speed * DeltaSeconds;
	if (!GetWorld()->SweepSingleByChannel(Blocked, From, From + Step + GetActorForwardVector() * 40.f, FQuat::Identity,
		ECC_Pawn, FCollisionShape::MakeSphere(55.f), Probe) || Blocked.ImpactNormal.Z >= 0.6f)
	{
		SetActorLocation(From + Step);
	}
	FollowGround(DeltaSeconds);
	if (StateClock >= DyingStumbleSeconds)
	{
		ApplyTilt(0.f, 0.f);
		SetState(EDawnAnimalState::Dead);
		Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	}
}

void ADawnAnimal::TickCollapse()
{
	// Dead starts the fall clip. The rib cage lands about 0.92 s into its 1.35 s duration.
	if (!bLandingPending) { return; }
	const bool bFalling = DieAnim && Mesh->IsPlaying();
	const float Phase = bFalling ? Mesh->GetPosition() / FMath::Max(.01f, DieAnim->GetPlayLength()) : 1.f;
	SetHeadPitch(25.f * (1.f - FMath::SmoothStep(.31f, .65f, Phase)));
	if (Phase < .65f) { return; }
	bLandingPending = false;
	LandingAudio->SetPitchMultiplier(FMath::FRandRange(.94f, 1.04f));
	LandingAudio->Play();
	if (!LastBreaths.IsEmpty())
	{
		DeathVoice->SetSound(LastBreaths[FMath::RandHelper(LastBreaths.Num())]);
		DeathVoice->SetPitchMultiplier(FMath::FRandRange(.99f, 1.04f));
		DeathVoice->Play();
	}
}

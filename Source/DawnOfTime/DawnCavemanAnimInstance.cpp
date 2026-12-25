// The Dawn of Time. Copyright (c) 2026 Joseph Sack.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "DawnCavemanAnimInstance.h"
#include "DawnCarryGrip.h"
#include "Animation/AnimInstanceProxy.h"
#include "Animation/AnimMontage.h"
#include "AnimationRuntime.h"
#include "TwoBoneIK.h"
#include "AnimNodes/AnimNode_RetargetPoseFromMesh.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "UObject/ConstructorHelpers.h"
#include "HAL/IConsoleManager.h"

namespace
{
	// SW_HitVoice1..6. Smoothed levels in 40 ms windows, in percent.
	// Keep a short tail of silence so the lips settle after each recording.
	void PoseImpactVoice(FPoseContext& Output, int32 Take, float Age)
	{
		static constexpr uint8 Levels[6][38] = {
			{0, 75, 100, 100, 98, 78, 60, 41, 17, 4, 0},
			{0, 40, 80, 100, 93, 74, 38, 25, 24, 26, 21, 12, 4, 0},
			{0, 45, 85, 100, 100, 99, 86, 87, 83, 88, 91, 96, 100, 100, 96, 81, 56, 20, 2, 0},
			{0, 31, 61, 94, 100, 100, 100, 100, 100, 95, 97, 93, 78, 61, 51, 48, 54, 55, 37, 26, 12, 2, 0},
			{0, 19, 44, 83, 92, 76, 84, 84, 70, 72, 65, 59, 63, 68, 77, 87, 89, 96, 100, 100, 95, 70, 35, 11, 1, 0},
			{0, 26, 55, 74, 82, 87, 88, 97, 95, 100, 100, 100, 100, 65, 54, 66, 86, 93, 87, 86, 87, 86, 72, 74, 80, 88, 90, 92, 100, 100, 87, 71, 64, 50, 24, 4, 0, 0},
		};
		if (Take < 0 || Take >= UE_ARRAY_COUNT(Levels) || Age < 0.f || Age >= 1.52f) { return; }
		const float Sample = Age * 25.f;
		const int32 I = FMath::FloorToInt(Sample);
		if (I + 1 >= UE_ARRAY_COUNT(Levels[0])) { return; }
		const float Voice = .01f * FMath::Lerp(float(Levels[Take][I]), float(Levels[Take][I + 1]), Sample - I);
		const float Jaw = Voice * (Take < 2 ? .37f : (Take < 4 ? .60f : .72f));
		const float Flinch = FMath::SmoothStep(0.f, .064f, Age) * (1.f - FMath::SmoothStep(.1f, .275f, Age));
		const float Strain = FMath::Max(.85f * Voice, Flinch);
		Output.Curve.Set(TEXT("CTRL_expressions_jawOpen"), Jaw);
		const auto Pair = [&Output](FName Left, FName Right, float Value)
		{
			Output.Curve.Set(Left, Value);
			Output.Curve.Set(Right, Value * .96f);
		};
		Pair(TEXT("CTRL_expressions_eyeBlinkL"), TEXT("CTRL_expressions_eyeBlinkR"), .87f * Flinch + .1f * Voice);
		Pair(TEXT("CTRL_expressions_eyeCheekRaiseL"), TEXT("CTRL_expressions_eyeCheekRaiseR"), .55f * Strain);
		Pair(TEXT("CTRL_expressions_browDownL"), TEXT("CTRL_expressions_browDownR"), .61f * Strain);
		Pair(TEXT("CTRL_expressions_noseWrinkleL"), TEXT("CTRL_expressions_noseWrinkleR"), .39f * Strain);
		Pair(TEXT("CTRL_expressions_mouthStretchL"), TEXT("CTRL_expressions_mouthStretchR"), .33f * Voice);
		Pair(TEXT("CTRL_expressions_mouthUpperLipRaiseL"), TEXT("CTRL_expressions_mouthUpperLipRaiseR"), .46f * Strain);
		Pair(TEXT("CTRL_expressions_mouthLowerLipDepressL"), TEXT("CTRL_expressions_mouthLowerLipDepressR"), .35f * Jaw);
	}

	// SW_IgnitionCry: the intake peaks at 0.10 s, the vowel starts at 0.24 s
	// and the last breath fades by 1.76 s. The face copies these curves into RigLogic.
	void PoseIgnitionCry(FPoseContext& Output, float Time, FCompactPoseBoneIndex Neck, const FVector& Right)
	{
		if (Time < 0.f || Time >= 1.91f) { return; }
		auto Pulse = [Time](float Start, float Peak, float Hold, float End)
		{
			return FMath::SmoothStep(Start, Peak, Time) * (1.f - FMath::SmoothStep(Hold, End, Time));
		};
		const float Gasp = Pulse(0.f, .095f, .12f, .285f);
		const float Cry = Pulse(.155f, .36f, 1.18f, 1.85f);
		const float Strain = Pulse(.07f, .31f, 1.27f, 1.91f);
		const float Release = Pulse(1.32f, 1.52f, 1.56f, 1.76f);
		const float Jaw = .29f * Gasp + .78f * Cry + .095f * Pulse(.26f,.42f,.48f,.67f)
			+ .055f * Pulse(.62f,.75f,.82f,1.12f) + .16f * Release;
		const float Blink = .85f * Pulse(.12f,.29f,.43f,.72f) + .31f * Pulse(.52f,.71f,1.18f,1.63f)
			+ .25f * Release;
		Output.Curve.Set(TEXT("CTRL_expressions_jawOpen"), Jaw);
		auto Pair = [&Output](FName Left, FName Right, float Value)
		{
			Output.Curve.Set(Left, Value);
			Output.Curve.Set(Right, Value * .94f);
		};
		Pair(TEXT("CTRL_expressions_mouthStretchL"), TEXT("CTRL_expressions_mouthStretchR"), .46f * Cry);
		Pair(TEXT("CTRL_expressions_mouthUpperLipRaiseL"), TEXT("CTRL_expressions_mouthUpperLipRaiseR"), .60f * Strain + .10f * Cry);
		Pair(TEXT("CTRL_expressions_mouthLowerLipDepressL"), TEXT("CTRL_expressions_mouthLowerLipDepressR"), .31f * Jaw);
		Pair(TEXT("CTRL_expressions_browDownL"), TEXT("CTRL_expressions_browDownR"), .58f * Strain);
		Pair(TEXT("CTRL_expressions_browRaiseInL"), TEXT("CTRL_expressions_browRaiseInR"), .32f * Gasp + .46f * Cry);
		Pair(TEXT("CTRL_expressions_eyeBlinkL"), TEXT("CTRL_expressions_eyeBlinkR"), Blink);
		Pair(TEXT("CTRL_expressions_eyeCheekRaiseL"), TEXT("CTRL_expressions_eyeCheekRaiseR"), .59f * Strain);
		Pair(TEXT("CTRL_expressions_noseWrinkleL"), TEXT("CTRL_expressions_noseWrinkleR"), .46f * Strain);
		if (Neck.IsValid())
		{
			// Let the chin lift with the voiced breath and settle before the lips close.
			const float Lift = 5.f * Cry + 3.f * Pulse(.14f, .38f, .48f, .91f) - 1.8f * Release;
			FCSPose<FCompactPose> Component;
			Component.InitPose(Output.Pose);
			const FQuat Parent = Component.GetComponentSpaceTransform(Output.Pose.GetParentBoneIndex(Neck)).GetRotation();
			const FQuat Tilt(Parent.UnrotateVector(Right), FMath::DegreesToRadians(-Lift));
			Output.Pose[Neck].SetRotation((Tilt * Output.Pose[Neck].GetRotation()).GetNormalized());
		}
	}

	// Live tuning for the spear grip (set from the console while playing).
	TAutoConsoleVariable<float> CVarHandCurl(TEXT("dawn.hand.curl"), 1.f, TEXT("Scale of the finger curl angles around the spear."));
	TAutoConsoleVariable<float> CVarLeftCurlSign(TEXT("dawn.hand.leftcurlsign"), 1.f, TEXT("1 or -1: curl direction of the left hand."));
	TAutoConsoleVariable<float> CVarRightCurlSign(TEXT("dawn.hand.rightcurlsign"), 1.f, TEXT("1 or -1: curl direction of the right hand."));
	TAutoConsoleVariable<float> CVarHandSpread(TEXT("dawn.hand.spread"), 0.f, TEXT("Degrees to close the fingers toward the middle finger."));
	TAutoConsoleVariable<float> CVarHandSpreadSign(TEXT("dawn.hand.spreadsign"), 1.f, TEXT("1 or -1: direction of the finger closing."));
	TAutoConsoleVariable<float> CVarElbowOut(TEXT("dawn.carry.elbowout"), 12.f, TEXT("How far the elbow swings out to the side when carrying (cm)."));
	TAutoConsoleVariable<float> CVarElbowDown(TEXT("dawn.carry.elbowdown"), 40.f, TEXT("How far the elbow hangs below the shoulder when carrying (cm)."));
	TAutoConsoleVariable<FString> CVarHandThumb(TEXT("dawn.hand.thumb"), TEXT(""),
		TEXT("Optional pitch yaw roll for each thumb joint in degrees. Empty uses the default grip."));
	constexpr float GripCurl[][3] = {{37.f, 58.f, 24.f}, {41.f, 62.f, 27.f}, {45.f, 64.f, 29.f}, {49.f, 65.f, 31.f}};

	// Index, middle, ring and pinky. The final two joints bring the fingertips around the shaft.
	constexpr float StickCurlExtra[][3] = {{0.f, 0.f, 0.f}, {28.f, 20.f, 18.f}, {21.f, 14.f, 12.f}, {1.f, 3.f, 5.f}};
	constexpr float CarryCurlExtra[][3] = {{4.f, 16.f, 21.f}, {3.f, 12.f, 15.f}, {-4.f, 9.f, 8.f}, {-7.f, 11.f, 10.f}};

	class FCavemanAnimProxy final : public FAnimInstanceProxy
	{
		enum class EGripRoll { Fixed, FollowForearm, TwoHandSpear, Firewood };
	public:
		FCavemanAnimProxy(UAnimInstance& Instance, UIKRetargeter* Retargeter)
			: FAnimInstanceProxy(&Instance)
		{
			Retarget.RetargetFrom = ERetargetSourceMode::CustomSkeletalMeshComponent;
			Retarget.IKRetargeterAsset = Retargeter;
		}

		virtual void PreUpdate(UAnimInstance* Instance, float DeltaSeconds) override
		{
			FAnimInstanceProxy::PreUpdate(Instance, DeltaSeconds);
			Retarget.PreUpdate(Instance);
			const UDawnCavemanAnimInstance* Body = CastChecked<UDawnCavemanAnimInstance>(Instance);
			const ACharacter* Character = Cast<ACharacter>(Instance->TryGetPawnOwner());
			ImpactAge = Character ? Character->GetWorld()->GetTimeSeconds() - Body->GetImpactTime() : 1.f;
			ReactionTake = Body->GetReactionTake();
			CryAge = Character ? Character->GetWorld()->GetAudioTimeSeconds() - Body->GetReactionTime() : -1.f;
			if (ReactionTake == INDEX_NONE && CryAge >= 0.f && CryAge < 1.91f)
			{
				CryRight = Instance->GetSkelMeshComponent()->GetComponentTransform().InverseTransformVectorNoScale(
					Character->GetActorRightVector());
			}
			if (ImpactAge < 0.82f)
			{
				const FTransform& MeshWorld = Instance->GetSkelMeshComponent()->GetComponentTransform();
				ImpactStrength = Body->GetImpactStrength();
				ImpactTravel = FMath::Max(0., (Character->GetActorLocation() - Body->GetImpactOrigin()).Dot(Body->GetImpactDirection()));
				ImpactTwist = Body->GetImpactTwist();
				ImpactDirection = MeshWorld.InverseTransformVectorNoScale(Body->GetImpactDirection());
				ImpactRight = MeshWorld.InverseTransformVectorNoScale(Character->GetActorRightVector());
				ImpactAxis = MeshWorld.InverseTransformVectorNoScale(
					FVector::CrossProduct(FVector::UpVector, Body->GetImpactDirection()));
			}
			const UCharacterMovementComponent* Movement = Character ? Character->GetCharacterMovement() : nullptr;
			bGroundStride = Movement && Movement->IsMovingOnGround() && Movement->CurrentFloor.IsWalkableFloor();
			if (bGroundStride)
			{
				StrideWorld = Instance->GetSkelMeshComponent()->GetComponentTransform();
				StrideVelocity = Character->GetVelocity();
				StrideRight = Character->GetActorRightVector();
				bStrideInput = !Movement->GetCurrentAcceleration().IsNearlyZero();
				bBrakingStride = Movement->GetCurrentAcceleration().IsNearlyZero() &&
					(bBrakingStride || StrideVelocity.Size2D() > 30.);
				FloorPoint = Movement->CurrentFloor.HitResult.ImpactPoint;
				FloorNormal = Movement->CurrentFloor.HitResult.ImpactNormal;
			}
			else { bBrakingStride = false; }
			StrideDelta = DeltaSeconds;
			// The running clip already swings a bent arm. Fade out the standing
			// wrist lift as the stride lengthens, then ease it back in on braking.
			const float Speed = Character ? Character->GetVelocity().Size2D() : 0.f;
			const float StandingSupport = 1.f - FMath::SmoothStep(60.f, 260.f, Speed);
			StickArmSupport = FMath::FInterpTo(StickArmSupport, StandingSupport, DeltaSeconds, 14.f);
			CarrySide = Body->GetCarrySide();
			bMaterialSpearCarry = Body->IsCarryingSpear();
			TwoHandProgress = FMath::FInterpConstantTo(TwoHandProgress,
				bMaterialSpearCarry && Body->IsTwoHandedCarry() ? 1.f : 0.f, DeltaSeconds, 1.35f);
			CraftFocus = Body->GetCraftFocus();
			for (int32 Side = 0; Side < 2; ++Side)
			{
				StickWeight[Side] = FMath::FInterpTo(StickWeight[Side], Body->IsHoldingStick(Side) ? 1.f : 0.f, DeltaSeconds, 12.f);
				MaterialGrip[Side] = FMath::FInterpTo(MaterialGrip[Side], Body->HasMaterialGrip(Side) ? 1.f : 0.f, DeltaSeconds, 14.f);
			}
			TransferPose = Body->GetSpearTransfer();
			HandoffPose = Body->GetSpearHandoff();
			if ((TransferPose.IsSet() || HandoffPose.IsSet() || TwoHandProgress > 0.f || StickWeight[0] + StickWeight[1] > 0.001f) && Character)
			{
				const FTransform& Mesh = Instance->GetSkelMeshComponent()->GetComponentTransform();
				if (TransferPose.IsSet())
				{
					TransferPose->Grip = TransferPose->Grip.GetRelativeTransform(Mesh);
				}
				if (HandoffPose.IsSet())
				{
					for (FDawnSpearTransferPose& Hand : HandoffPose->Hands)
					{
						Hand.Grip = Hand.Grip.GetRelativeTransform(Mesh);
					}
				}
				TransferForward = Mesh.InverseTransformVectorNoScale(Character->GetActorForwardVector());
				TransferRight = Mesh.InverseTransformVectorNoScale(Character->GetActorRightVector());
				TransferUp = Mesh.InverseTransformVectorNoScale(FVector::UpVector);
			}
			UAnimInstance* Source = Character ? Character->GetMesh()->GetAnimInstance() : nullptr;
			const FAnimMontageInstance* Thrust = Source && Body->GetSpearMontageId() != INDEX_NONE
				? Source->GetMontageInstanceForID(Body->GetSpearMontageId()) : nullptr;
			const bool bStance = Thrust && Thrust->IsValid();
			ThrustWeight = bStance ? Thrust->GetWeight() : 0.f;
			if (bStance)
			{
				const float Position = Thrust->GetPosition();
				const float Contact = Body->GetSpearContactTime();
				const float Extension = FMath::SmoothStep(Contact - 0.47f, Contact, Position) *
					(1.f - FMath::SmoothStep(Contact + 0.15f, Contact + 0.70f, Position));
				const FTransform& Mesh = Instance->GetSkelMeshComponent()->GetComponentTransform();
				const FVector Forward = Character->GetActorForwardVector();
				const FVector Right = Character->GetActorRightVector();
				const FVector Origin = Character->GetActorLocation();
				ThrustForward = Mesh.InverseTransformVectorNoScale(Forward);
				ThrustRight = Mesh.InverseTransformVectorNoScale(Right);
				ThrustUp = Mesh.InverseTransformVectorNoScale(FVector::UpVector);
				const float Handedness = CarrySide == 0 ? 1.f : -1.f;
				const FVector Direction = (Forward + Right * (Handedness * 0.105f) + FVector::UpVector * FMath::Lerp(0.09f, 0.21f, Extension)).GetSafeNormal();
				ThrustAxis = Mesh.InverseTransformVectorNoScale(Direction);
				const FVector RearGrip = Origin + Forward * FMath::Lerp(9.f, 39.f, Extension) +
					Right * (Handedness * FMath::Lerp(15.f, 10.f, Extension)) + FVector::UpVector * FMath::Lerp(8.f, 19.f, Extension);
				ThrustGrip[CarrySide] = Mesh.InverseTransformPosition(RearGrip);
				ThrustGrip[1 - CarrySide] = Mesh.InverseTransformPosition(RearGrip + Direction * (CarrySide == 0 ? 27.f : 19.f));
			}
			StanceWeight = FMath::FInterpTo(StanceWeight, bStance ? 1.f : 0.f, DeltaSeconds, 18.f);
			CarryWeight = FMath::FInterpTo(CarryWeight, Body->IsCarryingSpear() ? 1.f : 0.f, DeltaSeconds, 14.f);
			const FString ThumbSetting = CVarHandThumb.GetValueOnGameThread();
			if (ThumbSetting != LastThumbSetting)
			{
				LastThumbSetting = ThumbSetting;
				TArray<FString> Values;
				ThumbSetting.ParseIntoArrayWS(Values);
				bOverrideThumb = Values.Num() == 9;
				if (bOverrideThumb)
				{
					for (int32 Joint = 0; Joint < 3; ++Joint)
					{
						ThumbOverride[Joint] = FRotator(FCString::Atof(*Values[Joint * 3]), FCString::Atof(*Values[Joint * 3 + 1]),
							FCString::Atof(*Values[Joint * 3 + 2])).Quaternion();
					}
				}
			}
			const bool bRoasting = Character && Body->GetRoastWrist().IsSet();
			RoastWeight = FMath::FInterpTo(RoastWeight, bRoasting ? 1.f : 0.f, DeltaSeconds, 11.f);
			if (bRoasting)
			{
				const FTransform& MeshWorld = Instance->GetSkelMeshComponent()->GetComponentTransform();
				WristTarget = MeshWorld.InverseTransformPosition(Body->GetRoastWrist().GetValue());
				RodAxis = MeshWorld.InverseTransformVectorNoScale(Body->GetRoastPoint() - Body->GetRoastWrist().GetValue()).GetSafeNormal();
				CookRight = MeshWorld.InverseTransformVectorNoScale(Character->GetActorRightVector());
				CookUp = MeshWorld.InverseTransformVectorNoScale(FVector::UpVector);
				CookRoll = Body->GetRoastRoll();
				bCarryArmPose = Body->IsCarryArmPose();
				const float Moving = FMath::Clamp(Character->GetVelocity().Size2D() / 220.f, 0.f, 1.f);
				CarryMotion = FMath::FInterpTo(CarryMotion, Moving, DeltaSeconds, 7.f);
			}
			bSampleStandingPose = !bStance && StanceWeight < 0.01f && Character &&
				Character->GetCharacterMovement()->IsMovingOnGround() && Character->GetVelocity().IsNearlyZero(30.f);
		}

		virtual bool Evaluate(FPoseContext& Output) override
		{
			Retarget.Evaluate_AnyThread(Output);
			if (ImpactAge >= 0.f && ImpactAge < .58f && bGroundStride && !TransferPose.IsSet() &&
				!HandoffPose.IsSet() && ThrustWeight < .01f && TransferPelvis.IsValid())
			{
				PoseStagger(Output.Pose);
				bStartingStep = false;
				for (auto& Foot : StrideFeet) { Foot = {}; }
			}
			else { PlantRunningFeet(Output.Pose); }
			// Begin and end the jab from the carry pose instead of blending through the clip's arm wind-up.
			for (const FCompactPoseBoneIndex Bone : ArmBones)
			{
				const int32 Index = Bone.GetInt();
				if (bSampleStandingPose)
				{
					StandingArms.FindOrAdd(Index) = Output.Pose[Bone];
				}
				else if (ThrustWeight > 0.f)
				{
					if (const FTransform* Standing = StandingArms.Find(Index))
					{
						Output.Pose[Bone] = *Standing;
					}
				}
			}
			const float CurlScale = FMath::Clamp(CVarHandCurl.GetValueOnAnyThread(), 0.f, 1.3f);
			const float Spread = CVarHandSpread.GetValueOnAnyThread() * CVarHandSpreadSign.GetValueOnAnyThread();
			const float LeftSign = CVarLeftCurlSign.GetValueOnAnyThread() < 0.f ? -1.f : 1.f;
			const float RightSign = CVarRightCurlSign.GetValueOnAnyThread() < 0.f ? -1.f : 1.f;
			TArray<TPair<FCompactPoseBoneIndex, FQuat>, TInlineAllocator<19>> OpenFingers[2];
			const float SupportGrip = FMath::SmoothStep(0.76f, 1.f, TwoHandProgress);
			for (const FFingerPose& Finger : FingerPoses)
			{
				FTransform& Joint = Output.Pose[Finger.Bone];
				// Keep the MetaHuman's finger lengths and knuckle spacing when applying a retargeted pose.
				Joint.SetTranslation(Finger.Rest.GetTranslation());
				Joint.SetScale3D(Finger.Rest.GetScale3D());
				const int32 Side = Finger.bRight ? 0 : 1;
				const bool bTransferHand = (TransferPose.IsSet() && Side == TransferPose->Side) || HandoffPose.IsSet();
				const bool bMaterialHand = HandoffPose.IsSet() ? HandoffPose->Hands[Side].bMaterial :
					(bTransferHand ? TransferPose->bMaterial : MaterialGrip[Side] >= 0.01f);
				if (bTransferHand)
				{
					OpenFingers[Side].Emplace(Finger.Bone, Joint.GetRotation());
				}
				const bool bCarryGrip = (bCarryArmPose && Side == CarrySide) || (Side != CarrySide && SupportGrip > 0.f)
					|| bTransferHand || MaterialGrip[Side] > 0.f;
				const float Carry = Side == CarrySide ? CarryWeight : FMath::Max(StanceWeight * CarryWeight, SupportGrip);
				const float Weight = bTransferHand ? 1.f : FMath::Max3(MaterialGrip[Side], Carry, Side == (bCarryArmPose ? CarrySide : 0) ? RoastWeight : 0.f);
				if (Weight >= 0.01f)
				{
					const bool bStickGrip = HandoffPose.IsSet() ? HandoffPose->Hands[Side].bStick :
							(bTransferHand ? TransferPose->bStick : StickWeight[Side] > 0.01f);
					FQuat Target = Finger.Rest.GetRotation();
					if (Finger.bThumb)
					{
						Target = bCarryGrip ? Finger.CarryThumbGrip : Finger.ThumbGrip;
						if (bMaterialHand)
						{
							// Open the thumb web for the wider branch while preserving
							// the mirrored opposition and nail orientation.
							const float Open[] = {0.28f, 0.20f, 0.12f};
							Target = FQuat::Slerp(Target, Finger.Rest.GetRotation(), Open[Finger.Joint] * (bStickGrip ? 0.45f : 1.f));
						}
						if (bOverrideThumb)
						{
							Target = Finger.Rest.GetRotation() * ThumbOverride[Finger.Joint];
						}
					}
					else if (Finger.Joint != INDEX_NONE)
					{
						if (Finger.Joint == 0 && Spread != 0.f)
						{
							Target = Target * FQuat(Finger.SpreadAxis, FMath::DegreesToRadians(Spread * Finger.SpreadSign));
						}
						const float CarryCurl = bCarryGrip ? Finger.CarryCurlDegrees : 0.f;
						// Gathered branches are thicker than the spear shaft, so leave more
						// room between the fingertips and palm while holding a material.
						const float MaterialOpening = bMaterialHand ? 0.72f : 1.f;
						
						const float Angle = (Finger.CurlDegrees + CarryCurl + (bStickGrip ? Finger.StickCurlDegrees : 0.f)) * CurlScale * MaterialOpening * (Finger.bRight ? RightSign : LeftSign);
						Target = Target * FQuat(Finger.CurlAxis, FMath::DegreesToRadians(Angle));
					}
					Joint.SetRotation(FQuat::Slerp(Joint.GetRotation(), Target, Weight));
				}
			}
			for (int32 Side = 0; Side < 2; ++Side)
			{
				const float Weight = HandoffPose.IsSet() ? float(HandoffPose->Hands[Side].bStick) :
					(TransferPose.IsSet() && TransferPose->Side == Side ? float(TransferPose->bStick) : StickWeight[Side]);
				if (Weight <= 0.01f || HandGripBones[Side].Num() != UE_ARRAY_COUNT(DawnCarryGrip::Bones) ||
					!ThumbBend[Side].IsValid() || !ThumbEnd[Side].IsValid()) { continue; }
				FCSPose<FCompactPose> Component;
				Component.InitPose(Output.Pose);
				FVector Points[UE_ARRAY_COUNT(DawnCarryGrip::Bones)];
				for (int32 I = 0; I < UE_ARRAY_COUNT(Points); ++I)
				{
					Points[I] = Component.GetComponentSpaceTransform(HandGripBones[Side][I]).GetLocation();
				}
				const FTransform Grip = DawnCarryGrip::StickFrame(DawnCarryGrip::Frame(Points), Side);
				const FVector Tip = Component.GetComponentSpaceTransform(ThumbEnd[Side]).GetLocation();
				const FTransform Bend = Component.GetComponentSpaceTransform(ThumbBend[Side]);
				const FVector TowardWood = FVector::VectorPlaneProject(Grip.GetLocation() - Tip, Grip.GetRotation().GetRightVector());
				const FVector Reach = Tip - Bend.GetLocation();
				const FVector Press = TowardWood.GetSafeNormal() * FMath::Clamp(TowardWood.Size() - 1.85, 0., 0.68);
				const FQuat Swing = FQuat::FindBetweenVectors(Reach, Reach + Press);
				const FQuat Parent = Component.GetComponentSpaceTransform(Output.Pose.GetParentBoneIndex(ThumbBend[Side])).GetRotation();
				Output.Pose[ThumbBend[Side]].SetRotation(Parent.Inverse() * FQuat::Slerp(FQuat::Identity, Swing, Weight) * Bend.GetRotation());
			}
			if (bSampleStandingPose || StanceWeight >= 0.01f)
			{
				const FBoneContainer& Bones = Output.Pose.GetBoneContainer();
				for (const FCompactPoseBoneIndex Bone : StanceBones)
				{
					const int32 MeshIndex = Bones.MakeMeshPoseIndex(Bone).GetInt();
					if (bSampleStandingPose)
					{
						StandingPose.FindOrAdd(MeshIndex) = Output.Pose[Bone];
					}
					else
					{
						const FTransform* Standing = StandingPose.Find(MeshIndex);
						const FTransform& Base = Standing ? *Standing : Bones.GetRefPoseTransform(Bone);
						Output.Pose[Bone].Blend(Base, Output.Pose[Bone], 1.f - StanceWeight);
					}
				}
			}
			if (RoastWeight >= 0.01f)
			{
				ApplyRoastingArm(Output.Pose);
			}
			if (ThrustWeight > 0.f && TwoHandProgress < 1.f)
			{
				ApplyThrustArms(Output.Pose);
			}
			if (TwoHandProgress > 0.f)
			{
				ApplyTwoHandCarry(Output.Pose);
			}
			for (int32 Side = 0; Side < 2; ++Side)
			{
				const auto [ShoulderBone, ElbowBone, WristBone] = ThrustArm[Side];
				const float Support = StickWeight[Side] * StickArmSupport;
				if (Support < 0.001f || !ShoulderBone.IsValid() || !ElbowBone.IsValid() || !WristBone.IsValid()) { continue; }
				FCSPose<FCompactPose> Component;
				Component.InitPose(Output.Pose);
				const FVector Shoulder = Component.GetComponentSpaceTransform(ShoulderBone).GetLocation();
				const FVector Elbow = Component.GetComponentSpaceTransform(ElbowBone).GetLocation();
				const FVector Hand = Component.GetComponentSpaceTransform(WristBone).GetLocation();
				const double Upper = FVector::Dist(Shoulder, Elbow);
				const double Lower = FVector::Dist(Elbow, Hand);
				// Keep a soft 24-degree bend at rest, independent of arm length or idle wrist height.
				const double Reach = FMath::Sqrt(Upper * Upper + Lower * Lower +
					2. * Upper * Lower * FMath::Cos(FMath::DegreesToRadians(24.)));
				const FVector Direction = (Hand - Shoulder + TransferForward * 4.f +
					TransferRight * (Side == 0 ? 4.f : -4.f)).GetSafeNormal();
				const FVector Wrist = Shoulder + Direction * Reach;
				PoseTransferArm(Output.Pose, Component, Side, Support, nullptr, Wrist, EGripRoll::Fixed, true);
			}
			if (TransferPose.IsSet())
			{
				ApplySpearTransfer(Output.Pose, TransferPose.GetValue());
			}
			else
			{
				bTransferFeetPlanted = false;
			}
			if (HandoffPose.IsSet())
			{
				if (CraftFocus > 0.f && TransferSpine.IsValid() && WorkNeck.IsValid())
				{
					for (const auto Bone : {TransferSpine, WorkNeck})
					{
						FCSPose<FCompactPose> Current;
						Current.InitPose(Output.Pose);
						const FQuat Parent = Current.GetComponentSpaceTransform(Output.Pose.GetParentBoneIndex(Bone)).GetRotation();
						const float Angle = (Bone == WorkNeck ? 21.f : 8.f) * CraftFocus;
						const FQuat Tilt(TransferRight, FMath::DegreesToRadians(Angle));
						Output.Pose[Bone].SetRotation(Parent.Inverse() * Tilt * Parent * Output.Pose[Bone].GetRotation());
					}
				}
				FCSPose<FCompactPose> Component;
				Component.InitPose(Output.Pose);
				for (int32 Side = 0; Side < 2; ++Side)
				{
					const FDawnSpearTransferPose& Hand = HandoffPose->Hands[Side];
					PoseTransferArm(Output.Pose, Component, Side, Hand.Reach, &Hand.Grip, {}, EGripRoll::FollowForearm, false, Hand.bStick, false, Hand.bWorkGrip);
				}
			}
			for (int32 Side = 0; Side < 2; ++Side)
			{
				const float Fingers = HandoffPose.IsSet() ? HandoffPose->Hands[Side].Fingers :
					(TransferPose.IsSet() ? TransferPose->Fingers : 0.f);
				for (const auto& Finger : OpenFingers[Side])
				{
					FTransform& Joint = Output.Pose[Finger.Key];
					Joint.SetRotation(FQuat::Slerp(Finger.Value, Joint.GetRotation(), Fingers));
				}
			}
			if (ReactionTake == INDEX_NONE) { PoseIgnitionCry(Output, CryAge, WorkNeck, CryRight); }
			else { PoseImpactVoice(Output, ReactionTake, CryAge); }
			if (ImpactAge < 0.82f && TransferSpine.IsValid() && WorkNeck.IsValid())
			{
				const auto Pulse = [this](float Begin, float Peak, float End)
				{
					return ImpactStrength * FMath::SmoothStep(Begin, Peak, ImpactAge) *
						(1.f - FMath::SmoothStep(Peak, End, ImpactAge));
				};
				const float Recoil = Pulse(0.f, .115f, .39f);
				const float Recover = Pulse(.2f, .425f, .82f);
				const auto Rotate = [&](FCompactPoseBoneIndex Bone, const FVector& Axis, float Angle)
				{
					if (!Bone.IsValid()) { return; }
					FCSPose<FCompactPose> Component;
					Component.InitPose(Output.Pose);
					const FQuat Parent = Component.GetComponentSpaceTransform(Output.Pose.GetParentBoneIndex(Bone)).GetRotation();
					const FQuat Tilt(Parent.UnrotateVector(Axis), FMath::DegreesToRadians(Angle));
					Output.Pose[Bone].SetRotation(Tilt * Output.Pose[Bone].GetRotation());
				};
				Rotate(TransferSpine, ImpactAxis, 19.f * Recoil - 10.f * Recover);
				Rotate(TransferSpine, FVector::UpVector, -ImpactTwist * 21.f * Pulse(.015f, .18f, .62f));
				Rotate(WorkNeck, ImpactAxis, -11.f * Pulse(0.f, .08f, .21f) + 7.f * Pulse(.115f, .26f, .47f));
				// Free arms lag behind the chest, then reach out for balance.
				if (!TransferPose.IsSet() && !HandoffPose.IsSet() && TwoHandProgress < .01f && ThrustWeight < .01f)
				{
					for (int32 Side = 0; Side < 2; ++Side)
					{
						if (MaterialGrip[Side] > .01f || (Side == CarrySide && (CarryWeight > .01f || bCarryArmPose))) { continue; }
						const float Balance = Pulse(.04f, Side == 0 ? .23f : .28f, .75f);
						Rotate(ThrustArm[Side][0], ImpactAxis, 13.f * Recoil - 18.f * Balance);
						Rotate(ThrustArm[Side][0], FVector::CrossProduct(ImpactRight, FVector::UpVector),
							(Side == 0 ? 29.f : -24.f) * Balance);
						Rotate(ThrustArm[Side][1], ImpactRight, -24.f * Balance);
					}
				}
			}
			return true;
		}

	protected:
		virtual void Initialize(UAnimInstance* Instance) override
		{
			FAnimInstanceProxy::Initialize(Instance);
			if (const ACharacter* Character = Cast<ACharacter>(Instance->GetOwningActor()))
			{
				Retarget.SourceMeshComponent = Character->GetMesh();
			}
			Retarget.Initialize_AnyThread(FAnimationInitializeContext(this));
		}

		virtual void CacheBones() override
		{
			FAnimInstanceProxy::CacheBones();
			const FBoneContainer& Bones = GetRequiredBones();
			if (CachedSerial == Bones.GetSerialNumber())
			{
				return;
			}
			CachedSerial = Bones.GetSerialNumber();
			bStartingStep = false;
			bWasMoving = false;
			Retarget.CacheBones_AnyThread(FAnimationCacheBonesContext(this));
			const FReferenceSkeleton& ReferenceSkeleton = Bones.GetReferenceSkeleton();
			const FCompactPoseBoneIndex Left = Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(ReferenceSkeleton.FindBoneIndex(TEXT("thigh_l"))));
			const FCompactPoseBoneIndex Right = Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(ReferenceSkeleton.FindBoneIndex(TEXT("thigh_r"))));
			const int32 Pelvis = ReferenceSkeleton.FindBoneIndex(TEXT("pelvis"));
			const auto IsLegBone = [&Bones](FCompactPoseBoneIndex Bone, FCompactPoseBoneIndex Thigh)
			{
				return Thigh.IsValid() && (Bone == Thigh || Bones.BoneIsChildOf(Bone, Thigh));
			};
			StanceBones.Reset();
			for (int32 Index = 0; Index < Bones.GetBoneIndicesArray().Num(); ++Index)
			{
				const FCompactPoseBoneIndex Bone(Index);
				if (Index == 0 || Bones.MakeMeshPoseIndex(Bone).GetInt() == Pelvis ||
					IsLegBone(Bone, Left) || IsLegBone(Bone, Right))
				{
					StanceBones.Add(Bone);
				}
			}
			ArmBones.Reset();
			StandingArms.Reset();
			for (int32 Side = 0; Side < 2; ++Side)
			{
				const auto& Names = Side == 0 ? DawnCarryGrip::Bones : DawnCarryGrip::LeftBones;
				TArray<FCompactPoseBoneIndex>& GripBones = HandGripBones[Side];
				GripBones.Reset();
				for (FName Name : Names)
				{
					const int32 Index = ReferenceSkeleton.FindBoneIndex(Name);
					if (Index == INDEX_NONE) { break; }
					const auto Bone = Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(Index));
					if (!Bone.IsValid()) { break; }
					GripBones.Add(Bone);
				}
				const TCHAR* Joints[] = {Side == 0 ? TEXT("upperarm_r") : TEXT("upperarm_l"),
					Side == 0 ? TEXT("lowerarm_r") : TEXT("lowerarm_l"), Side == 0 ? TEXT("hand_r") : TEXT("hand_l")};
				const TCHAR* LegJoints[] = {Side == 0 ? TEXT("thigh_r") : TEXT("thigh_l"),
					Side == 0 ? TEXT("calf_r") : TEXT("calf_l"), Side == 0 ? TEXT("foot_r") : TEXT("foot_l")};
				Ball[Side] = Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(ReferenceSkeleton.FindBoneIndex(Side == 0 ? TEXT("ball_r") : TEXT("ball_l"))));
				StrideFeet[Side] = {};
				for (int32 Joint = 0; Joint < 3; ++Joint)
				{
					const int32 Index = ReferenceSkeleton.FindBoneIndex(Joints[Joint]);
					const auto Bone = Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(Index));
					ThrustArm[Side][Joint] = Bone;
					if (Bone.IsValid()) { ArmBones.Add(Bone); }
					TransferLeg[Side][Joint] = Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(ReferenceSkeleton.FindBoneIndex(LegJoints[Joint])));
				}
			}
			TransferPelvis = Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(Pelvis));
			TransferSpine = Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(ReferenceSkeleton.FindBoneIndex(TEXT("spine_01"))));
			WorkNeck = Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(ReferenceSkeleton.FindBoneIndex(TEXT("neck_01"))));
			bTransferFeetPlanted = false;

			RoastShoulder = ThrustArm[0][0];
			RoastElbow = ThrustArm[0][1];
			RoastHand = ThrustArm[0][2];
			CacheGripPose(Bones, ReferenceSkeleton);

		}

		virtual void Update(float DeltaSeconds) override
		{
			Retarget.Update_AnyThread(FAnimationUpdateContext(this, DeltaSeconds));
		}

	private:
		struct FStrideFoot
		{
			bool bSampled = false;
			bool bPlanted = false;
			FVector PreviousLocal = FVector::ZeroVector;
			FVector PreviousContact = FVector::ZeroVector;
			double PreviousHeight = 0.;
			FVector Anchor = FVector::ZeroVector;
			FVector Offset = FVector::ZeroVector;
			bool bStopPlant = false;
			bool bFinishingStep = false;
		};

		void PoseStagger(FCompactPose& Pose)
		{
			const float Load = ImpactStrength * FMath::SmoothStep(0.f, .15f, ImpactAge) *
				(1.f - FMath::SmoothStep(.23f, .58f, ImpactAge));
			const FVector Sink = -FVector::UpVector * (8. * Load);
			FCSPose<FCompactPose> Base;
			Base.InitPose(Pose);
			Pose[TransferPelvis].AddToTranslation(Base.GetComponentSpaceTransform(Pose.GetParentBoneIndex(TransferPelvis)).InverseTransformVector(Sink));
			const int32 Lead = ImpactDirection.Dot(ImpactRight) > .05 ? 0 : 1;
			for (int32 Side = 0; Side < 2; ++Side)
			{
				const auto [Hip, Knee, Ankle] = TransferLeg[Side];
				if (!Hip.IsValid() || !Knee.IsValid() || !Ankle.IsValid()) { continue; }
				const bool bLead = Side == Lead;
				const float T = FMath::Clamp((ImpactAge - (bLead ? .008f : .125f)) / (bLead ? .19f : .275f), 0.f, 1.f);
				const float Lift = FMath::Square(FMath::Sin(UE_PI * T));
				// Subtract actual capsule travel, including any distance lost to a wall.
				const float Reach = bLead ? FMath::Clamp(55.f * ImpactStrength - ImpactTravel, 0.f, 15.f) *
					FMath::SmoothStep(.01f, .145f, ImpactAge) * (1.f - FMath::SmoothStep(.22f, .37f, ImpactAge)) :
					-FMath::Min(30.f, ImpactTravel) * (1.f - FMath::SmoothStep(.135f, .4f, ImpactAge));
				const FVector Offset = ImpactDirection * Reach + FVector::UpVector * (Lift * 9.f * ImpactStrength) +
					ImpactRight * ((Side == 0 ? 5. : -5.) * Load);
				FTransform Upper = Base.GetComponentSpaceTransform(Hip);
				FTransform Lower = Base.GetComponentSpaceTransform(Knee);
				FTransform End = Base.GetComponentSpaceTransform(Ankle);
				const FQuat Sole = End.GetRotation();
				const FVector Goal = End.GetLocation() + Offset - Sink;
				const FVector Axis = (End.GetLocation() - Upper.GetLocation()).GetSafeNormal();
				const FVector Bend = FVector::VectorPlaneProject(Lower.GetLocation() - Upper.GetLocation(), Axis);
				const FVector Forward = FVector::CrossProduct(ImpactRight, FVector::UpVector);
				const FVector Pole = Lower.GetLocation() + 80. * Bend.GetSafeNormal(.01, Forward);
				AnimationCore::SolveTwoBoneIK(Upper, Lower, End, Pole, Goal, false, 1., 1.);
				End.SetRotation(Sole);
				Pose[Hip] = Upper.GetRelativeTransform(Base.GetComponentSpaceTransform(Pose.GetParentBoneIndex(Hip)));
				Pose[Knee] = Lower.GetRelativeTransform(Upper);
				Pose[Ankle] = End.GetRelativeTransform(Lower);
			}
		}

		void PlantRunningFeet(FCompactPose& Pose)
		{
			FCSPose<FCompactPose> Component;
			Component.InitPose(Pose);
			const double Speed = StrideVelocity.Size2D();
			const bool bCanStep = bGroundStride && !TransferPose.IsSet() && !HandoffPose.IsSet() && ThrustWeight <= 0.f;
			const bool bMoving = bCanStep && Speed > 1.;
			const FVector Origin = StrideWorld.GetLocation();
			if (!bCanStep || FVector::DistSquared(Origin, PreviousStrideOrigin) > FMath::Square(100.))
			{
				bStartingStep = false;
			}
			else if (bMoving && !bWasMoving && bStrideInput && StrideFeet[0].bSampled && StrideFeet[1].bSampled)
			{
				StepStart[0] = StrideFeet[0].PreviousContact;
				StepStart[1] = StrideFeet[1].PreviousContact;
				StepDirection = StrideVelocity.GetSafeNormal2D();
				StepSide = FVector::DotProduct(StepStart[0] - StepStart[1], StepDirection) <= 0. ? 0 : 1;
				StepOrigin = PreviousStrideOrigin;
				StepTime = 0.f;
				bStartingStep = true;
			}
			PreviousStrideOrigin = Origin;
			bWasMoving = bMoving;
			const double Distance = FVector::Dist2D(Origin, StepOrigin);
			if (bStartingStep && (Distance > 16. || Speed > 145.))
			{
				bStartingStep = false;
			}
			if (bStartingStep) { StepTime = FMath::Min(0.22f, StepTime + StrideDelta); }
			const double StepPhase = FMath::SmoothStep(0.f, 0.22f, StepTime);
			const double Width = FMath::SmoothStep(5., 100., Speed) * FMath::Lerp(3.5, 2., FMath::SmoothStep(240., 480., Speed));

			for (int32 Side = 0; Side < 2; ++Side)
			{
				FStrideFoot& Foot = StrideFeet[Side];
				const auto [Hip, Knee, Ankle] = TransferLeg[Side];
				if (!bGroundStride || TransferPose.IsSet() || HandoffPose.IsSet() || ThrustWeight > 0.f ||
					!Ball[Side].IsValid() || !Hip.IsValid() || !Knee.IsValid() || !Ankle.IsValid() ||
					StrideDelta <= UE_SMALL_NUMBER)
				{
					Foot = {};
					continue;
				}
				const FVector Local = Component.GetComponentSpaceTransform(Ball[Side]).GetLocation();
				const FVector Widen = FVector::VectorPlaneProject(StrideRight, FloorNormal).GetSafeNormal() * (Side == 0 ? Width : -Width);
				const FVector World = StrideWorld.TransformPosition(Local) + Widen;
				// Discard an old plant after a teleport, but retain it across a slow render frame.
				if (Foot.bStopPlant && FVector::DistSquared(World, Foot.Anchor) > FMath::Square(120.))
				{
					Foot = {};
				}
				const FVector Travel = StrideVelocity.GetSafeNormal2D();
				const double Sweep = -FVector::DotProduct(StrideWorld.TransformVector(Local - Foot.PreviousLocal), Travel) / StrideDelta;
				const double Height = FVector::DotProduct(World - FloorPoint, FloorNormal);
				if (!bBrakingStride)
				{
					Foot.bStopPlant = false;
					Foot.bFinishingStep = false;
				}
				if (Foot.bStopPlant && Height > 5.)
				{
					Foot.bStopPlant = false;
				}
				if (bBrakingStride && !Foot.bFinishingStep && Foot.bSampled && !Foot.bStopPlant && Height < 4. &&
					(Foot.bPlanted || (Height < 2.5 && Height <= Foot.PreviousHeight + 0.1)))
				{
					Foot.bStopPlant = true;
					Foot.Anchor = Foot.bPlanted ? Foot.PreviousContact : World;
				}
				const bool bContact = Foot.bSampled && StrideVelocity.Size2D() > 8. &&
					Sweep > (Foot.bPlanted ? 0. : 0.25 * StrideVelocity.Size2D()) && Height < (Foot.bPlanted ? 5. : 3.5);
				if (bStartingStep)
				{
					FVector Target = StepStart[Side];
					if (Side == StepSide)
					{
						Target += StepDirection * (FMath::Clamp(2. * Distance, 3., 22.) * StepPhase);
						Target += FloorNormal * (FMath::Clamp(1.8 + Distance * 0.25, 1.8, 4.) * FMath::Sin(PI * StepPhase));
					}
					const double GaitBlend = bStrideInput ? FMath::SmoothStep(4., 15., Distance) : 0.;
					Foot.Offset = (Target - World) * (1. - GaitBlend);
					Foot.bStopPlant = false;
				}
				else if (Foot.bStopPlant)
				{
					// Keep the last ground contact as the standing position until the next movement.
					Foot.Offset = FVector::VectorPlaneProject(Foot.Anchor - World, FloorNormal);
				}
				else if (bContact && !Foot.bFinishingStep)
				{
					if (!Foot.bPlanted)
					{
						Foot.Anchor = Foot.PreviousHeight < 3.5 && FVector::DistSquared(World, Foot.PreviousContact) < FMath::Square(12.)
							? Foot.PreviousContact : World + Foot.Offset;
					}
					Foot.Offset = FVector::VectorPlaneProject(Foot.Anchor - World, FloorNormal).GetClampedToMaxSize(22.);
				}
				else
				{
					Foot.Offset *= FMath::Exp(-30. * StrideDelta);
				}
				Foot.bSampled = true;
				Foot.bPlanted = bContact;
				Foot.PreviousLocal = Local;
				Foot.PreviousContact = World + Foot.Offset;
				Foot.PreviousHeight = Height;
				const FVector Correction = Foot.Offset + Widen;
				if (Correction.IsNearlyZero(0.02)) { continue; }
				FTransform Upper = Component.GetComponentSpaceTransform(Hip);
				FTransform Lower = Component.GetComponentSpaceTransform(Knee);
				FTransform End = Component.GetComponentSpaceTransform(Ankle);
				const FQuat Rotation = End.GetRotation();
				const FVector Target = End.GetLocation() + StrideWorld.InverseTransformVector(Correction);
				const double Reach = FVector::Dist(Upper.GetLocation(), Lower.GetLocation()) + FVector::Dist(Lower.GetLocation(), End.GetLocation());
				if (Foot.bStopPlant && FVector::Dist(Upper.GetLocation(), Target) > Reach + 1.)
				{
					// A trailing foot at full extension must finish its step before it can bear weight.
					Foot.bStopPlant = false;
					Foot.bFinishingStep = true;
				}
				const FVector LegAxis = (End.GetLocation() - Upper.GetLocation()).GetSafeNormal();
				const FVector Bend = FVector::VectorPlaneProject(Lower.GetLocation() - Upper.GetLocation(), LegAxis);
				const FVector Pole = Lower.GetLocation() + Bend.GetSafeNormal() * 75.;
				AnimationCore::SolveTwoBoneIK(Upper, Lower, End, Pole, Target, false, 1., 1.);
				End.SetRotation(Rotation);
				Pose[Hip] = Upper.GetRelativeTransform(Component.GetComponentSpaceTransform(Pose.GetParentBoneIndex(Hip)));
				Pose[Knee] = Lower.GetRelativeTransform(Upper);
				Pose[Ankle] = End.GetRelativeTransform(Lower);
			}
		}

		FStrideFoot StrideFeet[2];
		FVector StrideRight = FVector::RightVector;
		FVector PreviousStrideOrigin = FVector::ZeroVector;
		FVector StepOrigin = FVector::ZeroVector;
		FVector StepDirection = FVector::ForwardVector;
		FVector StepStart[2];
		float StepTime = 0.f;
		int32 StepSide = 0;
		bool bStartingStep = false;
		bool bWasMoving = false;
		bool bStrideInput = false;
		FCompactPoseBoneIndex Ball[2];
		bool bGroundStride = false;
		bool bBrakingStride = false;
		float StrideDelta = 0.f;
		FTransform StrideWorld = FTransform::Identity;
		FVector StrideVelocity = FVector::ZeroVector;
		FVector FloorPoint = FVector::ZeroVector;
		FVector FloorNormal = FVector::UpVector;

		struct FFingerPose
		{
			FCompactPoseBoneIndex Bone;
			FTransform Rest;
			FQuat ThumbGrip = FQuat::Identity;
			FVector CurlAxis;
			FVector SpreadAxis;
			float SpreadSign;
			float CurlDegrees;
			int32 Joint;
			bool bRight;
			bool bThumb;
			float CarryCurlDegrees = 0.f;
			FQuat CarryThumbGrip = FQuat::Identity;
			float StickCurlDegrees = 0.f;
		};

		// Place the shoulder above the elbow a neutral wrist would require.
		// The release transform of the branch is fixed, so take the remaining
		// reach out of the knees instead of rotating the fist away from the wood.
		double FirewoodHeightOffset(FCompactPose& Pose, const FDawnSpearTransferPose& Target) const
		{
			FCSPose<FCompactPose> Crouch;
			Crouch.InitPose(Pose);
			const auto [Upper, LowerArm, Palm] = ThrustArm[Target.Side];
			const auto& Bones = HandGripBones[Target.Side];
			if (!Upper.IsValid() || !LowerArm.IsValid() || !Palm.IsValid() || Bones.Num() != UE_ARRAY_COUNT(DawnCarryGrip::Bones)) { return 0.; }
			const FVector Shoulder = Crouch.GetComponentSpaceTransform(Upper).GetLocation();
			const FVector Joint = Crouch.GetComponentSpaceTransform(LowerArm).GetLocation();
			const FTransform Hand = Crouch.GetComponentSpaceTransform(Palm);
			FVector Points[UE_ARRAY_COUNT(DawnCarryGrip::Bones)];
			for (int32 I = 0; I < Bones.Num(); ++I)
			{
				Points[I] = Hand.InverseTransformPosition(Crouch.GetComponentSpaceTransform(Bones[I]).GetLocation());
			}
			const FTransform Local = DawnCarryGrip::StickFrame(DawnCarryGrip::Frame(Points), Target.Side);
			const FQuat Grip = Target.Grip.GetRotation();
			const FQuat Rotation = FRotationMatrix::MakeFromYX(-Grip.GetUpVector(), Grip.GetForwardVector()).ToQuat() *
				Local.GetRotation().Inverse();
			const FVector Along = (Rotation * (Target.Side == 0 ? HandAxes : LeftHandAxes)).GetForwardVector();
			const FVector Wrist = Target.Grip.GetLocation() - Rotation.RotateVector(Local.GetLocation() * Hand.GetScale3D());
			const FVector Elbow = Wrist - Along * FVector::Dist(Joint, Hand.GetLocation());
			const FVector Span = Shoulder - Elbow;
			const double Height = FMath::Sqrt(FMath::Max(0., FVector::DistSquared(Shoulder, Joint)
				- FVector::VectorPlaneProject(Span, TransferUp).SizeSquared()));
			return FMath::Clamp(Height - Span.Dot(TransferUp), -18., 10.) *
				FMath::SmoothStep(.28f, .83f, Target.Bend);
		}

		void ApplySpearTransfer(FCompactPose& Pose, const FDawnSpearTransferPose& Target)
		{
			if (!TransferPelvis.IsValid() || !TransferSpine.IsValid())
			{
				return;
			}
			FCSPose<FCompactPose> Standing;
			Standing.InitPose(Pose);
			if (!bTransferFeetPlanted)
			{
				for (int32 Side = 0; Side < 2; ++Side)
				{
					if (TransferLeg[Side][2].IsValid())
					{
						TransferFeet[Side] = Standing.GetComponentSpaceTransform(TransferLeg[Side][2]);
					}
				}
				bTransferFeetPlanted = true;
			}
			const FTransform PelvisParent = Standing.GetComponentSpaceTransform(Pose.GetParentBoneIndex(TransferPelvis));
			const FTransform SpineParent = Standing.GetComponentSpaceTransform(Pose.GetParentBoneIndex(TransferSpine));
			// A standing branch can be held well above the ground. Follow the height
			// of its grip so the elbow has room to flex behind the hand.
			const double Depth = Target.bFirewood ? FMath::Clamp(75. - .94 * (Target.GroundOffset.Z + 92.), 16., 58.) :
				(Target.bMaterial ? 57. : 62.) + FMath::Clamp((-88. - Target.GroundOffset.Z) * 0.92, -25., 12.);
			const double Handedness = Target.Side == 0 ? 1. : -1.;
			const double ForwardShift = Target.bFirewood ? -19. : -14. + FMath::Clamp((Target.GroundOffset.X - 42.) * 0.50, -10., 8.);
			const double SideShift = Handedness * (7. + FMath::Clamp((Target.GroundOffset.Y * Handedness - 39.) * 0.52, -24., 12.));
			const FVector Lower = (-TransferUp * Depth + TransferForward * ForwardShift + TransferRight * SideShift) * Target.Bend;
			Pose[TransferPelvis].AddToTranslation(PelvisParent.InverseTransformVector(Lower));
			const FQuat Lean(TransferRight, FMath::DegreesToRadians((Target.bMaterial ? 58.f : 66.f) * Target.Bend));
			Pose[TransferSpine].SetRotation(SpineParent.GetRotation().Inverse() * Lean *
				SpineParent.GetRotation() * Pose[TransferSpine].GetRotation());

			if (Target.bFirewood && Target.Bend > .28f)
			{
				const double Shift = FirewoodHeightOffset(Pose, Target);
				Pose[TransferPelvis].AddToTranslation(PelvisParent.InverseTransformVector(TransferUp * Shift));
			}
			FCSPose<FCompactPose> Component;
			Component.InitPose(Pose);
			TOptional<FVector> BraceOnThigh;
			for (int32 Side = 0; Side < 2; ++Side)
			{
				const auto [Hip, Knee, Foot] = TransferLeg[Side];
				if (!Hip.IsValid() || !Knee.IsValid() || !Foot.IsValid() || Target.Bend <= 0.f)
				{
					continue;
				}
				FTransform Upper = Component.GetComponentSpaceTransform(Hip);
				FTransform LowerLeg = Component.GetComponentSpaceTransform(Knee);
				FTransform Ankle = Component.GetComponentSpaceTransform(Foot);
				FTransform Plant = TransferFeet[Side];
				Plant.Blend(Standing.GetComponentSpaceTransform(Foot), TransferFeet[Side], FMath::Min(1.f, Target.Bend * 8.f));
				const FVector KneePole = Upper.GetLocation() + TransferForward * 75.f + TransferRight * (Side == 0 ? 29.f : -25.f);
				AnimationCore::SolveTwoBoneIK(Upper, LowerLeg, Ankle, KneePole, Plant.GetLocation(), false, 1., 1.);
				Ankle.SetRotation(Plant.GetRotation());
				Pose[Hip] = Upper.GetRelativeTransform(Component.GetComponentSpaceTransform(Pose.GetParentBoneIndex(Hip)));
				Pose[Knee] = LowerLeg.GetRelativeTransform(Upper);
				Pose[Foot] = Ankle.GetRelativeTransform(LowerLeg);
				if (Side != Target.Side)
				{
					BraceOnThigh = FMath::Lerp(Upper.GetLocation(), LowerLeg.GetLocation(), 0.9)
						+ TransferUp * 6. + TransferForward * 3. - TransferRight * (Handedness * 7.);
				}
			}

			// A two-handed harvest supplies its own arm targets after the torso is posed.
			if (Target.bWorkGrip && HandoffPose.IsSet()) { return; }
			PoseTransferArm(Pose, Component, Target.Side, Target.Reach, &Target.Grip, {},
				Target.bFirewood ? EGripRoll::Firewood : (Target.bFollowForearm ? EGripRoll::FollowForearm : EGripRoll::Fixed),
				false, Target.bStick, Target.bFollowForearm);
			if (Target.bMaterial && !Target.bBraceFreeHand && !(bMaterialSpearCarry && CarrySide != Target.Side))
			{
				const int32 Side = 1 - Target.Side;
				const FCompactPoseBoneIndex Shoulder = ThrustArm[Side][0];
				if (Shoulder.IsValid())
				{
					const float Sign = Side == 0 ? 1.f : -1.f;
					const FVector Wrist = Component.GetComponentSpaceTransform(Shoulder).GetLocation() +
						TransferForward * 18.f + TransferRight * (Sign * 14.f) - TransferUp * 38.f;
					PoseTransferArm(Pose, Component, Side, Target.Bend * 0.75f, nullptr, Wrist);
				}
			}
			else if ((!Target.bMaterial || Target.bBraceFreeHand) && BraceOnThigh.IsSet())
			{
				PoseThighBrace(Pose, Component, 1 - Target.Side, Target.Bend, BraceOnThigh.GetValue());
			}
		}

		void PoseThighBrace(FCompactPose& Pose, FCSPose<FCompactPose>& Component, int32 Side,
			float Bend, const FVector& Thigh) const
		{
			const auto [UpperBone, LowerBone, HandBone] = ThrustArm[Side];
			if (Bend <= 0.f || !UpperBone.IsValid() || !LowerBone.IsValid() || !HandBone.IsValid()) { return; }
			FTransform Upper = Component.GetComponentSpaceTransform(UpperBone);
			FTransform Lower = Component.GetComponentSpaceTransform(LowerBone);
			FTransform Hand = Component.GetComponentSpaceTransform(HandBone);
			const FVector Shoulder = Upper.GetLocation();
			const double UpperLength = FVector::Distance(Shoulder, Lower.GetLocation());
			const double LowerLength = FVector::Distance(Lower.GetLocation(), Hand.GetLocation());
			const double Sign = Side == 0 ? 1. : -1.;
			// Reach progressively towards the same-side thigh. Keep room at the elbow
			// even when the thigh is beyond the free hand's comfortable reach.
			const FVector ToThigh = Thigh - Shoulder;
			const FVector Out = TransferRight * Sign;
			// The torso can lean past the knee. Let the free hand balance ahead of the
			// chest in that case, keeping it below the shoulder and outside the leg.
			const FVector Brace = TransferForward * FMath::Clamp(ToThigh.Dot(TransferForward), 8., 26.)
				+ Out * FMath::Clamp(ToThigh.Dot(Out), 3., 14.)
				- TransferUp * FMath::Clamp(-ToThigh.Dot(TransferUp), 28., 46.);
			const FVector Reach = FMath::Lerp(Hand.GetLocation() - Shoulder, Brace, FMath::SmoothStep(0.f, 1.f, Bend));
			const double SoftBend = FMath::DegreesToRadians(FMath::Lerp(30., 44., double(Bend)));
			const double MaxReach = FMath::Sqrt(UpperLength * UpperLength + LowerLength * LowerLength +
				2. * UpperLength * LowerLength * FMath::Cos(SoftBend));
			const double MinReach = FMath::Sqrt(UpperLength * UpperLength + LowerLength * LowerLength +
				2. * UpperLength * LowerLength * FMath::Cos(FMath::DegreesToRadians(104.)));
			FVector Offset = Reach.GetClampedToSize(MinReach, MaxReach);
			if (TransferLeg[Side][2].IsValid())
			{
				// Leave space for the relaxed fingers above the planted foot's ground plane.
				const double Length = Offset.Size();
				const double Floor = FMath::Clamp((TransferFeet[Side].GetLocation() - Shoulder).Dot(TransferUp) + 8., -Length, Length);
				if (Offset.Dot(TransferUp) < Floor)
				{
					const FVector Across = FVector::VectorPlaneProject(Offset, TransferUp).GetSafeNormal();
					Offset = Across * FMath::Sqrt(FMath::Max(0., Length * Length - Floor * Floor)) + TransferUp * Floor;
				}
			}
			const FVector Wrist = Shoulder + Offset;
			const FVector Pole = Shoulder + TransferRight * (Sign * 24.) - TransferForward * 18. - TransferUp * 22.;
			AnimationCore::SolveTwoBoneIK(Upper, Lower, Hand, Pole, Wrist, false, 1., 1.);
			AlignElbowHinge(Side, Upper, Lower, Hand);
			const FVector Forearm = (Hand.GetLocation() - Lower.GetLocation()).GetSafeNormal();
			Hand.SetRotation(FRotationMatrix::MakeFromXZ(Forearm, TransferUp * Sign).ToQuat()
				* (Side == 0 ? HandAxes : LeftHandAxes).Inverse());
			const float Weight = FMath::SmoothStep(0.f, 0.42f, Bend);
			const FTransform Parent = Component.GetComponentSpaceTransform(Pose.GetParentBoneIndex(UpperBone));
			Pose[UpperBone].Blend(Pose[UpperBone], Upper.GetRelativeTransform(Parent), Weight);
			Pose[LowerBone].Blend(Pose[LowerBone], Lower.GetRelativeTransform(Upper), Weight);
			Pose[HandBone].Blend(Pose[HandBone], Hand.GetRelativeTransform(Lower), Weight);
		}

		void AlignElbowHinge(int32 Side, FTransform& Shoulder, FTransform& Elbow, const FTransform& Hand) const
		{
			if (!bElbowHingeValid[Side]) { return; }
			const FVector Upper = (Elbow.GetLocation() - Shoulder.GetLocation()).GetSafeNormal();
			const FVector Lower = (Hand.GetLocation() - Elbow.GetLocation()).GetSafeNormal();
			const FVector Hinge = FVector::CrossProduct(Upper, Lower).GetSafeNormal();
			if (Hinge.IsNearlyZero()) { return; }
			Shoulder.SetRotation(FRotationMatrix::MakeFromXY(Upper, Hinge).ToQuat() * UpperArmFrame[Side].Inverse());
			Elbow.SetRotation(FRotationMatrix::MakeFromXY(Lower, Hinge).ToQuat() * ForearmFrame[Side].Inverse());
		}

		void PoseTransferArm(FCompactPose& Pose, FCSPose<FCompactPose>& Component, int32 Side, float Weight,
			const FTransform* TargetGrip, TOptional<FVector> BraceWrist, EGripRoll Roll = EGripRoll::Fixed,
			bool bKeepWristPose = false, bool bStick = false, bool bLowReach = false, bool bWorkGrip = false) const
		{
			const auto [ShoulderBone, ElbowBone, HandBone] = ThrustArm[Side];
			if (Weight <= 0.f || !ShoulderBone.IsValid() || !ElbowBone.IsValid() || !HandBone.IsValid())
			{
				return;
			}
			FTransform Shoulder = Component.GetComponentSpaceTransform(ShoulderBone);
			FTransform Elbow = Component.GetComponentSpaceTransform(ElbowBone);
			FTransform Hand = Component.GetComponentSpaceTransform(HandBone);
			const float Handedness = Side == 0 ? 1.f : -1.f;
			FVector Wrist = BraceWrist.Get(Hand.GetLocation());
			FQuat HandRotation = Hand.GetRotation();
			FTransform GripInHand = FTransform::Identity;
			if (TargetGrip)
			{
				const auto& Bones = HandGripBones[Side];
				if (Bones.Num() != UE_ARRAY_COUNT(DawnCarryGrip::Bones))
				{
					return;
				}
				FVector Points[UE_ARRAY_COUNT(DawnCarryGrip::Bones)];
				for (int32 Index = 0; Index < Bones.Num(); ++Index)
				{
					Points[Index] = Hand.InverseTransformPosition(Component.GetComponentSpaceTransform(Bones[Index]).GetLocation());
				}
				GripInHand = DawnCarryGrip::Frame(Points);
				if (bStick) { GripInHand = DawnCarryGrip::StickFrame(GripInHand, Side); }
				const FQuat Grip = TargetGrip->GetRotation();
				HandRotation = FRotationMatrix::MakeFromYX(-Grip.GetUpVector(), Grip.GetForwardVector()).ToQuat() *
					GripInHand.GetRotation().Inverse();
				Wrist = TargetGrip->GetLocation() - HandRotation.RotateVector(GripInHand.GetLocation() * Hand.GetScale3D());
			}
			FVector ElbowPole = Shoulder.GetLocation() + TransferRight * (Handedness * 36.f) - TransferUp * 36.f;
			if (TargetGrip && Roll == EGripRoll::Fixed)
			{
				// Reaching over the shoulder (into a back basket): lift the elbow up and out in front
				// instead of folding it down and back, which pins the hand against the chest.
				const FVector ToWrist = Wrist - Shoulder.GetLocation();
				const float Overhead = FMath::SmoothStep(-18.f, 4.f, float(FVector::DotProduct(ToWrist, TransferUp))) *
					FMath::SmoothStep(18.f, 2.f, float(FVector::DotProduct(ToWrist, TransferForward)));
				if (Overhead > 0.f)
				{
					const FVector Raised = Shoulder.GetLocation() + TransferRight * (Handedness * 30.f) + TransferUp * 30.f + TransferForward * 22.f;
					ElbowPole = FMath::Lerp(ElbowPole, Raised, Overhead);
				}
			}
			if (TargetGrip && Roll == EGripRoll::Firewood)
			{
				// The rigid branch fixes the grip. Steer the elbow behind the
				// middle knuckle instead of bending the wrist to meet the branch.
				const FVector Along = (HandRotation * (Side == 0 ? HandAxes : LeftHandAxes)).GetForwardVector();
				const double Length = FVector::Dist(Elbow.GetLocation(), Hand.GetLocation());
				ElbowPole = Wrist - Along * Length + TransferRight * (Handedness * 2.5);
			}
			else if (TargetGrip && bWorkGrip)
			{
				const FQuat Desired = HandRotation;
				const FVector Along = TargetGrip->GetRotation().GetForwardVector();
				const double ForearmLength = FVector::Distance(Elbow.GetLocation(), Hand.GetLocation());
				// Give the elbow space on its own side. Then limit the wrist bend and
				// solve again around the grip centre so the adjustment keeps contact.
				ElbowPole = FMath::Lerp(ElbowPole, Wrist - Along * ForearmLength, 0.58);
				const double Behind = FVector::DotProduct(Shoulder.GetLocation() - Wrist, TransferForward);
				const FVector BehindHip = Shoulder.GetLocation() - TransferForward * 42. +
					TransferRight * (Handedness * 48.) - TransferUp * 10.;
				ElbowPole = FMath::Lerp(ElbowPole, BehindHip, FMath::SmoothStep(6., 22., Behind));
				for (int32 Pass = 0; Pass < 3; ++Pass)
				{
					FVector Joint, End;
					AnimationCore::SolveTwoBoneIK(Shoulder.GetLocation(), Elbow.GetLocation(), Hand.GetLocation(),
						ElbowPole, Wrist, Joint, End, false, 1., 1.);
					const FQuat Align = FQuat::FindBetweenNormals(Along, (End - Joint).GetSafeNormal());
					const double Bend = Align.GetAngle();
					const double Correction = 1. - FMath::Min(1., FMath::DegreesToRadians(14.) / FMath::Max(Bend, UE_SMALL_NUMBER));
					HandRotation = FQuat::Slerp(FQuat::Identity, Align, Correction) * Desired;
					Wrist = TargetGrip->GetLocation() - HandRotation.RotateVector(GripInHand.GetLocation() * Hand.GetScale3D());
				}
			}
			else if (TargetGrip && Roll != EGripRoll::Fixed && (bStick || Roll == EGripRoll::TwoHandSpear))
			{
				const FVector Axis = TargetGrip->GetRotation().GetUpVector();
				const FVector GripPoint = TargetGrip->GetLocation();
				const FVector Knuckles = Component.GetComponentSpaceTransform(HandGripBones[Side][4]).GetLocation();
				const FVector HandAxis = Hand.InverseTransformVectorNoScale(Knuckles - Hand.GetLocation()).GetSafeNormal();
				const double UpperLength = FVector::Dist(Shoulder.GetLocation(), Elbow.GetLocation());
				const double LowerLength = FVector::Dist(Elbow.GetLocation(), Hand.GetLocation());
				const FQuat Base = HandRotation;
				double Best = TNumericLimits<double>::Max();
				// Roll the palm around the wood. Prefer a straight wrist and an elbow on its own side.
				const int32 MaxRoll = Roll == EGripRoll::TwoHandSpear ? 90 : 30;
				for (int32 Degrees = -MaxRoll; Degrees <= MaxRoll; Degrees += 3)
				{
					const FQuat Rotation = FQuat(Axis, FMath::DegreesToRadians(double(Degrees))) * Base;
					const FVector CandidateWrist = GripPoint - Rotation.RotateVector(GripInHand.GetLocation() * Hand.GetScale3D());
					const FVector CandidateElbow = CandidateWrist - Rotation.RotateVector(HandAxis) * LowerLength;
					const double LengthError = FVector::Dist(Shoulder.GetLocation(), CandidateElbow) - UpperLength;
					const double Inward = FMath::Max(0., 3. - FVector::DotProduct(CandidateElbow - Shoulder.GetLocation(), TransferRight) * Handedness);
					const double Score = FMath::Square(LengthError) + 3. * FMath::Square(Inward) +
						0.035 * FVector::DistSquared(CandidateElbow, Shoulder.GetLocation() + TransferRight * (Handedness * 15.) - TransferUp * 26.) +
						0.0008 * FMath::Square(double(Degrees));
					if (Score < Best)
					{
						Best = Score;
						HandRotation = Rotation;
						Wrist = CandidateWrist;
						ElbowPole = CandidateElbow + TransferRight * (Handedness * Inward);
					}
				}
			}
			else if (TargetGrip && Roll == EGripRoll::FollowForearm)
			{
				// Use the first solve to find the forearm's approach. Adjust the grip roll
				// around the shaft, then solve again so the fingers still meet the same point.
				FVector JointPosition;
				FVector WristPosition;
				AnimationCore::SolveTwoBoneIK(Shoulder.GetLocation(), Elbow.GetLocation(), Hand.GetLocation(),
					ElbowPole, Wrist, JointPosition, WristPosition, false, 1., 1.);
				const FVector Axis = TargetGrip->GetRotation().GetUpVector();
				const FVector Palm = TargetGrip->GetRotation().GetForwardVector();
				const FVector Approach = FVector::VectorPlaneProject(WristPosition - JointPosition, Axis).GetSafeNormal();
				if (!Approach.IsNearlyZero())
				{
					const double Turn = FMath::Atan2(FVector::DotProduct(FVector::CrossProduct(Palm, Approach), Axis),
						0.35 + FMath::Max(0., FVector::DotProduct(Palm, Approach)));
					const FVector Fingers = FQuat(Axis, FMath::Clamp(Turn, -0.85, 0.85)).RotateVector(Palm);
					HandRotation = FRotationMatrix::MakeFromYX(-Axis, Fingers).ToQuat() * GripInHand.GetRotation().Inverse();
					Wrist = TargetGrip->GetLocation() - HandRotation.RotateVector(GripInHand.GetLocation() * Hand.GetScale3D());
				}
			}
			if (bLowReach)
			{
				// A belt-height basket calls for an outside elbow, even while the wrist rolls around the shaft.
				const FVector LowPole = Shoulder.GetLocation() + TransferRight * (Handedness * 30.f) - TransferUp * 28.f;
				ElbowPole = FMath::Lerp(LowPole, ElbowPole, 0.28);
			}
			AnimationCore::SolveTwoBoneIK(Shoulder, Elbow, Hand, ElbowPole, Wrist, false, 1., 1.);
			if (Roll == EGripRoll::Firewood) { AlignElbowHinge(Side, Shoulder, Elbow, Hand); }
			if (bKeepWristPose) { HandRotation = Elbow.GetRotation() * Pose[HandBone].GetRotation(); }
			else if (!TargetGrip)
			{
				// Let the balancing hand continue from the forearm with its palm toward the thigh.
				const FVector Forearm = (Hand.GetLocation() - Elbow.GetLocation()).GetSafeNormal();
				HandRotation = FRotationMatrix::MakeFromXZ(Forearm, TransferUp * Handedness).ToQuat() *
					(Side == 0 ? HandAxes : LeftHandAxes).Inverse();
			}
			Hand.SetRotation(HandRotation);
			Pose[ShoulderBone].Blend(Pose[ShoulderBone], Shoulder.GetRelativeTransform(
				Component.GetComponentSpaceTransform(Pose.GetParentBoneIndex(ShoulderBone))), Weight);
			Pose[ElbowBone].Blend(Pose[ElbowBone], Elbow.GetRelativeTransform(Shoulder), Weight);
			Pose[HandBone].Blend(Pose[HandBone], Hand.GetRelativeTransform(Elbow), Weight);
		}

		void ApplyTwoHandCarry(FCompactPose& Pose) const
		{
			if (!ThrustArm[0][0].IsValid() || !ThrustArm[1][0].IsValid()) { return; }
			FCSPose<FCompactPose> Component;
			Component.InitPose(Pose);
			const FVector Shoulders = (Component.GetComponentSpaceTransform(ThrustArm[0][0]).GetLocation()
				+ Component.GetComponentSpaceTransform(ThrustArm[1][0]).GetLocation()) * 0.5;
			const double Sign = CarrySide == 0 ? 1. : -1.;
			constexpr double GripSpacing = 32.;
			FVector Axis = (TransferForward * 0.55 - TransferRight * (Sign * 0.78) + TransferUp * 0.30).GetSafeNormal();
			FVector Rear = Shoulders + TransferForward * 18. + TransferRight * (Sign * 15.) - TransferUp * 36.;
			FVector RearFacing = TransferForward - TransferUp * 0.3;
			FVector FrontFacing = TransferForward + TransferUp * 0.4;
			if (ThrustWeight > 0.f)
			{
				// Move a single rigid shaft through the montage, keeping the grip points fixed on it.
				Axis = FMath::Lerp(Axis, ThrustAxis, ThrustWeight).GetSafeNormal();
				Rear = FMath::Lerp(Rear, ThrustGrip[1 - CarrySide] - ThrustAxis * (GripSpacing + 2.5), ThrustWeight);
				RearFacing = FMath::Lerp(RearFacing, -TransferRight * Sign - TransferUp * 0.82, ThrustWeight);
				FrontFacing = FMath::Lerp(FrontFacing, TransferRight * Sign - TransferUp * 0.36, ThrustWeight);
			}
			const FTransform RearGrip(FRotationMatrix::MakeFromZX(Axis, RearFacing).ToQuat(), Rear);
			const FTransform FrontGrip(FRotationMatrix::MakeFromZX(Axis, FrontFacing).ToQuat(), Rear + Axis * GripSpacing);
			// Present the shaft first. The other hand reaches it before its fingers close.
			PoseTransferArm(Pose, Component, CarrySide, FMath::SmoothStep(0.f, 0.66f, TwoHandProgress),
				&RearGrip, {}, EGripRoll::TwoHandSpear);
			PoseTransferArm(Pose, Component, 1 - CarrySide, FMath::SmoothStep(0.16f, 0.84f, TwoHandProgress),
				&FrontGrip, {}, EGripRoll::TwoHandSpear);
		}

		void ApplyThrustArms(FCompactPose& Pose) const
		{
			FCSPose<FCompactPose> Component;
			Component.InitPose(Pose);
			for (int32 Side = 0; Side < 2; ++Side)
			{
				const auto [ShoulderBone, ElbowBone, HandBone] = ThrustArm[Side];
				const auto& GripBones = HandGripBones[Side];
				if (!ShoulderBone.IsValid() || !ElbowBone.IsValid() || !HandBone.IsValid() ||
					GripBones.Num() != UE_ARRAY_COUNT(DawnCarryGrip::Bones))
				{
					continue;
				}
				FTransform Shoulder = Component.GetComponentSpaceTransform(ShoulderBone);
				FTransform Elbow = Component.GetComponentSpaceTransform(ElbowBone);
				FTransform Hand = Component.GetComponentSpaceTransform(HandBone);
				FVector Points[UE_ARRAY_COUNT(DawnCarryGrip::Bones)];
				for (int32 Index = 0; Index < GripBones.Num(); ++Index)
				{
					Points[Index] = Hand.InverseTransformPosition(Component.GetComponentSpaceTransform(GripBones[Index]).GetLocation());
				}
				const FTransform GripInHand = DawnCarryGrip::Frame(Points);
				const float Outward = Side == 0 ? 1.f : -1.f;
				const bool bRear = Side == CarrySide;
				const FVector AcrossShaft = -ThrustUp * (bRear ? 0.82f : 0.36f) + ThrustRight * (-Outward);
				const FQuat GripRotation = FRotationMatrix::MakeFromYX(-ThrustAxis, AcrossShaft).ToQuat();
				const FQuat HandRotation = GripRotation * GripInHand.GetRotation().Inverse();
				const FVector Wrist = ThrustGrip[Side] - HandRotation.RotateVector(GripInHand.GetLocation() * Hand.GetScale3D());
				const FVector ElbowPole = Shoulder.GetLocation() + ThrustForward * (bRear ? 8.f : 34.f) +
					ThrustRight * (Outward * (bRear ? 16.f : 35.f)) - ThrustUp * (bRear ? 50.f : 35.f);
				AnimationCore::SolveTwoBoneIK(Shoulder, Elbow, Hand, ElbowPole, Wrist, false, 1.0, 1.0);
				if (Side == 0)
				{
					AlignElbowHinge(Side, Shoulder, Elbow, Hand);
				}
				Hand.SetRotation(HandRotation);
				const FTransform Parent = Component.GetComponentSpaceTransform(Pose.GetParentBoneIndex(ShoulderBone));
				Pose[ShoulderBone].Blend(Pose[ShoulderBone], Shoulder.GetRelativeTransform(Parent), ThrustWeight);
				Pose[ElbowBone].Blend(Pose[ElbowBone], Elbow.GetRelativeTransform(Shoulder), ThrustWeight);
				Pose[HandBone].Blend(Pose[HandBone], Hand.GetRelativeTransform(Elbow), ThrustWeight);
			}
		}

		void ApplyRoastingArm(FCompactPose& Pose) const
		{
			const int32 Side = bCarryArmPose ? CarrySide : 0;
			const auto [ShoulderBone, ElbowBone, HandBone] = ThrustArm[Side];
			if (!ShoulderBone.IsValid() || !ElbowBone.IsValid() || !HandBone.IsValid())
			{
				return;
			}
			FCSPose<FCompactPose> Component;
			Component.InitPose(Pose);
			FTransform Shoulder = Component.GetComponentSpaceTransform(ShoulderBone);
			FTransform Elbow = Component.GetComponentSpaceTransform(ElbowBone);
			FTransform Hand = Component.GetComponentSpaceTransform(HandBone);
			
			FQuat GripInHand = Side == 0 ? HandAxes : LeftHandAxes;
			FVector PalmForward = FVector::ZeroVector;
			const auto& CarryGripBones = HandGripBones[Side];
			const bool bFitCarry = bCarryArmPose && CarryGripBones.Num() == UE_ARRAY_COUNT(DawnCarryGrip::Bones);
			if (bFitCarry)
			{
				FVector Points[UE_ARRAY_COUNT(DawnCarryGrip::Bones)];
				for (int32 I = 0; I < CarryGripBones.Num(); ++I)
				{
					Points[I] = Hand.InverseTransformPosition(Component.GetComponentSpaceTransform(CarryGripBones[I]).GetLocation());
				}
				GripInHand = DawnCarryGrip::Frame(Points).GetRotation();
				PalmForward = (Points[4] - Points[5]).GetSafeNormal();
			}
			const FVector Forward = FVector::CrossProduct(CookRight, CookUp).GetSafeNormal();
			const FVector ElbowOffset = bCarryArmPose
				? CookRight * ((Side == 0 ? 1.f : -1.f) * CVarElbowOut.GetValueOnAnyThread()) - CookUp * CVarElbowDown.GetValueOnAnyThread()
				: Forward * 28.f + CookRight * 36.f - CookUp * 18.f;
			AnimationCore::SolveTwoBoneIK(Shoulder, Elbow, Hand, Shoulder.GetLocation() + ElbowOffset,
				WristTarget, false, 1.0, 1.0);

			// Use the elbow-to-wrist line as the long axis of the palm. Turn the
			// skewer around the forearm so its roll cannot fold the hand sideways.
			const FVector Forearm = (Hand.GetLocation() - Elbow.GetLocation()).GetSafeNormal();
			FVector Across = FVector::VectorPlaneProject(RodAxis, Forearm).GetSafeNormal();
			if (Across.IsNearlyZero())
			{
				Across = FVector::VectorPlaneProject(bCarryArmPose ? -CookUp : CookRight, Forearm).GetSafeNormal();
			}
			Across = FQuat(Forearm, CookRoll).RotateVector(Across);
			const FQuat GripRotation = bFitCarry
				? FRotationMatrix::MakeFromYX(RodAxis, FQuat(RodAxis, CookRoll).RotateVector(Forearm)).ToQuat()
				: FRotationMatrix::MakeFromXY(Forearm, Across).ToQuat();
			Hand.SetRotation(GripRotation * GripInHand.Inverse());
			if (bFitCarry)
			{
				// Let the lower arm meet the grip with a neutral wrist.
				const FVector PalmDirection = Hand.GetRotation().RotateVector(PalmForward);
				const double LowerArmLength = FVector::Distance(Hand.GetLocation(), Elbow.GetLocation());
				Elbow.SetRotation(FQuat::FindBetweenNormals(Forearm, PalmDirection) * Elbow.GetRotation());
				Hand.SetLocation(Elbow.GetLocation() + PalmDirection * LowerArmLength);
			}
			// Retain part of the animated arm swing when carrying through a stride.
			const float ArmWeight = RoastWeight * (bCarryArmPose ? 1.f - 0.28f * CarryMotion : 1.f);
			const FTransform ShoulderParent = Component.GetComponentSpaceTransform(Pose.GetParentBoneIndex(ShoulderBone));
			Pose[ShoulderBone].Blend(Pose[ShoulderBone], Shoulder.GetRelativeTransform(ShoulderParent), ArmWeight);
			Pose[ElbowBone].Blend(Pose[ElbowBone], Elbow.GetRelativeTransform(Shoulder), ArmWeight);
			Pose[HandBone].Blend(Pose[HandBone], Hand.GetRelativeTransform(Elbow), ArmWeight);
		}

		void CacheGripPose(const FBoneContainer& Bones, const FReferenceSkeleton& ReferenceSkeleton)
		{
			const TArray<FTransform>& Local = ReferenceSkeleton.GetRefBonePose();
			TArray<FTransform> Component;
			FAnimationRuntime::FillUpComponentSpaceTransforms(ReferenceSkeleton, Local, Component);
			for (int32 Side = 0; Side < 2; ++Side)
			{
				const auto [UpperBone, LowerBone, HandBone] = ThrustArm[Side];
				bElbowHingeValid[Side] = false;
				if (!UpperBone.IsValid() || !LowerBone.IsValid() || !HandBone.IsValid()) { continue; }
				const FTransform& Shoulder = Component[Bones.MakeMeshPoseIndex(UpperBone).GetInt()];
				const FTransform& Elbow = Component[Bones.MakeMeshPoseIndex(LowerBone).GetInt()];
				const FTransform& Hand = Component[Bones.MakeMeshPoseIndex(HandBone).GetInt()];
				const FVector Upper = (Elbow.GetLocation() - Shoulder.GetLocation()).GetSafeNormal();
				const FVector Lower = (Hand.GetLocation() - Elbow.GetLocation()).GetSafeNormal();
				const FVector Hinge = FVector::CrossProduct(Upper, Lower).GetSafeNormal();
				bElbowHingeValid[Side] = !Hinge.IsNearlyZero();
				UpperArmFrame[Side] = Shoulder.GetRotation().Inverse() * FRotationMatrix::MakeFromXY(Upper, Hinge).ToQuat();
				ForearmFrame[Side] = Elbow.GetRotation().Inverse() * FRotationMatrix::MakeFromXY(Lower, Hinge).ToQuat();
			}
			FingerPoses.Reset();
			for (const TCHAR* Side : {TEXT("r"), TEXT("l")})
			{
				const auto Find = [&ReferenceSkeleton, Side](const TCHAR* Name)
				{
					return ReferenceSkeleton.FindBoneIndex(FName(FString::Printf(TEXT("%s_%s"), Name, Side)));
				};
				const int32 Index = Find(TEXT("index_01"));
				const int32 Middle = Find(TEXT("middle_01"));
				const int32 Pinky = Find(TEXT("pinky_01"));
				const int32 Hand = Find(TEXT("hand"));
				if (Index == INDEX_NONE || Middle == INDEX_NONE || Pinky == INDEX_NONE || Hand == INDEX_NONE)
				{
					continue;
				}
				const bool bRight = *Side == TEXT('r');
				const FVector Along = Component[Middle].GetLocation() - Component[Hand].GetLocation();
				const FVector Across = Component[Pinky].GetLocation() - Component[Index].GetLocation();
				if (bRight)
				{
					const FTransform& Wrist = Component[Hand];
					HandAxes = FRotationMatrix::MakeFromXY(Wrist.InverseTransformVectorNoScale(Along),
						Wrist.InverseTransformVectorNoScale(Across)).ToQuat();
				}
				else
				{
					const FTransform& Wrist = Component[Hand];
					LeftHandAxes = FRotationMatrix::MakeFromXY(Wrist.InverseTransformVectorNoScale(Along),
						Wrist.InverseTransformVectorNoScale(Across)).ToQuat();
				}
				// Across runs from the index knuckle to the pinky, so reverse the normal for the mirrored left hand.
				const FVector PalmNormal = FVector::CrossProduct(Across, Along).GetSafeNormal() * (bRight ? 1.f : -1.f);
				const FVector HandForward = Along.GetSafeNormal();
				const FVector HandWidth = FVector::VectorPlaneProject(Across, HandForward).GetSafeNormal();
				const TCHAR* Digits[] = {TEXT("index"), TEXT("middle"), TEXT("ring"), TEXT("pinky")};
				for (int32 Digit = 0; Digit < UE_ARRAY_COUNT(Digits); ++Digit)
				{
					const TCHAR* Finger = Digits[Digit];
					const int32 Metacarpal = Find(*FString::Printf(TEXT("%s_metacarpal"), Finger));
					if (Metacarpal != INDEX_NONE)
					{
						const FCompactPoseBoneIndex Bone = Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(Metacarpal));
						if (Bone.IsValid())
						{
							FingerPoses.Add({Bone, Local[Metacarpal], FQuat::Identity, FVector::ZeroVector,
								FVector::ZeroVector, 0.f, 0.f, INDEX_NONE, bRight, false});
						}
					}
					const int32 Knuckle = Find(*FString::Printf(TEXT("%s_01"), Finger));
					const float Lateral = Knuckle != INDEX_NONE
						? FVector::DotProduct(Component[Middle].GetLocation() - Component[Knuckle].GetLocation(), Across.GetSafeNormal()) : 0.f;
					const float Closing = FMath::Abs(Lateral) < 0.2f ? 0.f : (Lateral > 0.f ? 1.f : -1.f);
					for (int32 Joint = 0; Joint < 3; ++Joint)
					{
						const int32 MeshIndex = Find(*FString::Printf(TEXT("%s_%02d"), Finger, Joint + 1));
						if (MeshIndex == INDEX_NONE) { continue; }
						const FCompactPoseBoneIndex Bone = Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(MeshIndex));
						if (Bone.IsValid())
						{
							const int32 Neighbor = Find(*FString::Printf(TEXT("%s_%02d"), Finger, Joint == 2 ? 2 : Joint + 2));
							const FVector Direction = Neighbor == INDEX_NONE ? Along :
								(Component[Neighbor].GetLocation() - Component[MeshIndex].GetLocation()) * (Joint == 2 ? -1.f : 1.f);
							const FVector Hinge = FVector::CrossProduct(Direction, PalmNormal).GetSafeNormal();
							const FVector Axis = Component[MeshIndex].InverseTransformVectorNoScale(Hinge);
							const FVector SpreadAxis = Component[MeshIndex].InverseTransformVectorNoScale(PalmNormal);
							FingerPoses.Add({Bone, Local[MeshIndex], FQuat::Identity, Axis, SpreadAxis, Closing, GripCurl[Digit][Joint], Joint, bRight, false,
								CarryCurlExtra[Digit][Joint], FQuat::Identity, StickCurlExtra[Digit][Joint] + (bRight && Digit == 3 && Joint == 2 ? 15.f : 0.f)});
						}
					}
				}
				ThumbBend[bRight ? 0 : 1] = ThumbEnd[bRight ? 0 : 1] = FCompactPoseBoneIndex(INDEX_NONE);
				const int32 Thumb[] = {Find(TEXT("thumb_01")), Find(TEXT("thumb_02")), Find(TEXT("thumb_03"))};
				if (Thumb[0] == INDEX_NONE || Thumb[1] == INDEX_NONE || Thumb[2] == INDEX_NONE)
				{
					continue;
				}
				const FVector Opposed[] = {
					HandForward * 0.91f - HandWidth * 0.36f - PalmNormal * 0.17f,
					HandForward * 0.60f + HandWidth * 0.65f + PalmNormal * 0.20f,
					HandForward * 0.26f + HandWidth * 0.85f + PalmNormal * 0.33f
				};
				const float MaxSwing[] = {34.f, 60.f, 35.f};
				// Open the web at the base, then bring the thumb pad back onto the wood beside the index.
				const FVector CarryDirections[] = {
					HandForward * 0.70f - HandWidth * 0.56f + PalmNormal * 0.45f,
					HandForward * 0.72f - HandWidth * 0.39f + PalmNormal * 0.57f,
					HandForward * 0.38f + HandWidth * 0.91f + PalmNormal * 0.06f
				};
				ThumbBend[bRight ? 0 : 1] = Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(Thumb[1]));
				ThumbEnd[bRight ? 0 : 1] = Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(Thumb[2]));
				FTransform ThumbParent = Component[ReferenceSkeleton.GetParentIndex(Thumb[0])];
				FTransform CarryParent = ThumbParent;
				FQuat ParentThumbRoll = FQuat::Identity;
				for (int32 Joint = 0; Joint < 3; ++Joint)
				{
					const int32 MeshIndex = Thumb[Joint];
					const FVector ReferenceDirection = Joint < 2 ? Component[Thumb[Joint + 1]].GetLocation() - Component[MeshIndex].GetLocation()
						: Component[Thumb[2]].GetLocation() - Component[Thumb[1]].GetLocation();
					const FVector LocalDirection = Component[MeshIndex].InverseTransformVectorNoScale(ReferenceDirection);
					const auto AimJoint = [&](FTransform& Parent, const FVector& Aim, float Limit)
					{
						FTransform Posed = Local[MeshIndex] * Parent;
						const FQuat Swing = FQuat::FindBetweenVectors(Posed.TransformVectorNoScale(LocalDirection), Aim);
						const float Weight = FMath::Min(1.f, FMath::DegreesToRadians(Limit) / FMath::Max(UE_SMALL_NUMBER, Swing.GetAngle()));
						Posed.SetRotation(FQuat::Slerp(FQuat::Identity, Swing, Weight) * Posed.GetRotation());
						const FQuat Rotation = Posed.GetRelativeTransform(Parent).GetRotation();
						Parent = Posed;
						return Rotation;
					};
					const FQuat Grip = AimJoint(ThumbParent, Opposed[Joint], MaxSwing[Joint]);
					FQuat CarryGrip;
					{
						// The MetaHuman's right distal thumb extends along local -X.
						const FVector Axis = Joint == 2 && bRight ? -FVector::ForwardVector : LocalDirection.GetSafeNormal();
						constexpr float OppositionDegrees[] = {20.f, 38.f, 45.f};
						const FQuat Roll(Axis, FMath::DegreesToRadians(OppositionDegrees[Joint] * (bRight ? 1.f : -1.f)));
						CarryGrip = ParentThumbRoll.Inverse() * AimJoint(CarryParent, CarryDirections[Joint], Joint == 2 ? 65.f : 55.f) * Roll;
						ParentThumbRoll = Roll;
					}
					const FCompactPoseBoneIndex Bone = Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(MeshIndex));
					if (Bone.IsValid())
					{
						FingerPoses.Add({Bone, Local[MeshIndex], Grip, FVector::ZeroVector, FVector::ZeroVector, 0.f, 0.f, Joint, bRight, true, 0.f, CarryGrip});
					}
				}
			}
		}

		FAnimNode_RetargetPoseFromMesh Retarget;
		TArray<FCompactPoseBoneIndex> StanceBones;
		TArray<FFingerPose> FingerPoses;
		TMap<int32, FTransform> StandingPose;
		TOptional<uint16> CachedSerial;
		float StanceWeight = 0.f;
		float CarryWeight = 0.f;
		FCompactPoseBoneIndex RoastShoulder{INDEX_NONE};
		FCompactPoseBoneIndex RoastElbow{INDEX_NONE};
		FCompactPoseBoneIndex RoastHand{INDEX_NONE};
		bool bCarryArmPose = false;
		float CarryMotion = 0.f;
		TArray<FCompactPoseBoneIndex> HandGripBones[2];
		FCompactPoseBoneIndex ThumbBend[2], ThumbEnd[2];
		FCompactPoseBoneIndex ThrustArm[2][3];
		FCompactPoseBoneIndex TransferLeg[2][3];
		FCompactPoseBoneIndex TransferPelvis{INDEX_NONE};
		FCompactPoseBoneIndex TransferSpine{INDEX_NONE};
		TOptional<FDawnSpearTransferPose> TransferPose;
		TOptional<FDawnSpearHandoffPose> HandoffPose;
		int32 CarrySide = 0;
		float MaterialGrip[2] = {};
		float StickWeight[2] = {};
		float StickArmSupport = 1.f;
		bool bMaterialSpearCarry = false;
		float TwoHandProgress = 0.f;
		float CraftFocus = 0.f;
		float ImpactAge = 1.f;
		float ImpactStrength = 0.f;
		float ImpactTravel = 0.f;
		float ImpactTwist = 0.f;
		FVector ImpactDirection = FVector::ForwardVector;
		FVector ImpactRight = FVector::RightVector;
		float CryAge = -1.f;
		int32 ReactionTake = INDEX_NONE;
		FVector CryRight = FVector::RightVector;
		FVector ImpactAxis = FVector::ZeroVector;
		FCompactPoseBoneIndex WorkNeck{INDEX_NONE};
		FTransform TransferFeet[2];
		FVector TransferForward = FVector::ForwardVector;
		FVector TransferRight = FVector::RightVector;
		FVector TransferUp = FVector::UpVector;
		bool bTransferFeetPlanted = false;
		TArray<FCompactPoseBoneIndex> ArmBones;
		TMap<int32, FTransform> StandingArms;
		FVector ThrustGrip[2];
		FVector ThrustForward = FVector::ForwardVector;
		FVector ThrustRight = FVector::RightVector;
		FVector ThrustUp = FVector::UpVector;
		FVector ThrustAxis = FVector::ForwardVector;
		FQuat UpperArmFrame[2] = {FQuat::Identity, FQuat::Identity};
		FQuat ForearmFrame[2] = {FQuat::Identity, FQuat::Identity};
		bool bElbowHingeValid[2] = {};
		float ThrustWeight = 0.f;
		FQuat HandAxes = FQuat::Identity;
		FQuat LeftHandAxes = FQuat::Identity;
		FVector WristTarget = FVector::ZeroVector;
		FVector RodAxis = FVector::ForwardVector;
		FVector CookRight = FVector::RightVector;
		FVector CookUp = FVector::UpVector;
		float CookRoll = 0.f;
		float RoastWeight = 0.f;
		FString LastThumbSetting;
		FQuat ThumbOverride[3] = {FQuat::Identity, FQuat::Identity, FQuat::Identity};
		bool bOverrideThumb = false;
		bool bSampleStandingPose = false;
	};
}

UDawnCavemanAnimInstance::UDawnCavemanAnimInstance()
{
	static ConstructorHelpers::FObjectFinder<UIKRetargeter> Retargeter(TEXT(
		"/Game/StoneAge/Anim/RTG_Quinn_to_CavemanBody.RTG_Quinn_to_CavemanBody"));
	BodyRetargeter = Retargeter.Object;
}

FAnimInstanceProxy* UDawnCavemanAnimInstance::CreateAnimInstanceProxy()
{
	return new FCavemanAnimProxy(*this, BodyRetargeter);
}

void UDawnCavemanAnimInstance::DestroyAnimInstanceProxy(FAnimInstanceProxy* Proxy)
{
	delete Proxy;
}

USkeletalMeshComponent* UDawnCavemanAnimInstance::ConfigureCharacter(ACharacter& Character)
{
	USkeletalMeshComponent* Source = Character.GetMesh();
	if (!Source || !GetDefault<UDawnCavemanAnimInstance>()->BodyRetargeter)
	{
		return Source;
	}

	TInlineComponentArray<USkeletalMeshComponent*> Meshes(&Character);
	USkeletalMeshComponent** BodyPart = Meshes.FindByPredicate([Source](const USkeletalMeshComponent* Mesh)
	{
		return Mesh->GetFName() == TEXT("Body") && Mesh->LeaderPoseComponent.Get() == Source;
	});
	if (!BodyPart)
	{
		// Already configured: the Body drives its own animation and no longer follows the source.
		USkeletalMeshComponent** Done = Meshes.FindByPredicate([](const USkeletalMeshComponent* Mesh)
		{
			return Mesh->GetFName() == TEXT("Body") && Cast<UDawnCavemanAnimInstance>(Mesh->GetAnimInstance());
		});
		return Done ? *Done : Source;
	}

	USkeletalMeshComponent* Body = *BodyPart;
	Source->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
	Body->SetLeaderPoseComponent(nullptr);
	Body->AddTickPrerequisiteComponent(Source);
	Body->SetAnimInstanceClass(StaticClass());
	for (USkeletalMeshComponent* Mesh : Meshes)
	{
		if (Mesh->LeaderPoseComponent.Get() == Source)
		{
			Mesh->SetLeaderPoseComponent(Body);
		}
	}

	UCharacterMovementComponent* Movement = Character.GetCharacterMovement();
	Movement->MaxWalkSpeed = 480.f;
	Movement->MaxAcceleration = 1050.f;
	// On release the runner takes a short braking step before settling into idle.
	Movement->bUseSeparateBrakingFriction = true;
	Movement->BrakingFriction = 8.f;
	Movement->BrakingDecelerationWalking = 2400.f;
	Movement->GroundFriction = 6.f;
	Movement->RotationRate.Yaw = 360.f;
	return Body;
}






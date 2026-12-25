// The Dawn of Time. Copyright (c) 2026 Joseph Sack.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#include "DawnBuffaloAnimInstance.h"
#include "Animation/AnimSingleNodeInstanceProxy.h"
#include "Components/SkeletalMeshComponent.h"
#include "TwoBoneIK.h"

namespace
{
	class FBuffaloAnimProxy final : public FAnimSingleNodeInstanceProxy
	{
	public:
		explicit FBuffaloAnimProxy(UAnimInstance* Instance) : FAnimSingleNodeInstanceProxy(Instance) {}

		virtual void PreUpdate(UAnimInstance* Instance, float DeltaSeconds) override
		{
			FAnimSingleNodeInstanceProxy::PreUpdate(Instance, DeltaSeconds);
			auto* Buffalo = CastChecked<UDawnBuffaloAnimInstance>(Instance);
			Pitch = FMath::FInterpTo(Pitch, Buffalo->HeadPitch - 4.f * Buffalo->WarningPulse, DeltaSeconds, 14.f);
			Muzzle = FMath::FInterpTo(Muzzle, Buffalo->MuzzlePitch + 2.5f * Buffalo->WarningPulse, DeltaSeconds, 28.f);
			PitchAxis = Instance->GetSkelMeshComponent()->GetRelativeRotation().UnrotateVector(FVector::RightVector);
			Look = FMath::FInterpTo(Look, Buffalo->LookYaw, DeltaSeconds, 9.f);
			const float BankTarget = FMath::Clamp(Buffalo->TurnVelocity * Buffalo->GroundSpeed / 12500.f, -4.f, 4.f);
			Bank = FMath::FInterpTo(Bank, BankTarget, DeltaSeconds, 6.f);
			Brace = FMath::FInterpConstantTo(Brace, Buffalo->Brace, DeltaSeconds, 6.f);
			const float Rate = Buffalo->bPivot ? Buffalo->TurnVelocity : 0.f;
			StepWeight = FMath::FInterpConstantTo(StepWeight, FMath::SmoothStep(2.f, 35.f, FMath::Abs(Rate)), DeltaSeconds, 7.f);
			Phase = Buffalo->PivotPhase;
			Sweep = FMath::FInterpTo(Sweep, Buffalo->bPivot ? Buffalo->PivotSweep : 0.f, DeltaSeconds, 16.f);
			if (LastClip.Get() != Buffalo->GetCurrentAsset())
			{
				LastClip = Buffalo->GetCurrentAsset();
				FromPose = LastPose;
				BlendTime = 0.f;
			}
			BlendTime += DeltaSeconds;
		}

		virtual bool Evaluate(FPoseContext& Output) override
		{
			FAnimSingleNodeInstanceProxy::Evaluate(Output);
			// Blend from the last displayed stride, including interrupted transitions.
			const int32 Count = Output.Pose.GetNumBones();
			LastPose.SetNum(Count);
			const float Alpha = FMath::SmoothStep(0.f, 0.14f, BlendTime);
			for (FCompactPoseBoneIndex Bone : Output.Pose.ForEachBoneIndex())
			{
				FTransform& Local = Output.Pose[Bone];
				if (Alpha < 1.f && FromPose.Num() == Count)
				{
					Local.BlendWith(FromPose[Bone.GetInt()], 1.f - Alpha);
				}
				LastPose[Bone.GetInt()] = Local;
			}
			if (FMath::Abs(Pitch) + FMath::Abs(Look) + FMath::Abs(Bank) + Muzzle < .01f && StepWeight <= 0.f) { return true; }
			const FBoneContainer& Bones = Output.Pose.GetBoneContainer();
			const auto Find = [&](FName Name)
			{
				const int32 Index = Bones.GetReferenceSkeleton().FindBoneIndex(Name);
				return Index == INDEX_NONE ? FCompactPoseBoneIndex(INDEX_NONE) : Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(Index));
			};
			const FVector Up = FVector::UpVector;
			const FVector Forward = FVector::CrossProduct(PitchAxis, Up);
			const auto TurnBone = [&](FCompactPoseBoneIndex Bone, const FQuat& Rotation)
			{
				if (!Bone.IsValid()) { return; }
				FCSPose<FCompactPose> Component;
				Component.InitPose(Output.Pose);
				const FQuat Parent = Component.GetComponentSpaceTransform(Output.Pose.GetParentBoneIndex(Bone)).GetRotation();
				Output.Pose[Bone].SetRotation(Parent.Inverse() * Rotation * Parent * Output.Pose[Bone].GetRotation());
			};
			const auto Aim = [&](float Amount)
			{
				return FQuat(Up, FMath::DegreesToRadians(Look * Amount)) *
					FQuat(PitchAxis, FMath::DegreesToRadians(Pitch * Amount));
			};
			// Move the weight over the supporting pair and flex the knees a
			// little before reaching sideways. Keep bone lengths unchanged.
			if (StepWeight > 0.f || Brace > 0.f)
			{
				const auto Body = Find(TEXT("bip01"));
				if (Body.IsValid())
				{
					const float Beat = Phase * UE_TWO_PI;
					const FVector Shift = StepWeight * (PitchAxis * (1.8 * FMath::Sin(Beat)) -
						Up * (2.3 + .65 * FMath::Cos(2.f * Beat))) -
						Brace * (Forward * 5.5 + Up * 3.8);
					FCSPose<FCompactPose> Base;
					Base.InitPose(Output.Pose);
					Output.Pose[Body].AddToTranslation(Base.GetComponentSpaceTransform(Output.Pose.GetParentBoneIndex(Body)).InverseTransformVector(Shift));
					const auto Step = [&](FName EndName, float Offset, float Lift)
					{
						const auto End = Find(EndName);
						if (!End.IsValid()) { return; }
						const auto Joint = Output.Pose.GetParentBoneIndex(End);
						const auto Root = Output.Pose.GetParentBoneIndex(Joint);
						const auto Parent = Output.Pose.GetParentBoneIndex(Root);
						FTransform A = Base.GetComponentSpaceTransform(Root);
						FTransform B = Base.GetComponentSpaceTransform(Joint);
						FTransform C = Base.GetComponentSpaceTransform(End);
						// Counter-rotate the planted leg. During swing, recover the
						// full stride with zero ground velocity at both contacts.
						const float T = FMath::Frac(Phase + Offset);
						const float Swing = FMath::Clamp((T - .54f) / .46f, 0.f, 1.f);
						const float Arc = .27f - T + FMath::SmoothStep(0.f, 1.f, Swing);
						const FQuat Pivot(Up, FMath::DegreesToRadians(Arc * Sweep * StepWeight));
						const float Height = Lift * StepWeight * FMath::Square(FMath::Sin(UE_PI * Swing));
						const FVector Goal = Pivot.RotateVector(C.GetLocation()) + Up * Height - Shift;
						const FVector Axis = (C.GetLocation() - A.GetLocation()).GetSafeNormal();
						const FVector Bend = FVector::VectorPlaneProject(B.GetLocation() - A.GetLocation(), Axis);
						const FVector Pole = B.GetLocation() + Bend * 6.;
						const FQuat FootRotation = Pivot * C.GetRotation();
						AnimationCore::SolveTwoBoneIK(A, B, C, Pole, Goal, false, 1., 1.);
						const FQuat ParentRotation = Base.GetComponentSpaceTransform(Parent).GetRotation();
						Output.Pose[Root].SetRotation((ParentRotation.Inverse() * A.GetRotation()).GetNormalized());
						Output.Pose[Joint].SetRotation((A.GetRotation().Inverse() * B.GetRotation()).GetNormalized());
						Output.Pose[End].SetRotation((B.GetRotation().Inverse() * FootRotation).GetNormalized());
					};
					Step(TEXT("bip01_l_hand"), .5f, 10.f);
					Step(TEXT("bip01_r_hand"), 0.f, 10.f);
					Step(TEXT("bip01_l_horselink"), .04f, 8.f);
					Step(TEXT("bip01_r_horselink"), .54f, 8.f);
				}
			}
			TurnBone(Find(TEXT("bip01_spine1")), FQuat(Forward, FMath::DegreesToRadians(-Bank)));
			const auto Neck = Find(TEXT("bip01_neck"));
			if (Neck.IsValid())
			{
				// Both shoulder chains branch from the neck on this skeleton.
				// Cancel only the added neck motion at each shoulder socket.
				const FTransform Before = Output.Pose[Neck];
				TurnBone(Neck, Aim(.67f));
				for (const FName Name : {FName(TEXT("bip01_l_clavicle")), FName(TEXT("bip01_r_clavicle"))})
				{
					const auto Shoulder = Find(Name);
					if (Shoulder.IsValid() && Output.Pose.GetParentBoneIndex(Shoulder) == Neck)
					{
						Output.Pose[Shoulder] = (Output.Pose[Shoulder] * Before).GetRelativeTransform(Output.Pose[Neck]);
					}
				}
			}
			TurnBone(Find(TEXT("bip01_head")), Aim(.33f));
			// Buffalo_A1's partially weighted muzzle joint, separate from its head and ears.
			TurnBone(Find(TEXT("bone02")), FQuat(PitchAxis, FMath::DegreesToRadians(Muzzle)));
			return true;
		}

	private:
		TWeakObjectPtr<UAnimationAsset> LastClip;
		TArray<FTransform> FromPose;
		TArray<FTransform> LastPose;
		float BlendTime = 0.f;
		float Pitch = 0.f;
		float Muzzle = 0.f;
		float Look = 0.f;
		float Bank = 0.f;
		float Brace = 0.f;
		float StepWeight = 0.f;
		float Phase = 0.f;
		float Sweep = 0.f;
		FVector PitchAxis = FVector::RightVector;
	};
}

FAnimInstanceProxy* UDawnBuffaloAnimInstance::CreateAnimInstanceProxy()
{
	return new FBuffaloAnimProxy(this);
}

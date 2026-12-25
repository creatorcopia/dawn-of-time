// The Dawn of Time. Copyright (c) 2026 Joseph Sack.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include "Animation/AnimInstance.h"
#include "DawnSpearTransfer.h"
#include "DawnCavemanAnimInstance.generated.h"

class ACharacter;
class UIKRetargeter;
class USkeletalMeshComponent;

/** Retargets the hidden mannequin's pose onto the visible MetaHuman. */
UCLASS()
class UDawnCavemanAnimInstance : public UAnimInstance
{
	GENERATED_BODY()

public:
	UDawnCavemanAnimInstance();
	static USkeletalMeshComponent* ConfigureCharacter(ACharacter& Character);
	void BeginReaction(int32 Take, double AudioTime) { ReactionTake = Take; ReactionTime = AudioTime; }
	double GetReactionTime() const { return ReactionTime; }
	int32 GetReactionTake() const { return ReactionTake; }
	void ReactToImpact(FVector Direction, float Time, float Strength, float Twist, FVector Origin)
	{
		ImpactOrigin = Origin;
		ImpactDirection = Direction;
		ImpactTime = Time;
		ImpactStrength = Strength;
		ImpactTwist = Twist;
	}
	float GetImpactStrength() const { return ImpactStrength; }
	const FVector& GetImpactOrigin() const { return ImpactOrigin; }
	float GetImpactTwist() const { return ImpactTwist; }
	const FVector& GetImpactDirection() const { return ImpactDirection; }
	float GetImpactTime() const { return ImpactTime; }
	void SetSpearThrust(int32 MontageId, float ContactTime)
	{
		SpearMontageId = MontageId;
		SpearContactTime = ContactTime;
	}
	int32 GetSpearMontageId() const { return SpearMontageId; }
	float GetSpearContactTime() const { return SpearContactTime; }
	void SetCarryingSpear(bool bEnabled) { bCarryingSpear = bEnabled; if (!bEnabled) { bTwoHandedCarry = false; } }
	bool IsCarryingSpear() const { return bCarryingSpear; }
	void SetTwoHandedCarry(bool bEnabled) { bTwoHandedCarry = bEnabled; }
	bool IsTwoHandedCarry() const { return bTwoHandedCarry; }
	void SetMaterialGrip(int32 Side, bool Held, bool Stick = false) { MaterialGrip[Side] = Held; StickCarry[Side] = Stick; }
	bool IsHoldingStick(int32 Side) const { return StickCarry[Side]; }
	bool HasMaterialGrip(int32 Side) const { return MaterialGrip[Side]; }
	void SetCraftFocus(float Amount) { CraftFocus = Amount; }
	float GetCraftFocus() const { return CraftFocus; }
	void SetCarrySide(int32 Side) { CarrySide = Side; }
	int32 GetCarrySide() const { return CarrySide; }
	void SetRoastPose(TOptional<FVector> Wrist, const FVector& Point = FVector::ZeroVector, float Roll = 0.f, bool bCarryPose = false)
	{
		RoastWrist = Wrist;
		RoastPoint = Point;
		RoastRoll = Roll;
		bCarryArmPose = bCarryPose;
	}
	const TOptional<FVector>& GetRoastWrist() const { return RoastWrist; }
	const FVector& GetRoastPoint() const { return RoastPoint; }
	bool IsCarryArmPose() const { return bCarryArmPose; }
	float GetRoastRoll() const { return RoastRoll; }
	void SetSpearTransfer(TOptional<FDawnSpearTransferPose> Pose) { SpearTransfer = MoveTemp(Pose); }
	const TOptional<FDawnSpearTransferPose>& GetSpearTransfer() const { return SpearTransfer; }
	void SetSpearHandoff(TOptional<FDawnSpearHandoffPose> Pose) { SpearHandoff = MoveTemp(Pose); }
	const TOptional<FDawnSpearHandoffPose>& GetSpearHandoff() const { return SpearHandoff; }

protected:
	virtual FAnimInstanceProxy* CreateAnimInstanceProxy() override;
	virtual void DestroyAnimInstanceProxy(FAnimInstanceProxy* Proxy) override;

private:
	UPROPERTY()
	TObjectPtr<UIKRetargeter> BodyRetargeter;
	bool bCarryArmPose = false;
	int32 SpearMontageId = INDEX_NONE;
	float SpearContactTime = 0.f;
	bool bCarryingSpear = false;
	bool bTwoHandedCarry = false;
	bool MaterialGrip[2] = {};
	bool StickCarry[2] = {};
	float CraftFocus = 0.f;
	FVector ImpactDirection = FVector::ZeroVector;
	float ImpactTime = -1.f;
	float ImpactStrength = 0.f;
	FVector ImpactOrigin = FVector::ZeroVector;
	float ImpactTwist = 0.f;
	double ReactionTime = -10.;
	int32 ReactionTake = INDEX_NONE;
	int32 CarrySide = 0;
	TOptional<FVector> RoastWrist;
	FVector RoastPoint = FVector::ZeroVector;
	float RoastRoll = 0.f;
	TOptional<FDawnSpearTransferPose> SpearTransfer;
	TOptional<FDawnSpearHandoffPose> SpearHandoff;
};

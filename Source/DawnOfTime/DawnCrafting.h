// The Dawn of Time. Copyright (c) 2026 Joseph Sack.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "InputCoreTypes.h"
#include "DawnCrafting.generated.h"

class UStaticMesh;
class UMaterialInterface;
class UStaticMeshComponent;
class UAnimSequence;
class USoundWave;
class ACharacter;
class ADawnAnimal;
class ADawnFirePit;
class UDawnGatherSubsystem;
class USkeletalMeshComponent;
class ADawnStick;
struct FDawnSpearTransferPose;

/** Coordinates visible gathering, tool assembly, and handling of the carried spear. */
UCLASS()
class DAWNOFTIME_API ADawnCrafting : public AActor
{
	GENERATED_BODY()

public:
	ADawnCrafting();
	bool IsAssembling() const { return bAssembling; }
	virtual void Tick(float DeltaSeconds) override;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn|Craft")
	FKey CraftKey = EKeys::C;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn|Gather")
	FKey GatherKey = EKeys::V;

	UPROPERTY(EditAnywhere, Category = "Dawn|Gather", meta = (ClampMin = "50", Units = "cm"))
	float PickupRadius = 200.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn|Gather")
	FKey SetStickDownKey = EKeys::B;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn|Gather")
	FKey RingStoneKey = EKeys::N;
	FString RingPrompt;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn|Gather")
	FKey GrassKey = EKeys::Q;
	UPROPERTY(EditAnywhere, Category = "Dawn|Gather", meta = (ClampMin = "50", Units = "cm"))
	float GrassWalkRadius = 500.f;
	FString GrassPrompt;
	bool HoldingGrass() const { return bGrassHeld; }
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn|Gather")
	FKey SwitchStickKey = EKeys::J;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn|Craft")
	FKey SpearTransferKey = EKeys::G;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn|Craft")
	FKey SpearSwitchKey = EKeys::H;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn|Craft")
	FKey SpearGripKey = EKeys::Y;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn|Craft")
	int32 SpearSticks = 2;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn|Craft")
	int32 SpearStones = 1;

	/** Shaft mesh (defaults to the engine cylinder) and its bark material. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn|Craft")
	TObjectPtr<UStaticMesh> ShaftMesh;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn|Craft")
	TObjectPtr<UMaterialInterface> ShaftMaterial;

	/** Stone point lashed to the end. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn|Craft")
	TObjectPtr<UStaticMesh> TipMesh;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn|Craft")
	TObjectPtr<UMaterialInterface> TipMaterial;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn|Craft")
	FVector TipScale = FVector(0.05f, 0.05f, 0.11f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn|Craft")
	FName HandSocket = TEXT("HandGrip_R");

	/** Spear length in cm. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn|Craft")
	float SpearLength = 170.f;

	/** How the spear sits in the hand, relative to the socket. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn|Craft")
	FVector GripOffset = FVector(0.f, 0.f, 0.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn|Craft")
	FRotator GripRotation = FRotator(0.f, 0.f, -90.f);

	/** Put meat on a lit fire or collect a finished roast. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn|Cooking")
	FKey RoastKey = EKeys::F;

	/** Eat a piece of cooked meat from the inventory. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn|Craft")
	FKey EatKey = EKeys::R;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn|Craft")
	FKey ThrowKey = EKeys::T;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn|Craft")
	float MeatHeal = 40.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn|Craft")
	float MeatWarmth = 25.f;

	/** Shown by the HUD when crafting is possible. */
	UPROPERTY(Transient, BlueprintReadOnly, Category = "Dawn|Craft")
	FString PromptText;

	/** Spear thrust played on the player (retargeted Mixamo stab). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn|Craft")
	TObjectPtr<UAnimSequence> ThrustAnim;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn|Craft")
	float ThrustPlayRate = 1.2f;

	/** Plays the thrust; returns seconds until the point would strike (0 if no animation). */
	UFUNCTION(BlueprintCallable, Category = "Dawn|Craft")
	float PlayThrust();

	/** Fraction of the thrust animation around which the point can make contact. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dawn|Craft")
	float ThrustImpactFraction = 0.33f;

	bool TryThrust(ADawnAnimal& Animal);
	bool InCloseup() const;
	FString HarvestPrompt(const UDawnGatherSubsystem& Gather) const;
	void TryHarvest(ADawnAnimal& Animal);

	UPROPERTY(EditAnywhere, Category = "Dawn|Craft")
	FKey KnifeKey = EKeys::K;

	/** Builds the spear right away (testing helper). */
	UFUNCTION(BlueprintCallable, Category = "Dawn|Craft")
	void GiveSpear();

protected:
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	struct FHeldMaterial
	{
		TWeakObjectPtr<ADawnStick> Item;
		int32 Side = 0;
		FVector LocalGrip = FVector::ZeroVector;
		FVector OtherGrip = FVector::ZeroVector;
		TOptional<FTransform> ReceivedHold;
	};
	TArray<FHeldMaterial> HeldMaterials;
	TArray<FHeldMaterial> PackedMaterials;
	enum class EFieldScene : uint8 { None, Hunt, MakeKnife, ApproachCarcass, Carve };
	EFieldScene FieldScene = EFieldScene::None;
	TWeakObjectPtr<ADawnAnimal> SceneAnimal;
	TWeakObjectPtr<ADawnStick> KnifeStone;
	TWeakObjectPtr<APlayerController> SceneController;
	TWeakObjectPtr<AActor> PreviousView;
	UPROPERTY() TObjectPtr<class ACameraActor> FieldCamera;
	UPROPERTY() TObjectPtr<class URectLightComponent> FieldFill;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> FieldKnife;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> HarvestPortion;
	FVector WorkPoint = FVector::ZeroVector;
	float SceneTime = 0.f;
	float ApproachSide = 1.f;
	bool bKnifeDrawn = false;
	bool bSeparateStones = false;
	FTransform StoneStart[2];
	bool bPortionLifted = false;
	FTransform PortionInHand = FTransform::Identity;
	TOptional<FTransform> ReleasedCutInBasket;
	FTransform HarvestSeat = FTransform::Identity;
	bool bCutStored = false;
	struct FPackedCut
	{
		TWeakObjectPtr<UStaticMeshComponent> Mesh;
		int32 Servings;
	};
	TArray<FPackedCut> PackedCuts;
	FTransform CutSeat() const;
	void UpdateHarvestStow(FDawnSpearTransferPose& Support, const FVector& Lifted, float Time);
	void StoreCut(const FTransform& Seat, int32 Servings);
	void UpdatePackedCuts(int32 RawMeat);
	bool CanStartFieldWork() const;
	bool UpdateFieldScene(APlayerController& PC, ACharacter& Character, UDawnGatherSubsystem& Gather, float DeltaSeconds);
	void AnimateFieldWork(ACharacter& Character, UDawnGatherSubsystem& Gather);
	void BeginFieldView(APlayerController& PC, ACharacter& Character);
	void EndFieldView();
	void FrameFieldView(ACharacter& Character);
	void EndFieldScene();
	void ReleaseFieldCamera();
	void SeatWorkingStones(float Time);
	FTransform FieldHand(int32 Side) const;
	FTransform KnifeAtBelt(const ACharacter& Character) const;
	void PlaceKnife(const FTransform& Grip);
	UPROPERTY() TObjectPtr<class UInstancedStaticMeshComponent> Pack;
	enum class EPackAction : uint8 { None, Weave, Stow, Retrieve };
	EPackAction PackAction = EPackAction::None;
	FTransform PackMoveStart;
	FTransform PackHandStart;
	FTransform PackStickInHand;
	FTransform PackStickGrasp;
	FTransform PackStickSeat;
	bool bPackStickInHand = false;
	void UpdatePackStickGrip(const FHeldMaterial& Entry, float Time);
	static FVector BasketSlotCenter(int32 Slot, double Height);
	FTransform PackSlot(const FHeldMaterial& Entry, int32 Slot) const;
	bool bWearingPack = false;
	TMap<TWeakObjectPtr<ADawnStick>, FVector> WeaveStockScales;
	static constexpr int32 PackCapacity = 6;
	void UpdateBasketWeave(ACharacter& Character, float Time);
	void FinishBasketWeave();
	void UpdateWornStraps();
	void WearPack(ACharacter& Character, USkeletalMeshComponent& Body);
	bool UpdatePack(APlayerController& PC, ACharacter& Character, UDawnGatherSubsystem& Gather, float DeltaSeconds);
public:
	bool HasPack() const { return bWearingPack; }
	int32 PackCount() const { return PackedMaterials.Num() + PackedCuts.Num(); }
private:
	TWeakObjectPtr<ADawnStick> PickupItem;
	TWeakObjectPtr<APlayerController> PickupApproachController;
	FVector PickupStance = FVector::ZeroVector;
	float PickupApproachSeconds = 0.f;
	FTransform PickupGrip;
	FVector PickupOtherGrip;
	FTransform PickupRelative;
	float PickupFacing = 0.f;
	float PickupStartYaw = 0.f;
	int32 PickupSide = 0;
	bool bPickupContact = false;
	bool bPlacingMaterial = false;
	int32 RingSlot = INDEX_NONE;
	bool ApproachStoneSlot(APlayerController& PC, ACharacter& Character, UDawnGatherSubsystem& Gather, const FTransform& Hand, float DeltaSeconds);
	bool bFramingFirePit = false;
	enum class EGrassAction : uint8 { None, ApproachPick, Pull, Carry, ApproachLay, Lay };
	EGrassAction GrassAction = EGrassAction::None;
	UPROPERTY() TObjectPtr<UStaticMesh> GrassMesh;
	UPROPERTY(Transient) TArray<TObjectPtr<UStaticMeshComponent>> GrassPatches;
	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> Sheaf;
	bool bGrassHeld = false;
	bool bGrassSeeded = false;
	int32 GrassSide = 0;
	FVector GrassTarget = FVector::ZeroVector;
	FTransform GrassInHand;
	void SeedGrass(ACharacter& Character);
	bool UpdateGrass(APlayerController& PC, ACharacter& Character, UDawnGatherSubsystem& Gather,
		const FTransform (&Hands)[2], float DeltaSeconds);
	TWeakObjectPtr<ADawnFirePit> PlacementFire;
	TWeakObjectPtr<ADawnFirePit> ApproachingFire;
	TWeakObjectPtr<ADawnStick> FireBranch;
	TOptional<FTransform> FireRest;
	FVector WoodOutward = FVector::ForwardVector;
	FTransform PlacementStart;
	float FireApproachTime = 0.f;
	TWeakObjectPtr<ADawnFirePit> StrikingFire;
	FVector TinderPoint = FVector::ZeroVector;
	int32 Scrapes = 0;
	UPROPERTY() TObjectPtr<USoundWave> FireStrokeSounds[5];
	int32 NextScrapeSound = 0;
	bool bThrowingMaterial = false;
	FTransform PlacementGrip;
	FTransform PlacementRelative;
	TWeakObjectPtr<ADawnStick> SwitchingStick;
	FTransform StickHandRelative;
	FTransform StickHandoffStart;
	FTransform StickHandoffCenter;
	FVector StickCatchPoint;
	int32 StickFrom = 0;
	bool bStickTransferred = false;
	bool bAssembling = false;
	TArray<TWeakObjectPtr<ADawnStick>> Ingredients;
	TArray<FTransform> AssemblyStart;
	TArray<FTransform> AssemblyFinish;

	bool UpdateMaterials(APlayerController& PC, ACharacter& Character, UDawnGatherSubsystem& Gather, float DeltaSeconds);
	void UpdateAssembly(ACharacter& Character, UDawnGatherSubsystem& Gather, float DeltaSeconds);
	void ClearMaterialAction();
	void PrepareCharacter(ACharacter& Character);
	void AttachSpear(APawn* Pawn);
	void FinishThrust();
	void UpdateGrip();
	void UpdateFood(APlayerController& PC, APawn& Player, UDawnGatherSubsystem& Gather, float DeltaSeconds);
	void UpdateRoastPose(ACharacter* Character, ADawnFirePit* Fire, float DeltaSeconds);
	bool UpdateSpearTransfer(APlayerController& PC, ACharacter& Character, UDawnGatherSubsystem& Gather, float DeltaSeconds);
	bool UpdateSpearHandoff(APlayerController& PC, ACharacter& Character, UDawnGatherSubsystem& Gather, float DeltaSeconds);
	void BeginSpearHandling(APlayerController& PC, ACharacter& Character);
	FName GetSpearHandSocket(const USkeletalMeshComponent& Body) const;
	TOptional<FTransform> FindSpearRest(const ACharacter& Character) const;
	void FinishSpearTransfer();

	UPROPERTY() TObjectPtr<USceneComponent> SpearRoot;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> Shaft;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> Tip;
	TWeakObjectPtr<APawn> SpearOwner;
	TWeakObjectPtr<ACharacter> PreparedCharacter;
	TWeakObjectPtr<USkeletalMeshComponent> VisibleBody;
	TWeakObjectPtr<APlayerController> ThrustController;
	TWeakObjectPtr<ADawnAnimal> ThrustTarget;
	TWeakObjectPtr<ADawnFirePit> HeldRoast;
	FTransform AttachedGrip;
	FTransform SpearRest;
	FTransform TransferCarry;
	FTransform TransferRecoveryGrip;
	FTransform HandoffCenter;
	FTransform HandoffContact;
	TWeakObjectPtr<APlayerController> TransferController;
	float TransferTime = 0.f;
	float LastTransferStep = 0.f;
	uint8 TransferMovementMode = 0;
	bool bSpearOnGround = false;
	bool bTransferringSpear = false;
	bool bPickingUpSpear = false;
	bool bTransferContactFailed = false;
	bool bSwitchingHands = false;
	int32 CarrySide = 0;
	int32 HandoffFrom = 0;
	TOptional<FVector> PreviousTipPosition;
	TOptional<float> ThrustAimYaw;
	float ThrustStartYaw = 0.f;
	int32 ThrustMontageId = INDEX_NONE;
};

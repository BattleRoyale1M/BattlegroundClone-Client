#include "Combat/LagCompensationComponent.h"

#include "GameFramework/Character.h"
#include "Components/SkeletalMeshComponent.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "PhysicsEngine/SkeletalBodySetup.h"
#include "DrawDebugHelpers.h"
#include "Engine/World.h"

ULagCompensationComponent::ULagCompensationComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;
	PrimaryComponentTick.TickGroup = TG_PostUpdateWork;
}

void ULagCompensationComponent::BeginPlay()
{
	Super::BeginPlay();

	AActor* Owner = GetOwner();
	if (!Owner || !Owner->HasAuthority())
	{
		return;
	}

	if (const ACharacter* Character = Cast<ACharacter>(Owner))
	{
		Mesh = Character->GetMesh();
	}
	CacheHitBones();

	if (HitBoneIndices.Num() > 0)
	{
		SetComponentTickEnabled(true);
		UE_LOG(LogTemp, Log, TEXT("LagComp %s: recording %d bodies"), *Owner->GetName(), HitBoneIndices.Num());
	}
}

void ULagCompensationComponent::CacheHitBones()
{
	HitBones.Reset();
	HitBoneIndices.Reset();

	const UPhysicsAsset* PhysicsAsset = Mesh ? Mesh->GetPhysicsAsset() : nullptr;
	if (!PhysicsAsset)
	{
		return;
	}

	for (const TObjectPtr<USkeletalBodySetup>& BodySetup : PhysicsAsset->SkeletalBodySetups)
	{
		const int32 BoneIndex = BodySetup ? Mesh->GetBoneIndex(BodySetup->BoneName) : INDEX_NONE;
		HitBones.Add(BodySetup ? BodySetup->BoneName : NAME_None);
		HitBoneIndices.Add(BoneIndex);
	}
}

void ULagCompensationComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	FLagCompFrame Frame;
	SaveFrame(Frame);
	FrameHistory.AddHead(MoveTemp(Frame));

	while (FrameHistory.Num() > 2
		&& FrameHistory.GetHead()->GetValue().Time - FrameHistory.GetTail()->GetValue().Time > MaxRecordTime)
	{
		FrameHistory.RemoveNode(FrameHistory.GetTail());
	}

	if (bDrawDebug)
	{
		DrawFrame(FrameHistory.GetHead()->GetValue(), FColor::Orange, 0.f);
	}
}

void ULagCompensationComponent::SaveFrame(FLagCompFrame& OutFrame) const
{
	OutFrame.Time = GetWorld()->GetTimeSeconds();
	OutFrame.BoneTransforms.Reset(HitBoneIndices.Num());

	for (const int32 BoneIndex : HitBoneIndices)
	{
		OutFrame.BoneTransforms.Add(BoneIndex != INDEX_NONE ? Mesh->GetBoneTransform(BoneIndex) : FTransform::Identity);
	}
}

void ULagCompensationComponent::DrawFrame(const FLagCompFrame& Frame, const FColor& Color, float Duration) const
{
	const UPhysicsAsset* PhysicsAsset = Mesh ? Mesh->GetPhysicsAsset() : nullptr;
	if (!PhysicsAsset)
	{
		return;
	}

	const UWorld* World = GetWorld();
	const int32 Count = FMath::Min(PhysicsAsset->SkeletalBodySetups.Num(), Frame.BoneTransforms.Num());
	for (int32 Index = 0; Index < Count; ++Index)
	{
		const USkeletalBodySetup* BodySetup = PhysicsAsset->SkeletalBodySetups[Index];
		if (!BodySetup || HitBoneIndices[Index] == INDEX_NONE)
		{
			continue;
		}

		const FTransform& BoneTransform = Frame.BoneTransforms[Index];

		for (const FKSphylElem& Capsule : BodySetup->AggGeom.SphylElems)
		{
			const FVector Center = BoneTransform.TransformPosition(Capsule.Center);
			const FQuat Rotation = BoneTransform.GetRotation() * Capsule.Rotation.Quaternion();
			DrawDebugCapsule(World, Center, Capsule.Length * 0.5f + Capsule.Radius, Capsule.Radius, Rotation, Color, false, Duration);
		}

		for (const FKSphereElem& Sphere : BodySetup->AggGeom.SphereElems)
		{
			DrawDebugSphere(World, BoneTransform.TransformPosition(Sphere.Center), Sphere.Radius, 8, Color, false, Duration);
		}

		for (const FKBoxElem& Box : BodySetup->AggGeom.BoxElems)
		{
			const FVector Center = BoneTransform.TransformPosition(Box.Center);
			const FQuat Rotation = BoneTransform.GetRotation() * Box.Rotation.Quaternion();
			DrawDebugBox(World, Center, FVector(Box.X, Box.Y, Box.Z) * 0.5f, Rotation, Color, false, Duration);
		}
	}
}

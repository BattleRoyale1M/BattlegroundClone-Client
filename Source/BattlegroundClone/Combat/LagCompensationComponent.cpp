#include "Combat/LagCompensationComponent.h"

#include "GameFramework/Character.h"
#include "Components/SkeletalMeshComponent.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "PhysicsEngine/SkeletalBodySetup.h"
#include "DrawDebugHelpers.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"

static TAutoConsoleVariable<int32> CVarLagCompEnabled(
	TEXT("LagComp.Enabled"), 1,
	TEXT("1: 원격 클라가 직접 판정하고 서버가 되감아 확인, 0: 기존 서버 투사체 판정"));

static TAutoConsoleVariable<int32> CVarLagCompDrawDebug(
	TEXT("LagComp.DrawDebug"), 0,
	TEXT("서버 판정 부위 디버그 드로우 (현재 = 주황, 되감기 = 하늘, 확인 결과 = 초록/빨강)"));

static TAutoConsoleVariable<float> CVarLagCompDebugRewindDelay(
	TEXT("LagComp.DebugRewindDelay"), 0.f,
	TEXT("DrawDebug 중 N초 전 판정 부위를 함께 그림"));

bool ULagCompensationComponent::IsLagCompEnabled()
{
	return CVarLagCompEnabled.GetValueOnGameThread() != 0;
}

bool ULagCompensationComponent::IsDebugDrawEnabled()
{
	return CVarLagCompDrawDebug.GetValueOnGameThread() != 0;
}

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

	if (IsDebugDrawEnabled())
	{
		const FLagCompFrame& Newest = FrameHistory.GetHead()->GetValue();
		DrawFrame(Newest, FColor::Orange, 0.f);

		const float DebugRewindDelay = CVarLagCompDebugRewindDelay.GetValueOnGameThread();
		FLagCompFrame Rewound;
		if (DebugRewindDelay > 0.f && GetFrameAt(Newest.Time - DebugRewindDelay, Rewound))
		{
			DrawFrame(Rewound, FColor::Cyan, 0.f);
		}
	}
}

bool ULagCompensationComponent::GetFrameAt(double Time, FLagCompFrame& OutFrame) const
{
	using FNode = TDoubleLinkedList<FLagCompFrame>::TDoubleLinkedListNode;

	const FNode* Younger = FrameHistory.GetHead();
	if (!Younger)
	{
		return false;
	}
	if (Time >= Younger->GetValue().Time)
	{
		OutFrame = Younger->GetValue();
		return true;
	}
	if (Time < FrameHistory.GetTail()->GetValue().Time)
	{
		return false;
	}

	const FNode* Older = Younger->GetNextNode();
	while (Older && Older->GetValue().Time > Time)
	{
		Younger = Older;
		Older = Older->GetNextNode();
	}
	if (!Older)
	{
		return false;
	}

	InterpFrames(Older->GetValue(), Younger->GetValue(), Time, OutFrame);
	return true;
}

void ULagCompensationComponent::InterpFrames(const FLagCompFrame& Older, const FLagCompFrame& Younger, double Time, FLagCompFrame& OutFrame)
{
	const double Span = Younger.Time - Older.Time;
	const float Alpha = Span > UE_SMALL_NUMBER ? static_cast<float>(FMath::Clamp((Time - Older.Time) / Span, 0.0, 1.0)) : 1.f;

	const int32 Count = FMath::Min(Older.BoneTransforms.Num(), Younger.BoneTransforms.Num());
	OutFrame.Time = Time;
	OutFrame.BoneTransforms.SetNum(Count);

	for (int32 Index = 0; Index < Count; ++Index)
	{
		const FTransform& From = Older.BoneTransforms[Index];
		const FTransform& To = Younger.BoneTransforms[Index];
		OutFrame.BoneTransforms[Index] = FTransform(
			FQuat::Slerp(From.GetRotation(), To.GetRotation(), Alpha),
			FMath::Lerp(From.GetLocation(), To.GetLocation(), Alpha),
			To.GetScale3D());
	}
}

bool ULagCompensationComponent::ConfirmHit(const FLagCompFrame& Frame, const FVector& TraceStart, const FVector& InitialVelocity,
	float GravityZ, float MaxDistance, float BulletRadius, FHitResult& OutHit) const
{
	const int32 Count = FMath::Min(HitBones.Num(), Frame.BoneTransforms.Num());
	const float Speed = InitialVelocity.Size();
	if (Count == 0 || Speed < UE_KINDA_SMALL_NUMBER)
	{
		return false;
	}

	TArray<int32, TInlineAllocator<32>> Order;
	for (int32 Index = 0; Index < Count; ++Index)
	{
		if (HitBoneIndices[Index] == INDEX_NONE)
		{
			continue;
		}
		if (HitBones[Index] == TEXT("head"))
		{
			Order.Insert(Index, 0);
		}
		else
		{
			Order.Add(Index);
		}
	}

	constexpr float StepTime = 0.01f;
	const FVector Gravity(0.f, 0.f, GravityZ);
	const float MaxTime = MaxDistance / Speed + StepTime;
	const bool bDraw = IsDebugDrawEnabled();

	FVector A = TraceStart;
	FVector Velocity = InitialVelocity;
	for (float T = 0.f; T < MaxTime; T += StepTime)
	{
		const FVector NextVelocity = Velocity + Gravity * StepTime;
		const FVector B = A + (Velocity + NextVelocity) * 0.5f * StepTime;

		for (const int32 Index : Order)
		{
			FVector Impact;
			if (SegmentHitsBody(Index, Frame.BoneTransforms[Index], A, B, BulletRadius, Impact))
			{
				OutHit = FHitResult(GetOwner(), Mesh, Impact, -(B - A).GetSafeNormal());
				OutHit.ImpactPoint = Impact;
				OutHit.TraceStart = TraceStart;
				OutHit.TraceEnd = B;
				OutHit.BoneName = HitBones[Index];
				OutHit.bBlockingHit = true;
				if (bDraw)
				{
					DrawDebugLine(GetWorld(), TraceStart, Impact, FColor::Green, false, 3.f);
					DrawDebugPoint(GetWorld(), Impact, 12.f, FColor::Green, false, 3.f);
				}
				return true;
			}
		}

		if (bDraw)
		{
			DrawDebugLine(GetWorld(), A, B, FColor::Red, false, 3.f);
		}
		A = B;
		Velocity = NextVelocity;
	}
	return false;
}

bool ULagCompensationComponent::SegmentHitsBody(int32 BodyIndex, const FTransform& BoneTransform, const FVector& A, const FVector& B,
	float BulletRadius, FVector& OutImpact) const
{
	const UPhysicsAsset* PhysicsAsset = Mesh ? Mesh->GetPhysicsAsset() : nullptr;
	if (!PhysicsAsset || !PhysicsAsset->SkeletalBodySetups.IsValidIndex(BodyIndex) || !PhysicsAsset->SkeletalBodySetups[BodyIndex])
	{
		return false;
	}

	const FKAggregateGeom& AggGeom = PhysicsAsset->SkeletalBodySetups[BodyIndex]->AggGeom;
	const float Scale = BoneTransform.GetMaximumAxisScale();

	for (const FKSphylElem& Capsule : AggGeom.SphylElems)
	{
		const FVector Center = BoneTransform.TransformPosition(Capsule.Center);
		const FQuat Rotation = BoneTransform.GetRotation() * Capsule.Rotation.Quaternion();
		const FVector HalfAxis = Rotation.GetAxisZ() * (Capsule.Length * 0.5f * Scale);

		FVector OnSegment, OnAxis;
		FMath::SegmentDistToSegmentSafe(A, B, Center - HalfAxis, Center + HalfAxis, OnSegment, OnAxis);
		if (FVector::DistSquared(OnSegment, OnAxis) <= FMath::Square(Capsule.Radius * Scale + BulletRadius))
		{
			OutImpact = OnSegment;
			return true;
		}
	}

	for (const FKSphereElem& Sphere : AggGeom.SphereElems)
	{
		const FVector Center = BoneTransform.TransformPosition(Sphere.Center);
		const FVector OnSegment = FMath::ClosestPointOnSegment(Center, A, B);
		if (FVector::DistSquared(OnSegment, Center) <= FMath::Square(Sphere.Radius * Scale + BulletRadius))
		{
			OutImpact = OnSegment;
			return true;
		}
	}

	for (const FKBoxElem& Box : AggGeom.BoxElems)
	{
		const FTransform BoxTransform = FTransform(Box.Rotation.Quaternion(), Box.Center) * BoneTransform;
		const FVector LocalA = BoxTransform.InverseTransformPosition(A);
		const FVector LocalB = BoxTransform.InverseTransformPosition(B);
		const FVector Extent = FVector(Box.X, Box.Y, Box.Z) * 0.5f + FVector(BulletRadius / FMath::Max(Scale, UE_KINDA_SMALL_NUMBER));
		if (FMath::LineBoxIntersection(FBox(-Extent, Extent), LocalA, LocalB, LocalB - LocalA))
		{
			OutImpact = BoxTransform.TransformPosition(FMath::ClosestPointOnSegment(FVector::ZeroVector, LocalA, LocalB));
			return true;
		}
	}
	return false;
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

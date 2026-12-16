#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Containers/List.h"
#include "LagCompensationComponent.generated.h"

class USkeletalMeshComponent;

struct FLagCompFrame
{
	double Time = 0.0;
	TArray<FTransform> BoneTransforms;
};

UCLASS(ClassGroup = (Combat), meta = (BlueprintSpawnableComponent))
class BATTLEGROUNDCLONE_API ULagCompensationComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	ULagCompensationComponent();

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	const TDoubleLinkedList<FLagCompFrame>& GetFrameHistory() const { return FrameHistory; }
	const TArray<FName>& GetHitBones() const { return HitBones; }

	bool GetFrameAt(double Time, FLagCompFrame& OutFrame) const;

	void DrawFrame(const FLagCompFrame& Frame, const FColor& Color, float Duration) const;

protected:
	virtual void BeginPlay() override;

	UPROPERTY(EditDefaultsOnly, Category = "LagCompensation")
	float MaxRecordTime = 0.4f;

	UPROPERTY(EditAnywhere, Category = "LagCompensation")
	bool bDrawDebug = false;

	UPROPERTY(EditAnywhere, Category = "LagCompensation", meta = (ClampMin = "0.0"))
	float DebugRewindDelay = 0.f;

private:
	void CacheHitBones();
	void SaveFrame(FLagCompFrame& OutFrame) const;
	static void InterpFrames(const FLagCompFrame& Older, const FLagCompFrame& Younger, double Time, FLagCompFrame& OutFrame);

	UPROPERTY(Transient)
	TObjectPtr<USkeletalMeshComponent> Mesh;

	TArray<FName> HitBones;
	TArray<int32> HitBoneIndices;
	TDoubleLinkedList<FLagCompFrame> FrameHistory;
};

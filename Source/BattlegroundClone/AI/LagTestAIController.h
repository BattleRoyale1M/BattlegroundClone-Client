#pragma once

#include "CoreMinimal.h"
#include "AIController.h"
#include "LagTestAIController.generated.h"

UCLASS()
class BATTLEGROUNDCLONE_API ALagTestAIController : public AAIController
{
	GENERATED_BODY()

public:
	ALagTestAIController();
	virtual void Tick(float DeltaTime) override;

protected:
	virtual void OnPossess(APawn* InPawn) override;

	UPROPERTY(EditDefaultsOnly, Category = "LagTest")
	float StrafeHalfDistance = 400.f;

	UFUNCTION()
	void OnDummyHealthChanged(float Health, float MaxHealth);

private:
	FVector PointA = FVector::ZeroVector;
	FVector PointB = FVector::ZeroVector;
	bool bMovingToB = true;
	bool bHealing = false;
	float LastHealth = 0.f;
	int32 HitCount = 0;
};

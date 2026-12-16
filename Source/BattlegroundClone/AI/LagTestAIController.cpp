#include "AI/LagTestAIController.h"

#include "Character/DropCharacter.h"
#include "Combat/HealthComponent.h"

ALagTestAIController::ALagTestAIController()
{
	PrimaryActorTick.bCanEverTick = true;
}

void ALagTestAIController::OnPossess(APawn* InPawn)
{
	Super::OnPossess(InPawn);

	const FVector Start = InPawn->GetActorLocation();
	const FVector Right = InPawn->GetActorRightVector();
	PointA = Start - Right * StrafeHalfDistance;
	PointB = Start + Right * StrafeHalfDistance;

	if (ADropCharacter* Dummy = Cast<ADropCharacter>(InPawn))
	{
		if (UHealthComponent* HealthComp = Dummy->GetHealthComp())
		{
			LastHealth = HealthComp->GetHealth();
			HealthComp->OnHealthChanged.AddDynamic(this, &ALagTestAIController::OnDummyHealthChanged);
		}
	}
}

void ALagTestAIController::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

	APawn* Dummy = GetPawn();
	if (!Dummy)
	{
		return;
	}

	FVector ToGoal = (bMovingToB ? PointB : PointA) - Dummy->GetActorLocation();
	ToGoal.Z = 0.f;
	if (ToGoal.SizeSquared() < FMath::Square(30.f))
	{
		bMovingToB = !bMovingToB;
		return;
	}
	Dummy->AddMovementInput(ToGoal.GetSafeNormal());
}

void ALagTestAIController::OnDummyHealthChanged(float Health, float MaxHealth)
{
	const bool bDamaged = !bHealing && Health < LastHealth;
	const float Lost = LastHealth - Health;
	LastHealth = Health;
	if (!bDamaged)
	{
		return;
	}

	++HitCount;
	UE_LOG(LogTemp, Warning, TEXT("LagTest Hit #%d (-%.0f)"), HitCount, Lost);

	if (ADropCharacter* Dummy = Cast<ADropCharacter>(GetPawn()))
	{
		if (UHealthComponent* HealthComp = Dummy->GetHealthComp())
		{
			bHealing = true;
			HealthComp->Heal(MaxHealth, MaxHealth);
			bHealing = false;
		}
	}
}

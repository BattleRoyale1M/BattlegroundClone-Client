#include "Weapon/WeaponBase.h"

#include "Net/UnrealNetwork.h"
#include "Engine/DamageEvents.h"
#include "Components/SceneCaptureComponent2D.h"
#include "GameFramework/DamageType.h"
#include "Engine/Engine.h"

#include "Combat/ProjectilePoolSubsystem.h"

#include "Weapon/WeaponUserInterface.h"
#include "Components/StaticMeshComponent.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/Controller.h"
#include "Kismet/GameplayStatics.h"
#include "Engine/World.h"
#include "TimerManager.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/CapsuleComponent.h"
#include "GameFramework/Character.h"
#include "Combat/LagCompensationComponent.h"
#include "Core/DropPlayerController.h"

AWeaponBase::AWeaponBase()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;

	RootScene = CreateDefaultSubobject<USceneComponent>(TEXT("RootScene"));
	SetRootComponent(RootScene);
	WeaponMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("WeaponMesh"));
	WeaponMesh->SetupAttachment(RootScene);

	// 1인칭 스코프 카메라가 붙는 지점. 위치는 BP_WeaponBase 뷰포트에서 잡음.
	AimPoint = CreateDefaultSubobject<USceneComponent>(TEXT("AimPoint"));
	AimPoint->SetupAttachment(WeaponMesh, TEXT("Aim"));

	WeaponMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	WeaponMesh->SetCollisionProfileName(TEXT("NoCollision"));
	WeaponMesh->SetGenerateOverlapEvents(false);
	
	bReplicates = true;
	SetReplicatingMovement(true);
}

void AWeaponBase::GetLifetimeReplicatedProps(TArray<class FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AWeaponBase, CurrentAmmo);
	DOREPLIFETIME(AWeaponBase, ReserveAmmo);
	DOREPLIFETIME(AWeaponBase, bReloading);
	DOREPLIFETIME(AWeaponBase, CurrentFireMode);
}

void AWeaponBase::ServerStartFire_Implementation()
{
	StartFire();
}

void AWeaponBase::ServerStopFire_Implementation()
{
	StopFire();
}

void AWeaponBase::ServerSetFireMode_Implementation(EFireMode NewFireMode)
{
	SetFireMode(NewFireMode);
}

void AWeaponBase::ServerStartReload_Implementation()
{
	StartReload();
}

void AWeaponBase::BeginPlay()
{
	Super::BeginPlay();
	CurrentAmmo = MagSize;
}

void AWeaponBase::MulticastFireFX_Implementation(FVector TracerEnd, bool bHit)
{
	PlayFireFX();

	if (AActor* OwnerActor = GetOwner(); OwnerActor && OwnerActor->Implements<UWeaponUserInterface>())
	{
		IWeaponUserInterface::Execute_ReceiveWeaponRecoil(OwnerActor, RecoilPitch, RecoilYawRange, RecoilRecoverySpeed);
		IWeaponUserInterface::Execute_NotifyWeaponFired(OwnerActor);
	}
}

void AWeaponBase::MulticastReloadFX_Implementation(float Duration)
{
	if (ReloadSound && WeaponMesh)
	{
		UGameplayStatics::SpawnSoundAttached(ReloadSound, WeaponMesh);
	}

	if (AActor* OwnerActor = GetOwner(); OwnerActor && OwnerActor->Implements<UWeaponUserInterface>())
	{
		IWeaponUserInterface::Execute_NotifyWeaponReloadStarted(OwnerActor, Duration);
	}
}

void AWeaponBase::StartFire()
{
	if (!HasAuthority())
	{
		if (UsesClientSideHit())
		{
			LocalStartFire();
			return;
		}
		SpawnShadowBullet();
		ServerStartFire();
		return;
	}
	if (WeaponType == EWeaponType::Melee)
	{
		if (AActor* OwnerActor = GetOwner(); OwnerActor && OwnerActor->Implements<UWeaponUserInterface>())
		{
			IWeaponUserInterface::Execute_RequestMeleeAttack(OwnerActor, AttackMontage);
		}
		MeleeTrace();
		return;
	}
	if (bReloading)
	{
		return;
	}
	bTriggerHeld = true;
	Fire();

	// Single: 방금 Fire()로 한 발 나갔으니 타이머 없이 종료. Automatic일 때만 연사 타이머를 건다.
	if (CurrentFireMode == EFireMode::Automatic && bTriggerHeld && CurrentAmmo > 0)
	{
		const float Interval = 60.f / FMath::Max(RoundsPerMinute, 1.f);
		// 사격 간격(Interval)마다 ADropCharacter 클래스의 Fire 함수를 계속(반복) 실행하도록 타이머를 ON
		GetWorldTimerManager().SetTimer(
			FireTimerHandle, this, &AWeaponBase::Fire, Interval, true);
	}
}

void AWeaponBase::SetFireMode(EFireMode NewFireMode)
{
	if (!HasAuthority())
	{
		ServerSetFireMode(NewFireMode);
		return;
	}
	CurrentFireMode = NewFireMode;
}

void AWeaponBase::SetScopeCaptureActive(bool bActive, USceneComponent* AimView)
{
	USceneCaptureComponent2D* Capture = FindComponentByClass<USceneCaptureComponent2D>();
	if (!Capture)
	{
		return;
	}
	if (bActive)
	{
		Capture->HiddenActors.Reset();
		Capture->HiddenActors.Add(this);
		if (AActor* OwnerActor = GetOwner())
		{
			Capture->HiddenActors.Add(OwnerActor);
		}
		if (AimView && !bScopeCaptureOnAimView)
		{
			ScopeCaptureHomeParent = Capture->GetAttachParent();
			ScopeCaptureHomeSocket = Capture->GetAttachSocketName();
			ScopeCaptureHomeRelative = Capture->GetRelativeTransform();
			Capture->AttachToComponent(AimView, FAttachmentTransformRules::SnapToTargetNotIncludingScale);
			bScopeCaptureOnAimView = true;
		}
	}
	else if (bScopeCaptureOnAimView)
	{
		if (USceneComponent* HomeParent = ScopeCaptureHomeParent.Get())
		{
			Capture->AttachToComponent(HomeParent, FAttachmentTransformRules::KeepRelativeTransform, ScopeCaptureHomeSocket);
			Capture->SetRelativeTransform(ScopeCaptureHomeRelative);
		}
		bScopeCaptureOnAimView = false;
	}
	Capture->bCaptureEveryFrame = bActive;
	Capture->SetActive(bActive);
	if (WeaponMesh)
	{
		WeaponMesh->SetScalarParameterValueOnMaterials(TEXT("ScopeActive"), bActive ? 1.f : 0.f);
	}
}

void AWeaponBase::ClientShowAmmoEmpty_Implementation()
{
	if (AActor* OwnerActor = GetOwner(); OwnerActor && OwnerActor->Implements<UWeaponUserInterface>())
	{
		IWeaponUserInterface::Execute_NotifyAmmoEmpty(OwnerActor);
	}
}

void AWeaponBase::Fire()
{
	if (bReloading)
	{
		return;
	}
	if (CurrentAmmo <= 0)
	{
		StopFire();
		if (ReserveAmmo > 0)
		{
			StartReload();
		}
		else
		{
			ClientShowAmmoEmpty();
		}
		return;
	}

	FVector MuzzleLocation, ImpactPoint;
	FRotator LaunchRotation;
	bool bHit = false;
	if (!ComputeLaunch(MuzzleLocation, LaunchRotation, ImpactPoint, bHit))
	{
		return;
	}

	/*
	서버 권한에서 오브젝트 풀을 통해 총알 발사
	*/
	if (HasAuthority() && ProjectileClass)
	{
		if (UProjectilePoolSubsystem* PoolSubsystem = GetWorld()->GetSubsystem<UProjectilePoolSubsystem>())
		{
			PoolSubsystem->GetProjectile(
				ProjectileClass,
				MuzzleLocation,
				LaunchRotation,
				Damage,
				Range,
				GetOwner(),
				Cast<APawn>(GetOwner()),
				WeaponDisplayName
			);
		}
	}

	--CurrentAmmo;

	MulticastFireFX(ImpactPoint, bHit);

	// TODO: 발사 몽타주
}

void AWeaponBase::MeleeTrace()
{
	AController* C = GetOwningController();
	APawn* OwnerPawn = Cast<APawn>(GetOwner());
	if (!C || !OwnerPawn)
	{
		return;
	}

	FVector ViewLoc;
	FRotator ViewRot;
	C->GetPlayerViewPoint(ViewLoc, ViewRot);
	ViewRot.Pitch = 0.f;

	const FVector Start = OwnerPawn->GetActorLocation();
	const FVector End = Start + ViewRot.Vector() * Range;

	FHitResult Hit;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(MeleeTrace), true, this);
	Params.AddIgnoredActor(GetOwner());

	const bool bHit = GetWorld()->SweepSingleByChannel(
		Hit, Start, End, FQuat::Identity, ECC_Pawn,
		FCollisionShape::MakeSphere(40.f), Params);

	if (!bHit)
	{
		return;
	}
	UGameplayStatics::ApplyPointDamage(
		Hit.GetActor(),
		Damage,
		Hit.ImpactNormal,
		Hit,
		GetOwningController(),
		this,
		UDamageType::StaticClass()
	);
}

void AWeaponBase::PlayFireFX()
{
	if (!WeaponMesh)
	{
		return;
	}

	// 소켓이 없으면 컴포넌트 원점에 붙임 (GetMuzzleLocation 폴백과 동일 정책)
	const bool bHasSocket = WeaponMesh->DoesSocketExist(MuzzleSocketName);
	const FName AttachPoint = bHasSocket ? MuzzleSocketName : NAME_None;

	if (MuzzleFlashFX)
	{
		UNiagaraFunctionLibrary::SpawnSystemAttached(
			MuzzleFlashFX, WeaponMesh, AttachPoint,
			FVector::ZeroVector, FRotator::ZeroRotator,
			EAttachLocation::SnapToTarget,
			/*bAutoDestroy=*/true, /*bAutoActivate=*/true);
	}

	USoundBase* SoundToPlay = (CurrentFireMode == EFireMode::Automatic && FireSoundAuto) ? FireSoundAuto : FireSound;
	if (SoundToPlay)
	{
		UGameplayStatics::SpawnSoundAttached(
			SoundToPlay, WeaponMesh, AttachPoint,
			FVector::ZeroVector, FRotator::ZeroRotator,
			EAttachLocation::SnapToTarget, /*bStopWhenAttachedToDestroyed=*/false);
	}

	if (MuzzleLightIntensity > 0.f)
	{
		const FVector LightLoc = bHasSocket
			? WeaponMesh->GetSocketLocation(MuzzleSocketName)
			: WeaponMesh->GetComponentLocation();

		UPointLightComponent* Light = NewObject<UPointLightComponent>(this);
		Light->SetMobility(EComponentMobility::Movable);
		Light->SetIntensity(MuzzleLightIntensity);
		Light->SetLightColor(MuzzleLightColor);
		Light->SetAttenuationRadius(MuzzleLightRadius);
		Light->SetCastShadows(false);
		Light->RegisterComponent();
		Light->AttachToComponent(
			WeaponMesh, FAttachmentTransformRules::SnapToTargetNotIncludingScale, AttachPoint);
		Light->SetWorldLocation(LightLoc);

		// 짧게 번쩍이고 스스로 정리
		FTimerHandle LightTimer;
		TWeakObjectPtr<UPointLightComponent> WeakLight(Light);
		GetWorldTimerManager().SetTimer(LightTimer, [WeakLight]()
		{
			if (WeakLight.IsValid())
			{
				WeakLight->DestroyComponent();
			}
		}, FMath::Max(MuzzleLightFadeTime, 0.01f), false);
	}
}

void AWeaponBase::StopFire()
{
	if (!HasAuthority())
	{
		GetWorldTimerManager().ClearTimer(LocalFireTimerHandle);
		ServerStopFire();
		return;
	}
	bTriggerHeld = false;
	GetWorldTimerManager().ClearTimer(FireTimerHandle);
}

void AWeaponBase::StartReload()
{
	if (!HasAuthority())
	{
		ServerStartReload();
		return;
	}
	if (bReloading || CurrentAmmo >= MagSize || ReserveAmmo <= 0)
	{
		return;
	}
	bReloading = true;
	MulticastReloadFX(ReloadTime); // 서버 <-> 클라 동기화용
	OnReloadStarted.Broadcast(ReloadTime); // BP/UI용 이벤트
	StopFire();
	if (GEngine)
	{
		GEngine->AddOnScreenDebugMessage(-1, ReloadTime, FColor::Cyan, TEXT("Reloading..."));
	}
	GetWorldTimerManager().SetTimer(
		ReloadTimerHandle, this, &AWeaponBase::FinishReload, ReloadTime, false);
}

void AWeaponBase::FinishReload()
{
	const int32 Moved = FMath::Min(MagSize - CurrentAmmo, ReserveAmmo);
	CurrentAmmo += Moved;
	ReserveAmmo -= Moved;
	bReloading = false;

	if (bTriggerHeld)
	{
		StartFire();
	}
}

FVector AWeaponBase::GetMuzzleLocation() const
{
	if (WeaponMesh && WeaponMesh->DoesSocketExist(MuzzleSocketName))
	{
		return WeaponMesh->GetSocketLocation(MuzzleSocketName);
	}
	return WeaponMesh ? WeaponMesh->GetComponentLocation() : GetActorLocation();
}

AController* AWeaponBase::GetOwningController() const
{
	const APawn* OwnerPawn = Cast<APawn>(GetOwner());
	return OwnerPawn ? OwnerPawn->GetController() : nullptr;
}

bool AWeaponBase::GetAimTrace(FVector& OutStart, FVector& OutEnd, FRotator& OutViewRot) const
{
	AController* C = GetOwningController();
	if (!C)
	{
		return false;
	}
	FVector ViewLoc;
	C->GetPlayerViewPoint(ViewLoc, OutViewRot);
	OutStart = ViewLoc;
	OutEnd   = ViewLoc + OutViewRot.Vector() * Range;
	return true;
}

bool AWeaponBase::ComputeLaunch(FVector& OutMuzzle, FRotator& OutLaunchRotation, FVector& OutImpact, bool& bOutHit) const
{
	FVector Start, End;
	FRotator ViewRot;
	if (!GetAimTrace(Start, End, ViewRot))
	{
		return false;
	}

	FHitResult Hit;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(WeaponFire), true, this);
	Params.AddIgnoredActor(GetOwner());

	bOutHit = GetWorld()->LineTraceSingleByChannel(Hit, Start, End, ECC_Visibility, Params);

	FHitResult PawnHit;
	if (GetWorld()->LineTraceSingleByObjectType(PawnHit, Start, End, FCollisionObjectQueryParams(ECC_Pawn), Params)
		&& (!bOutHit || PawnHit.Distance < Hit.Distance))
	{
		Hit = PawnHit;
		bOutHit = true;
	}
	OutImpact = bOutHit ? Hit.ImpactPoint : End;
	OutMuzzle = WeaponMesh ? WeaponMesh->GetSocketLocation(MuzzleSocketName) : GetActorLocation();
	OutLaunchRotation = (OutImpact - OutMuzzle).Rotation();
	return true;
}

/*
 랙 보상 - 클라 판정 흐름
*/
bool AWeaponBase::UsesClientSideHit() const
{
	const APawn* OwnerPawn = Cast<APawn>(GetOwner());
	return ULagCompensationComponent::IsLagCompEnabled()
		&& WeaponType == EWeaponType::Gun
		&& ProjectileClass
		&& OwnerPawn && OwnerPawn->IsLocallyControlled();
}

float AWeaponBase::GetProjectileSpeed() const
{
	const AProjectileBullet* Default = ProjectileClass ? ProjectileClass->GetDefaultObject<AProjectileBullet>() : nullptr;
	return Default ? Default->GetInitialSpeed() : 0.f;
}

float AWeaponBase::GetProjectileGravityZ() const
{
	const AProjectileBullet* Default = ProjectileClass ? ProjectileClass->GetDefaultObject<AProjectileBullet>() : nullptr;
	return GetWorld()->GetGravityZ() * (Default ? Default->GetGravityScale() : 1.f);
}

float AWeaponBase::GetProjectileRadius() const
{
	const AProjectileBullet* Default = ProjectileClass ? ProjectileClass->GetDefaultObject<AProjectileBullet>() : nullptr;
	return Default ? Default->GetCollisionRadius() : 0.f;
}

void AWeaponBase::LocalStartFire()
{
	if (bReloading)
	{
		return;
	}
	LocalFire();

	if (CurrentFireMode == EFireMode::Automatic && CurrentAmmo > 0)
	{
		const float Interval = 60.f / FMath::Max(RoundsPerMinute, 1.f);
		GetWorldTimerManager().SetTimer(LocalFireTimerHandle, this, &AWeaponBase::LocalFire, Interval, true);
	}
}

void AWeaponBase::LocalFire()
{
	if (bReloading)
	{
		GetWorldTimerManager().ClearTimer(LocalFireTimerHandle);
		return;
	}
	if (CurrentAmmo <= 0)
	{
		GetWorldTimerManager().ClearTimer(LocalFireTimerHandle);
		if (ReserveAmmo > 0)
		{
			ServerStartReload();
		}
		else if (AActor* OwnerActor = GetOwner(); OwnerActor && OwnerActor->Implements<UWeaponUserInterface>())
		{
			IWeaponUserInterface::Execute_NotifyAmmoEmpty(OwnerActor);
		}
		return;
	}

	const double Now = GetWorld()->GetTimeSeconds();
	const float Interval = 60.f / FMath::Max(RoundsPerMinute, 1.f);
	if (LastLocalFireTime >= 0.0 && Now - LastLocalFireTime < Interval * 0.9f)
	{
		return;
	}

	FVector Muzzle, Impact;
	FRotator LaunchRotation;
	bool bHit = false;
	const float Speed = GetProjectileSpeed();
	if (Speed <= 0.f || !ComputeLaunch(Muzzle, LaunchRotation, Impact, bHit))
	{
		return;
	}
	LastLocalFireTime = Now;

	const FVector_NetQuantize Start(Muzzle);
	const FVector_NetQuantize100 Velocity(LaunchRotation.Vector() * Speed);
	const FVector QuantizedStart = FVector(FMath::RoundToDouble(Start.X), FMath::RoundToDouble(Start.Y), FMath::RoundToDouble(Start.Z));

	--CurrentAmmo;
	ServerFire(Start, Velocity);
	SpawnLocalBullet(QuantizedStart, Velocity, true);
}

void AWeaponBase::SpawnShadowBullet()
{
	const APawn* OwnerPawn = Cast<APawn>(GetOwner());
	if (WeaponType != EWeaponType::Gun || !ProjectileClass || bReloading || CurrentAmmo <= 0
		|| !OwnerPawn || !OwnerPawn->IsLocallyControlled())
	{
		return;
	}

	FVector Muzzle, Impact;
	FRotator LaunchRotation;
	bool bHit = false;
	const float Speed = GetProjectileSpeed();
	if (Speed > 0.f && ComputeLaunch(Muzzle, LaunchRotation, Impact, bHit))
	{
		SpawnLocalBullet(Muzzle, LaunchRotation.Vector() * Speed, false);
	}
}

void AWeaponBase::SpawnLocalBullet(const FVector& Start, const FVector& Velocity, bool bScore)
{
	FLocalBullet& Bullet = LocalBullets.AddDefaulted_GetRef();
	Bullet.LaunchStart = Start;
	Bullet.LaunchVelocity = Velocity;
	Bullet.Location = Start;
	Bullet.Velocity = Velocity;
	Bullet.bScore = bScore;
	SetActorTickEnabled(true);
}

void AWeaponBase::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

	TickLocalBullets(DeltaTime);
	if (LocalBullets.IsEmpty())
	{
		SetActorTickEnabled(false);
	}
}

void AWeaponBase::TickLocalBullets(float DeltaTime)
{
	if (LocalBullets.IsEmpty())
	{
		return;
	}

	UWorld* World = GetWorld();
	const FVector Gravity(0.f, 0.f, GetProjectileGravityZ());
	const FCollisionShape Shape = FCollisionShape::MakeSphere(GetProjectileRadius());

	FCollisionObjectQueryParams ObjectParams;
	ObjectParams.AddObjectTypesToQuery(ECC_WorldStatic);
	ObjectParams.AddObjectTypesToQuery(ECC_WorldDynamic);
	ObjectParams.AddObjectTypesToQuery(ECC_Pawn);
	ObjectParams.AddObjectTypesToQuery(ECC_PhysicsBody);

	FCollisionQueryParams Params(SCENE_QUERY_STAT(LocalBullet), false, this);
	Params.AddIgnoredActor(GetOwner());

	for (int32 Index = LocalBullets.Num() - 1; Index >= 0; --Index)
	{
		FLocalBullet& Bullet = LocalBullets[Index];
		const FVector NextVelocity = Bullet.Velocity + Gravity * DeltaTime;
		const FVector NextLocation = Bullet.Location + (Bullet.Velocity + NextVelocity) * 0.5f * DeltaTime;

		TArray<FHitResult> Hits;
		World->SweepMultiByObjectType(Hits, Bullet.Location, NextLocation, FQuat::Identity, ObjectParams, Shape, Params);
		Hits.Sort([](const FHitResult& L, const FHitResult& R) { return L.Time < R.Time; });

		bool bStopped = false;
		for (const FHitResult& Hit : Hits)
		{
			ACharacter* HitCharacter = Cast<ACharacter>(Hit.GetActor());
			if (HitCharacter && Hit.GetComponent() && Hit.GetComponent()->IsA<UCapsuleComponent>())
			{
				continue;
			}
			if (HitCharacter)
			{
				UE_LOG(LogTemp, Log, TEXT("LagComp Client hit [%s]: -> %s (%s)"),
					Bullet.bScore ? TEXT("ON") : TEXT("OFF"), *HitCharacter->GetName(), *Hit.BoneName.ToString());
				if (Bullet.bScore)
				{
					SendScoreRequest(HitCharacter, Bullet);
				}
			}
			bStopped = true;
			break;
		}

		Bullet.Traveled += FVector::Dist(Bullet.Location, NextLocation);
		Bullet.Location = NextLocation;
		Bullet.Velocity = NextVelocity;

		if (bStopped || Bullet.Traveled > Range)
		{
			LocalBullets.RemoveAtSwap(Index);
		}
	}
}

void AWeaponBase::SendScoreRequest(ACharacter* HitCharacter, const FLocalBullet& Bullet)
{
	const ADropPlayerController* PC = Cast<ADropPlayerController>(GetOwningController());
	if (!PC)
	{
		return;
	}
	const double HitTime = PC->GetServerTime() - PC->GetSingleTripTime();
	ServerScoreRequest(HitCharacter, Bullet.LaunchStart, Bullet.LaunchVelocity, HitTime);
}

/*
 랙 보상 - 서버 검증
*/
void AWeaponBase::ServerFire_Implementation(FVector_NetQuantize Start, FVector_NetQuantize100 Velocity)
{
	const double Now = GetWorld()->GetTimeSeconds();
	const float Interval = 60.f / FMath::Max(RoundsPerMinute, 1.f);
	const float Speed = GetProjectileSpeed();

	const TCHAR* RejectReason = nullptr;
	if (WeaponType != EWeaponType::Gun || !ProjectileClass)
	{
		RejectReason = TEXT("not a gun");
	}
	else if (bReloading || CurrentAmmo <= 0)
	{
		RejectReason = TEXT("no ammo");
	}
	else if (LastServerFireTime >= 0.0 && Now - LastServerFireTime < Interval * FireIntervalTolerance)
	{
		RejectReason = TEXT("fire rate");
	}
	else if (FVector::Dist(Start, GetMuzzleLocation()) > MaxMuzzleOffset)
	{
		RejectReason = TEXT("muzzle offset");
	}
	else if (!FMath::IsNearlyEqual(Velocity.Size(), Speed, Speed * 0.02f))
	{
		RejectReason = TEXT("speed");
	}

	if (RejectReason)
	{
		UE_LOG(LogTemp, Warning, TEXT("LagComp Fire rejected (%s): %s"), RejectReason, *GetNameSafe(GetOwner()));
		return;
	}

	LastServerFireTime = Now;
	--CurrentAmmo;

	FServerShot& Shot = PendingShots.AddDefaulted_GetRef();
	Shot.Start = Start;
	Shot.Velocity = Velocity;
	Shot.FireTime = Now;

	if (UProjectilePoolSubsystem* PoolSubsystem = GetWorld()->GetSubsystem<UProjectilePoolSubsystem>())
	{
		PoolSubsystem->GetProjectile(ProjectileClass, Start, Velocity.Rotation(), 0.f, Range,
			GetOwner(), Cast<APawn>(GetOwner()), WeaponDisplayName);
	}

	MulticastFireFX(Start + Velocity.GetSafeNormal() * Range, false);
}

bool AWeaponBase::ConsumeServerShot(const FVector& Start, const FVector& Velocity, FServerShot& OutShot)
{
	const double Now = GetWorld()->GetTimeSeconds();
	const float Speed = FMath::Max(GetProjectileSpeed(), 1.f);
	const double Lifetime = Range / Speed + MaxRewindTime + 1.0;
	PendingShots.RemoveAll([Now, Lifetime](const FServerShot& Shot) { return Now - Shot.FireTime > Lifetime; });

	for (int32 Index = 0; Index < PendingShots.Num(); ++Index)
	{
		const FServerShot& Shot = PendingShots[Index];
		if (FVector::DistSquared(Shot.Start, Start) <= 4.f && FVector::DistSquared(Shot.Velocity, Velocity) <= 4.f)
		{
			OutShot = Shot;
			PendingShots.RemoveAtSwap(Index);
			return true;
		}
	}
	return false;
}

void AWeaponBase::ServerScoreRequest_Implementation(ACharacter* HitCharacter, FVector_NetQuantize TraceStart, FVector_NetQuantize100 InitialVelocity, double HitTime)
{
	ULagCompensationComponent* LagComp = HitCharacter ? HitCharacter->FindComponentByClass<ULagCompensationComponent>() : nullptr;
	if (!LagComp || HitCharacter == GetOwner())
	{
		return;
	}

	const double Now = GetWorld()->GetTimeSeconds();
	const double Rewind = Now - HitTime;

	FServerShot Shot;
	FLagCompFrame Frame;
	const TCHAR* RejectReason = nullptr;
	if (!ConsumeServerShot(TraceStart, InitialVelocity, Shot))
	{
		RejectReason = TEXT("no matching shot");
	}
	else if (Rewind > MaxRewindTime || Rewind < -0.05)
	{
		RejectReason = TEXT("rewind out of range");
	}
	else if (!LagComp->GetFrameAt(HitTime, Frame))
	{
		RejectReason = TEXT("no frame");
	}

	if (RejectReason)
	{
		UE_LOG(LogTemp, Warning, TEXT("LagComp Score rejected (%s): %s -> %s, rewind %.0fms"),
			RejectReason, *GetNameSafe(GetOwner()), *HitCharacter->GetName(), Rewind * 1000.0);
		return;
	}

	if (ULagCompensationComponent::IsDebugDrawEnabled())
	{
		LagComp->DrawFrame(Frame, FColor::Cyan, 3.f);
	}

	FHitResult Hit;
	if (!LagComp->ConfirmHit(Frame, Shot.Start, Shot.Velocity, GetProjectileGravityZ(), Range, GetProjectileRadius(), Hit))
	{
		UE_LOG(LogTemp, Log, TEXT("LagComp Score miss: %s -> %s, rewind %.0fms"),
			*GetNameSafe(GetOwner()), *HitCharacter->GetName(), Rewind * 1000.0);
		return;
	}

	UE_LOG(LogTemp, Log, TEXT("LagComp Score confirmed: %s -> %s (%s), rewind %.0fms"),
		*GetNameSafe(GetOwner()), *HitCharacter->GetName(), *Hit.BoneName.ToString(), Rewind * 1000.0);

	UGameplayStatics::ApplyPointDamage(HitCharacter, Damage, Shot.Velocity.GetSafeNormal(), Hit,
		GetOwningController(), this, UDamageType::StaticClass());
}


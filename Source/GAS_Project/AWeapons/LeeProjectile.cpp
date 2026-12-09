// Fill out your copyright notice in the Description page of Project Settings.

#include "LeeProjectile.h"

#include "AbilitySystemBlueprintLibrary.h"
#include "AbilitySystemComponent.h"
#include "Abilities/GameplayAbilityTargetTypes.h"
#include "Components/SphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "GameplayEffect.h"
#include "TimerManager.h"
#include "GAS_Project/ACharacter/LeeDefenseComponent.h"
#include "GameFramework/ProjectileMovementComponent.h"
#include "GAS_Project/MyTags.h"
#include "GAS_Project/ATeam/LeeTeamSubsystem.h"
#include "Net/UnrealNetwork.h"
#include "UObject/ConstructorHelpers.h"

ALeeProjectile::ALeeProjectile()
{
	bReplicates = true;
	SetReplicateMovement(true);

	// 26.12.03 추가 - 평소엔 ProjectileMovement가 움직이고, 퍼펙트 가드 반사 중에만 액터 틱으로 곡선 이동한다
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;

	CollisionComponent = CreateDefaultSubobject<USphereComponent>(TEXT("CollisionComponent"));
	CollisionComponent->InitSphereRadius(12.0f);
	CollisionComponent->SetCollisionObjectType(ECC_WorldDynamic);
	CollisionComponent->SetCollisionResponseToAllChannels(ECR_Block);
	CollisionComponent->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	CollisionComponent->OnComponentHit.AddDynamic(this, &ALeeProjectile::OnProjectileHit);
	SetRootComponent(CollisionComponent);

	ProjectileMovement = CreateDefaultSubobject<UProjectileMovementComponent>(TEXT("ProjectileMovement"));
	ProjectileMovement->UpdatedComponent = CollisionComponent;
	ProjectileMovement->InitialSpeed = 1800.0f;
	ProjectileMovement->MaxSpeed = 1800.0f;
	ProjectileMovement->ProjectileGravityScale = 0.0f;
	ProjectileMovement->bRotationFollowsVelocity = true;

	// [테스트용] 2026.10.20 — 눈으로 보이는 기본 구체. 충돌/판정에는 관여하지 않는다(NoCollision).
	VisualMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("VisualMesh"));
	VisualMesh->SetupAttachment(CollisionComponent);
	VisualMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	VisualMesh->SetCastShadow(false);
	static ConstructorHelpers::FObjectFinder<UStaticMesh> SphereMeshFinder(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	if (SphereMeshFinder.Succeeded())
	{
		VisualMesh->SetStaticMesh(SphereMeshFinder.Object);
		VisualMesh->SetWorldScale3D(FVector(0.24f)); // 기본 구체(반지름 50) -> 대략 반지름 12로 축소
	}

	InitialLifeSpan = 3.0f;
}

void ALeeProjectile::BeginPlay()
{
	Super::BeginPlay();

	if (InstigatorActorRef)
	{
		CollisionComponent->IgnoreActorWhenMoving(InstigatorActorRef, true);
	}
}

void ALeeProjectile::InitProjectile(const FGameplayEffectSpecHandle& InDamageSpec, AActor* InInstigatorActor)
{
	DamageSpec = InDamageSpec;
	InstigatorActorRef = InInstigatorActor;
}

// 명중 시 사용할 넉백 값 저장 (발사 직전 GA가 호출)
void ALeeProjectile::InitKnockback(const FLeeKnockbackParams& InKnockback)
{
	Knockback = InKnockback;
}

// 26.12.09 추가 - 떠 있는 상태·발사 방향을 클라이언트에 복제한다
void ALeeProjectile::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ALeeProjectile, bHolding);
	DOREPLIFETIME(ALeeProjectile, LaunchDirection);
}

// 26.12.09 추가 - [서버] 그 자리에 멈춘다. 떠 있는 동안은 HoldLifeSpan까지만 남는다
void ALeeProjectile::StartHold()
{
	bHolding = true;
	ApplyHoldState();
	SetLifeSpan(HoldLifeSpan);
}

// 26.12.09 추가 - [서버] Direction 방향으로 날리고, 수명을 원래 비행 수명(InitialLifeSpan)으로 되돌린다
void ALeeProjectile::Launch(const FVector& Direction)
{
	LaunchDirection = Direction.GetSafeNormal();
	bHolding = false;
	ApplyHoldState();
	SetLifeSpan(InitialLifeSpan);
}

// 26.12.09 추가 - 클라이언트: 서버의 떠 있음/발사 상태를 따라간다
void ALeeProjectile::OnRep_Holding()
{
	ApplyHoldState();
}

// 26.12.09 추가 - 떠 있으면 멈추고, 아니면 LaunchDirection으로 기본 속도(InitialSpeed)만큼 날린다
void ALeeProjectile::ApplyHoldState()
{
	if (!ProjectileMovement)
	{
		return;
	}

	if (bHolding)
	{
		ProjectileMovement->StopMovementImmediately();
		return;
	}

	const FVector Direction = LaunchDirection;
	SetActorRotation(Direction.Rotation());
	ProjectileMovement->SetUpdatedComponent(CollisionComponent);
	ProjectileMovement->Velocity = Direction * ProjectileMovement->InitialSpeed;
	ProjectileMovement->SetComponentTickEnabled(true);
	ProjectileMovement->UpdateComponentVelocity();
}

// 서버 권위에서만 피해 판정 — 클라이언트는 리플리케이트된 이동만 본다
void ALeeProjectile::OnProjectileHit(UPrimitiveComponent* HitComponent, AActor* OtherActor, UPrimitiveComponent* OtherComp,
	FVector NormalImpulse, const FHitResult& Hit)
{
	if (!HasAuthority())
	{
		return;
	}

	if (!OtherActor || OtherActor == this || OtherActor == InstigatorActorRef)
	{
		return;
	}

	if (UAbilitySystemComponent* TargetASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(OtherActor))
	{
		// 아군 오사 방지 — 플레이어용 활/화살과 동일한 규칙 재사용
		if (ULeeTeamSubsystem* TeamSubsystem = GetWorld()->GetSubsystem<ULeeTeamSubsystem>())
		{
			if (!TeamSubsystem->CanCauseDamage(InstigatorActorRef, OtherActor))
			{
				// 26.12.03 수정 - 같은 편(동료 적 등)은 사라지지 않고 통과한다 (뒤에 있는 대상까지 날아가게)
				PassThroughAlly(OtherActor);
				return;
			}
		}

		if (DamageSpec.IsValid())
		{
			// [넉백] 퍼펙트 가드 여부는 데미지 적용 전에 기록 (가드불가 공격은 퍼펙트 가드가 통하지 않음)
			const bool bUnblockable = DamageSpec.Data->GetDynamicAssetTags().HasTagExact(MyTags::Souls::DamageType_Attack_Unblockable);
			const bool bPerfectGuard = !bUnblockable && TargetASC->HasMatchingGameplayTag(MyTags::Souls::Status_Guard_Perfect);

			// 26.12.02 추가 - 퍼펙트 가드: 투사체가 들어온 쪽(방어자 기준 오른쪽/왼쪽)을 패링 각도로 실어
			// 방어자의 패링 동작과 반사되어 튀는 방향을 같은 쪽으로 맞춘다 (0 = 오른쪽 기준, 30 = 오른쪽 위, 150 = 왼쪽 위)
			float SideSign = 1.0f;
			if (bPerfectGuard)
			{
				const FVector From = -ProjectileMovement->Velocity;
				float Right = FVector::DotProduct(From, OtherActor->GetActorRightVector());
				if (FMath::IsNearlyZero(Right, 1.0f))
				{
					Right = FVector::DotProduct(Hit.ImpactPoint - OtherActor->GetActorLocation(), OtherActor->GetActorRightVector());
				}
				SideSign = Right >= 0.0f ? 1.0f : -1.0f;
				// 26.12.03 추가 - 연속으로 막는 투사체(연사·화살 여러 발)는 좌우 번갈아 패링한다
				if (ULeeDefenseComponent* DefenderDefense = OtherActor->FindComponentByClass<ULeeDefenseComponent>())
				{
					SideSign = DefenderDefense->PickProjectileParrySide(SideSign);
				}
				DamageSpec.Data->SetSetByCallerMagnitude(MyTags::Souls::SetByCaller_ParryAngle, SideSign > 0.0f ? 30.0f : 150.0f);
			}

			DamageSpec.Data->GetContext().AddHitResult(Hit);
			TargetASC->ApplyGameplayEffectSpecToSelf(*DamageSpec.Data.Get());

			// [넉백] 퍼펙트 가드면 생략. bRotationFollowsVelocity=true라 액터 Yaw = 비행 방향
			if (!bPerfectGuard)
			{
				ULeeGameplayAbility_Knockback::SendKnockbackEvent(InstigatorActorRef, OtherActor, Knockback, GetActorRotation().Yaw);
			}
			// 26.12.02 추가 - 퍼펙트 가드면 사라지지 않고 쏜 적에게 되돌아간다 (이미 반사된 투사체는 제외)
			else if (bReflectOnPerfectGuard && !bReflected)
			{
				StartReflect(OtherActor, TargetASC, SideSign);
				return;
			}
		}
	}

	// 피해 대상이든 벽이든, 맞으면 소멸한다
	Destroy();
}

// 26.12.02 추가 - [서버] 퍼펙트 가드 반사: 방어자 ASC로 데미지 Spec을 새로 만들고(원래 피해 × ReflectDamageScale),
// 충돌 무시 대상을 쏜 적 → 방어자로 바꾼 뒤 곡선 비행을 시작한다 (26.12.03 수정 - 유도 대신 곡선)
void ALeeProjectile::StartReflect(AActor* Defender, UAbilitySystemComponent* DefenderASC, float SideSign)
{
	AActor* Shooter = InstigatorActorRef;

	if (DefenderASC && DamageSpec.IsValid() && DamageSpec.Data->Def)
	{
		const float OriginalDamage = DamageSpec.Data->GetSetByCallerMagnitude(MyTags::Souls::SetByCaller_Damage, /*WarnIfNotFound*/false, 0.0f);
		FGameplayEffectContextHandle Context = DefenderASC->MakeEffectContext();
		Context.AddSourceObject(this);
		FGameplayEffectSpecHandle ReflectSpec = DefenderASC->MakeOutgoingSpec(DamageSpec.Data->Def->GetClass(), 1.0f, Context);
		if (ReflectSpec.IsValid())
		{
			ReflectSpec.Data->SetSetByCallerMagnitude(MyTags::Souls::SetByCaller_Damage, OriginalDamage * ReflectDamageScale);
			ReflectSpec.Data->AddDynamicAssetTag(MyTags::Souls::DamageType_Attack_Projectile);
		}
		DamageSpec = ReflectSpec;
	}

	// 이제 방어자가 쏜 투사체 — 방어자는 통과하고 쏜 적에게는 맞는다
	if (Shooter)
	{
		CollisionComponent->IgnoreActorWhenMoving(Shooter, false);
	}
	CollisionComponent->IgnoreActorWhenMoving(Defender, true);
	InstigatorActorRef = Defender;
	ReflectTarget = Shooter;
	bReflected = true;

	// 26.12.03 수정 - 유도 이동은 너무 크게 돌아 쏜 적에게 닿지 못했다.
	// 시작점 → (패링한 쪽 옆·위로 휜 중간점) → 쏜 적의 2차 곡선을 정해진 시간에 따라가 반드시 도착하게 한다
	ProjectileMovement->StopMovementImmediately();
	ProjectileMovement->SetComponentTickEnabled(false);
	ReflectStart = GetActorLocation();
	ReflectSideDir = Defender->GetActorRightVector() * SideSign;
	ReflectElapsed = 0.0f;
	const float Distance = FVector::Dist(ReflectStart, GetReflectTargetLocation());
	ReflectDuration = FMath::Clamp(Distance / ReflectFlightSpeed, 0.3f, 1.5f);

	SetLifeSpan(ReflectLifeSpan);
	SetActorTickEnabled(true);

	UE_LOG(LogTemp, Log, TEXT("[Projectile] %s 퍼펙트 가드 반사 → %s 에게 되돌아감 (쪽 %s, 피해 x%.2f, %.2f초)"),
		*GetName(), *GetNameSafe(Shooter), SideSign > 0.0f ? TEXT("오른쪽") : TEXT("왼쪽"), ReflectDamageScale, ReflectDuration);
}

// 26.12.03 추가 - [서버] 같은 편에 닿음: 그 액터를 이동 무시 목록에 넣고 계속 날아간다.
// 일반 비행은 이번 틱에 ProjectileMovement가 명중으로 멈추므로 속도를 기억해 두었다가 다음 틱에 다시 켠다.
// 반사 비행(액터 틱 곡선)은 멈추지 않으므로 무시 목록만 추가하면 된다
void ALeeProjectile::PassThroughAlly(AActor* Ally)
{
	CollisionComponent->IgnoreActorWhenMoving(Ally, true);
	if (bReflected)
	{
		return;
	}

	const FVector KeepVelocity = ProjectileMovement->Velocity;
	GetWorldTimerManager().SetTimerForNextTick(FTimerDelegate::CreateWeakLambda(this, [this, KeepVelocity]()
	{
		if (ProjectileMovement && CollisionComponent)
		{
			ProjectileMovement->SetUpdatedComponent(CollisionComponent);
			ProjectileMovement->Velocity = KeepVelocity;
			ProjectileMovement->SetComponentTickEnabled(true);
			ProjectileMovement->UpdateComponentVelocity();
		}
	}));
}

// 26.12.03 추가 - 반사 곡선의 도착점: 쏜 적의 현재 위치(캡슐 중심). 쏜 적이 없으면 시작점 앞쪽
FVector ALeeProjectile::GetReflectTargetLocation() const
{
	if (const AActor* Target = ReflectTarget.Get())
	{
		return Target->GetActorLocation();
	}
	return ReflectStart + GetActorForwardVector() * 1000.0f;
}

// 26.12.03 추가 - [서버] 반사 중 매 틱 곡선 위 다음 위치로 쓸고 지나간다(Sweep).
// 쏜 적 캡슐에 닿으면 OnProjectileHit가 불려 반사 피해를 주고 사라진다. 곡선 끝까지 못 맞히면 사라진다
void ALeeProjectile::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (!bReflected || !HasAuthority())
	{
		return;
	}

	ReflectElapsed += DeltaSeconds;
	const float Alpha = FMath::Clamp(ReflectElapsed / ReflectDuration, 0.0f, 1.0f);

	// 2차 베지어: P0 시작, P1 = 시작과 도착 사이 30% 지점에서 옆·위로 민 점, P2 = 쏜 적 (매 틱 갱신)
	const FVector P0 = ReflectStart;
	const FVector P2 = GetReflectTargetLocation();
	const FVector P1 = FMath::Lerp(P0, P2, 0.3f) + ReflectSideDir * ReflectCurveSide + FVector::UpVector * ReflectCurveUp;
	const float InvAlpha = 1.0f - Alpha;
	const FVector NewLocation = InvAlpha * InvAlpha * P0 + 2.0f * InvAlpha * Alpha * P1 + Alpha * Alpha * P2;
	const FVector Tangent = 2.0f * InvAlpha * (P1 - P0) + 2.0f * Alpha * (P2 - P1);

	if (!Tangent.IsNearlyZero())
	{
		SetActorRotation(Tangent.Rotation());
	}
	SetActorLocation(NewLocation, /*bSweep*/true);

	// Sweep 명중으로 이미 소멸했으면 여기서 끝, 곡선 끝까지 왔는데 못 맞혔으면 사라진다
	if (IsValid(this) && Alpha >= 1.0f)
	{
		Destroy();
	}
}

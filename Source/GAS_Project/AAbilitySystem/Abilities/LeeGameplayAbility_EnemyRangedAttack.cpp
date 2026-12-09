// Fill out your copyright notice in the Description page of Project Settings.

#include "LeeGameplayAbility_EnemyRangedAttack.h"

#include "AbilitySystemComponent.h"
#include "Abilities/Tasks/AbilityTask_PlayMontageAndWait.h"
#include "Abilities/Tasks/AbilityTask_WaitGameplayEvent.h"
#include "AIController.h"
#include "MotionWarpingComponent.h"
#include "GameFramework/Character.h"
#include "Components/SkeletalMeshComponent.h"
#include "TimerManager.h"
#include "GAS_Project/MyTags.h"
#include "GAS_Project/AWeapons/LeeProjectile.h"

ULeeGameplayAbility_EnemyRangedAttack::ULeeGameplayAbility_EnemyRangedAttack(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	InstancingPolicy   = EGameplayAbilityInstancingPolicy::InstancedPerActor;
	NetExecutionPolicy = EGameplayAbilityNetExecutionPolicy::ServerInitiated;
	ActivationGroup    = ELeeAbilityActivationGroup::Exclusive_Blocking;

	// 지금은 원거리 어빌리티가 하나뿐이라(Light/Heavy 구분 없음) 식별 태그를 생성자에 고정한다.
	AbilityTags.AddTag(MyTags::Souls::Ability_Attack_Ranged);

	// StateTree의 Lee Activate Ability Task가 태그 폴링 fallback으로 종료를 판정하는 경로이므로 필수.
	ActivationOwnedTags.AddTag(MyTags::Souls::Status_Attack_Attacking);

	// 26.11.08 추가 - 마법 쉴드 중에는 투사체 공격을 하지 않는다 (AOE 공격은 막지 않음)
	ActivationBlockedTags.AddTag(MyTags::Souls::Status_Shield_Active);
	// 26.11.13 추가 - 그로기 중에는 공격을 시작하지 않는다 (StateTree에 그로기 검사가 없음)
	ActivationBlockedTags.AddTag(MyTags::Souls::Status_Groggy);
	// 26.11.25 추가 - 패리당한 뒤 대기 시간 동안 공격하지 않는다
	ActivationBlockedTags.AddTag(MyTags::Souls::Status_ParryRecovery);
	// 26.11.29 추가 - 피격 리액션 몽타주 재생 중에는 공격을 시작하지 않는다 (피격 모션을 공격이 끊지 않도록)
	ActivationBlockedTags.AddTag(MyTags::Souls::Status_HitReact);

	FireEventTag = MyTags::Souls::Event_Attack_Fire;
}

void ULeeGameplayAbility_EnemyRangedAttack::ActivateAbility(
	const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo,
	const FGameplayEventData* TriggerEventData)
{
	Super::ActivateAbility(Handle, ActorInfo, ActivationInfo, TriggerEventData);

	if (!ActorInfo || !ActorInfo->AvatarActor.IsValid())
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}

	if (AttackDataList.IsEmpty())
	{
		UE_LOG(LogTemp, Warning, TEXT("[LeeGA_EnemyRangedAttack] AttackDataList가 비어있습니다. BP에서 공격 데이터를 확인해주세요."));
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}

	const FLeeRangedAttackData& SelectedAttackData = AttackDataList[FMath::RandRange(0, AttackDataList.Num() - 1)];
	if (!SelectedAttackData.ProjectileClass)
	{
		UE_LOG(LogTemp, Warning, TEXT("[LeeGA_EnemyRangedAttack] 선택된 공격 데이터의 투사체 클래스가 비어있습니다."));
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}
	CurrentAttackData = SelectedAttackData;

	if (!CommitAbility(Handle, ActorInfo, ActivationInfo))
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}

	UpdateFacingWarpTarget();

	// [임시/테스트용] 2026.10.19 — Morgana용 캐스팅 몽타주가 아직 없어 Montage가 비면
	// Fire 이벤트/몽타주 재생 없이 즉시 발사하고 바로 종료한다. 몽타주가 준비되면 이 분기를 지운다.
	if (!CurrentAttackData.Montage)
	{
		UE_LOG(LogTemp, Warning, TEXT("[LeeGA_EnemyRangedAttack] Montage가 비어있어 애니메이션 없이 즉시 발사합니다 (임시)."));
		HandleFire();
		EndAbility(Handle, ActorInfo, ActivationInfo, true, false);
		return;
	}

	// Fire 이벤트 대기 — 다연발 몽타주를 지원하기 위해 반복 수신(OnlyTriggerOnce=false)
	if (FireEventTag.IsValid())
	{
		UAbilityTask_WaitGameplayEvent* FireTask =
			UAbilityTask_WaitGameplayEvent::WaitGameplayEvent(
				this, FireEventTag, /*OptionalExternalOwner*/nullptr, /*OnlyTriggerOnce*/false, /*OnlyMatchExact*/true);

		FireTask->EventReceived.AddDynamic(this, &ThisClass::OnFireEventReceived);
		FireTask->ReadyForActivation();
	}

	UAbilityTask_PlayMontageAndWait* MontageTask =
		UAbilityTask_PlayMontageAndWait::CreatePlayMontageAndWaitProxy(
			this, NAME_None, CurrentAttackData.Montage, /*PlayRate*/1.0f);

	MontageTask->OnCompleted.AddDynamic(this, &ThisClass::OnMontageCompleted);
	MontageTask->OnBlendOut.AddDynamic(this, &ThisClass::OnMontageCompleted);
	MontageTask->OnInterrupted.AddDynamic(this, &ThisClass::OnMontageInterrupted);
	MontageTask->OnCancelled.AddDynamic(this, &ThisClass::OnMontageInterrupted);
	MontageTask->ReadyForActivation();
}

// 조준 기준 대상 — AttackMelee::GetWarpFacingTarget과 동일 규약: AIController의 네이티브 Focus를 그대로 읽는다
AActor* ULeeGameplayAbility_EnemyRangedAttack::GetAimTarget() const
{
	APawn* Pawn = Cast<APawn>(GetAvatarActorFromActorInfo());
	AAIController* AIC = Pawn ? Cast<AAIController>(Pawn->GetController()) : nullptr;
	return AIC ? AIC->GetFocusActor() : nullptr;
}

// 회전 전용 워프 타깃 갱신 (AttackMelee의 "방식 B"와 동일 — 위치는 그대로, 방향만 대상 쪽으로)
void ULeeGameplayAbility_EnemyRangedAttack::UpdateFacingWarpTarget()
{
	AActor* Avatar = GetAvatarActorFromActorInfo();
	UMotionWarpingComponent* MW = Avatar ? Avatar->FindComponentByClass<UMotionWarpingComponent>() : nullptr;
	if (!MW)
	{
		return;
	}

	AActor* Target = GetAimTarget();
	if (!Target)
	{
		MW->RemoveWarpTarget(WarpTargetName);
		return;
	}

	const FVector AvatarLoc = Avatar->GetActorLocation();
	const FVector ToTargetDir = (Target->GetActorLocation() - AvatarLoc).GetSafeNormal2D();
	MW->AddOrUpdateWarpTargetFromLocationAndRotation(WarpTargetName, AvatarLoc, ToTargetDir.Rotation());
}

// Fire 이벤트 수신 — 26.12.09 수정: 공격 데이터의 FirePattern대로 쏜다
void ULeeGameplayAbility_EnemyRangedAttack::OnFireEventReceived(FGameplayEventData Payload)
{
	if (!GetActorInfo().IsNetAuthority() || !IsActive())
	{
		return;
	}

	HandleFire();
}

// 26.12.09 추가 - Fire 한 번을 FirePattern에 맞춰 처리한다. 발사 시점은 전부 몽타주의 Fire 노티파이가 정한다
void ULeeGameplayAbility_EnemyRangedAttack::HandleFire()
{
	switch (CurrentAttackData.FirePattern)
	{
	case ELeeRangedFirePattern::Fan:
		FireFan();
		break;

	case ELeeRangedFirePattern::HoverThenFire:
		// 첫 Fire = 띄움, 그다음 Fire마다 1발씩 날림 (다 날린 뒤 남는 Fire는 무시)
		if (!bHoverSpawned)
		{
			bHoverSpawned = true;
			SpawnHoverProjectiles();
		}
		else
		{
			LaunchNextHoverProjectile();
		}
		break;

	default:
		// 단발 — 연사는 몽타주에 Fire를 여러 개 찍어 Fire마다 1발씩 쏜다
		FireOnce();
		break;
	}
}

// 26.12.09 추가 - 발사 원점: 머즐 소켓이 있으면 소켓 위치, 없으면 액터 위치
FVector ULeeGameplayAbility_EnemyRangedAttack::GetMuzzleLocation() const
{
	const AActor* Avatar = GetAvatarActorFromActorInfo();
	const ACharacter* Character = Cast<ACharacter>(Avatar);
	if (Character && Character->GetMesh() && Character->GetMesh()->DoesSocketExist(CurrentAttackData.MuzzleSocketName))
	{
		return Character->GetMesh()->GetSocketLocation(CurrentAttackData.MuzzleSocketName);
	}
	return Avatar ? Avatar->GetActorLocation() : FVector::ZeroVector;
}

// 26.12.09 추가 - 데미지 Spec(투사체마다 따로)을 만들어 투사체 1개를 스폰한다.
// Spec을 투사체끼리 나눠 쓰면 퍼펙트 가드 반사가 Spec을 고칠 때 다른 투사체까지 바뀌므로 매번 새로 만든다
ALeeProjectile* ULeeGameplayAbility_EnemyRangedAttack::SpawnProjectile(const FVector& Location, const FRotator& Rotation)
{
	AActor* Avatar = GetAvatarActorFromActorInfo();
	UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo();
	if (!Avatar || !ASC || !CurrentAttackData.ProjectileClass)
	{
		return nullptr;
	}
	if (!DamageEffect)
	{
		UE_LOG(LogTemp, Warning, TEXT("[LeeGA_EnemyRangedAttack] DamageEffect가 설정되지 않음. BP에서 지정해주세요."));
		return nullptr;
	}

	FGameplayEffectSpecHandle SpecHandle = ASC->MakeOutgoingSpec(DamageEffect, GetAbilityLevel(), ASC->MakeEffectContext());
	if (!SpecHandle.IsValid())
	{
		return nullptr;
	}

	SpecHandle.Data->SetSetByCallerMagnitude(MyTags::Souls::SetByCaller_Damage, -CurrentAttackData.BaseDamage);
	SpecHandle.Data->AddDynamicAssetTag(MyTags::Souls::DamageType_Attack_Projectile);
	for (const FGameplayTag& DamageTypeTag : CurrentAttackData.DamageTypeTags)
	{
		SpecHandle.Data->AddDynamicAssetTag(DamageTypeTag);
	}

	const FTransform SpawnTransform(Rotation, Location);
	ALeeProjectile* Projectile = Avatar->GetWorld()->SpawnActorDeferred<ALeeProjectile>(
		CurrentAttackData.ProjectileClass, SpawnTransform,
		Avatar, Cast<APawn>(Avatar), ESpawnActorCollisionHandlingMethod::AlwaysSpawn);

	if (Projectile)
	{
		Projectile->InitProjectile(SpecHandle, Avatar);
		Projectile->InitKnockback(CurrentAttackData.Knockback);
		Projectile->FinishSpawning(SpawnTransform);
	}
	return Projectile;
}

// 실제 발사 처리 — 그 시점 타겟의 현재 위치로 투사체 1개를 발사한다(선행 조준 없음)
void ULeeGameplayAbility_EnemyRangedAttack::FireOnce()
{
	AActor* Target = GetAimTarget();
	if (!Target)
	{
		// 발사 순간 타겟이 없으면 유령 발사를 막는다 (사망/타겟 이탈 직후 등)
		return;
	}

	const FVector MuzzleLocation = GetMuzzleLocation();
	const FRotator AimRotation = (Target->GetActorLocation() - MuzzleLocation).GetSafeNormal().Rotation();
	SpawnProjectile(MuzzleLocation, AimRotation);

	UE_LOG(LogTemp, Log, TEXT("[LeeRanged] Fire actor=%s target=%s"), *GetNameSafe(GetAvatarActorFromActorInfo()), *GetNameSafe(Target));
}

// 26.12.09 추가 - [부채꼴] 대상 방향을 가운데로, 좌우 SpreadAngle 범위에 같은 간격으로 동시에 쏜다
void ULeeGameplayAbility_EnemyRangedAttack::FireFan()
{
	AActor* Target = GetAimTarget();
	if (!Target)
	{
		return;
	}

	const FVector MuzzleLocation = GetMuzzleLocation();
	const FRotator AimRotation = (Target->GetActorLocation() - MuzzleLocation).GetSafeNormal().Rotation();
	const int32 Count = FMath::Max(1, CurrentAttackData.ProjectileCount);

	for (int32 Index = 0; Index < Count; ++Index)
	{
		// 1발이면 가운데, 여러 발이면 -Spread/2 ~ +Spread/2를 같은 간격으로 나눈다
		const float YawOffset = (Count == 1) ? 0.0f
			: -CurrentAttackData.SpreadAngle * 0.5f + CurrentAttackData.SpreadAngle * Index / (Count - 1);
		SpawnProjectile(MuzzleLocation, AimRotation + FRotator(0.0f, YawOffset, 0.0f));
	}

	UE_LOG(LogTemp, Log, TEXT("[LeeRanged] Fan x%d actor=%s target=%s"), Count, *GetNameSafe(GetAvatarActorFromActorInfo()), *GetNameSafe(Target));
}

// 26.12.09 추가 - [띄웠다가 발사] 캐릭터 뒤쪽 위에 세운 반원(오른쪽→위→왼쪽) 위에 같은 간격으로 띄운다
void ULeeGameplayAbility_EnemyRangedAttack::SpawnHoverProjectiles()
{
	AActor* Avatar = GetAvatarActorFromActorInfo();
	AActor* Target = GetAimTarget();
	if (!Avatar || !Target)
	{
		return;
	}

	const FVector Forward = Avatar->GetActorForwardVector();
	const FVector Right = Avatar->GetActorRightVector();
	const FVector Center = Avatar->GetActorLocation() + FVector::UpVector * CurrentAttackData.HoverHeight - Forward * 30.0f;
	const int32 Count = FMath::Max(1, CurrentAttackData.ProjectileCount);

	for (int32 Index = 0; Index < Count; ++Index)
	{
		// 1발이면 맨 위(90도), 여러 발이면 0~180도를 같은 간격으로 나눈다
		const float AngleRad = FMath::DegreesToRadians((Count == 1) ? 90.0f : 180.0f * Index / (Count - 1));
		const FVector Location = Center
			+ Right * (FMath::Cos(AngleRad) * CurrentAttackData.HoverRadius)
			+ FVector::UpVector * (FMath::Sin(AngleRad) * CurrentAttackData.HoverRadius);
		const FRotator FacingTarget = (Target->GetActorLocation() - Location).GetSafeNormal().Rotation();

		if (ALeeProjectile* Projectile = SpawnProjectile(Location, FacingTarget))
		{
			Projectile->StartHold();
			HoveringProjectiles.Add(Projectile);
		}
	}

	UE_LOG(LogTemp, Log, TEXT("[LeeRanged] Hover x%d actor=%s"), HoveringProjectiles.Num(), *GetNameSafe(Avatar));
}

// 26.12.09 추가 - [띄웠다가 발사] 떠 있는 투사체를 하나 꺼내 그 순간 대상 위치로 날린다 (이미 사라진 것은 건너뜀)
void ULeeGameplayAbility_EnemyRangedAttack::LaunchNextHoverProjectile()
{
	while (HoveringProjectiles.Num() > 0 && !IsValid(HoveringProjectiles[0]))
	{
		HoveringProjectiles.RemoveAt(0);
	}
	if (HoveringProjectiles.Num() == 0)
	{
		return;
	}

	ALeeProjectile* Projectile = HoveringProjectiles[0];
	HoveringProjectiles.RemoveAt(0);

	const AActor* Target = GetAimTarget();
	const FVector Direction = Target
		? (Target->GetActorLocation() - Projectile->GetActorLocation()).GetSafeNormal()
		: Projectile->GetActorForwardVector();
	Projectile->Launch(Direction);
}

// 26.12.09 추가 - [띄웠다가 발사] 몽타주가 끝난 뒤 남은 투사체를 하나 날리고, 다 날렸으면 어빌리티를 끝낸다
void ULeeGameplayAbility_EnemyRangedAttack::LaunchRemainingHoverTick()
{
	LaunchNextHoverProjectile();

	if (HoveringProjectiles.Num() == 0)
	{
		EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, /*Replicate*/true, /*WasCancelled*/false);
	}
}

// 26.12.09 추가 - 남은 투사체 타이머를 멈추고, 아직 날리지 않은 투사체는 없앤다 (공격이 끊기면 떠 있던 것도 사라진다)
void ULeeGameplayAbility_EnemyRangedAttack::StopFirePattern()
{
	if (const AActor* Avatar = GetAvatarActorFromActorInfo())
	{
		Avatar->GetWorldTimerManager().ClearTimer(HoverFallbackTimerHandle);
	}

	for (ALeeProjectile* Projectile : HoveringProjectiles)
	{
		if (IsValid(Projectile))
		{
			Projectile->Destroy();
		}
	}
	HoveringProjectiles.Reset();
	bHoverSpawned = false;
}

// 몽타주 정상 종료(블렌드 아웃 포함) — 26.12.09 수정: 띄운 투사체가 남아 있으면 HoverFallbackInterval 간격으로
// 마저 날린 뒤 끝낸다 (Fire 노티파이가 띄운 수보다 적은 몽타주 대비). 남은 게 없으면 바로 끝낸다
void ULeeGameplayAbility_EnemyRangedAttack::OnMontageCompleted()
{
	const AActor* Avatar = GetAvatarActorFromActorInfo();
	if (Avatar && Avatar->GetWorldTimerManager().IsTimerActive(HoverFallbackTimerHandle))
	{
		// 블렌드 아웃·완료가 둘 다 불려도 타이머는 한 번만 시작한다
		return;
	}

	HoveringProjectiles.RemoveAll([](const TObjectPtr<ALeeProjectile>& Projectile) { return !IsValid(Projectile); });
	if (Avatar && HoveringProjectiles.Num() > 0)
	{
		Avatar->GetWorldTimerManager().SetTimer(HoverFallbackTimerHandle, this, &ThisClass::LaunchRemainingHoverTick,
			CurrentAttackData.HoverFallbackInterval, true, 0.0f);
		return;
	}

	EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, /*Replicate*/true, /*WasCancelled*/false);
}

void ULeeGameplayAbility_EnemyRangedAttack::OnMontageInterrupted()
{
	EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, /*Replicate*/true, /*WasCancelled*/true);
}

void ULeeGameplayAbility_EnemyRangedAttack::EndAbility(
	const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo,
	bool bReplicateEndAbility,
	bool bWasCancelled)
{
	if (!IsEndAbilityValid(Handle, ActorInfo))
	{
		return;
	}

	if (AActor* Avatar = ActorInfo ? ActorInfo->AvatarActor.Get() : nullptr)
	{
		if (UMotionWarpingComponent* MW = Avatar->FindComponentByClass<UMotionWarpingComponent>())
		{
			MW->RemoveWarpTarget(WarpTargetName);
		}
	}

	// 26.12.09 추가 - 연사·띄움 타이머 정지, 날리지 않은 투사체 제거
	StopFirePattern();

	CurrentAttackData = FLeeRangedAttackData();

	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}

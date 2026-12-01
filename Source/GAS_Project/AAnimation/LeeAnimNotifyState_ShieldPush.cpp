// 26.12.01 신규 - 방패 밀치기 구간 AnimNotifyState

#include "LeeAnimNotifyState_ShieldPush.h"

#include "AbilitySystemBlueprintLibrary.h"
#include "AbilitySystemComponent.h"
#include "DrawDebugHelpers.h"
#include "Abilities/GameplayAbilityTargetTypes.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Components/PrimitiveComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/OverlapResult.h"
#include "GAS_Project/MyTags.h"
#include "GAS_Project/AAbilitySystem/Abilities/LeeGameplayAbility_Knockback.h"
#include "GAS_Project/AAbilitySystem/Abilities/LeeGameplayAbility_ShieldPushed.h"

// 생성자 — 반복 데미지 기본값(데미지 5, 넉백·히트스톱 없음)과 마지막 넉백 기본값
ULeeAnimNotifyState_ShieldPush::ULeeAnimNotifyState_ShieldPush()
{
	HitOverride.bOverrideDamage = true;
	HitOverride.BaseDamage = 5.0f;
	HitOverride.bOverrideKnockback = true;
	HitOverride.Knockback.Offset = FVector::ZeroVector;
	HitOverride.bOverrideHitStop = true;
	HitOverride.HitStop.Duration = 0.0f;

	FinalKnockback.Offset = FVector(400.0f, 0.0f, 0.0f);
	FinalKnockback.Duration = 0.3f;
	FinalKnockback.GuardScale = 0.5f;
}

// 몽타주 에디터 표시 이름
FString ULeeAnimNotifyState_ShieldPush::GetNotifyName_Implementation() const
{
	return TEXT("Lee Shield Push");
}

// 서버 게임 월드에서만 판정
bool ULeeAnimNotifyState_ShieldPush::ShouldRun(const USkeletalMeshComponent* MeshComp) const
{
	const UWorld* World = MeshComp ? MeshComp->GetWorld() : nullptr;
	const AActor* OwnerActor = MeshComp ? MeshComp->GetOwner() : nullptr;
	return World && World->IsGameWorld() && OwnerActor && OwnerActor->HasAuthority();
}

// 구간 시작 — 끝나는 시각 기록, 잡은 목록 초기화
void ULeeAnimNotifyState_ShieldPush::NotifyBegin(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation,
	float TotalDuration, const FAnimNotifyEventReference& EventReference)
{
	Super::NotifyBegin(MeshComp, Animation, TotalDuration, EventReference);

	if (!ShouldRun(MeshComp))
	{
		return;
	}

	FShieldPushRuntime& Runtime = RuntimeMap.FindOrAdd(MeshComp);
	Runtime = FShieldPushRuntime();
	Runtime.EndTime = MeshComp->GetWorld()->GetTimeSeconds() + TotalDuration;
}

// 매 틱 — 풀려난 대상 정리, 간격마다 데미지, 새 대상 붙잡기
void ULeeAnimNotifyState_ShieldPush::NotifyTick(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation,
	float FrameDeltaTime, const FAnimNotifyEventReference& EventReference)
{
	Super::NotifyTick(MeshComp, Animation, FrameDeltaTime, EventReference);

	if (!ShouldRun(MeshComp))
	{
		return;
	}

	FShieldPushRuntime* Runtime = RuntimeMap.Find(MeshComp);
	AActor* OwnerActor = MeshComp->GetOwner();
	if (!Runtime || !OwnerActor)
	{
		return;
	}

	const float Now = MeshComp->GetWorld()->GetTimeSeconds();
	TArray<AActor*> VictimsToDamage;

	for (int32 Index = Runtime->Grabbed.Num() - 1; Index >= 0; --Index)
	{
		FGrabbedVictim& Grabbed = Runtime->Grabbed[Index];
		AActor* Victim = Grabbed.Actor.Get();
		const UAbilitySystemComponent* VictimASC = Victim ? UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(Victim) : nullptr;

		// 피해자 어빌리티가 끝났거나(퍼펙트 가드 등) 죽는 중이면 놓고, 이 구간에서는 다시 잡지 않는다
		const bool bStillGrabbed = VictimASC
			&& VictimASC->HasMatchingGameplayTag(MyTags::Souls::Status_ShieldPushed)
			&& !VictimASC->HasMatchingGameplayTag(MyTags::Souls::Status_Death_Dying);
		if (!bStillGrabbed)
		{
			if (Victim)
			{
				ULeeGameplayAbility_ShieldPushed::Release(OwnerActor, Victim);
				Runtime->Released.Add(Victim);
			}
			Runtime->Grabbed.RemoveAt(Index);
			continue;
		}

		if (Now >= Grabbed.NextDamageTime)
		{
			Grabbed.NextDamageTime = Now + DamageInterval;
			VictimsToDamage.Add(Victim);
		}
	}

	GrabNewVictims(OwnerActor, *Runtime);

	// 데미지는 맨 마지막에 보낸다 — 데미지 처리 중 패리로 몽타주가 끊기면 Runtime이 지워질 수 있기 때문
	for (AActor* Victim : VictimsToDamage)
	{
		SendDamageHit(OwnerActor, Victim);
	}
}

// 구간 끝 — 붙잡은 대상을 놓고, 몽타주가 정상 진행 중이면 마지막 넉백
void ULeeAnimNotifyState_ShieldPush::NotifyEnd(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation,
	const FAnimNotifyEventReference& EventReference)
{
	Super::NotifyEnd(MeshComp, Animation, EventReference);

	if (!MeshComp)
	{
		return;
	}

	FShieldPushRuntime Runtime;
	if (!RuntimeMap.RemoveAndCopyValue(MeshComp, Runtime) || !ShouldRun(MeshComp))
	{
		return;
	}

	AActor* OwnerActor = MeshComp->GetOwner();

	// 몽타주가 끊겨서(패리당함·그로기 등) 끝난 경우엔 넉백 없이 놓기만 한다
	bool bMontageStillPlaying = true;
	const UAnimMontage* Montage = Cast<UAnimMontage>(Animation);
	const UAnimInstance* AnimInstance = MeshComp->GetAnimInstance();
	if (Montage && AnimInstance)
	{
		bMontageStillPlaying = AnimInstance->Montage_IsPlaying(Montage);
	}

	for (const FGrabbedVictim& Grabbed : Runtime.Grabbed)
	{
		AActor* Victim = Grabbed.Actor.Get();
		if (!Victim)
		{
			continue;
		}

		ULeeGameplayAbility_ShieldPushed::Release(OwnerActor, Victim);

		if (bMontageStillPlaying && OwnerActor)
		{
			ULeeGameplayAbility_Knockback::SendKnockbackEvent(OwnerActor, Victim, FinalKnockback, OwnerActor->GetActorRotation().Yaw);
		}
	}
}

// 공격자 정면 박스 안의 적대 대상 중 아직 안 잡은 대상을 붙잡는다
void ULeeAnimNotifyState_ShieldPush::GrabNewVictims(AActor* OwnerActor, FShieldPushRuntime& Runtime) const
{
	UWorld* World = OwnerActor->GetWorld();
	const FRotator Facing(0.0f, OwnerActor->GetActorRotation().Yaw, 0.0f);
	const FVector BoxCenter = OwnerActor->GetActorLocation() + Facing.Vector() * GrabBoxForward;

	FCollisionQueryParams Params(SCENE_QUERY_STAT(LeeShieldPush), false);
	Params.AddIgnoredActor(OwnerActor);

	TArray<FOverlapResult> Overlaps;
	World->OverlapMultiByChannel(Overlaps, BoxCenter, Facing.Quaternion(), TraceChannel, FCollisionShape::MakeBox(GrabBoxExtent), Params);

	if (bDrawDebug)
	{
		DrawDebugBox(World, BoxCenter, GrabBoxExtent, Facing.Quaternion(), Overlaps.IsEmpty() ? FColor::Green : FColor::Red, false, 0.05f);
	}

	const IGenericTeamAgentInterface* OwnerTeam = Cast<IGenericTeamAgentInterface>(OwnerActor);
	const float Remaining = FMath::Max(Runtime.EndTime - World->GetTimeSeconds(), 0.05f);

	for (const FOverlapResult& Overlap : Overlaps)
	{
		AActor* Victim = Overlap.GetActor();
		if (!Victim || Runtime.Released.Contains(Victim))
		{
			continue;
		}

		const bool bAlreadyGrabbed = Runtime.Grabbed.ContainsByPredicate(
			[Victim](const FGrabbedVictim& Grabbed) { return Grabbed.Actor.Get() == Victim; });
		if (bAlreadyGrabbed)
		{
			continue;
		}

		if (OwnerTeam && OwnerTeam->GetTeamAttitudeTowards(*Victim) != TargetTeam)
		{
			continue;
		}

		// 히트스톱 등으로 구간이 조금 길어져도 먼저 풀리지 않게 0.5초 여유를 준다 (실제 해제는 NotifyEnd의 놓기 이벤트)
		if (ULeeGameplayAbility_ShieldPushed::TryGrab(OwnerActor, Victim, HoldDistance, Remaining + 0.5f))
		{
			FGrabbedVictim& NewGrabbed = Runtime.Grabbed.AddDefaulted_GetRef();
			NewGrabbed.Actor = Victim;
			NewGrabbed.NextDamageTime = 0.0f;	// 닿는 순간(다음 틱) 첫 데미지
		}
	}
}

// 공격자에게 히트 이벤트 전송 → 공격 GA(OnTraceEventReceived)가 HitOverride 값으로 데미지 GE를 적용한다
void ULeeAnimNotifyState_ShieldPush::SendDamageHit(AActor* OwnerActor, AActor* VictimActor) const
{
	UAbilitySystemComponent* OwnerASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(OwnerActor);
	if (!OwnerASC || !VictimActor)
	{
		return;
	}

	const FVector VictimLocation = VictimActor->GetActorLocation();
	const FVector ToAttacker = (OwnerActor->GetActorLocation() - VictimLocation).GetSafeNormal();
	const FHitResult HitResult(VictimActor, Cast<UPrimitiveComponent>(VictimActor->GetRootComponent()), VictimLocation, ToAttacker);

	FGameplayEffectContextHandle ContextHandle = OwnerASC->MakeEffectContext();
	ContextHandle.AddHitResult(HitResult);

	FGameplayEventData Payload;
	Payload.Instigator = OwnerActor;
	Payload.Target = VictimActor;
	Payload.ContextHandle = ContextHandle;
	Payload.OptionalObject = this;	// 공격 GA가 ILeeHitOverrideProvider로 반복 데미지 값을 읽는다
	Payload.TargetData.Add(new FGameplayAbilityTargetData_SingleTargetHit(HitResult));

	UAbilitySystemBlueprintLibrary::SendGameplayEventToActor(OwnerActor, MyTags::Abilities::Enemy::Trace, Payload);
}

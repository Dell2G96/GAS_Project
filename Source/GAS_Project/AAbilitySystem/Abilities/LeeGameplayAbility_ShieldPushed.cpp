// 26.12.01 신규 - 방패에 붙잡혀 밀려가는 피해자 어빌리티

#include "LeeGameplayAbility_ShieldPushed.h"

#include "AbilitySystemBlueprintLibrary.h"
#include "AbilitySystemComponent.h"
#include "Abilities/GameplayAbilityTargetTypes.h"
#include "Abilities/Tasks/AbilityTask_ApplyRootMotionMoveToActorForce.h"
#include "Abilities/Tasks/AbilityTask_PlayMontageAndWait.h"
#include "Abilities/Tasks/AbilityTask_WaitGameplayEvent.h"
#include "Curves/CurveFloat.h"
#include "GameFramework/RootMotionSource.h"
#include "GAS_Project/MyTags.h"

// 생성자 — ShieldPush 이벤트 트리거 등록, 잡혀 있는 동안 상태 태그 부여·구르기 차단, 진행 중인 다른 밀림은 취소
ULeeGameplayAbility_ShieldPushed::ULeeGameplayAbility_ShieldPushed(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	InstancingPolicy   = EGameplayAbilityInstancingPolicy::InstancedPerActor;
	NetExecutionPolicy = EGameplayAbilityNetExecutionPolicy::ServerInitiated;
	ActivationGroup    = ELeeAbilityActivationGroup::Independent;

	// 다른 판정 구간에서 다시 잡히면 새로 시작
	bRetriggerInstancedAbility = true;

	AbilityTags.AddTag(MyTags::Souls::Ability_ShieldPushed);
	ActivationOwnedTags.AddTag(MyTags::Souls::Status_ShieldPushed);
	ActivationBlockedTags.AddTag(MyTags::Souls::Status_Death_Dying);

	// 루트모션이 겹치지 않게 진행 중인 넉백·장판 힘·회피 이동을 끊는다
	CancelAbilitiesWithTag.AddTag(MyTags::Souls::Ability_Knockback);
	CancelAbilitiesWithTag.AddTag(MyTags::Souls::Ability_ZoneForce);
	CancelAbilitiesWithTag.AddTag(MyTags::Souls::Ability_Dodge);
	// 26.12.01 추가 - 재생 중이던 경직의 루트모션도 밀치기 이동을 덮어쓰므로 끊는다
	CancelAbilitiesWithTag.AddTag(MyTags::Souls::Ability_HitReaction);

	// 잡힌 뒤에는 구르기로 빠져나갈 수 없다
	BlockAbilitiesWithTag.AddTag(MyTags::Souls::Ability_Dodge);

	FAbilityTriggerData TriggerData;
	TriggerData.TriggerTag = MyTags::Souls::Event_Combat_ShieldPush;
	TriggerData.TriggerSource = EGameplayAbilityTriggerSource::GameplayEvent;
	AbilityTriggers.Add(TriggerData);
}

// [서버] 잡을 수 있는 상태인지 검사하고 ShieldPush 이벤트를 보낸 뒤, 실제로 잡혔는지 돌려준다
bool ULeeGameplayAbility_ShieldPushed::TryGrab(AActor* AttackerActor, AActor* VictimActor, float HoldDistance, float Duration)
{
	if (!AttackerActor || !VictimActor || Duration <= 0.0f)
	{
		return false;
	}

	const UAbilitySystemComponent* VictimASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(VictimActor);
	if (!VictimASC)
	{
		return false;
	}

	// 사망 중·무적(구르기 무적 포함)·슈퍼아머·띄워진 상태면 잡지 않는다 (넉백과 같은 규칙 + 무적)
	if (VictimASC->HasMatchingGameplayTag(MyTags::Souls::Status_Death_Dying)
		|| VictimASC->HasMatchingGameplayTag(MyTags::Souls::Status_Invincible)
		|| VictimASC->HasMatchingGameplayTag(MyTags::Souls::Status_SuperArmor)
		|| VictimASC->HasMatchingGameplayTag(MyTags::Souls::Status_Airborne))
	{
		return false;
	}

	// 붙잡는 거리는 TargetData(LocationInfo)의 위치 X에, 유지 시간은 EventMagnitude에 싣는다 (넉백 이벤트와 같은 방식)
	FGameplayAbilityTargetData_LocationInfo* HoldData = new FGameplayAbilityTargetData_LocationInfo();
	HoldData->TargetLocation.LocationType = EGameplayAbilityTargetingLocationType::LiteralTransform;
	HoldData->TargetLocation.LiteralTransform = FTransform(FVector(HoldDistance, 0.0f, 0.0f));

	FGameplayEventData Payload;
	Payload.EventTag = MyTags::Souls::Event_Combat_ShieldPush;
	Payload.Instigator = AttackerActor;
	Payload.Target = VictimActor;
	Payload.EventMagnitude = Duration;
	Payload.TargetData.Add(HoldData);

	UAbilitySystemBlueprintLibrary::SendGameplayEventToActor(VictimActor, MyTags::Souls::Event_Combat_ShieldPush, Payload);

	// 서버에서는 이벤트를 보내는 즉시 어빌리티가 켜진다 → 태그로 성공 여부 확인
	return VictimASC->HasMatchingGameplayTag(MyTags::Souls::Status_ShieldPushed);
}

// [서버] 놓기 이벤트 전송 — 피해자 어빌리티가 받아서 스스로 끝낸다
void ULeeGameplayAbility_ShieldPushed::Release(AActor* AttackerActor, AActor* VictimActor)
{
	if (!VictimActor)
	{
		return;
	}

	FGameplayEventData Payload;
	Payload.EventTag = MyTags::Souls::Event_Combat_ShieldPushRelease;
	Payload.Instigator = AttackerActor;
	Payload.Target = VictimActor;
	UAbilitySystemBlueprintLibrary::SendGameplayEventToActor(VictimActor, MyTags::Souls::Event_Combat_ShieldPushRelease, Payload);
}

// 공격자 정면 HoldDistance 지점을 따라가는 루트모션을 걸고, 놓기·퍼펙트 가드 이벤트를 기다린다
void ULeeGameplayAbility_ShieldPushed::ActivateAbility(const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo,
	const FGameplayEventData* TriggerEventData)
{
	Super::ActivateAbility(Handle, ActorInfo, ActivationInfo, TriggerEventData);

	AActor* Attacker = TriggerEventData ? const_cast<AActor*>(TriggerEventData->Instigator.Get()) : nullptr;
	const FGameplayAbilityTargetData* HoldData = TriggerEventData ? TriggerEventData->TargetData.Get(0) : nullptr;
	if (!Attacker || !HoldData || TriggerEventData->EventMagnitude <= 0.0f)
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}

	if (!FollowTimeCurve)
	{
		UE_LOG(LogTemp, Warning, TEXT("[ShieldPushed] FollowTimeCurve가 비어 있음 — 피해자가 방패보다 뒤처질 수 있습니다. GA_ShieldPushed BP에서 지정하세요."));
	}

	// 26.12.01 추가 - 밀림 몽타주 (가드 중이면 가드 자세 유지). 어빌리티가 끝나면(놓기·퍼펙트 가드) 함께 멈춘다
	PlayPushedMontage();

	// 26.12.01 추가 - 잡혀 있는 동안 몸에 맞을 때마다(반복 데미지) 밀림 몽타주를 처음부터 다시 재생
	UAbilityTask_WaitGameplayEvent* WaitPushHit = UAbilityTask_WaitGameplayEvent::WaitGameplayEvent(
		this, MyTags::Souls::Event_Combat_ShieldPushHit, nullptr, /*OnlyTriggerOnce*/false);
	WaitPushHit->EventReceived.AddDynamic(this, &ThisClass::OnShieldPushHit);
	WaitPushHit->ReadyForActivation();

	// 놓기 이벤트 / 퍼펙트 가드 성공 → 붙잡힘 해제
	UAbilityTask_WaitGameplayEvent* WaitRelease = UAbilityTask_WaitGameplayEvent::WaitGameplayEvent(
		this, MyTags::Souls::Event_Combat_ShieldPushRelease, nullptr, /*OnlyTriggerOnce*/true);
	WaitRelease->EventReceived.AddDynamic(this, &ThisClass::OnReleaseEventReceived);
	WaitRelease->ReadyForActivation();

	UAbilityTask_WaitGameplayEvent* WaitPerfectGuard = UAbilityTask_WaitGameplayEvent::WaitGameplayEvent(
		this, MyTags::Souls::Event_Defense_PerfectGuard, nullptr, /*OnlyTriggerOnce*/true);
	WaitPerfectGuard->EventReceived.AddDynamic(this, &ThisClass::OnReleaseEventReceived);
	WaitPerfectGuard->ReadyForActivation();

	// 공격자 정면(공격자 기준 X축) HoldDistance 지점을 계속 따라간다
	// 26.12.01 수정 - 높이는 피해자 현재 높이를 유지한다. 공격자와 캡슐 높이가 달라 목표가 위에 있으면
	// 루트모션이 위로 향해 피해자가 Falling(공중) 상태가 되기 때문
	FVector HoldOffset = HoldData->GetEndPoint();
	if (const AActor* Avatar = GetAvatarActorFromActorInfo())
	{
		HoldOffset.Z = Avatar->GetActorLocation().Z - Attacker->GetActorLocation().Z;
	}
	UAbilityTask_ApplyRootMotionMoveToActorForce* FollowTask = UAbilityTask_ApplyRootMotionMoveToActorForce::ApplyRootMotionMoveToActorForce(
		this, NAME_None, Attacker, HoldOffset, ERootMotionMoveToActorTargetOffsetType::AlignToTargetForward,
		TriggerEventData->EventMagnitude,
		/*TargetLerpSpeedHorizontal*/nullptr, /*TargetLerpSpeedVertical*/nullptr,
		/*bSetNewMovementMode*/false, /*MovementMode*/MOVE_Walking,
		/*bRestrictSpeedToExpected*/false, /*PathOffsetCurve*/nullptr, FollowTimeCurve,
		/*VelocityOnFinishMode*/ERootMotionFinishVelocityMode::SetVelocity, /*SetVelocityOnFinish*/FVector::ZeroVector,
		/*ClampVelocityOnFinish*/0.0f, /*bDisableDestinationReachedInterrupt*/true);
	FollowTask->OnFinished.AddDynamic(this, &ThisClass::OnFollowFinished);
	FollowTask->ReadyForActivation();
}

// 유지 시간 끝 — 어빌리티 종료
void ULeeGameplayAbility_ShieldPushed::OnFollowFinished(bool bDestinationReached, bool bTimedOut, FVector FinalTargetLocation)
{
	EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, false);
}

// 26.12.01 추가 - 밀림 몽타주를 처음부터 재생 (가드 중이면 재생하지 않아 가드 자세 유지). 어빌리티가 끝나면 함께 멈춘다
void ULeeGameplayAbility_ShieldPushed::PlayPushedMontage()
{
	const UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo();
	const bool bGuarding = ASC && ASC->HasMatchingGameplayTag(MyTags::Souls::Status_Guard_Active);
	if (!PushedMontage || !ASC || bGuarding)
	{
		return;
	}

	// 같은 몽타주를 다시 재생하면 엔진이 이전 재생을 끊고 처음부터 시작한다 (이전 태스크는 Interrupted로 정리됨)
	UAbilityTask_PlayMontageAndWait* MontageTask = UAbilityTask_PlayMontageAndWait::CreatePlayMontageAndWaitProxy(
		this, NAME_None, PushedMontage, /*Rate*/1.0f, /*StartSection*/NAME_None, /*bStopWhenAbilityEnds*/true);
	MontageTask->ReadyForActivation();
}

// 26.12.01 추가 - 잡혀 있는 동안 맞음 (DefenseComponent가 경직 대신 보냄) → 밀림 몽타주 다시 재생
void ULeeGameplayAbility_ShieldPushed::OnShieldPushHit(FGameplayEventData Payload)
{
	PlayPushedMontage();
}

// 놓기·퍼펙트 가드 — 어빌리티 종료 (루트모션 태스크도 같이 정리된다)
void ULeeGameplayAbility_ShieldPushed::OnReleaseEventReceived(FGameplayEventData Payload)
{
	EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, false);
}

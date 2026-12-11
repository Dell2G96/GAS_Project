 
 #include "LeeDefenseComponent.h"
 
 #include "AbilitySystemBlueprintLibrary.h"
 #include "AbilitySystemComponent.h"
 #include "TimerManager.h"
 #include "DrawDebugHelpers.h"
#include "GAS_Project/LeeLogChannels.h"
#include "GAS_Project/MyTags.h"
#include "GAS_Project/ACharacter/LeeHitStopSubsystem.h"
#include "GAS_Project/AEquipment/LeeEquipmentMeshSelection.h"
 #include "GAS_Project/AAbilitySystem/LeeAbilitySystemComponent.h"
 #include "GAS_Project/_Souls/Abilities/LeeSoulsStatSet.h"


// // 생성자 — 판정 로직은 델리게이트 기반이라 틱 불필요. 가드 원뿔 디버그 시각화용으로만 틱 사용 가능
ULeeDefenseComponent::ULeeDefenseComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;

	// 26.11.03 추가 - Client RPC(Client_SendDefenseEvent)를 쓰려면 컴포넌트가 복제되어야 한다
	SetIsReplicatedByDefault(true);
}

// BeginPlay — 서버에서만 StatSet 델리게이트 바인딩 예약 + 디버그 켜져 있으면 틱 활성화
void ULeeDefenseComponent::BeginPlay()
{
	Super::BeginPlay();

	// ASC/AttributeSet 초기화가 오너 BeginPlay 이후일 수 있으므로 다음 틱에 바인딩 (FinisherTargetComponent와 동일 패턴)
	if (GetOwnerRole() == ROLE_Authority)
	{
		GetWorld()->GetTimerManager().SetTimerForNextTick(this, &ThisClass::BindToStatSetDelegates);
	}

	// [디버그] 가드 원뿔 시각화 — 켜져 있을 때만 틱을 돌린다 (연출은 로컬 뷰포트 기준으로 그려짐)
	SetComponentTickEnabled(bDrawGuardArcDebug);
}

// [디버그] 매 틱 — 가드 상태(Status.Guard.Active)일 때만 전방 삼각형을 그린다
void ULeeDefenseComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	if (!bDrawGuardArcDebug)
	{
		return;
	}

	const UAbilitySystemComponent* ASC = GetOwnerASC();
	if (ASC && ASC->HasMatchingGameplayTag(MyTags::Souls::Status_Guard_Active))
	{
		DrawGuardArcDebug();
	}
}

// [디버그] Player(방어자)를 꼭짓점으로, 전방(ActorForward) 기준 ±GuardValidAngleDeg(half-angle) 방향의
//  두 변을 뻗어 삼각형(꼭짓점-왼쪽점-오른쪽점)으로 가드 유효범위를 그린다
void ULeeDefenseComponent::DrawGuardArcDebug() const
{
	const AActor* Owner = GetOwner();
	UWorld* World = GetWorld();
	if (!Owner || !World)
	{
		return;
	}

	// 삼각형 꼭짓점 = Player 위치, 기준 방향 = Player 전방(2D)
	const FVector Apex = Owner->GetActorLocation();
	const FVector Forward = Owner->GetActorForwardVector().GetSafeNormal2D();
	// GuardValidAngleDeg 자체가 half-angle(좌우 각각 허용 각도)이므로 그대로 사용 (ExecCalc의 판정식과 동일 해석)
	const float HalfAngle = GuardValidAngleDeg;
	const FColor TriangleColor = FColor::Green;

	// 왼쪽/오른쪽 변의 끝점
	const FVector LeftPoint = Apex + Forward.RotateAngleAxis(-HalfAngle, FVector::UpVector) * GuardArcDebugRadius;
	const FVector RightPoint = Apex + Forward.RotateAngleAxis(HalfAngle, FVector::UpVector) * GuardArcDebugRadius;

	// 삼각형 3변: 꼭짓점→왼쪽점, 꼭짓점→오른쪽점, 왼쪽점→오른쪽점(밑변)
	DrawDebugLine(World, Apex, LeftPoint, TriangleColor, false, -1.0f, 0, 2.0f);
	DrawDebugLine(World, Apex, RightPoint, TriangleColor, false, -1.0f, 0, 2.0f);
	DrawDebugLine(World, LeftPoint, RightPoint, TriangleColor, false, -1.0f, 0, 2.0f);

	// 전방(파란색) 기준선
	DrawDebugLine(World, Apex, Apex + Forward * GuardArcDebugRadius, FColor::Blue, false, -1.0f, 0, 1.5f);
}

// 오너 ASC의 LeeSoulsStatSet을 찾아 판정/고갈 델리게이트에 바인딩
void ULeeDefenseComponent::BindToStatSetDelegates()
{
	UAbilitySystemComponent* ASC = GetOwnerASC();
	const ULeeSoulsStatSet* SoulsSet = ASC ? ASC->GetSet<ULeeSoulsStatSet>() : nullptr;
	if (!SoulsSet)
	{
		UE_LOG(LogLee, Warning, TEXT("[LeeDefenseComponent] %s에서 LeeSoulsStatSet을 찾지 못했습니다. 방어 판정 후처리가 동작하지 않습니다."),
			*GetNameSafe(GetOwner()));
		return;
	}

	SoulsSet->OnDamageResolved.AddUObject(this, &ThisClass::HandleDamageResolved);
	SoulsSet->OnOutOfStamina.AddUObject(this, &ThisClass::HandleOutOfStamina);
}

// [서버] 데미지 판정 확정 — ExecCalc가 기록한 결과 태그별로 이벤트 발송 + 반대편 GE 적용
void ULeeDefenseComponent::HandleDamageResolved(AActor* EffectInstigator, AActor* /*EffectCauser*/,
	const FGameplayEffectSpec* EffectSpec, float /*EffectMagnitude*/, float /*OldValue*/, float NewValue)
{
	// 서버 아니라면 리턴
	if (GetOwnerRole() != ROLE_Authority || !EffectSpec)
	{
		return;
	}

	AActor* Owner = GetOwner();
	UAbilitySystemComponent* OwnerASC = GetOwnerASC();
	if (!Owner || !OwnerASC)
		return;

	const FGameplayTagContainer& ResultTags = EffectSpec->GetDynamicAssetTags();

	// [임시 진단 26.11.29] 모든 데미지 판정 결과 (가드·쉴드·회피 등 어느 분기로 갔는지)
	UE_LOG(LogLee, Warning, TEXT("[HitDiag] %s 판정 결과 HP=%.1f ResultTags=%s"),
		*GetNameSafe(Owner), NewValue, *ResultTags.ToStringSimple());

	// 공격자 액터 — 히트리액션 방향/모션워핑 계산에는 실제 월드 위치가 있는 폰(아바타)이 필요하다.
	// Player는 ASC가 PlayerState에 있어 EffectInstigator가 PlayerState(월드 위치 없음)이므로,
	// 인스티게이터 ASC의 아바타(폰)를 최우선으로 사용한다. (Enemy는 Pawn ASC라 그대로 폰)
	AActor* Attacker = EffectInstigator;
	const FGameplayEffectContextHandle& Ctx = EffectSpec->GetContext();
	if (UAbilitySystemComponent* InstigatorASC = Ctx.GetInstigatorAbilitySystemComponent())
	{
		if (AActor* Avatar = InstigatorASC->GetAvatarActor())
		{
			Attacker = Avatar;
		}
	}
	if (Attacker == EffectInstigator)
	{
		if (AActor* Causer = Ctx.GetEffectCauser())
		{
			Attacker = Causer;
		}
	}

	// 26.11.11 추가 - 몸에 맞은 피격(일반 피격·슈퍼아머 피격)은 결과와 상관없이 히트 이펙트를 먼저 낸다 (죽는 타격 포함)
	if (ResultTags.HasTagExact(MyTags::Souls::DamageResult_HitReact)
		|| ResultTags.HasTagExact(MyTags::Souls::DamageResult_ArmorHit))
	{
		ExecuteHitImpactCue(EffectSpec, Attacker, MyTags::Souls::GameplayCue_Hit_Impact);
	}

	// 26.11.12 추가 - 히트스톱 (싱글 전용): 몸에 맞은 타격(죽는 타격 포함)과 퍼펙트 가드에만. 일반 가드·회피·쉴드는 제외
	if (ResultTags.HasTagExact(MyTags::Souls::DamageResult_HitReact)
		|| ResultTags.HasTagExact(MyTags::Souls::DamageResult_ArmorHit)
		|| ResultTags.HasTagExact(MyTags::Souls::DamageResult_PerfectGuard))
	{
		ApplyHitStop(EffectSpec, Attacker);
	}

	// 26.11.03 추가 - 이번 피격으로 HP가 0 이하가 됐다면 사망(또는 다운) 처리가 이미 시작된 상태이므로 리액션을 하지 않는다
	// (리액션의 CancelExclusiveAbilities가 방금 켜진 GA_Hero_Death를 취소하려다 "CanBeCanceled is false" 에러를 남기던 문제)
	if (NewValue <= 0.0f)
	{
		return;
	}

	// 26.11.11 추가 - 데미지 없는 슈퍼아머 피격: 히트 이펙트(위)만 내고 리액션 없음
	if (ResultTags.HasTagExact(MyTags::Souls::DamageResult_ArmorHit))
	{
		return;
	}

	// ── 퍼펙트 회피: 방어자(Dodge 어빌리티)에게 알림 → 카운터윈도우 + 잔상 Cue ──
	if (ResultTags.HasTagExact(MyTags::Souls::DamageResult_PerfectDodge))
	{
		// UE_LOG(LogLee, Warning, TEXT("[임시디버그][PerfectDodge] 판정 성공 → Owner=%s 에 Event 발송"), *GetNameSafe(Owner));

		SendGameplayEventTo(Owner, MyTags::Souls::Event_Defense_PerfectDodge, Attacker);

		// 26.12.11 추가 - 퍼펙트 회피 보상: FP 획득
		GrantFP(PerfectDodgeFPGain);
		return;
	}

	// ── 26.11.08 추가 - 마법 쉴드 피격: 원래 피해량을 실어 쉴드 어빌리티에 알린다 (리액션 없음) ──
	if (ResultTags.HasTagExact(MyTags::Souls::DamageResult_ShieldHit))
	{
		FGameplayEventData Payload;
		Payload.EventTag = MyTags::Souls::Event_Defense_ShieldHit;
		Payload.Instigator = Attacker;
		Payload.Target = Owner;
		// SetByCaller 피해량은 음수(Health 감소량)이므로 절댓값을 쓴다
		Payload.EventMagnitude = FMath::Abs(EffectSpec->GetSetByCallerMagnitude(MyTags::Souls::SetByCaller_Damage, /*WarnIfNotFound*/false, 0.0f));
		UAbilitySystemBlueprintLibrary::SendGameplayEventToActor(Owner, MyTags::Souls::Event_Defense_ShieldHit, Payload);
		return;
	}

	// ── 퍼펙트 가드 (패리 연쇄): 방어자 패리 몽타주 + 공격자 스태미나 감소/패리당함 리액션 ──
	if (ResultTags.HasTagExact(MyTags::Souls::DamageResult_PerfectGuard))
	{
		// 26.11.12 추가 - 막은 지점에 퍼펙트 가드 불꽃·금속음, 막은 플레이어 화면 흔들림 (모든 클라이언트에 복제)
		ExecuteHitImpactCue(EffectSpec, Attacker, MyTags::Souls::GameplayCue_Guard_Perfect);

		// 26.11.29 추가 - 칼이 들어온 쪽 각도(공격 GA가 Spec에 실음, 없으면 NoParryAngle)를 서버·소유 클라에 같은 값으로 보낸다
		// → 가드 어빌리티가 이 각도로 방향별 패리 섹션을 고르므로 두 화면의 동작이 같다
		const float ParryAngle = EffectSpec->GetSetByCallerMagnitude(MyTags::Souls::SetByCaller_ParryAngle, /*WarnIfNotFound*/false, NoParryAngle);
		SendGameplayEventTo(Owner, MyTags::Souls::Event_Defense_PerfectGuard, Attacker, ParryAngle);
		SendEventToOwningClient(MyTags::Souls::Event_Defense_PerfectGuard, Attacker, ParryAngle);

		// 26.12.11 추가 - 퍼펙트 가드 보상: FP 획득 (근접·투사체·AOE 모두 이 분기를 지난다)
		GrantFP(PerfectGuardFPGain);

		// 26.12.02 추가 - 투사체(화살·마법탄)를 퍼펙트 가드하면 멀리서 쏜 공격자는 패링당하지 않는다
		// (스태미나 감소·공격 취소·패링당함 몽타주 없음). 대신 투사체가 공격자에게 반사된다 (ALeeProjectile)
		if (ResultTags.HasTagExact(MyTags::Souls::DamageType_Attack_Projectile))
		{
			UE_LOG(LogLee, Log, TEXT("[PerfectGuard] %s 투사체 퍼펙트 가드 — 공격자 %s 패링당함 없음"), *GetNameSafe(Owner), *GetNameSafe(Attacker));
			return;
		}

		UAbilitySystemComponent* AttackerASC =
			Attacker ? UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(Attacker) : nullptr;
		if (AttackerASC)
		{
			// 26.11.29 추가 - 공격자가 강경직까지 버티는 슈퍼아머(Heavy·NoDamage) 중이면 패리당함(공격 취소·몽타주)을 건너뛰고 공격을 이어간다.
			// 스태미나는 그대로 깎는다 — 0이 되면 슈퍼아머와 상관없이 그로기로 끊긴다 (일반 피격의 "스태미나 0" 규칙과 같음)
			const bool bAttackerIgnoresParry = IsStaggerBlockedBySuperArmor(AttackerASC, /*bHeavyHit*/true);

			// 스태미나 감소 GE 적용은 공격자의 OnOutOfStamina를 "동기적으로" 발동시킨다.
			// 먼저 연출 시작을 선언해두지 않으면 그로기 몽타주가 아래 Parried 이벤트보다 앞서 재생됐다가
			// 곧바로 패리당함 몽타주에 덮여 사라진다. 그래서 GE 적용 전에 보류 플래그를 세운다.
			// (패리를 무시할 때는 패리당함 몽타주가 없으므로 보류하지 않는다 → 스태미나 0이면 바로 그로기)
			ULeeDefenseComponent* AttackerDefense =
				Attacker ? Attacker->FindComponentByClass<ULeeDefenseComponent>() : nullptr;
			if (AttackerDefense && !bAttackerIgnoresParry)
			{
				AttackerDefense->BeginReaction();
			}

			// 공격자 스태미나 감소 GE — 원인 태그(ParryCounter)를 실어 고갈 시 PostureBreak로 분기되게 한다
			if (StaminaDamageEffect)
			{
				FGameplayEffectSpecHandle SpecHandle =
					AttackerASC->MakeOutgoingSpec(StaminaDamageEffect, /*Level*/1.0f, AttackerASC->MakeEffectContext());
				if (SpecHandle.IsValid())
				{
					// 노출 변수는 양수 비용, 적용 시점에만 음수 변환
					SpecHandle.Data->SetSetByCallerMagnitude(MyTags::Souls::SetByCaller_StaminaDamage, -StaminaDamageOnParry);
					SpecHandle.Data->AddDynamicAssetTag(MyTags::Souls::DamageType_ParryCounter);
					AttackerASC->ApplyGameplayEffectSpecToSelf(*SpecHandle.Data.Get());
				}
			}

			// 26.11.29 추가 - 슈퍼아머로 패리를 버텼으면 공격을 취소하지 않고 끝낸다
			if (bAttackerIgnoresParry)
			{
				// 스태미나가 이미 0이었으면 위 GE로는 고갈 이벤트(OnOutOfStamina)가 다시 오지 않으므로 여기서 직접 그로기로 보낸다
				// (일반 피격의 "이미 0이면 그로기" 검사와 같은 규칙. 방금 0이 돼 이미 그로기면 EnterGroggy가 걸러낸다)
				if (AttackerDefense
					&& AttackerASC->GetNumericAttribute(ULeeSoulsStatSet::GetStaminaAttribute()) <= 0.0f)
				{
					AttackerDefense->EnterGroggy(Owner);
					return;
				}

				UE_LOG(LogLee, Log, TEXT("[PerfectGuard] %s 슈퍼아머 중 — 패리당함 무시, 공격 유지"), *GetNameSafe(Attacker));
				return;
			}

			// 공격자의 공격(Exclusive_Blocking)을 먼저 취소해야 HitReaction(Exclusive_Replaceable)이 활성화된다
			CancelExclusiveAbilities(AttackerASC);
			SendGameplayEventTo(Attacker, MyTags::Souls::Event_Combat_Parried, Owner);

			// 스태미나가 고갈되지 않았다면 보류할 그로기도 없으므로 연출 플래그를 즉시 되돌린다
			// (패리당함 몽타주만 재생하고 끝나는 정상 케이스)
			if (AttackerDefense && !AttackerDefense->bGroggyPending)
			{
				AttackerDefense->bReactionInProgress = false;
			}
		}
		return;
	}

	// ── 일반 가드 피격: 플린치 + 잠시 회복 차단 (다크소울3식) ──
	if (ResultTags.HasTagExact(MyTags::Souls::DamageResult_GuardHit))
	{
		if (RegenBlockOnHitEffect)
		{
			OwnerASC->ApplyGameplayEffectToSelf(
				RegenBlockOnHitEffect->GetDefaultObject<UGameplayEffect>(), /*Level*/1.0f, OwnerASC->MakeEffectContext());
		}

		// 이 시점에는 스태미나 감소가 이미 반영돼 있다(ExecCalc가 스태미나→Health 순으로 출력).
		// 스태미나가 0 이하이면 가드 브레이크로 처리한다. 이렇게 하면 "이미 0인 채 가드 피격"처럼
		// OnOutOfStamina가 재발동하지 않는(엣지 트리거 누락) 상황에서도 반드시 가드가 풀린다.
		const float CurrentStamina = OwnerASC->GetNumericAttribute(ULeeSoulsStatSet::GetStaminaAttribute());
		if (CurrentStamina <= 0.0f)
		{
			BreakGuard(Attacker);
			return;
		}

		// 26.12.01 추가 - 방패에 붙잡혀 밀려가는 중이면 가드 자세 그대로 두고 플린치는 생략한다
		// (플린치가 반복 데미지마다 다시 재생되고, 그 루트모션이 밀치기 이동을 덮어쓰기 때문)
		if (OwnerASC->HasMatchingGameplayTag(MyTags::Souls::Status_ShieldPushed))
		{
			return;
		}

		// 같은 피격으로 이미 가드 브레이크됐다면 플린치는 생략 (브레이크 몽타주가 우선).
		// 그로기 GE는 브레이크 몽타주가 끝난 뒤에 붙으므로, 태그 대신 연출 진행 플래그로 판정한다.
		if (!bReactionInProgress && !OwnerASC->HasMatchingGameplayTag(MyTags::Souls::Status_Groggy))
		{
			SendGameplayEventTo(Owner, MyTags::Souls::Event_Defense_GuardHit, Attacker);
			SendEventToOwningClient(MyTags::Souls::Event_Defense_GuardHit, Attacker);
		}
		return;
	}

	// ── 일반 피격: 현재 행동을 끊고 경직 리액션 (강공격이면 루트모션 넉백 리액션으로 분기) ──
	if (ResultTags.HasTagExact(MyTags::Souls::DamageResult_HitReact))
	{
		// UE_LOG(LogLee, Warning, TEXT("[임시디버그][HitReact] Attacker(EffectInstigator)=%s Owner=%s"),
		// 	*GetNameSafe(Attacker), *GetNameSafe(Owner));

		// 모래 공격 — 경직 리액션은 그대로 두고 시야 방해 GE만 추가로 건다 (화면 효과는 GE의 GameplayCue가 담당)
		if (ResultTags.HasTagExact(MyTags::Souls::DamageType_Attack_Sand) && SandBlindEffect)
		{
			OwnerASC->ApplyGameplayEffectToSelf(
				SandBlindEffect->GetDefaultObject<UGameplayEffect>(), /*Level*/1.0f, OwnerASC->MakeEffectContext());
		}

		// 넉다운 진입 타격도 임시 HP가 채워진 뒤 여기에 도달하므로 상태 태그로 경직을 막는다.
		if (OwnerASC->HasMatchingGameplayTag(MyTags::Souls::Status_Downed))
		{
			UE_LOG(LogLee, Warning, TEXT("[HitDiag] %s → 넉다운 중이라 종료"), *GetNameSafe(Owner));
			return;
		}

		const bool bHeavyHit = ResultTags.HasTagExact(MyTags::Souls::DamageType_Attack_Heavy);

		// [임시 진단 26.11.29] 신오비 피격 애니메이션 미재생 원인 추적 — 원인 확인 후 [HitDiag] 로그 전부 삭제
		UE_LOG(LogLee, Warning, TEXT("[HitDiag] %s 일반 피격 진입 Heavy=%d Launch=%d Stamina=%.1f Tags=%s"),
			*GetNameSafe(Owner), bHeavyHit ? 1 : 0,
			ResultTags.HasTagExact(MyTags::Souls::DamageType_Attack_Launch) ? 1 : 0,
			OwnerASC->GetNumericAttribute(ULeeSoulsStatSet::GetStaminaAttribute()),
			*OwnerASC->GetOwnedGameplayTags().ToStringSimple());

		// 26.11.29 추가 - 띄우기(Air Combo): 떠 있는 동안의 피격과 띄우기 공격을 먼저 처리한다.
		// 스태미나 0 그로기 검사보다 앞에 둔다 — 띄워진 동안 스태미나가 0이면 착지하는 순간 그로기가 된다 (ULeeGameplayAbility_Airborne)
		if (HandleAirborneHit(OwnerASC, ResultTags, Attacker, bHeavyHit))
		{
			UE_LOG(LogLee, Warning, TEXT("[HitDiag] %s → HandleAirborneHit에서 종료"), *GetNameSafe(Owner));
			return;
		}

		// 26.11.19 추가 - 스태미나가 이미 0 이하인 채 맞으면 경직 대신 그로기 (가드 피격 경로의 "이미 0" 검사와 같은 규칙).
		// 가드 없는 피격은 스태미나를 깎지 않아 OnOutOfStamina(0이 되는 순간)가 다시 오지 않으므로 여기서 직접 판정한다.
		// 예: Enemy가 자기 공격 비용(NoGroggy)으로 0이 된 뒤 맞는 경우, 플레이어가 달리기·회피로 0이 된 뒤 맞는 경우.
		// 슈퍼아머보다 먼저 검사한다 — 스태미나 0은 체간이 무너진 상태라 공격 중이어도 그로기로 끊는다.
		if (!OwnerASC->HasMatchingGameplayTag(MyTags::Souls::Status_Groggy)
			&& OwnerASC->GetNumericAttribute(ULeeSoulsStatSet::GetStaminaAttribute()) <= 0.0f)
		{
			UE_LOG(LogLee, Warning, TEXT("[HitDiag] %s → 스태미나 0 그로기 경로로 종료"), *GetNameSafe(Owner));
			EnterGroggy(Attacker);
			return;
		}

		// 26.11.11 추가 - 슈퍼아머: 데미지는 이미 들어갔으므로 공격 취소·경직만 건너뛴다
		// (취소까지 건너뛰어야 "몽타주는 안 나오는데 공격만 끊기는" 문제가 생기지 않는다)
		if (IsStaggerBlockedBySuperArmor(OwnerASC, bHeavyHit))
		{
			UE_LOG(LogLee, Warning, TEXT("[HitDiag] %s → 슈퍼아머로 종료"), *GetNameSafe(Owner));
			return;
		}

		// 26.11.13 추가 - 그로기 중에는 데미지만 받고 경직은 건너뛴다.
		// 여기서 공격 취소·경직 이벤트를 보내면 그로기 몽타주를 재생하던 HitReaction이 경직으로 바뀌어,
		// 그로기 태그는 남았는데 서 있는(처형만 가능한) 어긋난 상태가 된다.
		if (OwnerASC->HasMatchingGameplayTag(MyTags::Souls::Status_Groggy))
		{
			UE_LOG(LogLee, Warning, TEXT("[HitDiag] %s → 그로기 중이라 종료"), *GetNameSafe(Owner));
			return;
		}

		// 26.12.01 추가 - 방패에 붙잡혀 밀려가는 중이면 경직 대신 ShieldPushed 어빌리티에 알려 밀림 몽타주를 다시 재생시킨다
		// (경직 몽타주는 루트모션이 밀치기 이동을 덮어써 방패에서 떨어지게 만들기 때문)
		// 서버·소유 클라이언트 양쪽에서 어빌리티가 돌기 때문에 두 곳에 보낸다 (가드 피격 이벤트와 같은 방식)
		if (OwnerASC->HasMatchingGameplayTag(MyTags::Souls::Status_ShieldPushed))
		{
			SendGameplayEventTo(Owner, MyTags::Souls::Event_Combat_ShieldPushHit, Attacker);
			SendEventToOwningClient(MyTags::Souls::Event_Combat_ShieldPushHit, Attacker);
			return;
		}

		CancelExclusiveAbilities(OwnerASC);

		// 가드불가 / 퍼펙트 가드 전용 공격을 일반 가드 중에 맞으면 → 상태 변화 없이 연출만 가드브레이크 몽타주로 대체
		// (그로기 GE·가드 어빌리티 강제종료는 하지 않음. 실제 가드브레이크는 스태미나 고갈 시 HandleOutOfStamina가 그대로 담당)
		if ((ResultTags.HasTagExact(MyTags::Souls::DamageType_Attack_Unblockable)
				|| ResultTags.HasTagExact(MyTags::Souls::DamageType_Attack_PerfectGuardOnly))
			&& OwnerASC->HasMatchingGameplayTag(MyTags::Souls::Status_Guard_Active))
		{
			UE_LOG(LogLee, Warning, TEXT("[HitDiag] %s → 가드불가 피격이라 GuardBreak 이벤트로 대체"), *GetNameSafe(Owner));
			SendGameplayEventTo(Owner, MyTags::Souls::Event_Combat_GuardBreak, Attacker);
			return;
		}

		const FGameplayTag& HitReactEventTag = bHeavyHit
			? MyTags::Souls::Event_Combat_HitReactHeavy
			: MyTags::Souls::Event_Combat_HitReact;
		SendGameplayEventTo(Owner, HitReactEventTag, Attacker);

		// [임시 진단 26.11.29] 이벤트 발송 직후 HitReaction이 실제로 켜졌는지 (안 켜졌으면 활성화가 막힌 것)
		{
			const FGameplayTagContainer HitReactionTags(MyTags::Souls::Ability_HitReaction);
			TArray<FGameplayAbilitySpec*> Specs;
			OwnerASC->GetActivatableGameplayAbilitySpecsByAllMatchingTags(HitReactionTags, Specs, /*bOnlyAbilitiesThatSatisfyTagRequirements*/false);
			bool bAnyActive = false;
			for (const FGameplayAbilitySpec* Spec : Specs)
			{
				bAnyActive |= (Spec && Spec->IsActive());
			}
			UE_LOG(LogLee, Warning, TEXT("[HitDiag] %s → %s 이벤트 발송, HitReaction 보유=%d 활성=%d"),
				*GetNameSafe(Owner), *HitReactEventTag.ToString(), Specs.Num(), bAnyActive ? 1 : 0);
		}
	}
}

// [서버] 스태미나 0 도달 — 원인 태그로 GuardBreak/PostureBreak 분기 
void ULeeDefenseComponent::HandleOutOfStamina(AActor* EffectInstigator, AActor* /*EffectCauser*/,
	const FGameplayEffectSpec* EffectSpec, float /*EffectMagnitude*/, float /*OldValue*/, float /*NewValue*/)
{
	if (GetOwnerRole() != ROLE_Authority || !EffectSpec)
	{
		return;
	}

	AActor* Owner = GetOwner();
	UAbilitySystemComponent* OwnerASC = GetOwnerASC();
	if (!Owner || !OwnerASC)
	{
		return;
	}

	const FGameplayTagContainer& CauseTags = EffectSpec->GetDynamicAssetTags();

	// 26.11.17 추가 - 달리기로 바닥난 것, Enemy가 끝까지 휘두르는 공격 비용으로 바닥난 것은 그로기가 아니다
	if (CauseTags.HasTagExact(MyTags::Souls::StaminaCause_Sprint)
		|| CauseTags.HasTagExact(MyTags::Souls::StaminaCause_NoGroggy))
	{
		return;
	}

	// ── 가드 중 피격으로 고갈 → 가드 브레이크 ──
	if (CauseTags.HasTagExact(MyTags::Souls::DamageResult_GuardHit))
	{
		// "0으로 떨어지는 순간" 경로 — HandleDamageResolved(이미 0 경로)와 동일한 헬퍼로 수렴
		BreakGuard(EffectInstigator);
		return;
	}

	// ── 그 외 모든 고갈 경로(패리 반격, 일반 피격 누적, 자체 소모 등) → 체간 붕괴(그로기) ──
	// 예전에는 ParryCounter만 처리하고 나머지는 그대로 return해서, 일반 전투로 스태미나가 마르면
	// Status.Groggy는 붙는데 PostureBreak 이벤트가 발송되지 않아 그로기 몽타주가 재생되지 않았다.
	EnterGroggy(EffectInstigator);
}

// [서버] 그로기 진입 단일 입구 — Exclusive 어빌리티 취소 + GE_Groggy 적용 + PostureBreak 이벤트 발송
void ULeeDefenseComponent::EnterGroggy(AActor* Instigator)
{
	EnterGroggyInternal(Instigator, /*bLying*/false);
}

// 26.11.29 추가 - [서버] 띄워졌다가 착지한 순간의 그로기 — 누운 채 그로기로 진입
void ULeeDefenseComponent::EnterGroggyFromLanding(AActor* Instigator)
{
	EnterGroggyInternal(Instigator, /*bLying*/true);
}

// [서버] 그로기 진입 본체 — bLying이면 PostureBreak 이벤트에 1을 실어 HitReaction이 누운 그로기 몽타주를 고르게 한다
void ULeeDefenseComponent::EnterGroggyInternal(AActor* Instigator, bool bLying)
{
	AActor* Owner = GetOwner();
	UAbilitySystemComponent* OwnerASC = GetOwnerASC();
	if (GetOwnerRole() != ROLE_Authority || !Owner || !OwnerASC)
	{
		return;
	}

	// 이미 그로기면 재진입하지 않는다 (몽타주 재시작 방지)
	if (OwnerASC->HasMatchingGameplayTag(MyTags::Souls::Status_Groggy))
	{
		return;
	}

	// 26.11.29 추가 - 띄워진 동안(공중·누움·기상)에는 그로기에 들어가지 않는다.
	// 착지 순간 스태미나가 0이면 ULeeGameplayAbility_Airborne이 어빌리티를 끝낸 뒤 EnterGroggyFromLanding으로 다시 부른다
	if (OwnerASC->HasMatchingGameplayTag(MyTags::Souls::Status_Airborne))
	{
		return;
	}

	// 가드브레이크/패리당함 연출 중이면 지금 진입하지 않고 예약만 한다.
	// 지금 PostureBreak를 발송하면 그로기 몽타주가 먼저 재생됐다가 선행 연출 몽타주에 덮여 사라진다.
	if (bReactionInProgress)
	{
		bGroggyPending = true;
		PendingGroggyInstigator = Instigator;

		// 연출 어빌리티가 어떤 이유로든(몽타주 미설정 등) 종료 콜백을 주지 못해도 그로기가 누락되지 않도록
		if (UWorld* World = GetWorld())
		{
			World->GetTimerManager().SetTimer(
				PendingGroggyTimeoutHandle, this, &ThisClass::ForceEnterPendingGroggy, PendingGroggyTimeout, /*bLoop*/false);
		}
		return;
	}

	CancelExclusiveAbilities(OwnerASC);
	ApplyGroggy();

	// GE 적용 이후에 발송해야 한다 — GA_HitReaction이 Status.Groggy 제거를 기다리는데,
	// 태그가 없는 상태로 태스크가 시작되면 즉시 종료 콜백이 날아온다.
	SendGameplayEventTo(Owner, MyTags::Souls::Event_Combat_PostureBreak, Instigator, bLying ? 1.0f : 0.0f);
}

// 26.11.29 추가 - [서버] 띄우기 관련 피격 처리. 처리했으면 true를 돌려 경직 처리를 건너뛰게 한다
bool ULeeDefenseComponent::HandleAirborneHit(UAbilitySystemComponent* OwnerASC, const FGameplayTagContainer& ResultTags,
	AActor* Attacker, bool bHeavyHit)
{
	AActor* Owner = GetOwner();
	if (!Owner || !OwnerASC)
	{
		return false;
	}

	// 이미 떠 있음 — 공중이면 살짝 다시 띄우고, 누움·기상 중이면 데미지만 받는다 (피격 애니메이션·경직 없음)
	if (OwnerASC->HasMatchingGameplayTag(MyTags::Souls::Status_Airborne))
	{
		if (!OwnerASC->HasMatchingGameplayTag(MyTags::Souls::Status_Airborne_Down))
		{
			SendGameplayEventTo(Owner, MyTags::Souls::Event_Combat_AirHit, Attacker);
		}
		return true;
	}

	// 띄우기 공격 — 띄울 수 있는 적이고, 그로기(처형 기회 유지)·슈퍼아머가 아닐 때만 띄운다
	if (!bCanBeLaunched
		|| !ResultTags.HasTagExact(MyTags::Souls::DamageType_Attack_Launch)
		|| OwnerASC->HasMatchingGameplayTag(MyTags::Souls::Status_Groggy)
		|| IsStaggerBlockedBySuperArmor(OwnerASC, bHeavyHit))
	{
		return false;
	}

	// 공격(Exclusive)과 가드(Independent)를 끊어야 Airborne(Exclusive_Blocking)이 켜지고, 공중에서 가드 자세로 남지 않는다
	CancelExclusiveAbilities(OwnerASC);
	const FGameplayTagContainer GuardAbilityTags(MyTags::Souls::Ability_Guard);
	OwnerASC->CancelAbilities(&GuardAbilityTags);

	// 26.11.29 추가 - 패리당함·가드브레이크 연출 중이었다면 위 취소로 연출이 끝나며 보류된 그로기가 방금 걸렸을 수 있다.
	// 그로기 중인 적은 띄우지 않는다는 규칙대로 여기서 멈춘다 (그로기 몽타주는 이미 시작됨, 데미지는 이미 들어감)
	if (OwnerASC->HasMatchingGameplayTag(MyTags::Souls::Status_Groggy))
	{
		return true;
	}

	SendGameplayEventTo(Owner, MyTags::Souls::Event_Combat_Launch, Attacker);

	// 어빌리티가 없거나 막혀 켜지지 않았으면 일반 경직으로 넘긴다 (BP에 GA_Airborne 누락 시 리액션이 사라지지 않게)
	if (!OwnerASC->HasMatchingGameplayTag(MyTags::Souls::Status_Airborne))
	{
		UE_LOG(LogLee, Warning, TEXT("[Airborne] %s 띄우기 실패 — 어빌리티 목록에 GA_Airborne이 있는지 확인하세요. 일반 경직으로 처리합니다."),
			*GetNameSafe(Owner));
		return false;
	}
	return true;
}

// [서버] 선행 리액션 연출 시작 — 이 구간의 그로기 진입은 연출이 끝날 때까지 보류된다
void ULeeDefenseComponent::BeginReaction()
{
	if (GetOwnerRole() != ROLE_Authority)
	{
		return;
	}

	bReactionInProgress = true;
}

// [서버] 선행 리액션 몽타주 종료 — 보류된 그로기가 있으면 지금 진입시킨다
void ULeeDefenseComponent::NotifyReactionFinished(AActor* Instigator)
{
	if (GetOwnerRole() != ROLE_Authority)
	{
		return;
	}

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(PendingGroggyTimeoutHandle);
	}

	bReactionInProgress = false;

	if (!bGroggyPending)
	{
		return;
	}
	bGroggyPending = false;

	// 예약 시점의 Instigator를 우선 사용한다 (몽타주 종료 콜백에는 공격자 정보가 없다)
	AActor* GroggyInstigator = PendingGroggyInstigator.IsValid() ? PendingGroggyInstigator.Get() : Instigator;
	PendingGroggyInstigator = nullptr;

	EnterGroggy(GroggyInstigator);
}

// [서버] 안전장치 — 연출 어빌리티가 종료 콜백을 주지 못한 경우 보류된 그로기를 강제 진입시킨다
void ULeeDefenseComponent::ForceEnterPendingGroggy()
{
	UE_LOG(LogLee, Warning,
		TEXT("[LeeDefenseComponent] %s: 리액션 몽타주 종료 통지가 %.1f초 안에 오지 않아 그로기를 강제 진입시킵니다. "
			 "GA_HitReaction의 가드브레이크/패리당함 몽타주 설정을 확인하세요."),
		*GetNameSafe(GetOwner()), PendingGroggyTimeout);

	NotifyReactionFinished(nullptr);
}

// 그로기 GE 적용 — 이미 그로기 상태면 중복 적용하지 않는다
void ULeeDefenseComponent::ApplyGroggy()
{
	UAbilitySystemComponent* ASC = GetOwnerASC();
	if (!ASC || ASC->HasMatchingGameplayTag(MyTags::Souls::Status_Groggy))
	{
		return;
	}

	if (!GroggyEffect)
	{
		UE_LOG(LogLee, Warning, TEXT("[LeeDefenseComponent] GroggyEffect가 설정되지 않음. BP에서 GE_Groggy를 지정해주세요."));
		return;
	}

	FGameplayEffectSpecHandle SpecHandle = ASC->MakeOutgoingSpec(GroggyEffect, /*Level*/1.0f, ASC->MakeEffectContext());
	if (!SpecHandle.IsValid())
	{
		return;
	}

	// 26.11.13 추가 - 캐릭터별 그로기 시간 (GE_Groggy의 Duration이 SetByCaller일 때 적용, 고정값 GE면 무시됨)
	SpecHandle.Data->SetSetByCallerMagnitude(MyTags::Souls::SetByCaller_Duration, GroggyDuration);
	const FActiveGameplayEffectHandle ActiveHandle = ASC->ApplyGameplayEffectSpecToSelf(*SpecHandle.Data.Get());

	// 스태미나 채우는 속도는 실제 적용된 GE 시간 기준으로 맞춘다 (GE가 고정값이어도 끝나는 순간 최대가 되도록)
	const FActiveGameplayEffect* ActiveGroggy = ASC->GetActiveGameplayEffect(ActiveHandle);
	const float ActualDuration = ActiveGroggy ? ActiveGroggy->GetDuration() : GroggyDuration;
	StartGroggyStaminaRecover(ActualDuration);
}

// [서버] 그로기 스태미나 회복 시작 — Duration 동안 0→최대로 차오르도록 타이머를 건다
void ULeeDefenseComponent::StartGroggyStaminaRecover(float Duration)
{
	UWorld* World = GetWorld();
	if (!World || !GroggyStaminaRecoverEffect || Duration <= 0.0f)
	{
		return;
	}

	GroggyStartTime = World->GetTimeSeconds();
	GroggyRecoverDuration = Duration;
	World->GetTimerManager().SetTimer(GroggyStaminaRecoverTimerHandle, this, &ThisClass::TickGroggyStaminaRecover,
		GroggyStaminaRecoverInterval, /*bLoop*/true);
}

// [서버] 그로기 스태미나 회복 틱 — 경과 비율만큼 채우고, 그로기가 끝났으면(만료·처형 등) 최대로 채운 뒤 정지
void ULeeDefenseComponent::TickGroggyStaminaRecover()
{
	UAbilitySystemComponent* ASC = GetOwnerASC();
	UWorld* World = GetWorld();
	if (!ASC || !World)
	{
		return;
	}

	const float MaxStamina = ASC->GetNumericAttribute(ULeeSoulsStatSet::GetMaxStaminaAttribute());
	const float Stamina = ASC->GetNumericAttribute(ULeeSoulsStatSet::GetStaminaAttribute());

	if (!ASC->HasMatchingGameplayTag(MyTags::Souls::Status_Groggy))
	{
		AddStamina(MaxStamina - Stamina);
		World->GetTimerManager().ClearTimer(GroggyStaminaRecoverTimerHandle);
		return;
	}

	const float Alpha = FMath::Clamp((World->GetTimeSeconds() - GroggyStartTime) / GroggyRecoverDuration, 0.0f, 1.0f);
	const float TargetStamina = MaxStamina * Alpha;
	if (TargetStamina > Stamina)
	{
		AddStamina(TargetStamina - Stamina);
	}
}

// [서버] 스태미나 더하기 — GroggyStaminaRecoverEffect(Instant, Stamina Add)에 양수 SetByCaller를 넣어 적용
void ULeeDefenseComponent::AddStamina(float Amount)
{
	UAbilitySystemComponent* ASC = GetOwnerASC();
	if (!ASC || !GroggyStaminaRecoverEffect || Amount <= 0.0f)
	{
		return;
	}

	FGameplayEffectSpecHandle SpecHandle = ASC->MakeOutgoingSpec(GroggyStaminaRecoverEffect, /*Level*/1.0f, ASC->MakeEffectContext());
	if (SpecHandle.IsValid())
	{
		SpecHandle.Data->SetSetByCallerMagnitude(MyTags::Souls::SetByCaller_StaminaDamage, Amount);
		ASC->ApplyGameplayEffectSpecToSelf(*SpecHandle.Data.Get());
	}
}

// 26.12.11 추가 - [서버] 퍼펙트 가드·퍼펙트 회피 보상으로 FP를 더한다 (FPChangeEffect가 비어 있으면 아무것도 안 함)
void ULeeDefenseComponent::GrantFP(float Amount)
{
	UAbilitySystemComponent* ASC = GetOwnerASC();
	if (!ASC || !FPChangeEffect || Amount <= 0.0f || GetOwnerRole() != ROLE_Authority)
	{
		return;
	}

	FGameplayEffectSpecHandle SpecHandle = ASC->MakeOutgoingSpec(FPChangeEffect, /*Level*/1.0f, ASC->MakeEffectContext());
	if (SpecHandle.IsValid())
	{
		SpecHandle.Data->SetSetByCallerMagnitude(MyTags::Souls::SetByCaller_FP, Amount);
		ASC->ApplyGameplayEffectSpecToSelf(*SpecHandle.Data.Get());
		UE_LOG(LogLee, Log, TEXT("[FP] %s +%.0f → %.0f"), *GetNameSafe(GetOwner()), Amount, ASC->GetNumericAttribute(ULeeSoulsStatSet::GetFPAttribute()));
	}
}

// 가드 브레이크 — 가드 어빌리티 강제 종료 + GuardBreak 이벤트. 그로기는 몽타주가 끝난 뒤 EnterGroggy()가 건다.
void ULeeDefenseComponent::BreakGuard(AActor* Attacker)
{
	UAbilitySystemComponent* ASC = GetOwnerASC();
	if (!ASC)
	{
		return;
	}

	// 이미 리액션 연출 중이거나 그로기면, 두 경로(OnOutOfStamina/OnDamageResolved)가 겹쳐도 한 번만 처리
	if (bReactionInProgress || ASC->HasMatchingGameplayTag(MyTags::Souls::Status_Groggy))
	{
		return;
	}
	BeginReaction();

	// 가드 어빌리티 강제 종료 (AbilityTags = Souls.Abilities.Guard 매칭)
	const FGameplayTagContainer GuardAbilityTags(MyTags::Souls::Ability_Guard);
	ASC->CancelAbilities(&GuardAbilityTags);

	SendGameplayEventTo(GetOwner(), MyTags::Souls::Event_Combat_GuardBreak, Attacker);
}

// Exclusive 그룹(공격 등) 어빌리티만 취소 — Independent(락온 등)는 유지한다
void ULeeDefenseComponent::CancelExclusiveAbilities(UAbilitySystemComponent* ASC)
{
	if (ULeeAbilitySystemComponent* LeeASC = Cast<ULeeAbilitySystemComponent>(ASC))
	{
		LeeASC->CancelActivationGroupAbilities(ELeeAbilityActivationGroup::Exclusive_Blocking, nullptr, /*bReplicateCancel*/true);
		LeeASC->CancelActivationGroupAbilities(ELeeAbilityActivationGroup::Exclusive_Replaceable, nullptr, /*bReplicateCancel*/true);
	}
}

// GameplayEvent 발송 헬퍼 — Instigator에 상대편 액터를 실어 리액션 방향(모션워핑) 계산에 쓴다
void ULeeDefenseComponent::SendGameplayEventTo(AActor* TargetActor, const FGameplayTag& EventTag, AActor* InstigatorActor, float Magnitude)
{
	if (!TargetActor || !EventTag.IsValid())
	{
		return;
	}

	FGameplayEventData Payload;
	Payload.EventTag = EventTag;
	Payload.Instigator = InstigatorActor;
	Payload.Target = TargetActor;
	Payload.EventMagnitude = Magnitude;
	UAbilitySystemBlueprintLibrary::SendGameplayEventToActor(TargetActor, EventTag, Payload);
}

// [서버] 오너가 원격 플레이어면 같은 이벤트를 소유 클라이언트로 전달 — 로컬 클라는 서버가 복제한 몽타주를 무시하므로
// 가드 어빌리티의 클라 인스턴스가 이 이벤트를 받아 플린치/패리 몽타주를 직접 재생해야 본인 화면에 보인다
void ULeeDefenseComponent::SendEventToOwningClient(const FGameplayTag& EventTag, AActor* InstigatorActor, float Magnitude)
{
	const APawn* OwnerPawn = Cast<APawn>(GetOwner());
	if (!OwnerPawn || !OwnerPawn->IsPlayerControlled() || OwnerPawn->IsLocallyControlled())
	{
		// AI이거나 리슨 서버 호스트 본인이면 서버에서 보낸 이벤트로 이미 충분하다
		return;
	}

	Client_SendDefenseEvent(EventTag, InstigatorActor, Magnitude);
}

// [클라이언트] 서버가 판정한 방어 이벤트를 로컬 오너에게 발송 (판정 자체는 서버 권위 그대로)
// 26.11.29 수정 - 서버가 정한 Magnitude(패리 각도 등)를 그대로 싣는다
void ULeeDefenseComponent::Client_SendDefenseEvent_Implementation(FGameplayTag EventTag, AActor* InstigatorActor, float Magnitude)
{
	SendGameplayEventTo(GetOwner(), EventTag, InstigatorActor, Magnitude);
}

// 26.12.03 추가 - 투사체 퍼펙트 가드 패링 쪽: 연속(ProjectileParryChainWindow 안)이면 직전과 반대쪽, 아니면 들어온 쪽
float ULeeDefenseComponent::PickProjectileParrySide(float IncomingSide)
{
	const float Now = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0f;
	const bool bChained = LastProjectileParrySide != 0.0f && (Now - LastProjectileParryTime) <= ProjectileParryChainWindow;
	const float Side = bChained ? -LastProjectileParrySide : (IncomingSide >= 0.0f ? 1.0f : -1.0f);

	LastProjectileParryTime = Now;
	LastProjectileParrySide = Side;
	return Side;
}

// 26.11.29 추가 - 칼끝 이동 → 방어자 기준 "칼이 들어온 쪽" 각도 (0 = 오른쪽, 90 = 위, 180 = 왼쪽, -90 = 아래)
float ULeeDefenseComponent::ComputeParryAngle(const AActor* Defender, const FVector& SwingDelta)
{
	if (!Defender || SwingDelta.IsNearlyZero())
	{
		return NoParryAngle;
	}

	// 칼이 출발한 쪽 = 이동 방향의 반대
	const FVector From = -SwingDelta;
	const float Right = FVector::DotProduct(From, Defender->GetActorRightVector());
	const float Up = FVector::DotProduct(From, FVector::UpVector);
	const float Forward = FVector::DotProduct(From, Defender->GetActorForwardVector());

	// 찌르기 — 좌우·상하 움직임보다 앞뒤(방어자 쪽으로 파고드는) 움직임이 크면 방향을 정하지 않는다
	if (FMath::Sqrt(Right * Right + Up * Up) < FMath::Abs(Forward))
	{
		return NoParryAngle;
	}

	return FMath::RadiansToDegrees(FMath::Atan2(Up, Right));
}

UAbilitySystemComponent* ULeeDefenseComponent::GetOwnerASC() const
{
	return UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(GetOwner());
}

// 26.11.11 추가 - 슈퍼아머로 이번 경직을 무시하는지 (일반 경직: 슈퍼아머 아무거나 / 강경직: Heavy·NoDamage만)
bool ULeeDefenseComponent::IsStaggerBlockedBySuperArmor(const UAbilitySystemComponent* ASC, bool bHeavyHit)
{
	if (!ASC)
	{
		return false;
	}

	if (bHeavyHit)
	{
		return ASC->HasMatchingGameplayTag(MyTags::Souls::Status_SuperArmor_Heavy)
			|| ASC->HasMatchingGameplayTag(MyTags::Souls::Status_SuperArmor_NoDamage);
	}

	// 부모 태그로 검사 — Light/Heavy/NoDamage 중 하나라도 있으면 true
	return ASC->HasMatchingGameplayTag(MyTags::Souls::Status_SuperArmor);
}

// 26.11.11 추가 - [서버] 공용 피격 이펙트 큐 실행. 근접 공격은 충돌 지점, 그 외는 피격자 위치에서 낸다 (모든 클라이언트에 복제)
void ULeeDefenseComponent::ExecuteHitImpactCue(const FGameplayEffectSpec* EffectSpec, AActor* Attacker, FGameplayTag CueTag) const
{
	AActor* Owner = GetOwner();
	UAbilitySystemComponent* OwnerASC = GetOwnerASC();
	if (!Owner || !OwnerASC || !EffectSpec)
	{
		return;
	}

	FGameplayCueParameters Params;
	Params.Instigator = Attacker;
	Params.Location = Owner->GetActorLocation();

	if (const FHitResult* HitResult = EffectSpec->GetContext().GetHitResult())
	{
		if (HitResult->bBlockingHit || !HitResult->ImpactPoint.IsZero())
		{
			Params.Location = HitResult->ImpactPoint;
		}
	}

	// 26.11.25 추가 - 퍼펙트 가드는 무기와 무기가 맞닿은 지점에서 터뜨린다.
	// 공격자 칼날 선분과 방어자 칼날 선분에서 서로 가장 가까운 두 점의 중간을 쓴다. (한쪽이라도 무기를 못 찾으면 기존 위치 유지)
	if (CueTag == MyTags::Souls::GameplayCue_Guard_Perfect && Attacker)
	{
		static const FName BaseSocket = TEXT("WeaponBase");
		static const FName TipSocket = TEXT("WeaponTip");
		FVector AttackerBase, AttackerTip, DefenderBase, DefenderTip;
		if (LeeEquipmentMeshSelection::FindWeaponBlade(Attacker, BaseSocket, TipSocket, AttackerBase, AttackerTip)
			&& LeeEquipmentMeshSelection::FindWeaponBlade(Owner, BaseSocket, TipSocket, DefenderBase, DefenderTip))
		{
			FVector OnAttackerBlade, OnDefenderBlade;
			FMath::SegmentDistToSegmentSafe(AttackerBase, AttackerTip, DefenderBase, DefenderTip, OnAttackerBlade, OnDefenderBlade);
			Params.Location = (OnAttackerBlade + OnDefenderBlade) * 0.5f;
		}
	}

	// 공격이 들어온 방향 (공격자 → 피격자)
	if (Attacker)
	{
		Params.Normal = (Owner->GetActorLocation() - Attacker->GetActorLocation()).GetSafeNormal2D();
	}

	OwnerASC->ExecuteGameplayCue(CueTag, Params);
}

// 26.11.12 추가 - 데미지 Spec에 실린 히트스톱 값으로 공격자·피격자(이 컴포넌트 소유자)를 잠깐 멈춘다 (싱글이 아니면 서브시스템이 무시)
// 26.11.26 수정 - 퍼펙트 가드면 PerfectGuardHitStopScale만큼 길게, 연속 타격 감쇠 없이 건다
void ULeeDefenseComponent::ApplyHitStop(const FGameplayEffectSpec* EffectSpec, AActor* Attacker) const
{
	float Duration = EffectSpec->GetSetByCallerMagnitude(MyTags::Souls::SetByCaller_HitStopDuration, /*WarnIfNotFound*/false, 0.0f);
	if (Duration <= 0.0f)
	{
		return;
	}

	const bool bPerfectGuard = EffectSpec->GetDynamicAssetTags().HasTagExact(MyTags::Souls::DamageResult_PerfectGuard);
	if (bPerfectGuard)
	{
		Duration *= PerfectGuardHitStopScale;
	}

	const float TimeScale = EffectSpec->GetSetByCallerMagnitude(MyTags::Souls::SetByCaller_HitStopTimeScale, /*WarnIfNotFound*/false, 0.05f);
	if (ULeeHitStopSubsystem* HitStopSubsystem = GetWorld() ? GetWorld()->GetSubsystem<ULeeHitStopSubsystem>() : nullptr)
	{
		HitStopSubsystem->ApplyHitStop(Attacker, GetOwner(), Duration, TimeScale, /*bApplyChainDecay*/!bPerfectGuard);
	}
}

// Vince Petrelli All Rights Reserved

#pragma once

#include "NativeGameplayTags.h"

// 프로젝트 전역 GameplayTag 선언부.
// 네임스페이스 = 태그 계열, 각 네임스페이스 내부는 입력 → 어빌리티 → 상태 → 이벤트 → 메시지/데미지/큐 순으로 정렬
namespace MyTags
{
	// CharacterMovementComponent의 MovementMode ↔ GameplayTag 매핑 테이블 (MyTags.cpp에서 정의)
	extern const TMap<uint8, FGameplayTag> MovementModeTagMap;
	extern const TMap<uint8, FGameplayTag> CustomMovementModeTagMap;

	// ===== 공용 =====
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(None);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(InputTag_Toggleable)
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(InputTag_Toggleable_TargetLock)

	// ----- 기타 -----
	// UE_DECLARE_GAMEPLAY_TAG_EXTERN(InputTag_Look)
	// UE_DECLARE_GAMEPLAY_TAG_EXTERN(InputTag_Move)
	// UE_DECLARE_GAMEPLAY_TAG_EXTERN(InputTag_EquipKnife)
	// UE_DECLARE_GAMEPLAY_TAG_EXTERN(InputTag_UnEquipKnife)

	// ===== 초기화 단계 (Lyra InitState) =====
	namespace InitState
	{
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Spawned)
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(DataAvailable)
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(DataInitialized)
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(GameplayReady)
	}

	// ===== Lyra 프레임워크 이식분 =====
	namespace Lyra
	{
		// ----- 입력 -----
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(InputTag_Move)
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(InputTag_Look_Mouse)
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(InputTag_Weapon_Fire)

		// ----- 어빌리티 -----
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Ability_Interaction_Activate);
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Ability_Interaction_Duraction_Message);

		// ----- 상태 -----
		// 이건 공용으로 사용하니까 살려야할지,,,말아야할지 고민 중
		// UE_DECLARE_GAMEPLAY_TAG_EXTERN(Status_Death_Dying)
		// UE_DECLARE_GAMEPLAY_TAG_EXTERN(Status_Death_Dead)
		// UE_DECLARE_GAMEPLAY_TAG_EXTERN(Status_Death_Dead)
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Status_Crouching)

		// ----- 메시지 채널 -----
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Lyra_QickBar_Message_SlotsChanged)
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Lyra_QickBar_Message_ActiveIndexChanged)
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Lyra_Elimination_Message)
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Lyra_Enemy_Found)
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Lyra_Enemy_Lost)

		// ----- UI / 플랫폼 -----
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(UI_Layer_Game)
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(UI_Layer_GameMenu)
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(UI_Layer_Menu)
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(UI_Layer_Modal)
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Platform_Trait_Input_PrimarlyController)
	}

	// ===== 소울라이크 신규 계열 =====
	namespace Souls
	{
		// ----- 입력 (InputTag) -----
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(InputTag_BowAim)
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(InputTag_BowFire)
		// Player 약공격/강공격 입력 태그 — LeeInputConfig/AbilitySet에서 사용
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(InputTag_Attack_Light);
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(InputTag_Attack_Heavy);
		// 가드(Hold) / 회피 입력 — LeeInputConfig의 AbilityInputActions에 연결
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(InputTag_Guard)
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(InputTag_Dodge)
		// 처형/암살 공용 입력 태그 (F키) — InputConfig에서 GA_Finisher와 연결
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(InputTag_Finisher)
		// 타겟 락온 입력 태그 — 토글은 AbilityInputActions(GA_TargetLock), 전환은 NativeInputActions
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(InputTag_TargetLock)
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(InputTag_TargetLock_SwitchLeft)
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(InputTag_TargetLock_SwitchRight)
		// 26.10.30 추가 - 에스트(회복약) 마시기 입력 — InputConfig에서 IA_SelfHeal과 연결
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(InputTag_Estus)
		// 26.11.09 추가 - 퀵슬롯 1/2/3 무기 선택 입력 (NativeInputActions)
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(InputTag_QuickSlot_1)
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(InputTag_QuickSlot_2)
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(InputTag_QuickSlot_3)
		// 26.12.11 추가 - 스킬 입력. 부모(InputTag.Skill)로 "스킬 입력인가"를 검사하고, 슬롯별 태그로 GA를 찾는다
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(InputTag_Skill)
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(InputTag_Skill_1)
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(InputTag_Skill_2)
		// 26.12.11 추가 - 스킬 GA 식별 태그
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Ability_Skill)

		// ----- 어빌리티 식별 태그 (AbilityTags / CancelAbilities 매칭용) -----
		// 약공격 어빌리티 식별 태그 — 약공격 BP의 AbilityTags에서 사용
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Ability_Attack_Melee_Light);
		// 강공격 어빌리티 식별 태그 — 강공격 BP의 AbilityTags에서 사용
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Ability_Attack_Melee_Heavy);
#pragma region 26.09.22 추가 - Enemy 원거리 공격 어빌리티 식별 태그
		// 원거리 공격 어빌리티 식별 태그 — 원거리 공격 BP의 AbilityTags에서 사용.
		// StateTree의 Lee Activate Ability Task가 이 태그로 어빌리티를 찾아 활성화한다.
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Ability_Attack_Ranged);
#pragma endregion
		// 26.11.10 추가 - Enemy AOE 공격 어빌리티 부모 태그 (BP는 하위 .Self / .Target을 Ability Tag로 쓴다)
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Ability_Attack_Aoe);
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Ability_Guard);
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Ability_Dodge);
		// 26.11.17 추가 - 달리기 어빌리티 식별 태그
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Ability_Sprint);
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Ability_HitReaction);
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Ability_Execution);
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Ability_Assassination);
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Ability_AssassinationVictim);
		// 타겟 락온 — 어빌리티 식별 태그, 상태 태그(레거시 MyTags::Status::TargetLock과 별개 네임스페이스), UI 메시지 채널
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Ability_TargetLock);
		// 26.10.30 추가 - 에스트 마시기 어빌리티 식별 태그
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Ability_Estus);
		// 26.11.06 추가 - 동료 부활 어빌리티 식별 태그 (가드·구르기·공격 입력 시 부활 취소용)
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Ability_Revive);
		// 26.11.08 추가 - 마법 Enemy 쉴드 어빌리티 식별 태그
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Ability_MagicShield);
		// 26.11.29 추가 - 넉백·장판 힘(루트모션 이동) 어빌리티 식별 태그 (띄우기 시작 시 취소·차단용)
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Ability_Knockback);
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Ability_ZoneForce);
		// 26.12.01 추가 - 방패에 붙잡혀 밀려가는 피해자 어빌리티 식별 태그 (ULeeGameplayAbility_ShieldPushed)
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Ability_ShieldPushed);
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Ability_Type_Action_BowAim)
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Ability_Type_Action_BowFire)
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Ability_Behavior_SurvivesDeath)

		// ----- 쿨다운 -----
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Cooldown_BowFire)
		// 26.11.08 추가 - 마법 쉴드 재사용 대기
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Cooldown_MagicShield);

		// ----- 공통 게임플레이 -----
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Gameplay_Damage)
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Gameplay_DamageImmunity)
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Gameplay_DamageSelfDestruct)
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Gameplay_FellOutOfWorld)
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Gameplay_Damage_Message)
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Gameplay_MovementStopped)

		// ----- 상태 - 전투 (공격/방어) -----
		// 근접 공격 어빌리티 식별 태그 — TryActivateAbilityByTag에서 사용
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Status_Attack_Melee);
		// 공격 중 상태 태그 — 어빌리티 활성 동안 ActivationOwnedTags로 자동 부여/제거
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Status_Attack_Attacking);
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Status_Guard_Active);
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Status_Guard_Perfect);
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Status_Dodge_Active);
		// 26.11.17 추가 - 달리는 중 (이동 속도 배율·이동 방향 회전은 LeeCharacterMovementComponent가 읽는다)
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Status_Sprinting);
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Status_Dodge_Perfect);
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Status_CounterWindow);
		// 26.11.08 추가 - 마법 쉴드 작동 중 (쉴드 어빌리티 ActivationOwnedTags)
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Status_Shield_Active);
		// 26.11.08 추가 - 가드를 든 채 퍼펙트 판정 시간을 다시 연다 (AI 방패 적 → GA_Guard)
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Event_Guard_RefreshPerfectWindow);
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Status_Stamina_RegenBlocked);
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Status_Invincible);
		// 26.11.11 추가 - 슈퍼아머 (부모 태그는 판정용, 실제로는 자식 태그를 붙인다)
		// Light: 데미지 받음/일반 경직만 무시, Heavy: 데미지 받음/강경직까지 무시, NoDamage: 데미지 0/모든 경직 무시
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Status_SuperArmor);
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Status_SuperArmor_Light);
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Status_SuperArmor_Heavy);
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Status_SuperArmor_NoDamage);
		// 26.11.13 추가 - 몽타주 이동 잠금 구간 (LeeAnimNotifyState_MoveLock이 붙임, 이동·몸 회전 0)
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Status_MoveLock);
		// 26.11.29 추가 - 공격 몽타주 이동 취소 구간 (LeeAnimNotifyState_MoveCancelWindow가 붙임, 방향키 입력 시 공격 종료)
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Status_MoveCancelable);
		// 26.11.11 추가 - 보스 2페이즈 전환(포효) 예약 중 — 새 공격 시작을 막고, 하던 행동이 끝나면 포효한다
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Status_Boss_PhaseChangeQueued);
		// 26.10.30 추가 - 에스트 마시는 중 (ActivationOwnedTags, 이동 감속 판정)
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Status_Estus_Drinking);
		// 26.11.02 추가 - 보스전 넉다운 상태 (이동만 가능, 동료가 부활 가능)
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Status_Downed);
		// 26.12.03 추가 - 원거리 AI가 엄폐 행동(숨기·엿보기) 중 (공용 트리 Cover 상태가 붙임, 평가기가 엄폐 쿨다운 계산에 사용)
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Status_AI_InCover);
		// 26.11.25 추가 - 패리당한 뒤 잠깐 공격하지 않는 상태 (일반 Enemy)
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Status_ParryRecovery);
		// 26.11.29 추가 - 피격 리액션(경직·패리당함·가드브레이크·그로기) 몽타주 재생 중. 공격 어빌리티 시작을 막는다
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Status_HitReact);
		// 26.11.26 추가 - 띄우기(Air Combo)로 공중에 뜬 상태 (뜬 순간 ~ 기상 끝). ABP 태그 맵·AI 정지·공중 피격 분기에 사용
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Status_Airborne);
		// 26.11.29 추가 - 띄워졌다가 착지해 누워 있는 구간 ~ 기상 끝 (피격 리액션 없이 데미지만, 다시 띄우지 않음)
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Status_Airborne_Down);
		// 26.11.29 추가 - 누운 채 그로기 (누운 그로기 몽타주 재생 중). 누운 처형 선택에 사용.
		// Status.Groggy의 자식으로 두지 않는다 — 자식이면 그로기 GE가 끝나도 Status.Groggy가 남은 것으로 판정된다
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Status_DownGroggy);
		// 26.12.01 추가 - 방패에 붙잡혀 밀려가는 중 (ULeeGameplayAbility_ShieldPushed의 ActivationOwnedTags)
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Status_ShieldPushed);

		// ----- 상태 - 처형/암살 (피니셔) -----
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Status_Groggy);
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Status_Vulnerable_Execution);
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Status_Executing);
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Status_Executied);
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Status_Assassinating);
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Status_Assassinated);
		// 피해자: 처형/암살 당하는 중 (GA_FinisherVictim의 ActivationOwnedTags, 중복 피니셔 잠금 겸용)
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Status_Finisher_Victim);
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Status_Unaware);

		// ----- 상태 - 사망 / 락온 -----
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Status_Death_Dying);
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Status_Death_Dead);
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Status_TargetLock);

		// ----- 이벤트 - 사망 / 이동 -----
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(GameplayEvent_Death)
		// 26.11.02 추가 - 넉다운 진입 / 동료에게 부활됨
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(GameplayEvent_Downed)
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(GameplayEvent_Revive)
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(GameplayEvent_Bow_SpawnArrow)
		// 26.11.09 추가 - 조준 중 좌클릭 발사 요청 (GA_BowFire → GA_BowAim)
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(GameplayEvent_Bow_ReleaseShot)
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Event_Movement_BowAnim)

		// ----- 이벤트 - 공격 (몽타주 AnimNotify 발신) -----
		//  공격 단계별 스태미나 비용 이벤트 — 몽타주 AnimNotify가 발사, AttackMelee가 반복 수신
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Event_Attack_CommitStep);
		// 콤보 입력 허용 구간 시작/끝 — 몽타주의 Lee Gameplay Event Window(Server) 노티파이가 발사
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Event_Attack_ComboWindowOpen);
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Event_Attack_ComboWindowClose);
		// 콤보 전환 실행 시점 — 몽타주의 Lee Gameplay Event(Server) 단발 노티파이가 발사, 큐된 입력을 이 시점에 소비
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Event_Attack_ComboTransition);
		// 다단 공격 몽타주에서 Warp 구간마다 워프 타깃을 재계산 — Lee Gameplay Event(Server) 노티파이가 2번째+ Warp 구간 직전에 발사
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Event_Attack_RefreshWarpTarget);
		// [신규] 원거리 공격 발사 시점 — 몽타주의 Lee Gameplay Event(Server) 노티파이가 발사, GA_EnemyRangedAttack이 수신해 투사체를 스폰
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Event_Attack_Fire);
		// 26.11.16 추가 - 차지(홀드) 시작 지점 — 몽타주의 Lee Gameplay Event(bSendOnLocalClient=true) 노티파이가 발사, 누르고 있으면 여기서 몽타주가 멈춘다
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Event_Attack_ChargeStart);

		// ----- 이벤트 - 방어 판정 (ULeeDefenseComponent 발신) -----
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Event_Defense_GuardHit);
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Event_Defense_PerfectGuard);
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Event_Defense_PerfectDodge);
		// 26.11.08 추가 - 쉴드 피격 (EventMagnitude = 원래 피해량)
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Event_Defense_ShieldHit);

		// ----- 이벤트 - 피격 리액션 -----
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Event_Combat_HitReact);
		// 강공격 피격 이벤트 — HitReact의 형제 태그 (추후 GA_HitReaction 확장에서 사용)
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Event_Combat_HitReactHeavy);
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Event_Combat_Parried);
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Event_Combat_GuardBreak);
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Event_Combat_PostureBreak);
		// 26.10.29 추가 - 넉백 이벤트 (공격 어빌리티 → 피해자 ULeeGameplayAbility_Knockback)
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Event_Combat_Knockback);
		// 26.11.12 추가 - AOE 장판 힘 이벤트 (AOE 예고 액터 → 피해자 ULeeGameplayAbility_ZoneForce, 밀기/당기기)
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Event_Combat_ZoneForce);
		// 26.11.29 추가 - 띄우기 이벤트 (ULeeDefenseComponent → 피해자 ULeeGameplayAbility_Airborne 활성화)
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Event_Combat_Launch);
		// 26.11.29 추가 - 공중에 뜬 상태에서 맞음 (ULeeDefenseComponent → 실행 중인 ULeeGameplayAbility_Airborne, 살짝 다시 띄움)
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Event_Combat_AirHit);
		// 26.12.01 추가 - 방패 밀치기 잡기/놓기 (LeeAnimNotifyState_ShieldPush → 피해자 ULeeGameplayAbility_ShieldPushed)
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Event_Combat_ShieldPush);
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Event_Combat_ShieldPushRelease);
		// 26.12.01 추가 - 잡혀 있는 동안 몸에 맞음 (ULeeDefenseComponent → ULeeGameplayAbility_ShieldPushed, 밀림 몽타주 다시 재생)
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Event_Combat_ShieldPushHit);

		// ----- 이벤트 - 에스트 -----
		// 26.10.30 추가 - 회복 시점 — 에스트 몽타주의 AnimNotify가 발사, GA_DrinkEstus가 수신해 회복 GE 적용
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Event_Estus_Heal);

		// ----- 이벤트 - 처형/암살 (피니셔) -----
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Event_Execution_Start);
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Event_Execution_End);
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Event_Assassination_Start);
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Event_Assassination_End);
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Event_BeFinished);
		// [신규] 피니셔 데미지 타이밍 — 공격자 몽타주의 AnimNotify가 발사, GA_Finisher가 수신
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Event_Finisher_Damage);

		// ----- 이벤트 - i-frame 윈도우 -----
		// i-frame 윈도우 이벤트 — ULeeAnimNotifyState_GameplayEvent가 발사 (보조 신호용)
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Event_Window_IFrame_Begin);
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Event_Window_IFrame_End);

		// ----- UI 메시지 채널 (GameplayMessageSubsystem) -----
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Message_Finisher_Prompt);
		// 26.11.30 추가 - 처형 프롬프트 숨김 요청 (F에서 상호작용이 처형을 이겼을 때). GA_Interact가 보내고 W_FinishPrompt가 받는다
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Message_Finisher_PromptSuppressed);
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Message_TargetLock);
		// 26.11.09 추가 - 활 차지 시작/종료 UI 메시지 (ULeeGameplayAbility_BowAim → ULeeBowChargeWidget)
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Message_Bow_Charge);
		// 26.10.29 추가 - 플레이어 사망/부활 UI 메시지 (ULeeSavePointSubsystem → ULeeDeathScreenWidget)
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Message_Death_YouDied);
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Message_Death_Respawn);
		// 26.11.02 추가 - 보스전 전멸 (YOU DIED만 표시, 부활 질문 없음 → 로비로 이동)
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Message_Death_PartyWiped);
		// 26.11.02 추가 - 보스전 보스 처치 (VICTORY 표시 → 일정 시간 후 각자 필드로 복귀)
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Message_Boss_Victory);

		// ----- 데미지 판정 결과 (ExecCalc → Spec DynamicAssetTags) -----
		// 데미지 판정 결과 — ULeeExecCalc_Damage가 Spec DynamicAssetTags에 기록,
		// LeeSoulsStatSet::PostGameplayEffectExecute → ULeeDefenseComponent가 읽어 분기
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(DamageResult_HitReact);
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(DamageResult_GuardHit);
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(DamageResult_PerfectGuard);
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(DamageResult_PerfectDodge);
		// 26.11.08 추가 - 마법 쉴드가 피해를 흡수함
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(DamageResult_ShieldHit);
		// 26.11.11 추가 - 슈퍼아머(NoDamage)로 데미지 0 처리됨 — 경직 없이 히트 이펙트만 낸다
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(DamageResult_ArmorHit);

		// ----- 데미지 속성 / 원인 -----
		// [신규] 강공격 속성 태그 — 공격 GE Spec의 DynamicAssetTag로 전달 (추후 강공격 피격 리액션에서 사용)
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(DamageType_Attack_Heavy);
		// 가드 불가 속성 태그 — 가드/퍼펙트 가드 무시 + 일반 회피 무적도 관통 → 퍼펙트 회피로만 회피 가능
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(DamageType_Attack_Unblockable);
		// 퍼펙트 가드 전용 속성 태그 — 일반 가드로는 막을 수 없고 퍼펙트 가드로만 막힘 (회피 무적은 그대로 유효)
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(DamageType_Attack_PerfectGuardOnly);
		// 26.11.29 추가 - 띄우기 속성 태그 — 몸에 맞으면 피해자를 공중에 띄운다 (대시 강공격, 최대 차지 강공격에 지정)
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(DamageType_Attack_Launch);
		// 스태미나 감소 원인 태그 — 스태미나 0 도달 시 GuardBreak/PostureBreak 분기 근거 (리뷰 P0-3)
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(DamageType_ParryCounter);
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(DamageType_DodgeCost);
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(StaminaCause_AttackCost);
		// 26.11.17 추가 - 달리기 스태미나 소모 — 이 원인으로 0이 되면 그로기에 빠지지 않는다 (LeeDefenseComponent)
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(StaminaCause_Sprint);
		// 26.11.17 추가 - 이 소모로 0이 되어도 그로기에 빠지지 않는다 (Enemy가 끝까지 휘두르는 공격 비용)
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(StaminaCause_NoGroggy);
		// [신규] 투사체(원거리) 공격 속성 태그 — 가드 방향 판정 기준을 투사체 위치로 바꾸는 등 원거리 전용 분기에 사용
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(DamageType_Attack_Projectile);
		// [신규 26.10.20] 모래 공격 속성 태그 — 피격 시 DefenseComponent가 시야 방해 GE(GE_SandBlind)를 건다
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(DamageType_Attack_Sand);
		// 26.11.10 추가 - AOE(범위) 공격 속성 태그 — AOE 예고 액터가 폭발할 때 데미지 Spec에 붙는다
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(DamageType_Attack_Aoe);

		// ----- SetByCaller -----
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(SetByCaller_Damage)
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(SetByCaller_StaminaDamage);
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(SetByCaller_Duration);
		// 26.11.12 추가 - 히트스톱 시간(초)·속도 배율. 근접 공격 GA가 데미지 Spec에 싣고, ULeeDefenseComponent가 판정 결과에 따라 사용
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(SetByCaller_HitStopDuration);
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(SetByCaller_HitStopTimeScale);
		// 26.11.29 추가 - 칼이 들어온 쪽 각도(도, 방어자 기준). 근접 공격 GA가 싣고, 퍼펙트 가드 때 방향별 패리 섹션 선택에 쓴다
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(SetByCaller_ParryAngle);
		// 26.12.11 추가 - FP 변경량 (획득은 양수, 스킬 비용은 음수). GE_FP_Change가 이 값을 FP에 더한다
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(SetByCaller_FP);

		// ----- GameplayCue -----
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(GameplayCue_FinishIndicator);
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(GameplayCue_Dodge_Perfect);
		// [신규 26.10.20] 모래 시야 방해 화면 효과 Cue (ALeeGameplayCue_SandBlind)
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(GameplayCue_SandBlind);
		// [신규 26.11.03] 퍼펙트 가드 전용(파란색) / 퍼펙트 회피 전용(빨간색) 공격 예고 무기 발광 Cue
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(GameplayCue_Attack_PerfectGuardOnly);
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(GameplayCue_Attack_Unblockable);
		// 26.11.08 추가 - 마법 쉴드 표시(유지) / 피격(금 갱신·파괴)
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(GameplayCue_Shield_Active);
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(GameplayCue_Shield_Hit);
		// 26.11.11 추가 - 공용 피격 이펙트·사운드 (몸에 맞은 모든 피격)
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(GameplayCue_Hit_Impact);
		// 26.11.12 추가 - 퍼펙트 가드 피드백 Cue (ULeeGameplayCueNotify_PerfectGuard)
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(GameplayCue_Guard_Perfect);
		// 26.11.16 추가 - 차지 공격 연출 Cue (시작 / 단계 도달 / 발사). RawMagnitude = 차지 단계
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(GameplayCue_Attack_Charge_Start);
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(GameplayCue_Attack_Charge_Level1);
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(GameplayCue_Attack_Charge_Level2);
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(GameplayCue_Attack_Charge_Release);

		// ----- 쿨타임 -----
		// [신규 26.10.20] 근접 공격 몽타주별 쿨다운 태그의 부모. 개별 태그(Souls.Cooldown.<Enemy>.<Attack>)는 DefaultGameplayTags.ini에 추가
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Cooldown);

		// ----- AI - 어택 토큰 Quota (ULeeAttackTokenComponent) -----
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Attacker_Melee);
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Attacker_Melee_Light);
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Attacker_Melee_Heavy);
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Attacker_Ranged);
		// [신규 26.11.22] 바짝 붙었을 때의 우선 공격 사용 기록용 (Quota 상한 설정에는 쓰지 않는다)
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Attacker_Priority);

		// ----- AI - StateTree 이벤트 (SendStateTreeEvent) -----
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(AIEvent_Died);
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(AIEvent_TargetChanged);
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(AIEvent_TargetInvalidated);
		// [신규] 그로기 진입/해제 AI 이벤트 — ULeeTargetSelectionComponent가 Status_Groggy 태그 변화를 감지해 발신
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(AIEvent_Groggy_Begin);
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(AIEvent_Groggy_End);
	}

	// ===== 레거시 계열 (C 접두사 클래스에서 사용) =====
	namespace SetByCaller
	{
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Projectile);
	}

	namespace Abilities
	{
		// ----- 공용 -----
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(ActivateOnGiven);

		// ----- 기본 공격 / 콤보 -----
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(BasicAttack);
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(BasicAttackPressed);
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(BasicAttackReleased);
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(HeavyAttack);
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(ComboChange);
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Combo1);
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Combo2);
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Combo3);
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Combo4);
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(ComboChangeEnd);
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(ComboDamage);

		// ----- 가드 / 회피 -----
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Guard);
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(GuardPressed);
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(GuardReleased);
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Roll);

		// ----- 처형 -----
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Execution);
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Victim);

		// ----- 기타 -----
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(TargetLock);
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(HitStop);
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Launch);
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Tertiary);

		namespace Equip
		{
			UE_DECLARE_GAMEPLAY_TAG_EXTERN(EquipKnife);
		}

		namespace UnEquip
		{
			UE_DECLARE_GAMEPLAY_TAG_EXTERN(UnEquipKnife);
		}

		namespace Enemy
		{
			UE_DECLARE_GAMEPLAY_TAG_EXTERN(Melee);
			UE_DECLARE_GAMEPLAY_TAG_EXTERN(Melee_Attack);
			UE_DECLARE_GAMEPLAY_TAG_EXTERN(Range);
			UE_DECLARE_GAMEPLAY_TAG_EXTERN(Range_Attack);
			UE_DECLARE_GAMEPLAY_TAG_EXTERN(Trace);
		}
	}	// Abilities

	namespace Events
	{
		// ----- 가드 -----
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Block_Hit);
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Block_Perfect);

		// ----- 타겟 전환 -----
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(SwitchTarget_Left);
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(SwitchTarget_Right);

		// ----- 투사체 -----
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(SpawnProjectile)

		namespace Combo
		{
			UE_DECLARE_GAMEPLAY_TAG_EXTERN(Combo_Start);
			UE_DECLARE_GAMEPLAY_TAG_EXTERN(Combo_End);
		}

		namespace Trace
		{
			UE_DECLARE_GAMEPLAY_TAG_EXTERN(Trace_Start);
			UE_DECLARE_GAMEPLAY_TAG_EXTERN(Trace_End);
		}

		namespace Hit
		{
			UE_DECLARE_GAMEPLAY_TAG_EXTERN(Hit);
			UE_DECLARE_GAMEPLAY_TAG_EXTERN(LightHit);
			UE_DECLARE_GAMEPLAY_TAG_EXTERN(HeavyHit);
			UE_DECLARE_GAMEPLAY_TAG_EXTERN(HitStop);
		}

		namespace Equip
		{
			UE_DECLARE_GAMEPLAY_TAG_EXTERN(Knife);
		}

		namespace UnEquip
		{
			UE_DECLARE_GAMEPLAY_TAG_EXTERN(Knife);
		}

		namespace Player
		{
			UE_DECLARE_GAMEPLAY_TAG_EXTERN(HitReact);
			UE_DECLARE_GAMEPLAY_TAG_EXTERN(Knockdown);
			UE_DECLARE_GAMEPLAY_TAG_EXTERN(Death);
		}

		namespace Enemy
		{
			UE_DECLARE_GAMEPLAY_TAG_EXTERN(HitReact);
			UE_DECLARE_GAMEPLAY_TAG_EXTERN(EndAttack);
			UE_DECLARE_GAMEPLAY_TAG_EXTERN(MeleeTraceHit);
		}
	}	// Events

	namespace Status
	{
		// ----- 가드 -----
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Guarding);
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(PerfectGuard);

		// ----- 락온 / 이동 -----
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(TargetLock);
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Strafing);
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Rolling);

		// ----- 장비 / 전투 모드 -----
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Equip);
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(UnEquip);
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(BattleMode);
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(IdleMode);

		// ----- 처형 -----
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Groggy);
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Executing);
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Executied);

		// ----- 피격 / 사망 -----
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(UnderAttack);
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Knockdown);
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Stun);
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(Dead);

		// ----- 어트리뷰트 임계값 -----
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(HealthFull);
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(HealthEmpty);
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(StaminaFull);
		UE_DECLARE_GAMEPLAY_TAG_EXTERN(StaminaEmpty);
	}
}

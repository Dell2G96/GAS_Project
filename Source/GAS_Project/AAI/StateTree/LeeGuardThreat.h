// 26.11.08 신규 - Enemy 공용 반응 가드: 플레이어 근접 공격의 타격 시점 감지

#pragma once

#include "CoreMinimal.h"
#include "LeeGuardThreat.generated.h"

class UAnimMontage;

/**
 * 플레이어 공격 감지 기억 — Lee Combat Context 평가기 인스턴스 데이터 안에 둔다.
 * 판정 구간(ANS_WeaponTrace)마다 확률을 한 번만 굴리기 위해 "이미 굴린 구간"을 기억한다.
 */
USTRUCT()
struct FLeeGuardThreatState
{
	GENERATED_BODY()

	/** 지금 보고 있는 플레이어 공격 몽타주 */
	UPROPERTY()
	TWeakObjectPtr<UAnimMontage> Montage;

	/** 직전 틱 재생 위치 — 값이 뒤로 가면 같은 몽타주를 다시 재생한 것으로 본다 */
	UPROPERTY()
	float LastPosition = 0.f;

	/** 확률을 이미 굴린 판정 노티파이 번호 (Montage->Notifies 인덱스) */
	UPROPERTY()
	int32 RolledNotifyIndex = INDEX_NONE;

	/** 이번 구간: 가드하기로 했는가 */
	UPROPERTY()
	bool bGuardRolled = false;

	/** 이번 구간: 퍼펙트 가드를 노리는가 */
	UPROPERTY()
	bool bPerfectRolled = false;

	/** 이번 구간: 퍼펙트 갱신 신호를 이미 보냈는가 */
	UPROPERTY()
	bool bRefreshIssued = false;

	/** 26.12.01 추가 - 이번 구간: 회피하기로 했는가 */
	UPROPERTY()
	bool bDodgeRolled = false;

	/** 26.12.01 추가 - 이번 구간: 퍼펙트 회피를 노리는가 */
	UPROPERTY()
	bool bPerfectDodgeRolled = false;

	// --- 26.12.01 추가 - 연속 공격 기억 (Reset()으로 지우지 않는다) ---
	/** 반응(가드·회피)하지 못하고 넘긴 판정 구간 수 — 이 수만큼 반응 확률에 계수를 곱한다 */
	UPROPERTY()
	int32 MissCount = 0;

	/** 마지막으로 플레이어 공격을 본 시각 (월드 초) — 오래 지나면 MissCount를 0으로 되돌린다 */
	UPROPERTY()
	double LastThreatTime = -1.0;

	// --- 26.12.02 추가 - 경직 탈출 기억 (Reset()으로 지우지 않는다) ---
	/** 경직이 이어지는 동안 본 판정 구간 수 (경직이 풀리면 0) */
	UPROPERTY()
	int32 HitReactHitCount = 0;

	/** 이번 경직에서 탈출 추첨을 시작할 타수 (경직이 시작될 때 Min~Max에서 무작위로 정한다) */
	UPROPERTY()
	int32 EscapeHitsNeeded = 0;

	/** 이번 공격 기억을 지운다 (타깃 없음, 공격 끝, 몽타주 교체 시). 연속 공격 기억은 남긴다 */
	void Reset();
};

/** 26.12.01 추가 - 반응(가드·회피) 확률 설정 — 평가기 파라미터를 묶어 넘긴다 */
struct FLeeReactionSettings
{
	/** 기본 가드 확률 (가드 + 회피 = 기본 반응 확률, 둘의 비율 = 가드:회피 선택 비율) */
	float GuardChance = 0.f;
	/** 가드하기로 했을 때 퍼펙트 가드(패링)를 노릴 확률 */
	float PerfectGuardChance = 0.f;
	/** 퍼펙트 가드: 판정 시작 몇 초 전에 퍼펙트 판정 시간을 다시 열지 */
	float PerfectGuardLeadTime = 0.1f;

	/** 기본 회피 확률 */
	float DodgeChance = 0.f;
	/** 회피하기로 했을 때 퍼펙트 회피를 노릴 확률 */
	float PerfectDodgeChance = 0.f;
	/** 일반 회피: 판정 시작 몇 초 전에 회피를 시작할지 (무적 구간 안, 퍼펙트 구간 밖에 맞도록) */
	float DodgeLeadTime = 0.35f;
	/** 퍼펙트 회피: 판정 시작 몇 초 전에 회피를 시작할지 (퍼펙트 구간 안에 맞도록) */
	float PerfectDodgeLeadTime = 0.1f;

	/** 반응하지 못한 구간마다 반응 확률에 곱할 계수 (1이면 상승 없음) */
	float MissChanceMultiplier = 1.f;
	/** 상승한 반응 확률의 상한 */
	float MaxReactChance = 1.f;
	/** 플레이어 공격이 이 시간(초) 동안 없으면 상승한 확률을 처음으로 되돌린다 */
	float MissResetTime = 2.f;

	/** 26.12.02 추가 - 경직 탈출: 경직 중 이 범위(무작위)만큼 맞은 뒤부터 다음 타격에 반응 추첨을 한다. Max가 0이면 탈출 없음 */
	int32 HitReactEscapeMinHits = 0;
	int32 HitReactEscapeMaxHits = 0;
};

/** 한 틱의 감지 결과 — 평가기 출력으로 그대로 옮긴다 */
struct FLeeGuardThreatResult
{
	/** 플레이어 근접 공격의 판정 구간이 진행 중이거나 다가오는 중인가 */
	bool bThreatActive = false;

	/** 지금 가드를 올려야 하는가 */
	bool bShouldGuardNow = false;

	/** 이번 틱에 퍼펙트 판정 시간을 다시 열어야 하는가 (구간당 한 번만 참) */
	bool bShouldRefreshPerfect = false;

	/** 26.12.01 추가 - 지금 회피를 시작해야 하는가 (일반·퍼펙트 리드 타임에 도달) */
	bool bShouldDodgeNow = false;

	/** 26.12.01 추가 - 지금 적용 중인 반응 확률 (연속 공격 계수 반영, 디버그용) */
	float ReactChance = 0.f;

	/** 26.12.01 추가 - 이번 틱에 새 판정 구간의 확률을 굴렸는가 (로그 출력용) */
	bool bRolledThisTick = false;

	/** 26.12.02 추가 - 이번 틱의 새 판정 구간을 행동 불가로 건너뛰었는가 (로그 출력용) */
	bool bSkippedThisTick = false;

	/** 26.12.02 추가 - 이번 틱에 경직 중 추첨으로 가드·회피가 뽑혔는가 (호출한 쪽이 경직 어빌리티를 취소해 빠져나간다) */
	bool bEscapedHitReact = false;
};

namespace LeeGuardThreat
{
	/**
	 * 타깃 플레이어의 공격 몽타주를 읽어 다음 타격까지 남은 시간을 계산하고, 구간마다 반응 확률을 한 번 굴린다.
	 * 26.12.01 수정 - 가드뿐 아니라 회피도 고르고, 반응하지 못한 구간이 이어질수록 반응 확률을 올린다.
	 * bCountMiss: 이번 구간을 "반응 못함"으로 셀 수 있는 상황인가 (근접 거리일 때만 참)
	 * bCanReact: 지금 가드·회피를 실행할 수 있는가 (26.12.02 추가). 거짓이면(그로기·공격 중) 추첨하지 않고
	 *            그 구간을 "반응 못함"으로만 세어 확률을 올린다 — 행동이 풀린 뒤 첫 타격에서 높아진 확률로 반응한다
	 * bInHitReact: 경직 중인가 (26.12.02 추가). 경직 중에는 탈출 타수에 도달한 뒤부터만 추첨한다
	 */
	FLeeGuardThreatResult Update(FLeeGuardThreatState& State, const AActor* Target,
		const FLeeReactionSettings& Settings, double Now, bool bCountMiss, bool bCanReact, bool bInHitReact);
}

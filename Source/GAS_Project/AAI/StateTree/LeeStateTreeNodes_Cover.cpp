// 26.12.03 신규 - 원거리 AI 엄폐용 StateTree 노드: 숨어서 기다리기, 상태 동안 태그 붙이기

#include "LeeStateTreeNodes_Cover.h"

#include "AbilitySystemBlueprintLibrary.h"
#include "AbilitySystemComponent.h"
#include "StateTreeExecutionContext.h"

// 숨기 시작: 조준이 풀린 뒤 기다릴 시간을 무작위로 정한다
EStateTreeRunStatus FLeeStateTreeTask_HideInCover::EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	Data.ElapsedSeconds = 0.f;
	Data.ClearSeconds = 0.f;
	Data.ClearTargetSeconds = FMath::FRandRange(Data.HideMinSeconds, FMath::Max(Data.HideMinSeconds, Data.HideMaxSeconds));
	return EStateTreeRunStatus::Running;
}

// 조준 중이면 기다림을 처음부터, 풀린 뒤 정한 시간이 지나거나 최대 시간이 지나면 끝
EStateTreeRunStatus FLeeStateTreeTask_HideInCover::Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	Data.ElapsedSeconds += DeltaTime;
	Data.ClearSeconds = Data.bAimedAtByTarget ? 0.f : Data.ClearSeconds + DeltaTime;

	if (Data.ClearSeconds >= Data.ClearTargetSeconds || Data.ElapsedSeconds >= Data.MaxHideSeconds)
	{
		return EStateTreeRunStatus::Succeeded;
	}
	return EStateTreeRunStatus::Running;
}

// 틱이 필요 없는 태스크 (들어올 때 붙이고 나갈 때 뗀다)
FLeeStateTreeTask_AddLooseTagWhileActive::FLeeStateTreeTask_AddLooseTagWhileActive()
{
	bShouldCallTick = false;
}

// 상태 진입: 자기 ASC에 루즈 태그를 붙인다
EStateTreeRunStatus FLeeStateTreeTask_AddLooseTagWhileActive::EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	if (UAbilitySystemComponent* ASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(Data.Actor))
	{
		if (Data.Tag.IsValid())
		{
			ASC->AddLooseGameplayTag(Data.Tag);
		}
	}
	return EStateTreeRunStatus::Running;
}

// 상태 종료: 붙였던 태그를 뗀다
void FLeeStateTreeTask_AddLooseTagWhileActive::ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	if (UAbilitySystemComponent* ASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(Data.Actor))
	{
		if (Data.Tag.IsValid())
		{
			ASC->RemoveLooseGameplayTag(Data.Tag);
		}
	}
}

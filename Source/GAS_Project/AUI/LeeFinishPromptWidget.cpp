// Fill out your copyright notice in the Description page of Project Settings.

#include "LeeFinishPromptWidget.h"

#include "GAS_Project/MyTags.h"

void ULeeFinishPromptWidget::NativeConstruct()
{
	Super::NativeConstruct();

	// [주의] WidgetComponent가 위젯을 생성할 때 Outer는 WidgetComponent가 아니라 GameInstance로 설정된다
	// (UUserWidget::CreateWidgetInstance(UWorld&) 참고). 따라서 GetTypedOuter<UWidgetComponent>()로는
	// 절대 오너를 자동 감지할 수 없다 — WidgetComponent 쪽(BP)에서 위젯 생성 직후 SetWatchedEnemy()를
	// 명시적으로 호출해줘야 한다.

	UGameplayMessageSubsystem& MessageSystem = UGameplayMessageSubsystem::Get(this);
	ListenerHandle = MessageSystem.RegisterListener(
		MyTags::Souls::Message_Finisher_Prompt, this, &ULeeFinishPromptWidget::HandlePromptMessage);

	// 26.11.30 추가 - F에서 상호작용이 처형을 이기는 동안 숨김
	SuppressListenerHandle = MessageSystem.RegisterListener(
		MyTags::Souls::Message_Finisher_PromptSuppressed, this, &ULeeFinishPromptWidget::HandleSuppressMessage);
}

void ULeeFinishPromptWidget::NativeDestruct()
{
	ListenerHandle.Unregister();
	SuppressListenerHandle.Unregister();

	Super::NativeDestruct();
}

// 프롬프트 상태 수신 — 감시 중인 Enemy의 메시지만 저장하고 화면에 반영한다
void ULeeFinishPromptWidget::HandlePromptMessage(FGameplayTag /*Channel*/, const FLeeFinisherPromptMessage& Message)
{
	// 전역 채널이므로, 감시 대상이 지정돼 있다면 그 Enemy가 보낸 메시지만 반응한다
	if (WatchedEnemy.IsValid() && Message.Target != WatchedEnemy.Get())
	{
		return;
	}

	FinishTarget = (Message.Phase == ELeeFinisherPromptPhase::Hidden) ? nullptr : Message.Target;

	// 26.11.30 수정 - 숨김 중에도 최신 상태는 저장해 둔다 (숨김이 풀릴 때 이 값으로 되돌림)
	LastMessage = Message;

	// 리뷰 반영 - 숨김 중에는 다시 그리지 않는다 (이미 Hidden이라 BP 숨김 연출이 반복되지 않게)
	if (!bSuppressed)
	{
		ApplyPrompt();
	}
}

// 26.11.30 추가 - 숨김 요청 수신 — 바뀌었을 때만 다시 그린다
void ULeeFinishPromptWidget::HandleSuppressMessage(FGameplayTag /*Channel*/, const FLeeFinisherPromptSuppressMessage& Message)
{
	if (bSuppressed == Message.bSuppressed)
	{
		return;
	}
	bSuppressed = Message.bSuppressed;

	// 원래 숨김 상태인 위젯은 다시 그릴 필요가 없다 (BP 숨김 연출이 반복되지 않게)
	if (LastMessage.Phase != ELeeFinisherPromptPhase::Hidden)
	{
		ApplyPrompt();
	}
}

// 26.11.30 추가 - 숨기는 중이면 Hidden, 아니면 마지막으로 받은 상태로 BP에 알린다
void ULeeFinishPromptWidget::ApplyPrompt()
{
	if (!IsValid(LastMessage.Target))
	{
		return;	// 아직 받은 상태가 없거나 대상이 사라짐
	}

	const ELeeFinisherPromptPhase ShownPhase = bSuppressed ? ELeeFinisherPromptPhase::Hidden : LastMessage.Phase;
	OnPromptChanged(LastMessage.Target, LastMessage.Type, ShownPhase);
}

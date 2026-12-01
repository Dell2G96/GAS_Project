// Fill out your copyright notice in the Description page of Project Settings.


#include "LeeGameplayAbility_Interact.h"

#include "AbilitySystemComponent.h"
#include "GAS_Project/MyTags.h"
#include "GAS_Project/AInteraction/IInteractableTarget.h"
#include "GAS_Project/AInteraction/InteractionStatics.h"
#include "GAS_Project/AInteraction/Tasks/AbilityTask_GrantNearbyInteraction.h"
#include "GAS_Project/APlayer/LeePlayerController.h"
#include "GAS_Project/AUI/IndicatorDescriptor.h"
#include "GAS_Project/System/LeeIndicatorManagerComponent.h"
#include "GAS_Project/AAbilitySystem/Abilities/LeeGameplayAbility_Finisher.h"
#include "GAS_Project/ACharacter/LeeFinisherTargetComponent.h"
#include "GameFramework/Controller.h"
#include "GameFramework/GameplayMessageSubsystem.h"
#include "GameFramework/Pawn.h"
#include "TimerManager.h"


ULeeGameplayAbility_Interact::ULeeGameplayAbility_Interact(const FObjectInitializer& ObjectInitializer)
	:Super(ObjectInitializer)
{
	ActivationPolicy = ELeeAbilityActivationPolicy::OnSpawn;
	InstancingPolicy = EGameplayAbilityInstancingPolicy::InstancedPerActor;
	NetExecutionPolicy = EGameplayAbilityNetExecutionPolicy::LocalPredicted;
}

void ULeeGameplayAbility_Interact::ActivateAbility(const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo,
	const FGameplayEventData* TriggerEventData)
{
	Super::ActivateAbility(Handle, ActorInfo, ActivationInfo, TriggerEventData);
	
	UAbilitySystemComponent* AbilitySystem = GetAbilitySystemComponentFromActorInfo();
	if (AbilitySystem && AbilitySystem->GetOwnerRole() == ROLE_Authority )
	{
		UAbilityTask_GrantNearbyInteraction* Task = UAbilityTask_GrantNearbyInteraction::GrantAbilitiesForNearbyInteractors(this, InteractionScanRange, InteractionScanRate);
		Task->ReadyForActivation();
	}

	// 26.11.30 추가 - [로컬] 처형·상호작용 프롬프트 중재 (진 쪽 프롬프트 숨김). 프롬프트는 조종하는 화면에만 있다
	if (IsLocallyControlled())
	{
		if (UWorld* World = GetWorld())
		{
			World->GetTimerManager().SetTimer(PromptArbitrationTimerHandle, this, &ThisClass::UpdatePromptArbitration,
				InteractionScanRate, /*bLoop*/true);
		}
	}
}

// 26.11.30 추가 - 종료 — 중재 타이머를 멈추고 숨겨 둔 처형 프롬프트를 되돌린다
void ULeeGameplayAbility_Interact::EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled)
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(PromptArbitrationTimerHandle);
	}
	SetFinisherPromptSuppressed(false);

	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}

void ULeeGameplayAbility_Interact::UpdateInteractions(const TArray<FInteractionOption>& InteractionOptions)
{
	if (ALeePlayerController* PC = GetLeePlayerControllerFromActorInfo())
	{
		if (ULeeIndicatorManagerComponent* IndicatorManager = ULeeIndicatorManagerComponent::GetComponent(PC))
		{
			for (UIndicatorDescriptor* Indicator : Indicators)
			{
				IndicatorManager->RemoveIndicator(Indicator);
			}
			Indicators.Reset();
			
			for (const FInteractionOption& InteractionOption : InteractionOptions)
			{
				AActor* InteractableTargetActor = UInteractionStatics::GetActorFromInteractableTarget(InteractionOption.InteractableTarget);
				
				TSoftClassPtr<UUserWidget> InteractionWidgetClass = InteractionOption.InteractionWidgetClass.IsNull() ? DefaultInteractionWidgetClass : InteractionOption.InteractionWidgetClass;
				
				UIndicatorDescriptor* Indicator = NewObject<UIndicatorDescriptor>();
				Indicator->SetDataObject(InteractableTargetActor);
				Indicator->SetDisplayText(InteractionOption.Text);	// 26.11.06 추가 - 프롬프트 위젯이 옵션 문구를 표시하도록 전달
				Indicator->SetSceneComponent(InteractableTargetActor->GetRootComponent());
				Indicator->SetIndicatorClass(InteractionWidgetClass);
				IndicatorManager->AddIndicator(Indicator);
				
				Indicators.Add(Indicator);
			}
		}
		else
		{
			
		}
	}
	CurrentOptions = InteractionOptions;

	// 26.11.30 추가 - 새로 만든 인디케이터는 보이는 상태이므로, 처형이 이기고 있으면 바로 숨긴다
	if (IsLocallyControlled())
	{
		UpdatePromptArbitration();
	}
}

// F 키 — 26.11.30 수정: 처형과 상호작용 중 이긴 쪽 하나만 실행한다
void ULeeGameplayAbility_Interact::TriggerInteraction()
{
	FGameplayAbilitySpecHandle FinisherHandle;
	AActor* FinisherTarget = nullptr;
	const ELeeInteractChoice Choice = ChooseAction(FinisherHandle, FinisherTarget);

	// 26.11.30 리뷰 반영 - 처형 진행 중이거나 둘 다 없으면 아무것도 하지 않는다
	if (Choice == ELeeInteractChoice::None)
	{
		return;
	}

	if (Choice == ELeeInteractChoice::Finisher)
	{
		// 26.11.30 리뷰 반영 - 처형은 서버(권위)에서만 켠다.
		// 이 함수는 F 입력이 복제돼 서버에서도 실행되므로, 게스트까지 요청을 보내면 같은 결정이 두 번 실행된다.
		// 처형이 막혀 있어도(공격 중 등) 숨겨 둔 상호작용으로 넘어가지 않는다 — 플레이어가 보지 못한 행동이 실행되지 않게
		if (HasAuthority(&CurrentActivationInfo))
		{
			if (UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo())
			{
				ASC->TryActivateAbility(FinisherHandle);
			}
		}
		return;
	}

	  if (CurrentOptions.Num() == 0)
    {
	  	// 현재 사용 가능한 상호작용 옵션이 없으면 즉시 종료
       return;
    }

    UAbilitySystemComponent* AbilitySystem = GetAbilitySystemComponentFromActorInfo();
    // 상호작용을 실행할 능력 시스템 컴포넌트를 가져옵니다
    if (AbilitySystem)
    {
       const FInteractionOption& InteractionOption = CurrentOptions[0];
       // 첫 번째(우선순위가 높은) 상호작용 옵션을 선택합니다

       AActor* Instigator = GetAvatarActorFromActorInfo();
       // 상호작용을 시작한 주체(플레이어 캐릭터)를 가져옵니다
       AActor* InteractableTargetActor = UInteractionStatics::GetActorFromInteractableTarget(InteractionOption.InteractableTarget);
       // 인터랙션 대상의 실제 액터를 가져옵니다
    	
       // 대상이 전달할 이벤트 데이터를 커스터마이즈할 수 있도록 허용합니다
       // 대상 액터만 아는 커스텀 데이터가 필요할 경우를 대비합니다
       FGameplayEventData Payload;
       Payload.EventTag = MyTags::Lyra::Ability_Interaction_Activate;  
    	// 상호작용 활성화 이벤트 태그 설정
       Payload.Instigator = Instigator;  // 이벤트 발생자(플레이어) 설정
       Payload.Target = InteractableTargetActor;  // 기본 타겟 설정

   
       // 필요시 인터랙션 대상이 이벤트 데이터를 조작할 수 있도록 합니다
       // 예: 벽의 버튼이 문 액터를 지정하고 싶을 때 Target을 문 액터로 오버라이드할 수 있습니다
       InteractionOption.InteractableTarget->CustomizeInteractionEventData(          MyTags::Lyra::Ability_Interaction_Activate , Payload);

      
       // 페이로드에서 타겟 액터를 가져와 상호작용의 '아바타'로 사용하고,
       // 원본 InteractableTarget 액터를 소유자 액터로 사용합니다
       AActor* TargetActor = const_cast<AActor*>(ToRawPtr(Payload.Target));

       // 상호작용에 필요한 액터 정보를 초기화합니다
       FGameplayAbilityActorInfo ActorInfo;
       ActorInfo.InitFromActor(InteractableTargetActor, TargetActor, InteractionOption.TargetAbilitySystem);

       // 이벤트 태그를 사용하여 능력을 트리거합니다
       const bool bSuccess = InteractionOption.TargetAbilitySystem->TriggerAbilityFromGameplayEvent(
          InteractionOption.TargetInteractionAbilityHandle,  // 실행할 능력 핸들
          &ActorInfo,                                        // 액터 정보
          MyTags::Lyra::Ability_Interaction_Activate,                  // 트리거 태그
          &Payload,                                          // 이벤트 페이로드
          *InteractionOption.TargetAbilitySystem             // 대상 ASC
       );
    }
}

// 26.11.30 추가 - F 키 중재: 하나만 있으면 그것, 둘 다 있으면 조준 방향에 더 가까운 쪽 (각도 차이가 작으면 처형 우선)
ELeeInteractChoice ULeeGameplayAbility_Interact::ChooseAction(FGameplayAbilitySpecHandle& OutFinisherHandle, AActor*& OutFinisherTarget) const
{
	OutFinisherTarget = nullptr;

	// 26.11.30 리뷰 반영 - 내 처형이 진행 중이면 F를 무시한다.
	// 처형이 시작되면 대상이 후보에서 빠져 결과가 "상호작용"으로 바뀌는데, 그때 상호작용(부활 등)이 처형을 끊지 않게 한다
	if (IsFinisherActive())
	{
		return ELeeInteractChoice::None;
	}

	OutFinisherTarget = FindFinisherCandidate(OutFinisherHandle);
	const bool bHasInteraction = CurrentOptions.Num() > 0;

	if (!OutFinisherTarget)
	{
		return bHasInteraction ? ELeeInteractChoice::Interaction : ELeeInteractChoice::None;
	}
	if (!bHasInteraction)
	{
		return ELeeInteractChoice::Finisher;
	}

	// 둘 다 있음 — 상호작용 대상 액터를 모르면 예전처럼 상호작용
	const AActor* InteractActor = UInteractionStatics::GetActorFromInteractableTarget(CurrentOptions[0].InteractableTarget);
	if (!InteractActor)
	{
		return ELeeInteractChoice::Interaction;
	}

	const float FinisherAngle = GetAimAngleTo(OutFinisherTarget);
	const float InteractAngle = GetAimAngleTo(InteractActor);
	return (FinisherAngle <= InteractAngle + FinisherPriorityAngleDeg)
		? ELeeInteractChoice::Finisher
		: ELeeInteractChoice::Interaction;
}

// 26.11.30 추가 - 이 캐릭터의 처형 어빌리티(ULeeGameplayAbility_Finisher)와 같은 규칙으로 지금 처형 가능한 대상을 찾는다
AActor* ULeeGameplayAbility_Interact::FindFinisherCandidate(FGameplayAbilitySpecHandle& OutFinisherHandle) const
{
	UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo();
	const FGameplayAbilityActorInfo* Info = GetCurrentActorInfo();
	if (!ASC || !Info)
	{
		return nullptr;
	}

	for (const FGameplayAbilitySpec& Spec : ASC->GetActivatableAbilities())
	{
		// 처형 규칙(거리·각도)은 클래스 기본값만 쓰므로 CDO로 판정해도 된다
		const ULeeGameplayAbility_Finisher* Finisher = Cast<ULeeGameplayAbility_Finisher>(Spec.Ability);
		if (!Finisher)
		{
			continue;
		}

		ELeeFinisherType UnusedType;
		if (AActor* Target = Finisher->FindFinisherTarget(Info, UnusedType))
		{
			OutFinisherHandle = Spec.Handle;
			return Target;
		}
	}
	return nullptr;
}

// 26.11.30 리뷰 반영 - 내 처형 어빌리티가 실행 중인지 (스펙의 활성 상태는 조종 클라에도 복제된다)
bool ULeeGameplayAbility_Interact::IsFinisherActive() const
{
	UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo();
	if (!ASC)
	{
		return false;
	}

	for (const FGameplayAbilitySpec& Spec : ASC->GetActivatableAbilities())
	{
		if (Spec.IsActive() && Cast<ULeeGameplayAbility_Finisher>(Spec.Ability))
		{
			return true;
		}
	}
	return false;
}

// 26.11.30 추가 - 조준 방향(ControlRotation)과 "폰 시점 → 대상" 사이 각도.
// 카메라 대신 ControlRotation·폰 위치를 쓰는 이유: 서버와 조종 클라가 같은 값을 가져 F 판단 결과가 어긋나지 않는다
// (락온 중에는 락온 카메라가 ControlRotation을 구동하므로 락온 대상이 자연스럽게 가장 가깝다)
float ULeeGameplayAbility_Interact::GetAimAngleTo(const AActor* Target) const
{
	const APawn* Pawn = Cast<APawn>(GetAvatarActorFromActorInfo());
	const AController* Controller = Pawn ? Pawn->GetController() : nullptr;
	if (!Controller || !Target)
	{
		return 0.0f;
	}

	const FVector AimDir = Controller->GetControlRotation().Vector();
	const FVector ToTarget = (Target->GetActorLocation() - Pawn->GetPawnViewLocation()).GetSafeNormal();
	const float Dot = FMath::Clamp(FVector::DotProduct(AimDir, ToTarget), -1.0f, 1.0f);
	return FMath::RadiansToDegrees(FMath::Acos(Dot));
}

// 26.11.30 추가 - [로컬] 진 쪽 프롬프트 숨기기: 처형이 이기면 상호작용 인디케이터, 상호작용이 처형 후보를 이기면 처형 프롬프트
void ULeeGameplayAbility_Interact::UpdatePromptArbitration()
{
	FGameplayAbilitySpecHandle UnusedHandle;
	AActor* FinisherTarget = nullptr;
	const ELeeInteractChoice Choice = ChooseAction(UnusedHandle, FinisherTarget);

	// 26.11.30 리뷰 반영 - "상호작용"이 이길 때만 보인다 (처형이 이기거나 처형 진행 중이면 숨김)
	const bool bShowInteraction = (Choice == ELeeInteractChoice::Interaction);
	for (UIndicatorDescriptor* Indicator : Indicators)
	{
		if (Indicator)
		{
			Indicator->SetDesiredVisibility(bShowInteraction);
		}
	}

	SetFinisherPromptSuppressed(Choice == ELeeInteractChoice::Interaction && FinisherTarget != nullptr);
}

// 26.11.30 추가 - [로컬] 처형 프롬프트 숨김 요청 — 바뀔 때만 로컬 메시지로 보낸다 (W_FinishPrompt가 수신)
void ULeeGameplayAbility_Interact::SetFinisherPromptSuppressed(bool bSuppress)
{
	if (bFinisherPromptSuppressed == bSuppress)
	{
		return;
	}
	bFinisherPromptSuppressed = bSuppress;

	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	FLeeFinisherPromptSuppressMessage Message;
	Message.bSuppressed = bSuppress;
	UGameplayMessageSubsystem::Get(World).BroadcastMessage(MyTags::Souls::Message_Finisher_PromptSuppressed, Message);
}


















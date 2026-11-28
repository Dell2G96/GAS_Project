// Fill out your copyright notice in the Description page of Project Settings.

#include "LeeTargetLockComponent.h"

#include "AbilitySystemBlueprintLibrary.h"
#include "AbilitySystemComponent.h"
#include "Engine/OverlapResult.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/GameplayMessageSubsystem.h"
#include "GameFramework/PlayerController.h"
#include "GAS_Project/MyTags.h"
#include "GAS_Project/LeeLogChannels.h"
#include "GAS_Project/ACharacter/LeeTargetLockTargetComponent.h"
#include "GAS_Project/ATeam/LeeTeamSubsystem.h"
#include "GAS_Project/AUI/IndicatorDescriptor.h"
#include "GAS_Project/System/LeeIndicatorManagerComponent.h"
#include "Blueprint/UserWidget.h"

ULeeTargetLockComponent::ULeeTargetLockComponent(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	// 락온 중에만 검사가 필요하므로 기본은 꺼두고 락온 시작 시에만 켠다
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;
}

void ULeeTargetLockComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	// Pawn 소멸/UnPossess 시 락온 상태·이동 플래그·UI가 남지 않도록 안전망
	BreakLock();

	Super::EndPlay(EndPlayReason);
}

void ULeeTargetLockComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	if (SwitchCooldownRemaining > 0.0f)
	{
		SwitchCooldownRemaining -= DeltaTime;
	}

	if (!IsLocked())
	{
		return;
	}

	AActor* Target = LockedTarget.Get();
	APawn* OwnerPawn = GetPawn<APawn>();
	if (!IsValid(Target) || !OwnerPawn)
	{
		UE_LOG(LogLee, Log, TEXT("[LockOn] %s 자동 해제: 타겟/Pawn 무효"), *GetNetDebugString());
		BreakLock();
		return;
	}

	// 사망 검사
	UAbilitySystemComponent* TargetASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(Target);
	if (!TargetASC ||
		TargetASC->HasMatchingGameplayTag(MyTags::Souls::Status_Death_Dying) ||
		TargetASC->HasMatchingGameplayTag(MyTags::Souls::Status_Death_Dead))
	{
		UE_LOG(LogLee, Log, TEXT("[LockOn] %s 자동 해제: 타겟 사망/ASC 없음 Target=%s"), *GetNetDebugString(), *GetNameSafe(Target));
		BreakLock();
		return;
	}

	// 거리 검사 (히스테리시스 — BreakRadius는 LockRadius보다 크게 설정되어 있어야 경계에서 안 떨림)
	const float DistSq = FVector::DistSquared(OwnerPawn->GetActorLocation(), Target->GetActorLocation());
	if (DistSq > FMath::Square(BreakRadius))
	{
		UE_LOG(LogLee, Log, TEXT("[LockOn] %s 자동 해제: 거리 초과 Dist=%.0f Break=%.0f"),
			*GetNetDebugString(), FMath::Sqrt(DistSq), BreakRadius);
		BreakLock();
		return;
	}

	// 시야 검사 (유예 시간 기반 — 잠깐 기둥 뒤로 지나가는 것은 유지)
	if (bRequireLineOfSight)
	{
		if (const APlayerController* PC = Cast<APlayerController>(OwnerPawn->GetController()))
		{
			FVector ViewLoc;
			FRotator ViewRot;
			PC->GetPlayerViewPoint(ViewLoc, ViewRot);

			if (!HasLineOfSight(ViewLoc, Target))
			{
				LineOfSightLostElapsed += DeltaTime;
				if (LineOfSightLostElapsed >= LineOfSightGraceTime)
				{
					UE_LOG(LogLee, Log, TEXT("[LockOn] %s 자동 해제: 시야 상실 %.2f초 ViewLoc=%s"),
						*GetNetDebugString(), LineOfSightLostElapsed, *ViewLoc.ToCompactString());
					BreakLock();
					return;
				}
			}
			else
			{
				LineOfSightLostElapsed = 0.0f;
			}
		}
	}

	// [LockOn] 진단: 1초마다 이 머신의 회전 방식과 회전값을 남긴다 (서버/클라 비교용)
	DiagLogElapsed += DeltaTime;
	if (DiagLogElapsed >= 1.0f)
	{
		DiagLogElapsed = 0.0f;
		const ACharacter* Character = Cast<ACharacter>(OwnerPawn);
		const UCharacterMovementComponent* MoveComp = Character ? Character->GetCharacterMovement() : nullptr;
		UE_LOG(LogLee, Log, TEXT("[LockOn] %s 상태 Target=%s OrientToMove=%d UseCtrlDesired=%d ActorYaw=%.1f CtrlYaw=%.1f"),
			*GetNetDebugString(), *GetNameSafe(Target),
			MoveComp ? MoveComp->bOrientRotationToMovement : -1,
			MoveComp ? MoveComp->bUseControllerDesiredRotation : -1,
			OwnerPawn->GetActorRotation().Yaw,
			OwnerPawn->GetControlRotation().Yaw);
	}
}

bool ULeeTargetLockComponent::ToggleLock()
{
	UE_LOG(LogLee, Log, TEXT("[LockOn] %s ToggleLock 호출 (현재 %s)"),
		*GetNetDebugString(), IsLocked() ? TEXT("락온 중 → 해제") : TEXT("해제 상태 → 시작 시도"));

	if (IsLocked())
	{
		BreakLock();
		return true;
	}
	return TryStartLock();
}

bool ULeeTargetLockComponent::TryStartLock()
{
	APawn* OwnerPawn = GetPawn<APawn>();
	APlayerController* PC = OwnerPawn ? Cast<APlayerController>(OwnerPawn->GetController()) : nullptr;
	if (!PC)
	{
		UE_LOG(LogLee, Log, TEXT("[LockOn] %s 시작 실패: PlayerController 없음"), *GetNetDebugString());
		return false;
	}

	FVector ViewLoc;
	FRotator ViewRot;
	PC->GetPlayerViewPoint(ViewLoc, ViewRot);
	const FVector ViewForward = ViewRot.Vector();
	const float MinDot = FMath::Cos(FMath::DegreesToRadians(ViewConeHalfAngleDeg));

	TArray<AActor*> Candidates;
	GatherCandidates(Candidates);

	// [LockOn] 진단: 이 머신이 어떤 시점으로 판정했는지 (서버의 원격 PC 시점이 게스트 카메라와 같은지 비교)
	UE_LOG(LogLee, Log, TEXT("[LockOn] %s 시작 판정 ViewLoc=%s ViewRot=%s 후보=%d"),
		*GetNetDebugString(), *ViewLoc.ToCompactString(), *ViewRot.ToCompactString(), Candidates.Num());

	AActor* Best = nullptr;
	float BestScore = -1.0f;

	for (AActor* Candidate : Candidates)
	{
		const FVector ToCandidate = (GetFocusLocationFor(Candidate) - ViewLoc).GetSafeNormal();
		const float Dot = FVector::DotProduct(ViewForward, ToCandidate);
		if (Dot < MinDot)
		{
			UE_LOG(LogLee, Log, TEXT("[LockOn] %s   제외(시야각) %s Dot=%.2f Min=%.2f"),
				*GetNetDebugString(), *GetNameSafe(Candidate), Dot, MinDot);
			continue;
		}

		if (bRequireLineOfSight && !HasLineOfSight(ViewLoc, Candidate))
		{
			UE_LOG(LogLee, Log, TEXT("[LockOn] %s   제외(시야 가림) %s"), *GetNetDebugString(), *GetNameSafe(Candidate));
			continue;
		}

		// 화면 중앙에 가까울수록(Dot 높음) 우선, 락온 포인트의 Priority를 가산 (보스 우선)
		float Score = Dot;
		if (const ULeeTargetLockTargetComponent* TargetComp = ULeeTargetLockTargetComponent::FindTargetLockTargetComponent(Candidate))
		{
			Score += TargetComp->GetLockPriority();
		}

		if (Score > BestScore)
		{
			BestScore = Score;
			Best = Candidate;
		}
	}

	if (!Best)
	{
		UE_LOG(LogLee, Log, TEXT("[LockOn] %s 시작 실패: 조건을 통과한 후보 없음"), *GetNetDebugString());
		return false;
	}

	UE_LOG(LogLee, Log, TEXT("[LockOn] %s 시작 성공 Target=%s"), *GetNetDebugString(), *GetNameSafe(Best));
	StartLockOnActor(Best);
	return true;
}

void ULeeTargetLockComponent::StartLockOnActor(AActor* Target)
{
	LockedTarget = Target;
	LineOfSightLostElapsed = 0.0f;
	SwitchCooldownRemaining = 0.0f;

	CacheAndApplyMovementFlags();
	ApplyStatusTag(true);
	UpdateIndicator(true);
	BroadcastLockMessage(true);

	SetComponentTickEnabled(true);
}

void ULeeTargetLockComponent::BreakLock()
{
	if (!IsLocked())
	{
		return;
	}

	RestoreMovementFlags();
	ApplyStatusTag(false);
	UpdateIndicator(false);
	BroadcastLockMessage(false);

	LockedTarget = nullptr;
	LineOfSightLostElapsed = 0.0f;
	SetComponentTickEnabled(false);
}

// 화면상 현재 타겟의 좌/우에 있는 후보 중 플레이어와 수평 거리가 가장 가까운 적으로 락온 대상을 바꾼다
bool ULeeTargetLockComponent::SwitchTarget(bool bWantRight)
{
	if (!IsLocked() || SwitchCooldownRemaining > 0.0f)
	{
		return false;
	}

	APawn* OwnerPawn = GetPawn<APawn>();
	APlayerController* PC = OwnerPawn ? Cast<APlayerController>(OwnerPawn->GetController()) : nullptr;
	if (!PC)
	{
		return false;
	}

	TArray<AActor*> Candidates;
	GatherCandidates(Candidates);
	Candidates.Remove(LockedTarget.Get());
	if (Candidates.Num() == 0)
	{
		return false;
	}

	FVector2D CurrentScreenPos;
	if (!PC->ProjectWorldLocationToScreen(GetFocusLocationFor(LockedTarget.Get()), CurrentScreenPos))
	{
		return false;
	}

	// 좌/우 판정은 화면 기준(현재 타겟보다 왼쪽/오른쪽), 선택은 플레이어와 수평 거리가 가장 가까운 적
	const FVector PlayerLocation = OwnerPawn->GetActorLocation();
	AActor* Best = nullptr;
	float BestDistSq = TNumericLimits<float>::Max();

	for (AActor* Candidate : Candidates)
	{
		FVector2D ScreenPos;
		if (!PC->ProjectWorldLocationToScreen(GetFocusLocationFor(Candidate), ScreenPos))
		{
			continue;
		}

		const float DeltaX = ScreenPos.X - CurrentScreenPos.X;
		if (bWantRight ? (DeltaX <= 0.0f) : (DeltaX >= 0.0f))
		{
			continue;
		}

		const float DistSq = FVector::DistSquared2D(PlayerLocation, Candidate->GetActorLocation());
		if (DistSq < BestDistSq)
		{
			BestDistSq = DistSq;
			Best = Candidate;
		}
	}

	if (!Best)
	{
		// 화면 좌/우에 후보가 없음 (Wrap은 1차 구현 범위 밖 — 필요 시 반대쪽 끝으로 확장)
		return false;
	}

	// [LockOn] 진단: 타겟 전환은 입력을 받은 머신(소유 클라)에서만 실행된다 → 서버 타겟과 달라지는지 확인
	UE_LOG(LogLee, Log, TEXT("[LockOn] %s 타겟 전환 %s → %s"),
		*GetNetDebugString(), *GetNameSafe(LockedTarget.Get()), *GetNameSafe(Best));

	// 대상만 교체 — 이동 플래그/태그는 유지, 인디케이터만 갱신 (카메라는 RInterpTo로 자연스럽게 새 타겟으로 이동)
	UpdateIndicator(false);
	LockedTarget = Best;
	UpdateIndicator(true);
	BroadcastLockMessage(true);
	LineOfSightLostElapsed = 0.0f;
	SwitchCooldownRemaining = SwitchCooldown;
	return true;
}

FVector ULeeTargetLockComponent::GetLockedTargetFocusLocation() const
{
	return GetFocusLocationFor(LockedTarget.Get());
}

void ULeeTargetLockComponent::GatherCandidates(TArray<AActor*>& OutCandidates) const
{
	OutCandidates.Reset();

	const APawn* OwnerPawn = GetPawn<APawn>();
	UWorld* World = OwnerPawn ? OwnerPawn->GetWorld() : nullptr;
	if (!World)
	{
		return;
	}

	TArray<FOverlapResult> Overlaps;
	FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(LeeTargetLock), /*bTraceComplex*/false, OwnerPawn);
	World->OverlapMultiByObjectType(
		Overlaps,
		OwnerPawn->GetActorLocation(),
		FQuat::Identity,
		FCollisionObjectQueryParams(ECC_Pawn),
		FCollisionShape::MakeSphere(LockRadius),
		QueryParams);

	for (const FOverlapResult& Overlap : Overlaps)
	{
		AActor* Candidate = Overlap.GetActor();
		if (Candidate && IsValidCandidate(Candidate))
		{
			OutCandidates.AddUnique(Candidate);
		}
	}
}

bool ULeeTargetLockComponent::IsValidCandidate(AActor* Candidate) const
{
	if (!Candidate || Candidate == GetPawn<APawn>())
	{
		return false;
	}

	// 락온 후보는 LeeTargetLockTargetComponent를 부착한 액터로 한정 (화이트리스트)
	const ULeeTargetLockTargetComponent* TargetComp = ULeeTargetLockTargetComponent::FindTargetLockTargetComponent(Candidate);
	if (!TargetComp || !TargetComp->CanBeLocked())
	{
		return false;
	}

	UAbilitySystemComponent* CandidateASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(Candidate);
	if (!CandidateASC)
	{
		return false;
	}

	if (CandidateASC->HasMatchingGameplayTag(MyTags::Souls::Status_Death_Dying) ||
		CandidateASC->HasMatchingGameplayTag(MyTags::Souls::Status_Death_Dead))
	{
		return false;
	}

	if (!PassesTeamFilter(Candidate))
	{
		return false;
	}

	return true;
}

bool ULeeTargetLockComponent::PassesTeamFilter(AActor* Candidate) const
{
	const APawn* OwnerPawn = GetPawn<APawn>();
	const UWorld* World = OwnerPawn ? OwnerPawn->GetWorld() : nullptr;
	if (!OwnerPawn || !World)
	{
		return false;
	}

	if (const ULeeTeamSubsystem* TeamSubsystem = World->GetSubsystem<ULeeTeamSubsystem>())
	{
		const ELeeTeamComparison Comparison = TeamSubsystem->CompareTeams(OwnerPawn, Candidate);
		// 같은 팀(코옵 파트너 등)만 명시적으로 제외한다. 팀 미설정(InvalidArgument)은 허용 —
		// 팀 시스템이 아직 구성되지 않은 적에게도 락온이 동작해야 하기 때문이다 (Fail-open).
		return Comparison != ELeeTeamComparison::OnSameTeam;
	}

	return true;
}

bool ULeeTargetLockComponent::HasLineOfSight(const FVector& From, AActor* Candidate) const
{
	const UWorld* World = GetWorld();
	if (!World || !Candidate)
	{
		return true;
	}

	FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(LeeTargetLockLOS), /*bTraceComplex*/false, GetPawn<APawn>());
	QueryParams.AddIgnoredActor(Candidate);

	// 26.11.22 수정 - 벽·기둥·지형(WorldStatic)만 시야를 가린다고 판정한다.
	// 이전에는 Visibility 채널을 써서 타겟 앞을 지나가는 다른 적(캡슐·메시)에도 시야가 막혀 락온이 풀렸다.
	FHitResult Hit;
	const bool bBlocked = World->LineTraceSingleByObjectType(Hit, From, GetFocusLocationFor(Candidate),
		FCollisionObjectQueryParams(ECC_WorldStatic), QueryParams);
	return !bBlocked;
}

FVector ULeeTargetLockComponent::GetFocusLocationFor(AActor* Candidate) const
{
	if (const ULeeTargetLockTargetComponent* TargetComp = ULeeTargetLockTargetComponent::FindTargetLockTargetComponent(Candidate))
	{
		return TargetComp->GetFocusLocation();
	}
	return Candidate ? Candidate->GetActorLocation() : FVector::ZeroVector;
}

void ULeeTargetLockComponent::CacheAndApplyMovementFlags()
{
	if (ACharacter* Character = Cast<ACharacter>(GetPawn<APawn>()))
	{
		if (UCharacterMovementComponent* MoveComp = Character->GetCharacterMovement())
		{
			bSavedOrientRotationToMovement = MoveComp->bOrientRotationToMovement;
			bMovementFlagsCached = true;

			// bUseControllerDesiredRotation은 건드리지 않는다 — 이미 true인 캐릭터라면
			// OrientRotationToMovement를 끄는 것만으로 ControlRotation(=락온 카메라가 매 프레임
			// 타겟 방향으로 채움) 기준 회전으로 자동 전환된다.
			MoveComp->bOrientRotationToMovement = false;

			if (LockedMaxWalkSpeed > 0.0f)
			{
				CachedMaxWalkSpeed = MoveComp->MaxWalkSpeed;
				MoveComp->MaxWalkSpeed = LockedMaxWalkSpeed;
			}
		}
	}
}

void ULeeTargetLockComponent::RestoreMovementFlags()
{
	if (!bMovementFlagsCached)
	{
		return;
	}

	if (ACharacter* Character = Cast<ACharacter>(GetPawn<APawn>()))
	{
		if (UCharacterMovementComponent* MoveComp = Character->GetCharacterMovement())
		{
			MoveComp->bOrientRotationToMovement = bSavedOrientRotationToMovement;
			if (LockedMaxWalkSpeed > 0.0f)
			{
				MoveComp->MaxWalkSpeed = CachedMaxWalkSpeed;
			}
		}
	}

	bMovementFlagsCached = false;
}

void ULeeTargetLockComponent::ApplyStatusTag(bool bApply)
{
	APawn* OwnerPawn = GetPawn<APawn>();
	UAbilitySystemComponent* ASC = OwnerPawn ? UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(OwnerPawn) : nullptr;
	if (!ASC)
	{
		return;
	}

	if (bApply)
	{
		ASC->AddReplicatedLooseGameplayTag(MyTags::Souls::Status_TargetLock);
	}
	else
	{
		ASC->RemoveReplicatedLooseGameplayTag(MyTags::Souls::Status_TargetLock);
	}
}

void ULeeTargetLockComponent::UpdateIndicator(bool bShow)
{
	APawn* OwnerPawn = GetPawn<APawn>();
	APlayerController* PC = OwnerPawn ? Cast<APlayerController>(OwnerPawn->GetController()) : nullptr;
	if (!PC)
	{
		return;
	}

	ULeeIndicatorManagerComponent* IndicatorManager = ULeeIndicatorManagerComponent::GetComponent(PC);
	if (!IndicatorManager)
	{
		return;
	}

	if (!bShow)
	{
		if (LockIndicator)
		{
			IndicatorManager->RemoveIndicator(LockIndicator);
			LockIndicator = nullptr;
		}
		return;
	}

	AActor* Target = LockedTarget.Get();
	if (!Target || !IndicatorWidgetClass)
	{
		return;
	}

	USceneComponent* AnchorComponent = ULeeTargetLockTargetComponent::FindTargetLockTargetComponent(Target);
	if (!AnchorComponent)
	{
		AnchorComponent = Target->GetRootComponent();
	}

	LockIndicator = NewObject<UIndicatorDescriptor>();
	LockIndicator->SetDataObject(Target);
	LockIndicator->SetSceneComponent(AnchorComponent);
	LockIndicator->SetIndicatorClass(TSoftClassPtr<UUserWidget>(IndicatorWidgetClass));
	IndicatorManager->AddIndicator(LockIndicator);
}

void ULeeTargetLockComponent::BroadcastLockMessage(bool bLocked) const
{
	const APawn* OwnerPawn = GetPawn<APawn>();
	if (!OwnerPawn)
	{
		return;
	}

	FLeeTargetLockMessage Message;
	Message.Instigator = const_cast<APawn*>(OwnerPawn);
	Message.Target = LockedTarget.Get();
	Message.bLocked = bLocked;

	UGameplayMessageSubsystem::Get(OwnerPawn->GetWorld()).BroadcastMessage(MyTags::Souls::Message_TargetLock, Message);
}

// [LockOn] 진단 로그 접두어 — "서버/클라 · 로컬 조종 여부 · Pawn 이름"
FString ULeeTargetLockComponent::GetNetDebugString() const
{
	const APawn* OwnerPawn = GetPawn<APawn>();
	const ENetMode NetMode = GetWorld() ? GetWorld()->GetNetMode() : NM_Standalone;
	const TCHAR* MachineText = (NetMode == NM_Client) ? TEXT("Client") : TEXT("Server");
	const bool bLocal = OwnerPawn && OwnerPawn->IsLocallyControlled();
	return FString::Printf(TEXT("[%s %s %s]"), MachineText, bLocal ? TEXT("Local") : TEXT("Remote"), *GetNameSafe(OwnerPawn));
}

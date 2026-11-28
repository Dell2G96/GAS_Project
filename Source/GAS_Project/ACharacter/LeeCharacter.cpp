// Fill out your copyright notice in the Description page of Project Settings.


#include "LeeCharacter.h"

#include "LeeCharacterMovementComponent.h"
#include "LeeHealthComponent.h"
#include "LeeHeroComponent.h"
#include "LeePawnExtensionComponent.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimInstance.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/WidgetComponent.h"
#include "GAS_Project/AUI/LeeReviveGaugeWidget.h"
#include "GAS_Project/LeeLogChannels.h"
#include "GAS_Project/MyTags.h"
#include "GAS_Project/AAbilitySystem/LeeAbilitySystemComponent.h"
#include "GAS_Project/ACamera/LeeCameraComponent.h"
#include "GAS_Project/AInput/LeeInputComponent.h"
#include "GAS_Project/APlayer/LeePlayerController.h"
#include "GAS_Project/APlayer/LeePlayerState.h"
#include "GAS_Project/ATeam/LeeTeamCreationComponent.h"
#include "GAS_Project/AInteraction/InteractionQuery.h"
#include "GAS_Project/APhysics/LeeCollisionChannels.h"
#include "GameFramework/GameStateBase.h"
#include "Net/UnrealNetwork.h"


static FName NAME_LeeCharacterCollisionProfile_Capsule(TEXT("LeePawnCapsule"));
static FName NAME_LeeCharacterCollisionProfile_Mesh(TEXT("LeePawnMesh"));


ALeeCharacter::ALeeCharacter(const FObjectInitializer& ObjectInitializer)
	:Super(ObjectInitializer.SetDefaultSubobjectClass<ULeeCharacterMovementComponent>(ACharacter::CharacterMovementComponentName))
{
	PrimaryActorTick.bCanEverTick = false;
	PrimaryActorTick.bStartWithTickEnabled = false;

	UCapsuleComponent* CapsuleComp = GetCapsuleComponent();
	check(CapsuleComp);
	CapsuleComp->InitCapsuleSize(40.0f, 90.0f);
	CapsuleComp->SetCollisionProfileName(NAME_LeeCharacterCollisionProfile_Capsule);
	// 26.11.02 추가 - 넉다운된 캐릭터를 상호작용 스캔(부활)이 찾을 수 있도록 Interaction 채널에 Overlap 응답
	CapsuleComp->SetCollisionResponseToChannel(Lee_TraceChannel_Interaction, ECR_Overlap);
	
	USkeletalMeshComponent* MeshComp = GetMesh();
	check(MeshComp);
	MeshComp->SetRelativeRotation(FRotator(0.0f, -90.0f, 0.0f));  // Rotate mesh to be X forward since it is exported as Y forward.
	MeshComp->SetCollisionProfileName(NAME_LeeCharacterCollisionProfile_Mesh);
	
	ULeeCharacterMovementComponent* LeeMoveComp = CastChecked<ULeeCharacterMovementComponent>(GetCharacterMovement());
	LeeMoveComp->GravityScale = 1.0f;
	LeeMoveComp->MaxAcceleration = 2400.0f;
	LeeMoveComp->BrakingFrictionFactor = 1.0f;
	LeeMoveComp->BrakingFriction = 6.0f;
	LeeMoveComp->GroundFriction = 8.0f;
	LeeMoveComp->BrakingDecelerationWalking = 1400.0f;
	LeeMoveComp->RotationRate = FRotator(0.0f, 720.0f, 0.0f);
	LeeMoveComp->bAllowPhysicsRotationDuringAnimRootMotion = false;
	LeeMoveComp->GetNavAgentPropertiesRef().bCanCrouch = true;
	LeeMoveComp->bCanWalkOffLedgesWhenCrouching = true;
	LeeMoveComp->SetCrouchedHalfHeight(65.0f);
	LeeMoveComp->bUseControllerDesiredRotation = true;
    LeeMoveComp->bOrientRotationToMovement = true;
	
	PawnExtComponent = CreateDefaultSubobject<ULeePawnExtensionComponent>(TEXT("PawnExtComponent"));
	{
		PawnExtComponent->OnAbilitySystemInitialized_RegistedAndCall(
			FSimpleMulticastDelegate::FDelegate::CreateUObject(this, &ThisClass::OnAbilitySystemInitialized));
		
		PawnExtComponent->OnAbilitySystemUnInitialized_Registed(FSimpleMulticastDelegate::FDelegate::CreateUObject(this,&ThisClass::OnAbilitySystemUnInitialized));
	}
	
	// 26.03.23 23:45 - InputComponentClass 주석 해제: Cast<ULeeInputComponent> 성공을 위해 필수
	

	// CameraComponent 생성
	{
		CameraComponent = CreateDefaultSubobject<ULeeCameraComponent>(TEXT("CameraComponent"));
		CameraComponent->SetRelativeLocation(FVector(-300.0f, 0.0f, 75.0f));
	}

	// HealthComponent 생성
	{
		HealthComponent = CreateDefaultSubobject<ULeeHealthComponent>(TEXT("HealthComponent"));
		HealthComponent->OnDeathStarted.AddDynamic(this,&ThisClass::OnDeathStarted);
		HealthComponent->OnDeathFinished.AddDynamic(this,&ThisClass::OnDeathFinished);
	}
}

void ALeeCharacter::PreInitializeComponents()
{
	Super::PreInitializeComponents();
}


void ALeeCharacter::BeginPlay()
{
	Super::BeginPlay();

	UWorld* World = GetWorld();

	const bool bRegisterWithSignificanceManager = !IsNetMode(NM_DedicatedServer);
	if (bRegisterWithSignificanceManager)
	{
		// if (ULeeSignificanceManager* SignificanceManager = USignificanceManager::Get<ULeeSignificanceManager>(World))
		// {
		// 	//@TODO: SignificanceManager->RegisterObject(this, (EFortSignificanceType)SignificanceType);
		// }
	}
}

void ALeeCharacter::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	Super::EndPlay(EndPlayReason);
}


void ALeeCharacter::Reset()
{
	DisableMovementAndCollision();

	K2_OnReset();

	UninitAndDestroy();

}

void ALeeCharacter::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME_CONDITION(ThisClass, ReplicatedAcceleration, COND_SimulatedOnly);
	DOREPLIFETIME(ThisClass, MyTeamID)
	DOREPLIFETIME(ThisClass, DownedDeathServerTime);
	DOREPLIFETIME(ThisClass, DownedPausedRemaining);
}

void ALeeCharacter::PreReplication(IRepChangedPropertyTracker& ChangedPropertyTracker)
{
	Super::PreReplication(ChangedPropertyTracker);

	if (UCharacterMovementComponent* MovementComponent = GetCharacterMovement())
	{
		// Compress Acceleration: XY components as direction + magnitude, Z component as direct value
		const double MaxAccel = MovementComponent->MaxAcceleration;
		const FVector CurrentAccel = MovementComponent->GetCurrentAcceleration();
		double AccelXYRadians, AccelXYMagnitude;
		FMath::CartesianToPolar(CurrentAccel.X, CurrentAccel.Y, AccelXYMagnitude, AccelXYRadians);

		ReplicatedAcceleration.AccelXYRadians   = FMath::FloorToInt((AccelXYRadians / TWO_PI) * 255.0);     // [0, 2PI] -> [0, 255]
		ReplicatedAcceleration.AccelXYMagnitude = FMath::FloorToInt((AccelXYMagnitude / MaxAccel) * 255.0);	// [0, MaxAccel] -> [0, 255]
		ReplicatedAcceleration.AccelZ           = FMath::FloorToInt((CurrentAccel.Z / MaxAccel) * 127.0);   // [-MaxAccel, MaxAccel] -> [-127, 127]
	}

}

void ALeeCharacter::NotifyControllerChanged()
{
	const FGenericTeamId OldTeamId = GetGenericTeamId();

	Super::NotifyControllerChanged();

	// Update our team ID based on the controller (Controller → PlayerState → GameState의 EnemyTeamId 순으로 조회)
	if (HasAuthority() && (GetController() != nullptr))
	{
		MyTeamID = ResolveTeamID();
		ConditionalBroadcastTeamChanged(this, OldTeamId, MyTeamID);
	}
}

ALeePlayerController* ALeeCharacter::GetLeePlayerController() const
{
	return Cast<ALeePlayerController>(GetController());
}


ALeePlayerState* ALeeCharacter::GetLeePlayerState() const
{
	return CastChecked<ALeePlayerState>(GetPlayerState(), ECastCheckedType::NullAllowed);
}



void ALeeCharacter::OnAbilitySystemInitialized()
{
	ULeeAbilitySystemComponent* LeeASC = Cast<ULeeAbilitySystemComponent>(GetAbilitySystemComponent());
	check(LeeASC);

	HealthComponent->InitializeWithAbilitySystem(LeeASC);
}

void ALeeCharacter::OnAbilitySystemUnInitialized()	
{
	HealthComponent->UninitializeAbilitySystem();
}


// Controller → 내 PlayerState → GameState의 EnemyTeamId 매핑 순서로 유효한(NoTeam 아닌) 팀 ID를 찾는다
FGenericTeamId ALeeCharacter::ResolveTeamID() const
{
	// 1순위: Controller가 유효한 팀 정보를 제공하면 사용
	if (const ILeeTeamAgentInterface* ControllerAsTeamProvider = Cast<ILeeTeamAgentInterface>(GetController()))
	{
		const FGenericTeamId ControllerTeamID = ControllerAsTeamProvider->GetGenericTeamId();
		if (ControllerTeamID != FGenericTeamId::NoTeam)
		{
			return ControllerTeamID;
		}
	}

	// 2순위: Controller가 팀을 안 주면(인터페이스가 없거나 NoTeam), 내 PlayerState(ALeePlayerState 등)에서 조회
	if (const ILeeTeamAgentInterface* PlayerStateAsTeamProvider = Cast<ILeeTeamAgentInterface>(GetPlayerState()))
	{
		const FGenericTeamId PlayerStateTeamID = PlayerStateAsTeamProvider->GetGenericTeamId();
		if (PlayerStateTeamID != FGenericTeamId::NoTeam)
		{
			return PlayerStateTeamID;
		}
	}

	// 3순위: 그래도 없으면(PlayerState 없이 일반 AI가 조종하는 Enemy) GameState의 LeeTeamCreationComponent에서 Enemy 클래스별 팀 ID를 조회
	if (HasAuthority())
	{
		return IntegerToGenericTeamId(ResolveEnemyTeamIdFromGameState());
	}

	return FGenericTeamId::NoTeam;
}

void ALeeCharacter::PossessedBy(AController* NewController)
{
	const FGenericTeamId OldTeamID = MyTeamID;

	Super::PossessedBy(NewController);

	PawnExtComponent->HandleControllerChanged();

	// 이후 Controller의 팀이 바뀌는 것도 계속 수신 대기
	if (ILeeTeamAgentInterface* ControllerAsTeamProvider = Cast<ILeeTeamAgentInterface>(NewController))
	{
		ControllerAsTeamProvider->GetTeamChangedDelegateChecked().AddDynamic(this, &ThisClass::OnControllerChangedTeam);
	}

	MyTeamID = ResolveTeamID();

	

	ConditionalBroadcastTeamChanged(this, OldTeamID, MyTeamID);
}

// PlayerState/Controller가 팀 정보를 안 주는 Enemy를 위해, GameState의 LeeTeamCreationComponent에 등록된 클래스별 팀 ID를 조회
int32 ALeeCharacter::ResolveEnemyTeamIdFromGameState() const
{
	const AGameStateBase* GameState = GetWorld() ? GetWorld()->GetGameState() : nullptr;
	const ULeeTeamCreationComponent* TeamCreationComponent = GameState ? GameState->FindComponentByClass<ULeeTeamCreationComponent>() : nullptr;

	return TeamCreationComponent ? TeamCreationComponent->ResolveEnemyTeamId(GetClass()) : GenericTeamIdToInteger(FGenericTeamId::NoTeam);
}


void ALeeCharacter::UnPossessed()
{
	AController* const OldController = GetController();

	// Stop listening for changes from the old controller
	const FGenericTeamId OldTeamID = MyTeamID;
	if (ILeeTeamAgentInterface* ControllerAsTeamProvider = Cast<ILeeTeamAgentInterface>(OldController))
	{
		ControllerAsTeamProvider->GetTeamChangedDelegateChecked().RemoveAll(this);
	}

	Super::UnPossessed();

	PawnExtComponent->HandleControllerChanged();

	// Determine what the new team ID should be afterwards
	MyTeamID = DetermineNewTeamAfterPossessionEnds(OldTeamID);
	ConditionalBroadcastTeamChanged(this, OldTeamID, MyTeamID);
}

void ALeeCharacter::OnRep_Controller()
{
	Super::OnRep_Controller();

	PawnExtComponent->HandleControllerChanged();
}

void ALeeCharacter::OnRep_PlayerState()
{
	Super::OnRep_PlayerState();

	PawnExtComponent->HandlePlayerStateReplicated();
}

void ALeeCharacter::SetupPlayerInputComponent(UInputComponent* PlayerInputComponent)
{
	Super::SetupPlayerInputComponent(PlayerInputComponent);

	PawnExtComponent->SetupPlayerInputComponent();

	// 26.03.23 23:45 - InitState가 이미 DataInitialized에 도달했지만
	// Pawn->InputComponent가 null이어서 InitializePlayerInput이 호출되지 못한 경우의 보완 처리
	if (ULeeHeroComponent* HeroComp = ULeeHeroComponent::FindHeroComponent(this))
	{
		// 26.11.01 수정 - DataInitialized 도달 전이면 HandleChangeInitState가 처리한다
		// (원격 클라이언트는 PlayerState보다 이 함수가 먼저 와서 InitializePlayerInput이 두 번 호출되던 문제)
		if (!HeroComp->GetReadyToBindInputs() && HeroComp->HasReachedInitState(MyTags::InitState::DataInitialized))
		{
			HeroComp->InitializePlayerInput(PlayerInputComponent);
		}
	}
}



void ALeeCharacter::InitializeGameplayTags()
{
	// Clear tags that may be lingering on the ability system from the previous pawn.
	if (ULeeAbilitySystemComponent* LeeASC = GetLeeAbilitySystemComponent())
	{
		for (const TPair<uint8, FGameplayTag>& TagMapping : MyTags::MovementModeTagMap)
		{
			if (TagMapping.Value.IsValid())
			{
				LeeASC->SetLooseGameplayTagCount(TagMapping.Value, 0);
			}
		}

		for (const TPair<uint8, FGameplayTag>& TagMapping : MyTags::CustomMovementModeTagMap
			)
		{
			if (TagMapping.Value.IsValid())
			{
				LeeASC->SetLooseGameplayTagCount(TagMapping.Value, 0);
			}
		}

		ULeeCharacterMovementComponent* LeeMoveComp = CastChecked<ULeeCharacterMovementComponent>(GetCharacterMovement());
		SetMovementModeTag(LeeMoveComp->MovementMode, LeeMoveComp->CustomMovementMode, true);
	}
}

void ALeeCharacter::GetOwnedGameplayTags(FGameplayTagContainer& TagContainer) const
{
	if (const ULeeAbilitySystemComponent* LeeASC = GetLeeAbilitySystemComponent())
	{
		LeeASC->GetOwnedGameplayTags(TagContainer);
	}
}

bool ALeeCharacter::HasMatchingGameplayTag(FGameplayTag TagToCheck) const
{
	if (const ULeeAbilitySystemComponent* LeeASC = GetLeeAbilitySystemComponent())
	{
		return LeeASC->HasMatchingGameplayTag(TagToCheck);
	}

	return false;
}


bool ALeeCharacter::HasAllMatchingGameplayTags(const FGameplayTagContainer& TagContainer) const
{
	if (const ULeeAbilitySystemComponent* LeeASC = GetLeeAbilitySystemComponent())
	{
		return LeeASC->HasAllMatchingGameplayTags(TagContainer);
	}

	return false;
}

bool ALeeCharacter::HasAnyMatchingGameplayTags(const FGameplayTagContainer& TagContainer) const
{
	if (const ULeeAbilitySystemComponent* LeeASC = GetLeeAbilitySystemComponent())
	{
		return LeeASC->HasAnyMatchingGameplayTags(TagContainer);
	}

	return false;
}

void ALeeCharacter::FellOutOfWorld(const class UDamageType& dmgType)
{
	HealthComponent->DamageSelfDestruct(/*bFellOutOfWorld=*/ true);
}


class ULeeAbilitySystemComponent* ALeeCharacter::GetLeeAbilitySystemComponent() const
{
	return Cast<ULeeAbilitySystemComponent>(GetAbilitySystemComponent());
}


UAbilitySystemComponent* ALeeCharacter::GetAbilitySystemComponent() const
{
	return PawnExtComponent->GetLeeAbilitySystemComponent();
}

// DeathMontages 중 하나를 랜덤 선택 (서버에서 한 번만 골라 사망 이벤트에 실어 보낸다)
UAnimMontage* ALeeCharacter::GetRandomDeathMontage() const
{
	if (DeathMontages.IsEmpty())
	{
		return nullptr;
	}
	return DeathMontages[FMath::RandRange(0, DeathMontages.Num() - 1)];
}

// 26.11.02 추가 - 내가 넉다운 상태이고, 요청자가 서 있는 아군 캐릭터일 때만 부활 옵션을 준다
void ALeeCharacter::GatherInteractionOptions(const FInteractionQuery& InteractQuery, FInteractionOptionBuilder& OptionBuilder)
{
	if (!HasMatchingGameplayTag(MyTags::Souls::Status_Downed))
	{
		return;
	}

	const ALeeCharacter* Requester = Cast<ALeeCharacter>(InteractQuery.RequestingAvatar.Get());
	if (!Requester || Requester == this
		|| Requester->HasMatchingGameplayTag(MyTags::Souls::Status_Downed)
		|| Requester->HasMatchingGameplayTag(MyTags::Souls::Status_Death_Dying))
	{
		return;
	}

	if (GetTeamAttitudeTowards(*Requester) != ETeamAttitude::Friendly)
	{
		return;
	}

	// 26.11.06 추가 - "대상 이름 + 부활 + 사망까지 남은 초" 문구. 초나 이름이 바뀔 때만 새로 만든다
	const int32 Seconds = FMath::CeilToInt(GetDownedRemainingTime());
	const FString Name = GetPlayerState() ? GetPlayerState()->GetPlayerName() : GetName();
	if (Seconds != CachedReviveSeconds || Name != CachedReviveName || CachedReviveInteractionText.IsEmpty())
	{
		FFormatNamedArguments Args;
		Args.Add(TEXT("Name"), FText::FromString(Name));
		Args.Add(TEXT("Action"), ReviveInteractionOption.Text);
		Args.Add(TEXT("Seconds"), Seconds);
		CachedReviveInteractionText = FText::Format(ReviveInteractionFormat, Args);
		CachedReviveSeconds = Seconds;
		CachedReviveName = Name;
	}

	FInteractionOption Option = ReviveInteractionOption;
	Option.Text = CachedReviveInteractionText;
	OptionBuilder.AddInteractionOption(Option);
}

// 26.11.06 추가 - [서버] 사망 카운트다운 시작: 타이머를 걸고 사망 예정 서버 시간을 복제한다
void ALeeCharacter::StartDownedCountdown(float Duration)
{
	if (!HasAuthority())
	{
		return;
	}

	ActiveReviverCount = 0;
	DownedPausedRemaining = -1.0f;
	GetWorldTimerManager().SetTimer(DownedCountdownHandle, this, &ThisClass::HandleDownedCountdownExpired, Duration, false);

	const AGameStateBase* GameState = GetWorld()->GetGameState();
	DownedDeathServerTime = (GameState ? GameState->GetServerWorldTimeSeconds() : GetWorld()->GetTimeSeconds()) + Duration;
}

// 26.11.06 추가 - [서버] 카운트다운 정지·초기화
void ALeeCharacter::StopDownedCountdown()
{
	GetWorldTimerManager().ClearTimer(DownedCountdownHandle);
	ActiveReviverCount = 0;
	DownedDeathServerTime = -1.0f;
	DownedPausedRemaining = -1.0f;
}

// 26.11.06 추가 - [서버] 첫 번째 부활자가 붙으면 타이머를 멈추고 남은 시간을 복제한다
void ALeeCharacter::AddReviver()
{
	// 카운트다운이 없으면(넉다운 아님) 무시. 이미 멈춰 있으면(다른 부활자) 인원 수만 늘린다
	if (!HasAuthority() || !GetWorldTimerManager().TimerExists(DownedCountdownHandle))
	{
		return;
	}

	if (++ActiveReviverCount == 1)
	{
		DownedPausedRemaining = GetWorldTimerManager().GetTimerRemaining(DownedCountdownHandle);
		GetWorldTimerManager().PauseTimer(DownedCountdownHandle);
	}
}

// 26.11.06 추가 - [서버] 마지막 부활자가 떨어지면 멈춘 시간부터 다시 진행한다
void ALeeCharacter::RemoveReviver()
{
	if (!HasAuthority() || ActiveReviverCount <= 0)
	{
		return;
	}

	if (--ActiveReviverCount == 0 && GetWorldTimerManager().TimerExists(DownedCountdownHandle))
	{
		GetWorldTimerManager().UnPauseTimer(DownedCountdownHandle);

		const AGameStateBase* GameState = GetWorld()->GetGameState();
		const float Now = GameState ? GameState->GetServerWorldTimeSeconds() : GetWorld()->GetTimeSeconds();
		DownedDeathServerTime = Now + GetWorldTimerManager().GetTimerRemaining(DownedCountdownHandle);
		DownedPausedRemaining = -1.0f;
	}
}

// 26.11.06 추가 - 사망까지 남은 시간: 멈춰 있으면 멈춘 값, 진행 중이면 (사망 예정 시간 - 현재 서버 시간)
float ALeeCharacter::GetDownedRemainingTime() const
{
	if (DownedPausedRemaining >= 0.0f)
	{
		return DownedPausedRemaining;
	}
	if (DownedDeathServerTime < 0.0f)
	{
		return 0.0f;
	}

	const AGameStateBase* GameState = GetWorld() ? GetWorld()->GetGameState() : nullptr;
	const float Now = GameState ? GameState->GetServerWorldTimeSeconds() : (GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0f);
	return FMath::Max(0.0f, DownedDeathServerTime - Now);
}

// 26.11.06 추가 - [서버] 카운트다운 만료 → 구독자(GA_Downed)에게 알림
void ALeeCharacter::HandleDownedCountdownExpired()
{
	DownedDeathServerTime = -1.0f;
	DownedPausedRemaining = -1.0f;
	OnDownedCountdownExpired.Broadcast();
}

// 26.11.04 추가 - 가슴 소켓에 WidgetComponent를 (없으면 만들어) 붙이고 부활 게이지를 Duration초 동안 채운다
void ALeeCharacter::ShowReviveGauge(float Duration)
{
	if (!ReviveGaugeWidgetClass)
	{
		return;
	}

	if (!ReviveGaugeComponent)
	{
		ReviveGaugeComponent = NewObject<UWidgetComponent>(this, TEXT("ReviveGaugeComponent"));
		ReviveGaugeComponent->SetupAttachment(GetMesh(), ReviveGaugeSocket);
		ReviveGaugeComponent->SetWidgetSpace(EWidgetSpace::Screen);	// 화면 공간: 카메라 방향과 상관없이 항상 정면으로 보인다
		ReviveGaugeComponent->SetDrawAtDesiredSize(true);
		ReviveGaugeComponent->SetWidgetClass(ReviveGaugeWidgetClass);
		ReviveGaugeComponent->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		ReviveGaugeComponent->RegisterComponent();
		ReviveGaugeComponent->InitWidget();	// 위젯 인스턴스를 바로 만들어 아래 StartProgress가 동작하게 한다
	}

	UE_LOG(LogLee, Log, TEXT("[ReviveGauge] Show %s Duration=%.1f"), *GetName(), Duration);
	ReviveGaugeComponent->SetVisibility(true);
	if (ULeeReviveGaugeWidget* GaugeWidget = Cast<ULeeReviveGaugeWidget>(ReviveGaugeComponent->GetUserWidgetObject()))
	{
		GaugeWidget->StartProgress(Duration, this);
	}
}

// 26.11.04 추가 - 부활 게이지 숨김
void ALeeCharacter::HideReviveGauge()
{
	if (ReviveGaugeComponent)
	{
		UE_LOG(LogLee, Log, TEXT("[ReviveGauge] Hide %s"), *GetName());
		ReviveGaugeComponent->SetVisibility(false);
	}
}

void ALeeCharacter::OnDeathStarted(AActor* OwningActor)
{
	DisableMovementAndCollision();
}

void ALeeCharacter::OnDeathFinished(AActor* OwningActor)
{
	GetWorld()->GetTimerManager().SetTimerForNextTick(this, &ThisClass::DestroyDueToDeath);
}

// 서버 → 모든 머신: 사망 페이드 연출 BP 이벤트 실행 (파괴는 서버의 FinishDeath가 담당)
void ALeeCharacter::MulticastStartDeathFade_Implementation(float FadeDuration)
{
	K2_OnDeathFadeStarted(FadeDuration);
}

// 26.11.29 추가 - 서버 → 모든 머신: 메시를 래그돌로 전환 (공중이면 떨어지고, 누워 있으면 그 자리에서 힘이 풀린다).
// 피직스 에셋이 없으면 아무것도 하지 않는다. 각 화면이 따로 계산하므로 시체 위치는 화면마다 조금 다를 수 있다 (곧 디졸브로 사라짐)
void ALeeCharacter::MulticastStartRagdoll_Implementation()
{
	USkeletalMeshComponent* MeshComp = GetMesh();
	if (!MeshComp || !MeshComp->GetPhysicsAsset())
	{
		UE_LOG(LogLee, Warning, TEXT("[Ragdoll] %s 메시에 피직스 에셋이 없어 래그돌을 켜지 않습니다."), *GetName());
		return;
	}

	// 재생 중인 몽타주(공중 피격·기상 등)를 멈추고 물리로 넘긴다
	if (UAnimInstance* AnimInstance = MeshComp->GetAnimInstance())
	{
		AnimInstance->StopAllMontages(0.0f);
	}

	MeshComp->SetCollisionProfileName(TEXT("Ragdoll"));
	MeshComp->SetAllBodiesSimulatePhysics(true);
	MeshComp->SetSimulatePhysics(true);
	MeshComp->WakeAllRigidBodies();
	MeshComp->bBlendPhysics = true;

	// 26.11.29 추가 - 캡슐 충돌·이동도 모든 머신에서 끈다. 사망 처리(OnDeathStarted)는 서버에서만 캡슐을 꺼서,
	// 게스트 화면에는 메시만 떨어지고 보이지 않는 캡슐이 공중 사망 위치에 디졸브 끝까지 남았다 (서버에서는 두 번째 호출이라 영향 없음)
	DisableMovementAndCollision();
}

void ALeeCharacter::DisableMovementAndCollision()
{
	if (GetController())
	{
		GetController()->SetIgnoreMoveInput(true);
	}

	UCapsuleComponent* CapsuleComp = GetCapsuleComponent();
	check(CapsuleComp);
	CapsuleComp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	CapsuleComp->SetCollisionResponseToAllChannels(ECR_Ignore);

	ULeeCharacterMovementComponent* LeeMoveComp = CastChecked<ULeeCharacterMovementComponent>(GetCharacterMovement());
	LeeMoveComp->StopMovementImmediately();
	LeeMoveComp->DisableMovement();
}

// 사망 완료 정리: BP OnDeathFinished(인벤토리 정리 등) 실행 후 숨김·파괴. 두 번째 호출은 무시한다
void ALeeCharacter::DestroyDueToDeath()
{
	// 26.11.03 추가 - 리셋에서 직접 호출한 뒤 OnDeathFinished의 다음 틱 타이머로 다시 들어오면
	// Controller가 이미 떨어져 BP ClearInventory가 GetController(None)를 읽으므로 한 번만 실행한다
	if (bDeathCleanupDone)
	{
		return;
	}
	bDeathCleanupDone = true;

	K2_OnDeathFinished();

	UninitAndDestroy();
}


void ALeeCharacter::UninitAndDestroy()
{
	if (GetLocalRole() == ROLE_Authority)
	{
		DetachFromControllerPendingDestroy();
		SetLifeSpan(0.1f);
	}

	// Uninitialize the ASC if we're still the avatar actor (otherwise another pawn already did it when they became the avatar actor)
	if (ULeeAbilitySystemComponent* LeeASC = GetLeeAbilitySystemComponent())
	{
		if (LeeASC->GetAvatarActor() == this)
		{
			PawnExtComponent->UnInitializeAbilitySystem();
		}
	}

	SetActorHiddenInGame(true);
}


void ALeeCharacter::OnMovementModeChanged(EMovementMode PrevMovementMode, uint8 PreviousCustomMode)
{
	Super::OnMovementModeChanged(PrevMovementMode, PreviousCustomMode);

	ULeeCharacterMovementComponent* LeeMoveComp = CastChecked<ULeeCharacterMovementComponent>(GetCharacterMovement());

	SetMovementModeTag(PrevMovementMode, PreviousCustomMode, false);
	SetMovementModeTag(LeeMoveComp->MovementMode, LeeMoveComp->CustomMovementMode, true);
}

void ALeeCharacter::SetMovementModeTag(EMovementMode MovementMode, uint8 CustomMovementMode, bool bTagEnabled)
{
	if (ULeeAbilitySystemComponent* LeeASC = GetLeeAbilitySystemComponent())
	{
		const FGameplayTag* MovementModeTag = nullptr;
		if (MovementMode == MOVE_Custom)
		{
			MovementModeTag = MyTags::CustomMovementModeTagMap.Find(CustomMovementMode);
		}
		else
		{
			MovementModeTag = MyTags::MovementModeTagMap.Find(MovementMode);
		}

		if (MovementModeTag && MovementModeTag->IsValid())
		{
			LeeASC->SetLooseGameplayTagCount(*MovementModeTag, (bTagEnabled ? 1 : 0));
		}
	}
}

void ALeeCharacter::ToggleCrouch()
{
	const ULeeCharacterMovementComponent* LeeMoveComp = CastChecked<ULeeCharacterMovementComponent>(GetCharacterMovement());

	if (IsCrouched() || LeeMoveComp->bWantsToCrouch)
	{
		UnCrouch();
	}
	else if (LeeMoveComp->IsMovingOnGround())
	{
		Crouch();
	}
}

void ALeeCharacter::OnStartCrouch(float HalfHeightAdjust, float ScaledHalfHeightAdjust)
{
	if (ULeeAbilitySystemComponent* LeeASC = GetLeeAbilitySystemComponent())
	{
		LeeASC->SetLooseGameplayTagCount(MyTags::Lyra::Status_Crouching, 1);
	}


	Super::OnStartCrouch(HalfHeightAdjust, ScaledHalfHeightAdjust);
}

void ALeeCharacter::OnEndCrouch(float HalfHeightAdjust, float ScaledHalfHeightAdjust)
{
	if (ULeeAbilitySystemComponent* LeeASC = GetLeeAbilitySystemComponent())
	{
		LeeASC->SetLooseGameplayTagCount(MyTags::Lyra::Status_Crouching, 0);
	}

	Super::OnEndCrouch(HalfHeightAdjust, ScaledHalfHeightAdjust);
}

bool ALeeCharacter::CanJumpInternal_Implementation() const
{
	// same as ACharacter's implementation but without the crouch check
	return JumpIsAllowedInternal();
}

void ALeeCharacter::OnRep_ReplicatedAcceleration()
{
	if (ULeeCharacterMovementComponent* LeeMovementComponent = Cast<ULeeCharacterMovementComponent>(GetCharacterMovement()))
	{
		// Decompress Acceleration
		const double MaxAccel         = LeeMovementComponent->MaxAcceleration;
		const double AccelXYMagnitude = double(ReplicatedAcceleration.AccelXYMagnitude) * MaxAccel / 255.0; // [0, 255] -> [0, MaxAccel]
		const double AccelXYRadians   = double(ReplicatedAcceleration.AccelXYRadians) * TWO_PI / 255.0;     // [0, 255] -> [0, 2PI]

		FVector UnpackedAcceleration(FVector::ZeroVector);
		FMath::PolarToCartesian(AccelXYMagnitude, AccelXYRadians, UnpackedAcceleration.X, UnpackedAcceleration.Y);
		UnpackedAcceleration.Z = double(ReplicatedAcceleration.AccelZ) * MaxAccel / 127.0; // [-127, 127] -> [-MaxAccel, MaxAccel]

		LeeMovementComponent->SetReplicatedAcceleration(UnpackedAcceleration);
	}
}

void ALeeCharacter::SetGenericTeamId(const FGenericTeamId& NewTeamID)
{
	if (GetController() == nullptr)
	{
		if (HasAuthority())
		{
			const FGenericTeamId OldTeamID = MyTeamID;
			MyTeamID = NewTeamID;
			ConditionalBroadcastTeamChanged(this, OldTeamID, MyTeamID);
		}
		else
		{
			UE_LOG(LogLee, Error, TEXT("You can't set the team ID on a character (%s) except on the authority"), *GetPathNameSafe(this));
		}
	}
	else
	{
		UE_LOG(LogLee, Error, TEXT("You can't set the team ID on a possessed character (%s); it's driven by the associated controller"), *GetPathNameSafe(this));
	}
}

FGenericTeamId ALeeCharacter::GetGenericTeamId() const
{
	return MyTeamID;
}

ETeamAttitude::Type ALeeCharacter::GetTeamAttitudeTowards(const AActor& Other) const
{
	// 1순위: 내 Controller(LeePlayerBotController 등)에게 판정 위임
	if (const IGenericTeamAgentInterface* ControllerTeam = Cast<IGenericTeamAgentInterface>(GetController()))
	{
		return ControllerTeam->GetTeamAttitudeTowards(Other);
	}

	// 2순위: Controller 없을 때 — 상대방 팀 ID 직접 비교
	FGenericTeamId OtherTeamId = FGenericTeamId::NoTeam;

	// 상대가 Pawn이면 Controller 또는 PlayerState에서 팀 ID 조회
	if (const APawn* OtherPawn = Cast<APawn>(&Other))
	{
		if (const IGenericTeamAgentInterface* OtherController = Cast<IGenericTeamAgentInterface>(OtherPawn->GetController()))
		{
			OtherTeamId = OtherController->GetGenericTeamId();
		}
		else if (const ILeeTeamAgentInterface* OtherPS = Cast<ILeeTeamAgentInterface>(OtherPawn->GetPlayerState()))
		{
			OtherTeamId = OtherPS->GetGenericTeamId();
		}
	}
	else if (const IGenericTeamAgentInterface* OtherTeamAgent = Cast<IGenericTeamAgentInterface>(&Other))
	{
		OtherTeamId = OtherTeamAgent->GetGenericTeamId();
	}

	

	if (OtherTeamId == FGenericTeamId::NoTeam || MyTeamID == FGenericTeamId::NoTeam)
	{
		return ETeamAttitude::Neutral;
	}

	return (MyTeamID == OtherTeamId) ? ETeamAttitude::Friendly : ETeamAttitude::Hostile;
}


FOnLeeTeamIndexChangedDelegate* ALeeCharacter::GetOnTeamIndexChangedDelegate()
{
	return &OnTeamChangedDelegate;
}


void ALeeCharacter::OnControllerChangedTeam(UObject* TeamAgent, int32 OldTeam, int32 NewTeam)
{
	const FGenericTeamId MyOldTeamID = MyTeamID;
	MyTeamID = IntegerToGenericTeamId(NewTeam);
	ConditionalBroadcastTeamChanged(this, MyOldTeamID, MyTeamID);
}

void ALeeCharacter::OnRep_MyTeamID(FGenericTeamId OldTeamID)
{
	ConditionalBroadcastTeamChanged(this, OldTeamID, MyTeamID);
}

bool ALeeCharacter::UpdateSharedReplication()
{
	if (GetLocalRole() == ROLE_Authority)
	{
		FSharedRepMovement SharedMovement;
		if (SharedMovement.FillForCharacter(this))
		{
			// Only call FastSharedReplication if data has changed since the last frame.
			// Skipping this call will cause replication to reuse the same bunch that we previously
			// produced, but not send it to clients that already received. (But a new client who has not received
			// it, will get it this frame)
			if (!SharedMovement.Equals(LastSharedReplication, this))
			{
				LastSharedReplication = SharedMovement;
				SetReplicatedMovementMode(SharedMovement.RepMovementMode);

				FastSharedReplication(SharedMovement);
			}
			return true;
		}
	}

	// We cannot fastrep right now. Don't send anything.
	return false;
}

void ALeeCharacter::FastSharedReplication_Implementation(const FSharedRepMovement& SharedRepMovement)
{
	if (GetWorld()->IsPlayingReplay())
	{
		return;
	}

	// Timestamp is checked to reject old moves.
	if (GetLocalRole() == ROLE_SimulatedProxy)
	{
		// Timestamp
		SetReplicatedServerLastTransformUpdateTimeStamp(SharedRepMovement.RepTimeStamp);

		// Movement mode
		if (GetReplicatedMovementMode() != SharedRepMovement.RepMovementMode)
		{
			SetReplicatedMovementMode(SharedRepMovement.RepMovementMode);
			GetCharacterMovement()->bNetworkMovementModeChanged = true;
			GetCharacterMovement()->bNetworkUpdateReceived = true;
		}

		// Location, Rotation, Velocity, etc.
		FRepMovement& MutableRepMovement = GetReplicatedMovement_Mutable();
		MutableRepMovement = SharedRepMovement.RepMovement;

		// This also sets LastRepMovement
		OnRep_ReplicatedMovement();

		// Jump force
		SetProxyIsJumpForceApplied(SharedRepMovement.bProxyIsJumpForceApplied);

		// Crouch
		if (IsCrouched() != SharedRepMovement.bIsCrouched)
		{
			SetIsCrouched(SharedRepMovement.bIsCrouched);
			OnRep_IsCrouched();
		}
	}
}

FSharedRepMovement::FSharedRepMovement()
{
	RepMovement.LocationQuantizationLevel = EVectorQuantization::RoundTwoDecimals;
}

bool FSharedRepMovement::FillForCharacter(ACharacter* Character)
{
	if (USceneComponent* PawnRootComponent = Character->GetRootComponent())
	{
		UCharacterMovementComponent* CharacterMovement = Character->GetCharacterMovement();

		RepMovement.Location = FRepMovement::RebaseOntoZeroOrigin(PawnRootComponent->GetComponentLocation(), Character);
		RepMovement.Rotation = PawnRootComponent->GetComponentRotation();
		RepMovement.LinearVelocity = CharacterMovement->Velocity;
		RepMovementMode = CharacterMovement->PackNetworkMovementMode();
		bProxyIsJumpForceApplied = Character->GetProxyIsJumpForceApplied() || (Character->JumpForceTimeRemaining > 0.0f);
		bIsCrouched = Character->IsCrouched();

		// Timestamp is sent as zero if unused
		if ((CharacterMovement->NetworkSmoothingMode == ENetworkSmoothingMode::Linear) || CharacterMovement->bNetworkAlwaysReplicateTransformUpdateTimestamp)
		{
			RepTimeStamp = CharacterMovement->GetServerLastTransformUpdateTimeStamp();
		}
		else
		{
			RepTimeStamp = 0.f;
		}

		return true;
	}
	return false;
}

bool FSharedRepMovement::Equals(const FSharedRepMovement& Other, ACharacter* Character) const
{
	if (RepMovement.Location != Other.RepMovement.Location)
	{
		return false;
	}

	if (RepMovement.Rotation != Other.RepMovement.Rotation)
	{
		return false;
	}

	if (RepMovement.LinearVelocity != Other.RepMovement.LinearVelocity)
	{
		return false;
	}

	if (RepMovementMode != Other.RepMovementMode)
	{
		return false;
	}

	if (bProxyIsJumpForceApplied != Other.bProxyIsJumpForceApplied)
	{
		return false;
	}

	if (bIsCrouched != Other.bIsCrouched)
	{
		return false;
	}

	return true;
}

bool FSharedRepMovement::NetSerialize(FArchive& Ar, class UPackageMap* Map, bool& bOutSuccess)
{
	bOutSuccess = true;
	RepMovement.NetSerialize(Ar, Map, bOutSuccess);
	Ar << RepMovementMode;
	Ar << bProxyIsJumpForceApplied;
	Ar << bIsCrouched;

	// Timestamp, if non-zero.
	uint8 bHasTimeStamp = (RepTimeStamp != 0.f);
	Ar.SerializeBits(&bHasTimeStamp, 1);
	if (bHasTimeStamp)
	{
		Ar << RepTimeStamp;
	}
	else
	{
		RepTimeStamp = 0.f;
	}

	return true;
}


#include "LeeFPGaugeWidget.h"

#include "Components/PanelWidget.h"
#include "Components/ProgressBar.h"
#include "GameFramework/PlayerController.h"
#include "GAS_Project/ACharacter/LeeHealthComponent.h"

// 위젯 생성 시 Pawn 변경(리스폰)을 구독하고, 현재 Pawn에 바로 바인딩
void ULeeFPGaugeWidget::NativeConstruct()
{
	Super::NativeConstruct();

	if (APlayerController* PlayerController = GetOwningPlayer())
	{
		PlayerController->OnPossessedPawnChanged.AddUniqueDynamic(this, &ThisClass::HandlePossessedPawnChanged);
		BindToPawn(PlayerController->GetPawn());
	}
}

// 위젯 제거 시 모든 델리게이트 바인딩 해제
void ULeeFPGaugeWidget::NativeDestruct()
{
	if (APlayerController* PlayerController = GetOwningPlayer())
	{
		PlayerController->OnPossessedPawnChanged.RemoveDynamic(this, &ThisClass::HandlePossessedPawnChanged);
	}
	UnbindFromHealthComponent();

	Super::NativeDestruct();
}

// 새 Pawn에 빙의(리스폰)하면 새로운 HealthComponent로 다시 바인딩
void ULeeFPGaugeWidget::HandlePossessedPawnChanged(APawn* OldPawn, APawn* NewPawn)
{
	BindToPawn(NewPawn);
}

// Pawn의 HealthComponent를 찾아 FP 변경 이벤트를 구독하고 현재 값으로 갱신
void ULeeFPGaugeWidget::BindToPawn(APawn* Pawn)
{
	UnbindFromHealthComponent();

	ULeeHealthComponent* HealthComponent = ULeeHealthComponent::FindHealthComponent(Pawn);
	if (!HealthComponent)
	{
		RefreshOrbs(0.0f);
		return;
	}

	HealthComponent->OnFPChanged.AddUniqueDynamic(this, &ThisClass::HandleFPChanged);
	BoundHealthComponent = HealthComponent;

	// ASC 초기화 전이면 0이 나오지만, InitializeWithAbilitySystem이 초기값을 한 번 브로드캐스트해 준다
	RefreshOrbs(HealthComponent->GetFP());
}

// 이전 HealthComponent 구독 해제
void ULeeFPGaugeWidget::UnbindFromHealthComponent()
{
	if (ULeeHealthComponent* HealthComponent = BoundHealthComponent.Get())
	{
		HealthComponent->OnFPChanged.RemoveDynamic(this, &ThisClass::HandleFPChanged);
	}
	BoundHealthComponent.Reset();
}

// FP 변경 수신 (퍼펙트 성공 / 스킬 사용 / 복원) → 구슬 갱신 + BP 연출 이벤트
void ULeeFPGaugeWidget::HandleFPChanged(ULeeHealthComponent* HealthComponent, float OldValue, float NewValue, AActor* Instigator)
{
	RefreshOrbs(NewValue);
	OnFPUpdated(OldValue, NewValue);
}

// i번째 구슬 채움 = (FP - i × PointsPerOrb) ÷ PointsPerOrb 를 0~1로 제한
void ULeeFPGaugeWidget::RefreshOrbs(float FP)
{
	if (!Box_Orbs)
	{
		return;
	}

	int32 OrbIndex = 0;
	for (UWidget* Child : Box_Orbs->GetAllChildren())
	{
		if (UProgressBar* Orb = Cast<UProgressBar>(Child))
		{
			const float Fill = (FP - OrbIndex * PointsPerOrb) / PointsPerOrb;
			Orb->SetPercent(FMath::Clamp(Fill, 0.0f, 1.0f));
			++OrbIndex;
		}
	}
}

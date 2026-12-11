#pragma once

#include "CoreMinimal.h"
#include "CommonUserWidget.h"
#include "LeeFPGaugeWidget.generated.h"

class UPanelWidget;
class ULeeHealthComponent;

// 26.12.11 추가 - FP 구슬 게이지 HUD. Box_Orbs 안의 진행 바(구슬)들을 앞에서부터 PointsPerOrb점씩 채운다.
// 구슬 수·모양은 BP에서 Box_Orbs에 UProgressBar를 넣어 정한다 (기본 3개 = 최대 FP 30).
UCLASS(Abstract, Blueprintable)
class GAS_PROJECT_API ULeeFPGaugeWidget : public UCommonUserWidget
{
	GENERATED_BODY()

public:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

protected:
	/** FP가 바뀌었을 때 BP 연출용 (구슬이 꽉 찼을 때 반짝임 등) */
	UFUNCTION(BlueprintImplementableEvent, Category = "Lee|FP")
	void OnFPUpdated(float OldFP, float NewFP);

private:
	UFUNCTION()
	void HandlePossessedPawnChanged(APawn* OldPawn, APawn* NewPawn);

	UFUNCTION()
	void HandleFPChanged(ULeeHealthComponent* HealthComponent, float OldValue, float NewValue, AActor* Instigator);

	void BindToPawn(APawn* Pawn);
	void UnbindFromHealthComponent();
	void RefreshOrbs(float FP);

protected:
	/** 구슬(UProgressBar)들을 담는 패널. 진행 바가 아닌 자식은 건너뛴다 */
	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UPanelWidget> Box_Orbs;

	/** 구슬 1개를 채우는 FP 점수 (스킬 비용 1칸과 같게 둔다) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Lee|FP", meta = (ClampMin = "1.0"))
	float PointsPerOrb = 10.0f;

private:
	// 현재 바인딩 중인 HealthComponent (리스폰 시 교체)
	TWeakObjectPtr<ULeeHealthComponent> BoundHealthComponent;
};

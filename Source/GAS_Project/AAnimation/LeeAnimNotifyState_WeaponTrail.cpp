// 26.12.04 신규 - 장착 무기의 칼날을 따라 검 트레일 나이아가라를 켜는 노티파이 스테이트

#include "LeeAnimNotifyState_WeaponTrail.h"

#include "Components/MeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "GAS_Project/AEquipment/LeeEquipmentInstance.h"
#include "GAS_Project/AEquipment/LeeEquipmentManagerComponent.h"
#include "GAS_Project/AEquipment/LeeEquipmentMeshSelection.h"

// 생성자 — 몽타주 편집기에서 구분하기 쉽게 노티파이 색 지정
ULeeAnimNotifyState_WeaponTrail::ULeeAnimNotifyState_WeaponTrail()
{
#if WITH_EDITORONLY_DATA
	NotifyColor = FColor(255, 200, 80, 255);
#endif
}

// 구간 시작 — 칼날 중앙에, Z축이 칼끝을 향하도록 트레일을 붙이고 칼날 길이를 폭으로 넘긴다
// (트레일 팩 리본은 붙은 지점을 중심으로 컴포넌트 Z축 방향으로 폭을 펼친다)
void ULeeAnimNotifyState_WeaponTrail::NotifyBegin(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation,
	float TotalDuration, const FAnimNotifyEventReference& EventReference)
{
	Super::NotifyBegin(MeshComp, Animation, TotalDuration, EventReference);

	if (!MeshComp || !TrailSystem)
	{
		return;
	}

	// 화면 연출 전용 — 화면이 없는 데디케이티드 서버는 건너뛴다
	const UWorld* World = MeshComp->GetWorld();
	if (!World || World->GetNetMode() == NM_DedicatedServer)
	{
		return;
	}

	UMeshComponent* BladeMesh = FindBladeMesh(MeshComp);
	if (!BladeMesh)
	{
		return;
	}

	const FVector Base = BladeMesh->GetSocketLocation(BaseSocket);
	const FVector Tip = BladeMesh->GetSocketLocation(TipSocket);
	const FVector Blade = Tip - Base;
	if (Blade.IsNearlyZero())
	{
		return;
	}

	const FVector Center = (Base + Tip) * 0.5f;
	const FRotator Rotation = FRotationMatrix::MakeFromZ(Blade.GetSafeNormal()).Rotator();

	// 폭을 먼저 넣고 켜야 첫 입자부터 맞는 폭으로 나온다
	UNiagaraComponent* Trail = UNiagaraFunctionLibrary::SpawnSystemAttached(TrailSystem, BladeMesh, BaseSocket,
		Center, Rotation, EAttachLocation::KeepWorldPosition, /*bAutoDestroy*/ true, /*bAutoActivate*/ false);
	if (!Trail)
	{
		return;
	}

	if (!WidthParameterName.IsNone())
	{
		Trail->SetVariableFloat(WidthParameterName, Blade.Size() * WidthScale);
	}
	Trail->Activate(true);

	// 같은 캐릭터에서 이전 트레일이 남아 있으면 먼저 멈춘다 (콤보로 같은 몽타주를 다시 재생한 경우)
	if (TWeakObjectPtr<UNiagaraComponent>* Previous = ActiveTrails.Find(MeshComp))
	{
		if (UNiagaraComponent* PreviousTrail = Previous->Get())
		{
			PreviousTrail->Deactivate();
		}
	}
	ActiveTrails.Add(MeshComp, Trail);
}

// 구간 끝 — 새 입자만 멈춘다. 이미 그린 리본은 수명 동안 자연스럽게 사라진 뒤 컴포넌트가 자동 삭제된다
void ULeeAnimNotifyState_WeaponTrail::NotifyEnd(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation,
	const FAnimNotifyEventReference& EventReference)
{
	Super::NotifyEnd(MeshComp, Animation, EventReference);

	TWeakObjectPtr<UNiagaraComponent> Trail;
	if (MeshComp && ActiveTrails.RemoveAndCopyValue(MeshComp, Trail) && Trail.IsValid())
	{
		Trail->Deactivate();
	}
}

// 몽타주 편집기에 표시할 이름 — 트레일 시스템 이름을 함께 보여 준다
FString ULeeAnimNotifyState_WeaponTrail::GetNotifyName_Implementation() const
{
	return TrailSystem ? FString::Printf(TEXT("WeaponTrail (%s)"), *TrailSystem->GetName()) : TEXT("WeaponTrail");
}

// 칼날 소켓 두 개를 모두 가진 무기 메시 찾기
// 1) EquipmentAttachSocket 지정 시: 그 소켓에 붙은 장비 메시만 (쌍수 구분)
// 2) 미지정 시: 장비 무기 액터 → 캐릭터에 직접 붙은 무기 컴포넌트 → 몽타주 편집기 미리보기 장비 순서
UMeshComponent* ULeeAnimNotifyState_WeaponTrail::FindBladeMesh(USkeletalMeshComponent* MeshComp) const
{
	AActor* Owner = MeshComp ? MeshComp->GetOwner() : nullptr;
	if (!Owner)
	{
		return nullptr;
	}

	TArray<UMeshComponent*> Candidates;
	if (!EquipmentAttachSocket.IsNone())
	{
		Candidates = LeeEquipmentMeshSelection::FindMeshes(Owner, EquipmentAttachSocket);
	}
	else
	{
		if (const ULeeEquipmentManagerComponent* Manager = Owner->FindComponentByClass<ULeeEquipmentManagerComponent>())
		{
			for (const ULeeEquipmentInstance* Instance : Manager->GetEquipmentInstancesOfType(ULeeEquipmentInstance::StaticClass()))
			{
				for (AActor* WeaponActor : Instance ? Instance->GetSpawnedActors() : TArray<AActor*>())
				{
					if (IsValid(WeaponActor))
					{
						TArray<UMeshComponent*> WeaponMeshes;
						WeaponActor->GetComponents(WeaponMeshes);
						Candidates.Append(WeaponMeshes);
					}
				}
			}
		}

		TArray<UMeshComponent*> OwnerMeshes;
		Owner->GetComponents(OwnerMeshes);
		Candidates.Append(OwnerMeshes);
		Candidates.Append(LeeEquipmentMeshSelection::FindPreviewMeshes(Owner));
	}

	for (UMeshComponent* Mesh : Candidates)
	{
		if (IsValid(Mesh) && Mesh != MeshComp && Mesh->DoesSocketExist(BaseSocket) && Mesh->DoesSocketExist(TipSocket))
		{
			return Mesh;
		}
	}
	return nullptr;
}

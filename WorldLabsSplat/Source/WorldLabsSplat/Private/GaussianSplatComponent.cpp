#include "GaussianSplatComponent.h"
#include "GaussianSplatSceneProxy.h"
#include "GaussianSplatMaterialUtils.h"
#include "WorldLabsSplatActor.h"
#include "Materials/Material.h"

UGaussianSplatComponent::UGaussianSplatComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetCastShadow(false);
	bSelectable = true;
	Mobility = EComponentMobility::Movable;
	SplatMaterial = nullptr;
}

void UGaussianSplatComponent::SetSplatAsset(UGaussianSplatAsset* InAsset)
{
	SplatAsset = InAsset;
	if (SplatAsset && !SplatAsset->GetRenderData())
	{
		SplatAsset->InitResources();
	}
	MarkRenderStateDirty();
	UpdateBounds();
}

FPrimitiveSceneProxy* UGaussianSplatComponent::CreateSceneProxy()
{
	if (!SplatAsset || SplatAsset->Cloud.NumPoints <= 0)
	{
		return nullptr;
	}

	if (!SplatAsset->GetRenderData())
	{
		SplatAsset->InitResources();
	}

	return new FGaussianSplatSceneProxy(this);
}

FBoxSphereBounds UGaussianSplatComponent::CalcBounds(const FTransform& LocalToWorld) const
{
	if (SplatAsset)
	{
		return SplatAsset->Cloud.LocalBounds.TransformBy(LocalToWorld);
	}
	return FBoxSphereBounds(LocalToWorld.GetLocation(), FVector(100.0f), 100.0f);
}

void UGaussianSplatComponent::GetUsedMaterials(TArray<UMaterialInterface*>& OutMaterials, bool bGetDebugMaterials) const
{
	OutMaterials.Add(WorldLabs::ResolveSplatMaterial(SplatMaterial));
}

void UGaussianSplatComponent::OnRegister()
{
	Super::OnRegister();
	if (SplatAsset && !SplatAsset->GetRenderData())
	{
		SplatAsset->InitResources();
	}
}

void UGaussianSplatComponent::OnUnregister()
{
	Super::OnUnregister();
}

#if WITH_EDITOR
void UGaussianSplatComponent::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);

	const FName PropName = PropertyChangedEvent.GetPropertyName();
	if (PropName == GET_MEMBER_NAME_CHECKED(UGaussianSplatComponent, bDeferredRelighting))
	{
		if (AWorldLabsSplatActor* OwnerActor = Cast<AWorldLabsSplatActor>(GetOwner()))
		{
			OwnerActor->bDeferredRelighting = bDeferredRelighting;
			OwnerActor->ApplyShadowProxySettings();
			return;
		}
	}

	MarkRenderStateDirty();
	UpdateBounds();
}
#endif

#include "WorldLabsSplatActor.h"
#include "GaussianSplatMaterialUtils.h"
#include "GaussianSplatAsset.h"
#include "WorldLabsSplatDeferred.h"
#include "HAL/IConsoleManager.h"

AWorldLabsSplatActor::AWorldLabsSplatActor()
{
	PrimaryActorTick.bCanEverTick = false;

	SplatComponent = CreateDefaultSubobject<UGaussianSplatComponent>(TEXT("SplatComponent"));
	SetRootComponent(SplatComponent);

	CollisionMeshComponent = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("CollisionMesh"));
	CollisionMeshComponent->SetupAttachment(SplatComponent);
	CollisionMeshComponent->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	CollisionMeshComponent->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
	CollisionMeshComponent->SetGenerateOverlapEvents(false);
	CollisionMeshComponent->bDisallowNanite = true;
	CollisionMeshComponent->bCastShadowAsTwoSided = true;
	CollisionMeshComponent->bUseAsOccluder = true;
}

void AWorldLabsSplatActor::ConfigureFromAssets(UGaussianSplatAsset* InSplat, UStaticMesh* InCollisionMesh)
{
	if (SplatComponent)
	{
		SplatComponent->SetSplatAsset(InSplat);
		SplatComponent->bDeferredRelighting = bDeferredRelighting;
	}

	if (CollisionMeshComponent)
	{
		CollisionMeshComponent->SetStaticMesh(InCollisionMesh);
	}

	ApplyShadowProxySettings();
}

void AWorldLabsSplatActor::ApplyShadowProxySettings()
{
	if (!CollisionMeshComponent)
	{
		return;
	}

	const bool bHasMesh = CollisionMeshComponent->GetStaticMesh() != nullptr;

	// Component checkbox is what Details shows under SplatComponent; keep actor in sync.
	const bool bWantRelight = SplatComponent
		? SplatComponent->bDeferredRelighting
		: bDeferredRelighting;
	bDeferredRelighting = bWantRelight;

	const bool bProxyNormals = bWantRelight && bHasMesh && WorldLabsCanDeferredGBufferInject();
	static const IConsoleVariable* MeshLightingCVar = IConsoleManager::Get().FindConsoleVariable(TEXT("r.WorldLabs.MeshLighting"));
	const bool bMeshLighting = bWantRelight && bHasMesh && !bProxyNormals
		&& MeshLightingCVar && MeshLightingCVar->GetInt() != 0;
	const bool bHide = (bProxyNormals || bMeshLighting) ? false : bHideCollisionMesh;

	CollisionMeshComponent->bDisallowNanite = true;
	CollisionMeshComponent->SetCastShadow(bUseMeshAsShadowProxy);
	CollisionMeshComponent->SetHiddenInGame(bHide);
	CollisionMeshComponent->SetVisibility(!bHide);
	CollisionMeshComponent->bCastHiddenShadow = bUseMeshAsShadowProxy && bHide;
	CollisionMeshComponent->bCastShadowAsTwoSided = true;
	CollisionMeshComponent->bUseAsOccluder = true;
	CollisionMeshComponent->SetVisibleInRayTracing(!bHide);

	if (bProxyNormals)
	{
		if (UMaterialInterface* ProxyMat = WorldLabs::GetProxyMeshMaterial())
		{
			CollisionMeshComponent->SetMaterial(0, ProxyMat);
		}
	}
	else if (bMeshLighting)
	{
		if (UMaterialInterface* ReceiverMat = WorldLabs::GetShadowReceiverMaterial())
		{
			CollisionMeshComponent->SetMaterial(0, ReceiverMat);
		}
	}

	if (SplatComponent)
	{
		// Do not overwrite bDeferredRelighting here — that made the Details checkbox look locked.
		SplatComponent->bEnableRelighting = bWantRelight;
		SplatComponent->MarkRenderStateDirty();
	}
}

void AWorldLabsSplatActor::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	ApplyShadowProxySettings();
}

void AWorldLabsSplatActor::BeginPlay()
{
	Super::BeginPlay();
	ApplyShadowProxySettings();
}

#if WITH_EDITOR
void AWorldLabsSplatActor::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);

	const FName PropName = PropertyChangedEvent.GetPropertyName();
	if (PropName == GET_MEMBER_NAME_CHECKED(AWorldLabsSplatActor, bDeferredRelighting) && SplatComponent)
	{
		SplatComponent->bDeferredRelighting = bDeferredRelighting;
	}
	ApplyShadowProxySettings();
}
#endif

#include "WorldLabsSplatEditorModule.h"
#include "AssetToolsModule.h"
#include "IAssetTools.h"
#include "WorldLabsZipFactory.h"
#include "GaussianSplatAssetFactory.h"
#include "AssetTypeActions_Base.h"
#include "GaussianSplatAsset.h"

#define LOCTEXT_NAMESPACE "WorldLabsSplatEditor"

class FAssetTypeActions_GaussianSplatAsset : public FAssetTypeActions_Base
{
public:
	virtual FText GetName() const override { return LOCTEXT("GaussianSplatAsset", "Gaussian Splat Asset"); }
	virtual FColor GetTypeColor() const override { return FColor(80, 160, 220); }
	virtual UClass* GetSupportedClass() const override { return UGaussianSplatAsset::StaticClass(); }
	virtual uint32 GetCategories() override { return EAssetTypeCategories::Misc; }
};

void FWorldLabsSplatEditorModule::StartupModule()
{
	IAssetTools& AssetTools = FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get();
	SplatAssetActions = MakeShared<FAssetTypeActions_GaussianSplatAsset>();
	AssetTools.RegisterAssetTypeActions(SplatAssetActions.ToSharedRef());
}

void FWorldLabsSplatEditorModule::ShutdownModule()
{
	if (FModuleManager::Get().IsModuleLoaded("AssetTools"))
	{
		IAssetTools& AssetTools = FModuleManager::GetModuleChecked<FAssetToolsModule>("AssetTools").Get();
		if (SplatAssetActions.IsValid())
		{
			AssetTools.UnregisterAssetTypeActions(SplatAssetActions.ToSharedRef());
		}
	}
	SplatAssetActions.Reset();
}

#undef LOCTEXT_NAMESPACE

IMPLEMENT_MODULE(FWorldLabsSplatEditorModule, WorldLabsSplatEditor)

#pragma once

#include "CoreMinimal.h"
#include "Factories/Factory.h"
#include "WorldLabsZipFactory.generated.h"

/**
 * Imports a World Labs zip package:
 *   manifest.json + splats/*.(ply|spz) + mesh/*.glb
 * into Content/{Name}/BP_{Name}, GS_{Name}, Collision/SM_{Name}.
 */
UCLASS()
class UWorldLabsZipFactory : public UFactory
{
	GENERATED_BODY()

public:
	UWorldLabsZipFactory();

	virtual bool FactoryCanImport(const FString& Filename) override;
	virtual UObject* FactoryCreateFile(
		UClass* InClass,
		UObject* InParent,
		FName InName,
		EObjectFlags Flags,
		const FString& Filename,
		const TCHAR* Parms,
		FFeedbackContext* Warn,
		bool& bOutOperationCanceled) override;
};

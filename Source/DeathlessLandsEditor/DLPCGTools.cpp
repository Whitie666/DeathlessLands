#include "DLPCGTools.h"

#include "GameFramework/Actor.h"
#include "PCGComponent.h"
#include "UObject/UnrealType.h"
#include "Components/StaticMeshComponent.h"
#include "MeshMerge/MeshMergingSettings.h"
#include "IMeshMergeUtilities.h"
#include "MeshMergeModule.h"
#include "Modules/ModuleManager.h"

namespace
{
	FProperty* FindProp(const UObject* Object, const FString& Name)
	{
		if (!Object)
		{
			return nullptr;
		}
		for (TFieldIterator<FProperty> It(Object->GetClass()); It; ++It)
		{
			if (It->GetName() == Name || It->GetAuthoredName() == Name)
			{
				return *It;
			}
		}
		return nullptr;
	}
}

bool UDLPCGTools::SetPropertyText(UObject* Object, const FString& PropertyName, const FString& Text)
{
	FProperty* Property = FindProp(Object, PropertyName);
	if (!Property)
	{
		UE_LOG(LogTemp, Warning, TEXT("DLPCGTools: %s has no property %s"), *GetNameSafe(Object), *PropertyName);
		return false;
	}
	Object->Modify();
	Object->PreEditChange(Property);
	const TCHAR* Result = Property->ImportText_InContainer(*Text, Object, Object, PPF_None);
	FPropertyChangedEvent Event(Property, EPropertyChangeType::ValueSet);
	Object->PostEditChangeProperty(Event);
	if (!Result)
	{
		UE_LOG(LogTemp, Warning, TEXT("DLPCGTools: could not read %s for %s.%s"), *Text.Left(200), *GetNameSafe(Object), *PropertyName);
	}
	return Result != nullptr;
}

FString UDLPCGTools::GetPropertyText(UObject* Object, const FString& PropertyName)
{
	FString Out;
	if (const FProperty* Property = FindProp(Object, PropertyName))
	{
		Property->ExportText_InContainer(0, Out, Object, Object, Object, PPF_None);
	}
	return Out;
}

TArray<FString> UDLPCGTools::ListBlueprintProperties(UObject* Object)
{
	TArray<FString> Out;
	if (!Object)
	{
		return Out;
	}
	for (TFieldIterator<FProperty> It(Object->GetClass()); It; ++It)
	{
		const FProperty* Property = *It;
		if (Property->GetOwnerClass() && Property->GetOwnerClass()->HasAnyClassFlags(CLASS_Native))
		{
			continue;
		}
		FString Value;
		Property->ExportText_InContainer(0, Value, Object, Object, Object, PPF_None);
		Out.Add(FString::Printf(TEXT("%s (%s) = %s"), *Property->GetName(), *Property->GetCPPType(), *Value.Left(160)));
	}
	return Out;
}

int32 UDLPCGTools::MergeActorsToMesh(const TArray<AActor*>& Actors, const FString& PackageName)
{
	TArray<UPrimitiveComponent*> Components;
	UWorld* World = nullptr;
	for (AActor* Actor : Actors)
	{
		if (!Actor)
		{
			continue;
		}
		World = Actor->GetWorld();
		TArray<UStaticMeshComponent*> Meshes;
		Actor->GetComponents(Meshes);
		for (UStaticMeshComponent* Mesh : Meshes)
		{
			if (Mesh && Mesh->GetStaticMesh())
			{
				Components.Add(Mesh);
			}
		}
	}
	if (Components.Num() == 0 || !World)
	{
		UE_LOG(LogTemp, Warning, TEXT("MergeActorsToMesh: nothing to merge for %s"), *PackageName);
		return 0;
	}
	FMeshMergingSettings Settings;
	Settings.bMergeMaterials = false;
	Settings.bGenerateLightMapUV = false;
	Settings.LODSelectionType = EMeshLODSelectionType::CalculateLOD;
	TArray<UObject*> Assets;
	FVector Location;
	const IMeshMergeUtilities& Merge = FModuleManager::Get().LoadModuleChecked<IMeshMergeModule>("MeshMergeUtilities").GetUtilities();
	Merge.MergeComponentsToStaticMesh(Components, World, Settings, nullptr, nullptr, PackageName, Assets, Location, TNumericLimits<float>::Max(), true);
	UE_LOG(LogTemp, Display, TEXT("MergeActorsToMesh: %d components into %s, %d assets"), Components.Num(), *PackageName, Assets.Num());
	return Assets.Num() > 0 ? Components.Num() : 0;
}

void UDLPCGTools::RefreshActor(AActor* Actor)
{
	if (Actor)
	{
		Actor->PostEditChange();
		Actor->RerunConstructionScripts();
		Actor->MarkPackageDirty();
	}
}

bool UDLPCGTools::SetupComponent(UPCGComponent* Component, bool bPartitioned, int32 Seed)
{
	if (!Component)
	{
		return false;
	}
	Component->Modify();
	Component->Seed = Seed;
	Component->SetIsPartitioned(bPartitioned);
	Component->SetEditingMode(EPCGEditorDirtyMode::Normal, EPCGEditorDirtyMode::Normal);
	Component->MarkPackageDirty();
	return true;
}

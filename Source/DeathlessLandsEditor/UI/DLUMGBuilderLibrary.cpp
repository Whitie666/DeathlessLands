// DeathlessLands - Royal UI kit v2: JSON -> Widget Blueprint tree builder (editor only). See the header.
#include "DLUMGBuilderLibrary.h"   // same folder: works with or without Public/Private module layout

#include "WidgetBlueprint.h"
#include "Blueprint/WidgetTree.h"
#include "Blueprint/UserWidget.h"
#include "Components/PanelWidget.h"
#include "Components/PanelSlot.h"
#include "Components/Widget.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Kismet2/CompilerResultsLog.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Misc/OutputDevice.h"
#include "Misc/PackageName.h"
#include "Engine/Font.h"
#include "Engine/FontFace.h"
#include "Fonts/CompositeFont.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "UObject/Package.h"

// UWidgetBlueprint::OnVariableAdded/OnVariableRemoved keep WidgetVariableNameToGuidMap in step (UE 5.x designer does
// the same). Set to 0 if a future engine drops them; the compiler then fills missing guids with a warning.
#ifndef DL_UMGB_VARIABLE_GUIDS
#define DL_UMGB_VARIABLE_GUIDS 1
#endif

namespace DLUMGB
{
	static const FName RootName(TEXT("DL_Root"));

	/** Collects ImportText errors (avoids depending on where FStringOutputDevice lives in this engine version). */
	struct FErrCollector : public FOutputDevice
	{
		FString Text;
		virtual void Serialize(const TCHAR* V, ELogVerbosity::Type, const FName&) override { Text += V; }
	};

	struct FCtx
	{
		UWidgetBlueprint* WBP = nullptr;
		UWidgetTree* Tree = nullptr;
		TArray<FString> Problems;
		int32 Built = 0;
		void Problem(const FString& S) { Problems.Add(S); }
	};

	static FString ToObjectPath(const FString& In)
	{
		if (In.Contains(TEXT("."))) return In;
		return In + TEXT(".") + FPackageName::GetLongPackageAssetName(In);
	}

	static UClass* ResolveClass(const FString& Type, FString& Err)
	{
		if (Type.StartsWith(TEXT("WBP:")))
		{
			const FString Path = ToObjectPath(Type.Mid(4));
			UWidgetBlueprint* B = LoadObject<UWidgetBlueprint>(nullptr, *Path);
			if (!B || !B->GeneratedClass)
			{
				Err = FString::Printf(TEXT("widget blueprint %s not found or not compiled"), *Path);
				return nullptr;
			}
			return B->GeneratedClass;
		}
		TArray<FString> Candidates;
		if (Type.StartsWith(TEXT("/Script/")))
		{
			Candidates.Add(Type);
		}
		else
		{
			for (const TCHAR* Module : { TEXT("UMG"), TEXT("CommonUI"), TEXT("DeathlessLands") })
			{
				Candidates.Add(FString::Printf(TEXT("/Script/%s.%s"), Module, *Type));
			}
		}
		for (const FString& C : Candidates)
		{
			UClass* Cls = FindObject<UClass>(nullptr, *C);
			if (!Cls) Cls = LoadObject<UClass>(nullptr, *C, nullptr, LOAD_Quiet | LOAD_NoWarn);
			if (Cls && Cls->IsChildOf(UWidget::StaticClass())) return Cls;
		}
		Err = FString::Printf(TEXT("unknown widget type '%s'"), *Type);
		return nullptr;
	}

	static FString JsonToText(const TSharedPtr<FJsonValue>& V)
	{
		switch (V->Type)
		{
		case EJson::String: return V->AsString();
		case EJson::Boolean: return V->AsBool() ? TEXT("True") : TEXT("False");
		case EJson::Number:
		{
			const double D = V->AsNumber();
			if (FMath::IsNearlyEqual(D, FMath::RoundToDouble(D)) && FMath::Abs(D) < 1.0e9)
			{
				return FString::Printf(TEXT("%lld"), static_cast<long long>(FMath::RoundToDouble(D)));
			}
			return FString::SanitizeFloat(D);
		}
		default: return FString();
		}
	}

	/** Sets Owner's property at a dotted Path (walks struct members) from a JSON value. */
	static bool ImportValue(UObject* Owner, const UStruct* Struct, void* Container, const FString& Path,
		const TSharedPtr<FJsonValue>& Value, FString& Err)
	{
		FString Head = Path, Tail;
		Path.Split(TEXT("."), &Head, &Tail);
		FProperty* Prop = FindFProperty<FProperty>(Struct, *Head);
		if (!Prop)
		{
			Err = FString::Printf(TEXT("no property '%s' on %s"), *Head, *Struct->GetName());
			return false;
		}
		void* ValuePtr = Prop->ContainerPtrToValuePtr<void>(Container);
		if (!Tail.IsEmpty())
		{
			FStructProperty* SP = CastField<FStructProperty>(Prop);
			if (!SP)
			{
				Err = FString::Printf(TEXT("'%s' is not a struct, cannot set '%s'"), *Head, *Tail);
				return false;
			}
			return ImportValue(Owner, SP->Struct, ValuePtr, Tail, Value, Err);
		}
		const FString Text = JsonToText(Value);
		if (FTextProperty* TP = CastField<FTextProperty>(Prop))
		{
			TP->SetPropertyValue(ValuePtr, FText::FromString(Text));
			return true;
		}
		if (FBoolProperty* BP = CastField<FBoolProperty>(Prop))
		{
			BP->SetPropertyValue(ValuePtr, Text.ToBool());
			return true;
		}
		FErrCollector ImportErrors;
		const TCHAR* Result = Prop->ImportText_Direct(*Text, ValuePtr, Owner, PPF_None, &ImportErrors);
		if (!Result)
		{
			Err = FString::Printf(TEXT("could not import '%s' = %s (%s)"), *Path, *Text, *ImportErrors.Text);
			return false;
		}
		return true;
	}

	static void ApplyProps(FCtx& Ctx, UObject* Target, const TSharedPtr<FJsonObject>* Props, const FString& Where)
	{
		if (!Props || !Target) return;
		for (const TPair<FString, TSharedPtr<FJsonValue>>& KV : (*Props)->Values)
		{
			FString Err;
			if (!ImportValue(Target, Target->GetClass(), Target, KV.Key, KV.Value, Err))
			{
				Ctx.Problem(FString::Printf(TEXT("%s: %s"), *Where, *Err));
			}
		}
	}

	static UWidget* BuildNode(FCtx& Ctx, const TSharedPtr<FJsonObject>& Node, UWidget* Parent, const FString& ParentSlotName)
	{
		FString Type;
		if (!Node->TryGetStringField(TEXT("type"), Type))
		{
			Ctx.Problem(TEXT("node without \"type\""));
			return nullptr;
		}
		FString Err;
		UClass* Cls = ResolveClass(Type, Err);
		if (!Cls)
		{
			Ctx.Problem(Err);
			return nullptr;
		}
		FString NameStr;
		Node->TryGetStringField(TEXT("name"), NameStr);
		FName Name = NameStr.IsEmpty() ? NAME_None : FName(*NameStr);
		if (Name != NAME_None && Ctx.Tree->FindWidget(Name))
		{
			Ctx.Problem(FString::Printf(TEXT("duplicate widget name %s (renamed automatically)"), *NameStr));
			Name = NAME_None;
		}
		UWidget* W = Ctx.Tree->ConstructWidget<UWidget>(Cls, Name);
		if (!W)
		{
			Ctx.Problem(FString::Printf(TEXT("could not construct %s"), *Type));
			return nullptr;
		}
		bool bVar = !NameStr.IsEmpty();
		Node->TryGetBoolField(TEXT("var"), bVar);
		W->bIsVariable = bVar;
#if DL_UMGB_VARIABLE_GUIDS
		Ctx.WBP->OnVariableAdded(W->GetFName());
#endif
		++Ctx.Built;
		const FString Where = FString::Printf(TEXT("%s (%s)"), *W->GetName(), *Type);

		const TSharedPtr<FJsonObject>* Props = nullptr;
		if (Node->TryGetObjectField(TEXT("props"), Props)) ApplyProps(Ctx, W, Props, Where);

		// attach to the parent first, so the slot exists for "slot" properties
		if (Parent)
		{
			if (!ParentSlotName.IsEmpty())
			{
				if (UUserWidget* UW = Cast<UUserWidget>(Parent))
				{
					UW->SetContentForSlot(FName(*ParentSlotName), W);
				}
				else
				{
					Ctx.Problem(FString::Printf(TEXT("%s: parent is not a user widget, named slot %s ignored"), *Where, *ParentSlotName));
				}
			}
			else if (UPanelWidget* Panel = Cast<UPanelWidget>(Parent))
			{
				if (!Panel->AddChild(W))
				{
					Ctx.Problem(FString::Printf(TEXT("%s: %s cannot take another child"), *Where, *Parent->GetName()));
				}
			}
			else
			{
				Ctx.Problem(FString::Printf(TEXT("%s: parent %s is not a panel"), *Where, *Parent->GetName()));
			}
		}
		const TSharedPtr<FJsonObject>* SlotProps = nullptr;
		if (Node->TryGetObjectField(TEXT("slot"), SlotProps))
		{
			if (W->Slot) ApplyProps(Ctx, W->Slot, SlotProps, Where + TEXT(" slot"));
			else if (Parent) Ctx.Problem(Where + TEXT(": has slot props but no slot"));
		}

		const TArray<TSharedPtr<FJsonValue>>* Children = nullptr;
		if (Node->TryGetArrayField(TEXT("children"), Children))
		{
			for (const TSharedPtr<FJsonValue>& C : *Children)
			{
				const TSharedPtr<FJsonObject>* CO = nullptr;
				if (C->TryGetObject(CO)) BuildNode(Ctx, *CO, W, FString());
			}
		}
		const TSharedPtr<FJsonObject>* NamedSlots = nullptr;
		if (Node->TryGetObjectField(TEXT("named_slots"), NamedSlots))
		{
			for (const TPair<FString, TSharedPtr<FJsonValue>>& KV : (*NamedSlots)->Values)
			{
				const TSharedPtr<FJsonObject>* CO = nullptr;
				if (KV.Value->TryGetObject(CO)) BuildNode(Ctx, *CO, W, KV.Key);
			}
		}
		return W;
	}

	static void ClearTree(FCtx& Ctx)
	{
		TArray<UWidget*> All;
		Ctx.Tree->GetAllWidgets(All);
		for (UWidget* W : All)
		{
#if DL_UMGB_VARIABLE_GUIDS
			Ctx.WBP->OnVariableRemoved(W->GetFName());
#endif
			W->Modify();
			// same as the designer's delete: move the old object out of the way so its name is free again
			W->Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors);
		}
		Ctx.Tree->RootWidget = nullptr;
	}

	static FString Compile(UBlueprint* BP, bool& bOk)
	{
		FCompilerResultsLog Results;
		Results.bSilentMode = true;
		FKismetEditorUtilities::CompileBlueprint(BP, EBlueprintCompileOptions::SkipGarbageCollection, &Results);
		bOk = Results.NumErrors == 0 && BP->Status != BS_Error;
		FString Out;
		for (const TSharedRef<FTokenizedMessage>& M : Results.Messages)
		{
			if (M->GetSeverity() == EMessageSeverity::Error || M->GetSeverity() == EMessageSeverity::Warning)
			{
				Out += M->ToText().ToString() + TEXT("\n");
			}
		}
		return Out;
	}
}

bool UDLUMGBuilderLibrary::BuildWidgetTree(UObject* WidgetBlueprint, const FString& LayoutJson, bool bForce, FString& OutReport)
{
	using namespace DLUMGB;
	FCtx Ctx;
	Ctx.WBP = Cast<UWidgetBlueprint>(WidgetBlueprint);
	if (!Ctx.WBP || !Ctx.WBP->WidgetTree)
	{
		OutReport = TEXT("not a widget blueprint");
		return false;
	}
	Ctx.Tree = Ctx.WBP->WidgetTree;

	TSharedPtr<FJsonObject> Doc;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(LayoutJson);
	if (!FJsonSerializer::Deserialize(Reader, Doc) || !Doc.IsValid())
	{
		OutReport = TEXT("layout JSON does not parse");
		return false;
	}
	const TSharedPtr<FJsonObject>* RootNode = nullptr;
	if (!Doc->TryGetObjectField(TEXT("root"), RootNode))
	{
		OutReport = TEXT("layout JSON has no \"root\"");
		return false;
	}

	if (UWidget* Existing = Ctx.Tree->RootWidget)
	{
		// an empty default root (e.g. the CanvasPanel a factory adds to a new WBP) is not hand work: replace it
		const UPanelWidget* ExistingPanel = Cast<UPanelWidget>(Existing);
		const bool bEmptyDefaultRoot = ExistingPanel && ExistingPanel->GetChildrenCount() == 0;
		if (Existing->GetFName() != RootName && !bEmptyDefaultRoot && !bForce)
		{
			OutReport = FString::Printf(TEXT("SKIPPED: tree was made by hand (root %s). Use force to replace it."), *Existing->GetName());
			return false;
		}
	}

	Ctx.WBP->Modify();
	Ctx.Tree->Modify();
	ClearTree(Ctx);

	// the builder's ownership mark: the root is always named DL_Root (set before construction, so the variable guid
	// is registered under the final name)
	(*RootNode)->SetStringField(TEXT("name"), RootName.ToString());
	UWidget* Root = BuildNode(Ctx, *RootNode, nullptr, FString());
	if (!Root)
	{
		OutReport = FString::Join(Ctx.Problems, TEXT("\n"));
		return false;
	}
	Ctx.Tree->RootWidget = Root;

	FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Ctx.WBP);
	bool bCompiled = false;
	const FString CompileLog = Compile(Ctx.WBP, bCompiled);

	OutReport = FString::Printf(TEXT("%d widgets, %d problems, compile %s"), Ctx.Built, Ctx.Problems.Num(), bCompiled ? TEXT("OK") : TEXT("FAILED"));
	for (const FString& P : Ctx.Problems) OutReport += TEXT("\n  problem: ") + P;
	if (!CompileLog.IsEmpty()) OutReport += TEXT("\n  compiler: ") + CompileLog.Replace(TEXT("\n"), TEXT("\n  compiler: "));
	return bCompiled;
}

bool UDLUMGBuilderLibrary::ApplyClassDefaults(UObject* Blueprint, const FString& DefaultsJson, FString& OutReport)
{
	using namespace DLUMGB;
	UBlueprint* BP = Cast<UBlueprint>(Blueprint);
	if (!BP || !BP->GeneratedClass)
	{
		OutReport = TEXT("not a compiled blueprint");
		return false;
	}
	TSharedPtr<FJsonObject> Doc;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(DefaultsJson);
	if (!FJsonSerializer::Deserialize(Reader, Doc) || !Doc.IsValid())
	{
		OutReport = TEXT("defaults JSON does not parse");
		return false;
	}
	UObject* CDO = BP->GeneratedClass->GetDefaultObject();
	CDO->Modify();
	TArray<FString> Problems;
	for (const TPair<FString, TSharedPtr<FJsonValue>>& KV : Doc->Values)
	{
		FString Err;
		if (!ImportValue(CDO, CDO->GetClass(), CDO, KV.Key, KV.Value, Err)) Problems.Add(Err);
	}
	FBlueprintEditorUtils::MarkBlueprintAsModified(BP);
	bool bOk = false;
	const FString Log = Compile(BP, bOk);
	OutReport = FString::Printf(TEXT("%d defaults, %d problems, compile %s"), Doc->Values.Num(), Problems.Num(), bOk ? TEXT("OK") : TEXT("FAILED"));
	for (const FString& P : Problems) OutReport += TEXT("\n  problem: ") + P;
	if (!Log.IsEmpty()) OutReport += TEXT("\n  compiler: ") + Log;
	return bOk && Problems.Num() == 0;
}

UObject* UDLUMGBuilderLibrary::CreateCompositeFont(const FString& FontAssetPath, const TArray<FString>& TypefaceNames,
	const TArray<UObject*>& FontFaces, FString& OutReport)
{
	if (TypefaceNames.Num() != FontFaces.Num() || FontFaces.Num() == 0)
	{
		OutReport = TEXT("TypefaceNames and FontFaces must have the same, non-zero length");
		return nullptr;
	}
	const FString AssetName = FPackageName::GetLongPackageAssetName(FontAssetPath);
	UFont* Font = LoadObject<UFont>(nullptr, *DLUMGB::ToObjectPath(FontAssetPath), nullptr, LOAD_Quiet | LOAD_NoWarn);
	if (!Font)
	{
		UPackage* Pkg = CreatePackage(*FontAssetPath);
		Font = NewObject<UFont>(Pkg, *AssetName, RF_Public | RF_Standalone | RF_Transactional);
		FAssetRegistryModule::AssetCreated(Font);
	}
	Font->Modify();
	Font->FontCacheType = EFontCacheType::Runtime;
	FTypeface& Typeface = Font->CompositeFont.DefaultTypeface;
	Typeface.Fonts.Reset();
	int32 Added = 0;
	for (int32 i = 0; i < FontFaces.Num(); ++i)
	{
		UFontFace* Face = Cast<UFontFace>(FontFaces[i]);
		if (!Face)
		{
			OutReport += FString::Printf(TEXT("entry %d is not a UFontFace\n"), i);
			continue;
		}
		FTypefaceEntry& Entry = Typeface.Fonts.AddDefaulted_GetRef();
		Entry.Name = FName(*TypefaceNames[i]);
		Entry.Font = FFontData(Face);
		++Added;
	}
	Font->PostEditChange();
	Font->MarkPackageDirty();
	OutReport += FString::Printf(TEXT("%s: %d typefaces"), *FontAssetPath, Added);
	return Font;
}

bool UDLUMGBuilderLibrary::SetBlueprintParent(UObject* Blueprint, const FString& ParentClassPath, FString& OutReport)
{
	UBlueprint* BP = Cast<UBlueprint>(Blueprint);
	if (!BP)
	{
		OutReport = TEXT("not a blueprint");
		return false;
	}
	UClass* NewParent = FindObject<UClass>(nullptr, *ParentClassPath);
	if (!NewParent) NewParent = LoadObject<UClass>(nullptr, *ParentClassPath, nullptr, LOAD_Quiet | LOAD_NoWarn);
	if (!NewParent)
	{
		OutReport = FString::Printf(TEXT("parent class %s not found (is the game module compiled?)"), *ParentClassPath);
		return false;
	}
	if (BP->ParentClass == NewParent)
	{
		OutReport = TEXT("parent already set");
		return true;
	}
	if (BP->ParentClass && BP->ParentClass->IsChildOf(UUserWidget::StaticClass()) && !NewParent->IsChildOf(UUserWidget::StaticClass()))
	{
		OutReport = FString::Printf(TEXT("%s is not a UserWidget class"), *ParentClassPath);
		return false;
	}
	const FString OldName = BP->ParentClass ? BP->ParentClass->GetName() : FString(TEXT("None"));
	BP->Modify();
	BP->ParentClass = NewParent;
	FBlueprintEditorUtils::RefreshAllNodes(BP);
	FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(BP);
	bool bOk = false;
	const FString Log = DLUMGB::Compile(BP, bOk);
	OutReport = FString::Printf(TEXT("parent %s -> %s, compile %s"), *OldName, *NewParent->GetName(), bOk ? TEXT("OK") : TEXT("FAILED"));
	if (!Log.IsEmpty()) OutReport += TEXT("\n  compiler: ") + Log;
	return bOk;
}

FString UDLUMGBuilderLibrary::CompileAndReport(UObject* Blueprint)
{
	UBlueprint* BP = Cast<UBlueprint>(Blueprint);
	if (!BP) return TEXT("not a blueprint");
	bool bOk = false;
	const FString Log = DLUMGB::Compile(BP, bOk);
	return bOk ? (Log.IsEmpty() ? FString(TEXT("OK")) : TEXT("OK (warnings)\n") + Log) : TEXT("FAILED\n") + Log;
}

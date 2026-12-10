// DeathlessLands - see header.

#include "HUD/DLHUDEditPanelWidget.h"
#include "Localization/DLLoc.h"   // localization_sk
#include "HUD/DLHUDSubsystem.h"
#include "Components/ComboBoxString.h"
#include "Components/Slider.h"
#include "Components/TextBlock.h"

#define LOCTEXT_NAMESPACE "DLHUDEdit"

void UDLHUDEditPanelWidget::BindToHUD(UDLHUDSubsystem* InHUD)
{
	HUD = InHUD;
	if (FilePathText && InHUD)
	{
		FilePathText->SetText(FText::FromString(InHUD->GetConfigFilePath()));
	}
	if (ProfileCombo && InHUD)
	{
		ProfileCombo->ClearOptions();
		for (const FString& Name : InHUD->GetProfileNames())
		{
			ProfileCombo->AddOption(Name);
		}
		ProfileCombo->SetSelectedOption(InHUD->GetActiveProfile());
	}
	RefreshFromLayout();
}

void UDLHUDEditPanelWidget::NativeDestruct()
{
	HUD.Reset();
	Super::NativeDestruct();
}

void UDLHUDEditPanelWidget::SetSelectedElement(EDLHUDElement Element, const FText& Name)
{
	Selected = Element;
	if (TitleText)
	{
		TitleText->SetText(Name);
	}
	RefreshFromLayout();
}

FDLHUDElementLayout UDLHUDEditPanelWidget::GetSelectedLayout() const
{
	const UDLHUDSubsystem* H = HUD.Get();
	return H ? H->GetLayout(Selected) : FDLHUDElementLayout();
}

void UDLHUDEditPanelWidget::RefreshFromLayout()
{
	const UDLHUDSubsystem* H = HUD.Get();
	if (!H)
	{
		return;
	}
	const FDLHUDElementLayout L = H->GetLayout(Selected);
	if (PositionText)
	{
		PositionText->SetText(FText::Format(LOCTEXT("Pos", "X {0}  Y {1}"), FText::AsNumber(FMath::RoundToInt(L.Position.X)), FText::AsNumber(FMath::RoundToInt(L.Position.Y))));
	}
	if (PreviewText)
	{
		PreviewText->SetText(DLLoc::T(H->GetLayoutPreviewText(Selected)));   // localization_sk
	}
	if (OpacitySlider) { OpacitySlider->SetValue(L.Opacity); }
	if (SpacingSlider) { SpacingSlider->SetValue(L.SlotSpacing); }
	OnRefresh(Selected, L);
}

bool UDLHUDEditPanelWidget::IsBar() const
{
	return Selected == EDLHUDElement::SkillBar || Selected == EDLHUDElement::RelicBar
		|| Selected == EDLHUDElement::PartyFrames || Selected == EDLHUDElement::AllianceFrames;
}

bool UDLHUDEditPanelWidget::HasStatusIcons() const
{
	return Selected == EDLHUDElement::Buffs || Selected == EDLHUDElement::Debuffs
		|| Selected == EDLHUDElement::TargetFrame || Selected == EDLHUDElement::PartyFrames;
}

void UDLHUDEditPanelWidget::ModifyLayout(TFunctionRef<void(FDLHUDElementLayout&)> Fn)
{
	UDLHUDSubsystem* H = HUD.Get();
	if (!H)
	{
		return;
	}
	FDLHUDElementLayout L = H->GetLayout(Selected);
	Fn(L);
	L.Sanitize();
	H->SetLayout(Selected, L, false); // root re-places it and calls RefreshFromLayout
}

void UDLHUDEditPanelWidget::SetColumns(int32 Columns)       { ModifyLayout([Columns](FDLHUDElementLayout& L) { L.Columns = Columns; }); }
void UDLHUDEditPanelWidget::SetScale(float Scale)           { ModifyLayout([Scale](FDLHUDElementLayout& L) { L.Scale = Scale; }); }
void UDLHUDEditPanelWidget::SetOpacity(float Opacity)       { ModifyLayout([Opacity](FDLHUDElementLayout& L) { L.Opacity = Opacity; }); }
void UDLHUDEditPanelWidget::SetSlotSpacing(float Spacing)   { ModifyLayout([Spacing](FDLHUDElementLayout& L) { L.SlotSpacing = Spacing; }); }

void UDLHUDEditPanelWidget::SetAnchor(EDLHUDAnchor Anchor)
{
	// Keep the part where it is on screen: only the reference point changes. Simple version: reset the offset to a
	// sensible margin from the new anchor (players then drag it). Margin 24 px toward the inside.
	ModifyLayout([Anchor](FDLHUDElementLayout& L)
	{
		const int32 i = static_cast<int32>(Anchor);
		const float X = (i % 3 == 0) ? 24.f : (i % 3 == 2 ? -24.f : 0.f);
		const float Y = (i / 3 == 0) ? 24.f : (i / 3 == 2 ? -24.f : 0.f);
		L.Anchor = Anchor;
		L.Position = FVector2D(X, Y);
	});
}

void UDLHUDEditPanelWidget::SetOption(FName BoolOption, bool bValue)
{
	ModifyLayout([BoolOption, bValue](FDLHUDElementLayout& L)
	{
		if (FBoolProperty* Prop = FindFProperty<FBoolProperty>(FDLHUDElementLayout::StaticStruct(), BoolOption))
		{
			Prop->SetPropertyValue_InContainer(&L, bValue);
		}
	});
}

bool UDLHUDEditPanelWidget::GetOption(FName BoolOption) const
{
	const FDLHUDElementLayout L = GetSelectedLayout();
	const FBoolProperty* Prop = FindFProperty<FBoolProperty>(FDLHUDElementLayout::StaticStruct(), BoolOption);
	return Prop ? Prop->GetPropertyValue_InContainer(&L) : false;
}

void UDLHUDEditPanelWidget::Save()       { if (UDLHUDSubsystem* H = HUD.Get()) { H->EndEditMode(true); } }
void UDLHUDEditPanelWidget::Cancel()     { if (UDLHUDSubsystem* H = HUD.Get()) { H->EndEditMode(false); } }
void UDLHUDEditPanelWidget::ResetThis()  { if (UDLHUDSubsystem* H = HUD.Get()) { H->ResetElement(Selected); } }
void UDLHUDEditPanelWidget::ResetAll()   { if (UDLHUDSubsystem* H = HUD.Get()) { H->ResetAll(); } }
void UDLHUDEditPanelWidget::OpenConfigFolder() { if (const UDLHUDSubsystem* H = HUD.Get()) { H->OpenConfigFolder(); } }

void UDLHUDEditPanelWidget::SwitchProfile(const FString& Name)
{
	if (UDLHUDSubsystem* H = HUD.Get())
	{
		H->SwitchProfile(Name);
		BindToHUD(H); // refresh the profile list
	}
}

void UDLHUDEditPanelWidget::CopyLayout()
{
	if (const UDLHUDSubsystem* H = HUD.Get())
	{
		H->CopyLayoutToClipboard();
		ShowToast(LOCTEXT("Copied", "Layout copied. Paste it to a friend."));
	}
}

void UDLHUDEditPanelWidget::PasteLayout()
{
	if (UDLHUDSubsystem* H = HUD.Get())
	{
		ShowToast(H->PasteLayoutFromClipboard() ? LOCTEXT("Pasted", "Layout pasted. Save to keep it.") : LOCTEXT("NoLayout", "The clipboard has no HUD layout."));
	}
}

#undef LOCTEXT_NAMESPACE

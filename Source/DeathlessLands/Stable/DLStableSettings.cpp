#include "Stable/DLStableSettings.h"

UDLStableSettings::UDLStableSettings()
{
	CategoryName = TEXT("Game");
	SectionName = TEXT("DeathlessLands Stable");
	// First guess for the UE5 mannequin leg axes (thigh X runs down the bone, Z bends it forward). The rider pose
	// screenshot test (DL.Stable.RiderShots) shows 8 sign variants side by side; write the right one into DefaultGame.ini.
	SaddleThighL = FRotator(-28.f, 78.f, 0.f);
	SaddleThighR = FRotator(28.f, 78.f, 0.f);
	SaddleCalfL = FRotator(0.f, -88.f, 0.f);
	SaddleCalfR = FRotator(0.f, -88.f, 0.f);
	KneelThighL = FRotator(-8.f, 85.f, 0.f);
	KneelThighR = FRotator(8.f, 85.f, 0.f);
	KneelCalfL = FRotator(0.f, -150.f, 0.f);
	KneelCalfR = FRotator(0.f, -150.f, 0.f);
}

FString DLStableNames::CleanName(const FString& In)
{
	FString Out;
	for (const TCHAR C : In)
	{
		if (FChar::IsAlnum(C) || C == TEXT(' ') || C == TEXT('\'') || C == TEXT('-')) Out.AppendChar(C);
	}
	Out.TrimStartAndEndInline();
	while (Out.ReplaceInline(TEXT("  "), TEXT(" ")) > 0) {}
	return Out.Left(FMath::Clamp(UDLStableSettings::Get()->MaxNameLength, 4, 40));
}

// localization_sk (6 Dec 2026): runtime text translation for strings that do not travel as localized FText.
//
// Two paths make the game Slovak:
//   1. Native UE localization (Config/Localization/Game_*.ini -> Content/Localization/Game/sk/Game.locres) for every
//      FText: LOCTEXT in C++, FText DataTable fields, WBP text. Filled from the same dictionary by Tools/loc/fill_po.py.
//   2. This file, for everything built from FString: DataTable FString fields, FString::Printf UI lines, canvas HUD
//      text, Slate option labels, server messages. Display code calls DLLoc::T / DLLoc::S right where the text is shown.
//
// Dictionary: Content/Localization/DLText/<lang>.dltext (UTF-8, staged as UFS, see DefaultGame.ini). Lines:
//   E<TAB>english<TAB>translation               exact string
//   T<TAB>english with {0}<TAB>translation      template; {N} captures, captures are translated again (nested names)
//   A<TAB>english adjective<TAB>m|f|n|p          adjective forms (masc|fem|neut|plural) for "Adjective Noun" lines
//   N<TAB>english noun<TAB>translation<TAB>g    noun with grammatical gender g = m f n p
// Escapes inside fields: \n \t \\. Lines starting with # are comments.
// In translations: "{0}|plural(one=x,few=y,other=z)" picks the Slovak plural form for the number in {0};
// "{0}|gender(m=x,f=y,n=z,p=w)" picks by the gender of the noun captured in {0}.
// "{0}|agree(1)" puts the adjective captured in {0} into the gender of the noun captured in {1}.
//
// English (or any culture without a .dltext file) returns the text unchanged at almost no cost.
// Results are cached (bounded, cleared when full: no unbounded growth). Game thread only; other threads get the input back.
// CVar dl.Loc.Enable 0 turns the runtime layer off (rollback); dl.Loc.Reload reloads the file; dl.Loc.Missing dumps misses.
#pragma once

#include "CoreMinimal.h"

namespace DLLoc
{
	/** Translated string for the current language; the input when there is no translation. */
	DEATHLESSLANDS_API FString S(const FString& English);
	/** FText::FromString(S(English)). Use instead of FText::FromString for any text the player reads. */
	DEATHLESSLANDS_API FText T(const FString& English);
	/** For an FText that may not be localized (FromString, FromName, untranslated table row): looked up by its
	 *  display string. FText that is already localized by the native pipeline is returned unchanged. */
	DEATHLESSLANDS_API FText T(const FText& Text);
	/** English source for a translated display string (exact entries only), or the input. Used by voiceover lookups. */
	DEATHLESSLANDS_API FString English(const FString& Display);
	/** True when the current language has a loaded dictionary (anything but English). */
	DEATHLESSLANDS_API bool IsActive();
	/** Two-letter language code in use ("en", "sk"). */
	DEATHLESSLANDS_API FString CurrentLanguage();
	/** Languages the game ships, as code + native name, for the Settings menu. */
	DEATHLESSLANDS_API const TArray<TPair<FString, FString>>& AvailableLanguages();
	/** Switch language now and save it to GameUserSettings.ini ([Internationalization] Language/Locale). */
	DEATHLESSLANDS_API void SetLanguage(const FString& Code);
	/** Main menu picker text, in the current language: "LANGUAGE  ‹ ENGLISH ›" / "JAZYK  ‹ SLOVENČINA ›". */
	DEATHLESSLANDS_API FText LanguagePickerLabel();
	/** Next (+1) or previous (-1) shipped language, saved like Settings > Game > Language (both read CurrentLanguage). */
	DEATHLESSLANDS_API void CycleLanguage(int32 Direction = 1);
}

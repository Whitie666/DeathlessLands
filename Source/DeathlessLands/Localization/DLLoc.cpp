// localization_sk (6 Dec 2026): see DLLoc.h.
#include "Localization/DLLoc.h"

#include "Internationalization/Internationalization.h"
#include "Internationalization/Culture.h"
#include "Internationalization/Text.h"
#include "Kismet/KismetInternationalizationLibrary.h"
#include "HAL/IConsoleManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

DEFINE_LOG_CATEGORY_STATIC(LogDLLoc, Log, All);

namespace DLLocPrivate
{
	static TAutoConsoleVariable<int32> CVarLocEnable(TEXT("dl.Loc.Enable"), 1,
		TEXT("1 = translate FString UI text with Content/Localization/DLText/<lang>.dltext (Slovak etc.). 0 = off (rollback)."));

	constexpr int32 MaxCache = 8192;      // cleared when full: bounded memory
	constexpr int32 MaxMissing = 4096;

	struct FTemplate
	{
		TArray<FString> Literals;        // Literals.Num() == Slots.Num() + 1
		TArray<int32> Slots;             // placeholder index per gap
		FString Translation;
		int32 LongestLiteral = 0;        // index into Literals, quick reject
	};

	struct FAdjective
	{
		FString Forms[4];                // m f n p
	};

	struct FNoun
	{
		FString Text;
		int32 Gender = 0;                // 0 m, 1 f, 2 n, 3 p
	};

	struct FDictionary
	{
		FString Language;                // "" = none loaded
		TMap<FString, FString> Exact;
		TMap<FString, FString> Reverse;  // translation -> English (exact entries)
		TArray<FTemplate> Templates;
		TMap<FString, FAdjective> Adjectives;
		TMap<FString, FNoun> Nouns;
		TMap<FString, FString> Cache;
		TSet<FString> Missing;
		bool bHooked = false;
	};

	FDictionary& Dict()
	{
		static FDictionary D;
		return D;
	}

	FString Unescape(const FString& In)
	{
		if (!In.Contains(TEXT("\\"))) { return In; }
		FString Out;
		Out.Reserve(In.Len());
		for (int32 i = 0; i < In.Len(); ++i)
		{
			const TCHAR C = In[i];
			if (C == TEXT('\\') && i + 1 < In.Len())
			{
				const TCHAR N = In[++i];
				Out.AppendChar(N == TEXT('n') ? TEXT('\n') : (N == TEXT('t') ? TEXT('\t') : N));
			}
			else
			{
				Out.AppendChar(C);
			}
		}
		return Out;
	}

	int32 GenderIndex(const FString& G)
	{
		if (G.StartsWith(TEXT("f"))) { return 1; }
		if (G.StartsWith(TEXT("n"))) { return 2; }
		if (G.StartsWith(TEXT("p"))) { return 3; }
		return 0;
	}

	/** "Picked up {0} ({1})" -> literals + slots. False when the pattern has no placeholder. */
	bool ParseTemplate(const FString& En, FTemplate& Out)
	{
		FString Lit;
		for (int32 i = 0; i < En.Len(); ++i)
		{
			if (En[i] == TEXT('{'))
			{
				int32 j = i + 1;
				while (j < En.Len() && FChar::IsDigit(En[j])) { ++j; }
				if (j > i + 1 && j < En.Len() && En[j] == TEXT('}'))
				{
					Out.Literals.Add(Lit);
					Lit.Reset();
					Out.Slots.Add(FCString::Atoi(*En.Mid(i + 1, j - i - 1)));
					i = j;
					continue;
				}
			}
			Lit.AppendChar(En[i]);
		}
		Out.Literals.Add(Lit);
		if (Out.Slots.Num() == 0) { return false; }
		for (int32 k = 1; k < Out.Literals.Num(); ++k)
		{
			if (Out.Literals[k].Len() > Out.Literals[Out.LongestLiteral].Len()) { Out.LongestLiteral = k; }
		}
		return true;
	}

	void Load(const FString& Language)
	{
		FDictionary& D = Dict();
		D.Exact.Reset(); D.Reverse.Reset(); D.Templates.Reset(); D.Adjectives.Reset(); D.Nouns.Reset();
		D.Cache.Reset(); D.Missing.Reset();
		D.Language.Reset();
		if (Language.IsEmpty() || Language == TEXT("en")) { return; }

		const FString Path = FPaths::ProjectContentDir() / TEXT("Localization/DLText") / (Language + TEXT(".dltext"));
		TArray<FString> Lines;
		if (!FFileHelper::LoadFileToStringArray(Lines, *Path))
		{
			UE_LOG(LogDLLoc, Warning, TEXT("No dictionary for '%s' at %s: FString UI text stays English."), *Language, *Path);
			return;
		}
		int32 Bad = 0;
		for (const FString& Line : Lines)
		{
			if (Line.IsEmpty() || Line[0] == TEXT('#')) { continue; }
			TArray<FString> F;
			Line.ParseIntoArray(F, TEXT("\t"), false);
			if (F.Num() < 3 || F[1].IsEmpty() || F[2].IsEmpty()) { ++Bad; continue; }
			const FString En = Unescape(F[1]);
			const FString Tr = Unescape(F[2]);
			const TCHAR Kind = F[0].Len() ? F[0][0] : TEXT('?');
			if (Kind == TEXT('E'))
			{
				D.Exact.Add(En, Tr);
				D.Reverse.FindOrAdd(Tr, En);
			}
			else if (Kind == TEXT('T'))
			{
				FTemplate T;
				if (ParseTemplate(En, T)) { T.Translation = Tr; D.Templates.Add(MoveTemp(T)); }
				else { D.Exact.Add(En, Tr); }
			}
			else if (Kind == TEXT('A'))
			{
				TArray<FString> Forms;
				Tr.ParseIntoArray(Forms, TEXT("|"), false);
				FAdjective A;
				for (int32 k = 0; k < 4; ++k) { A.Forms[k] = Forms.IsValidIndex(k) ? Forms[k] : (Forms.Num() ? Forms[0] : Tr); }
				D.Adjectives.Add(En, A);
			}
			else if (Kind == TEXT('N'))
			{
				FNoun N;
				N.Text = Tr;
				N.Gender = F.IsValidIndex(3) ? GenderIndex(F[3]) : 0;
				D.Nouns.Add(En, N);
				D.Exact.FindOrAdd(En, Tr);
				D.Reverse.FindOrAdd(Tr, En);
			}
			else { ++Bad; }
		}
		// Longer templates first: the most specific pattern wins.
		D.Templates.StableSort([](const FTemplate& A, const FTemplate& B)
		{
			int32 LA = 0, LB = 0;
			for (const FString& L : A.Literals) { LA += L.Len(); }
			for (const FString& L : B.Literals) { LB += L.Len(); }
			return LA > LB;
		});
		D.Language = Language;
		UE_LOG(LogDLLoc, Log, TEXT("Loaded %s: %d exact, %d templates, %d adjectives, %d nouns (%d bad lines)."),
			*Path, D.Exact.Num(), D.Templates.Num(), D.Adjectives.Num(), D.Nouns.Num(), Bad);
	}

	FString CurrentCode()
	{
		return FInternationalization::Get().GetCurrentLanguage()->GetTwoLetterISOLanguageName();
	}

	void EnsureLoaded()
	{
		FDictionary& D = Dict();
		if (!D.bHooked)
		{
			D.bHooked = true;
			FInternationalization::Get().OnCultureChanged().AddLambda([]() { Load(CurrentCode()); });
			Load(CurrentCode());
		}
	}

	/** Slovak (and Czech) plural category: 1 one, 2-4 few, else other. */
	const TCHAR* PluralCategory(const FString& Number)
	{
		FString Digits = Number.TrimStartAndEnd();
		Digits.ReplaceInline(TEXT(" "), TEXT(""));
		Digits.ReplaceInline(TEXT(" "), TEXT(""));
		Digits.ReplaceInline(TEXT(","), TEXT(""));
		if (Digits.StartsWith(TEXT("+")) || Digits.StartsWith(TEXT("-"))) { Digits.RightChopInline(1); }
		if (Digits.IsEmpty() || Digits.Contains(TEXT("."))) { return TEXT("other"); }
		for (TCHAR C : Digits) { if (!FChar::IsDigit(C)) { return TEXT("other"); } }
		const int64 N = FCString::Atoi64(*Digits);
		if (N == 1) { return TEXT("one"); }
		if (N >= 2 && N <= 4) { return TEXT("few"); }
		return TEXT("other");
	}

	FString TranslateInner(const FString& In, int32 Depth, int32* OutGender);

	/** Gender of an English noun phrase (its last word or the whole phrase). -1 unknown. */
	int32 GenderOf(const FString& English)
	{
		const FDictionary& D = Dict();
		if (const FNoun* N = D.Nouns.Find(English)) { return N->Gender; }
		int32 Space = INDEX_NONE;
		if (English.FindLastChar(TEXT(' '), Space))
		{
			if (const FNoun* N = D.Nouns.Find(English.Mid(Space + 1))) { return N->Gender; }
		}
		return -1;
	}

	/** Picks "name(k=v,k=v)" options after a placeholder: |plural(...) or |gender(...). */
	bool ApplySelector(FString& Out, int32 At, const FString& Kind, const FString& Key)
	{
		const FString Head = TEXT("|") + Kind + TEXT("(");
		if (!Out.Mid(At, Head.Len()).Equals(Head)) { return false; }
		const int32 Open = At + Head.Len();
		const int32 Close = Out.Find(TEXT(")"), ESearchCase::CaseSensitive, ESearchDir::FromStart, Open);
		if (Close == INDEX_NONE) { return false; }
		TArray<FString> Options;
		Out.Mid(Open, Close - Open).ParseIntoArray(Options, TEXT(","), false);
		FString Pick, Other;
		for (const FString& O : Options)
		{
			FString K, V;
			if (!O.Split(TEXT("="), &K, &V)) { continue; }
			K.TrimStartAndEndInline();
			if (K == Key) { Pick = V; }
			if (K == TEXT("other") || K == TEXT("m")) { if (Other.IsEmpty()) { Other = V; } }
		}
		Out = Out.Left(At) + (Pick.IsEmpty() ? Other : Pick) + Out.Mid(Close + 1);
		return true;
	}

	FString Fill(const FTemplate& T, const TArray<FString>& EnglishArgs, int32 Depth)
	{
		static const TCHAR* GenderKeys[4] = { TEXT("m"), TEXT("f"), TEXT("n"), TEXT("p") };
		FString Out = T.Translation;
		// "{0}|agree(1)": {0} is an adjective (A line) that takes the gender of the noun in {1} ("Vzácna prilba").
		for (int32 Slot = 0; Slot < EnglishArgs.Num(); ++Slot)
		{
			const FString Head = FString::Printf(TEXT("{%d}|agree("), Slot);
			int32 At = Out.Find(Head, ESearchCase::CaseSensitive);
			while (At != INDEX_NONE)
			{
				const int32 Close = Out.Find(TEXT(")"), ESearchCase::CaseSensitive, ESearchDir::FromStart, At + Head.Len());
				if (Close == INDEX_NONE) { break; }
				const int32 Other = FCString::Atoi(*Out.Mid(At + Head.Len(), Close - At - Head.Len()));
				int32 G = EnglishArgs.IsValidIndex(Other) ? GenderOf(EnglishArgs[Other]) : 0;
				if (G < 0 && EnglishArgs.IsValidIndex(Other)) { TranslateInner(EnglishArgs[Other], Depth + 1, &G); }
				const FAdjective* A = Dict().Adjectives.Find(EnglishArgs[Slot]);
				const FString Word = A ? A->Forms[FMath::Clamp(G, 0, 3)] : TranslateInner(EnglishArgs[Slot], Depth + 1, nullptr);
				Out = Out.Left(At) + Word + Out.Mid(Close + 1);
				At = Out.Find(Head, ESearchCase::CaseSensitive, ESearchDir::FromStart, At + Word.Len());
			}
		}
		for (int32 Slot = 0; Slot < EnglishArgs.Num(); ++Slot)
		{
			const FString Token = FString::Printf(TEXT("{%d}"), Slot);
			const FString& Arg = EnglishArgs[Slot];
			int32 Gender = GenderOf(Arg);
			const FString Tr = TranslateInner(Arg, Depth + 1, Gender < 0 ? &Gender : nullptr);
			int32 Pos = 0;
			while ((Pos = Out.Find(Token, ESearchCase::CaseSensitive, ESearchDir::FromStart, Pos)) != INDEX_NONE)
			{
				const int32 After = Pos + Token.Len();
				if (ApplySelector(Out, After, TEXT("plural"), PluralCategory(Arg)) ||
					ApplySelector(Out, After, TEXT("gender"), GenderKeys[FMath::Clamp(Gender, 0, 3)]))
				{
					// The selector replaced "|kind(...)"; the "{N}" before it is dropped: only the chosen word stays.
					Out.RemoveAt(Pos, Token.Len(), EAllowShrinking::No);
					continue;
				}
				Out = Out.Left(Pos) + Tr + Out.Mid(After);
				Pos += Tr.Len();
			}
		}
		return Out;
	}

	bool MatchTemplate(const FTemplate& T, const FString& In, TArray<FString>& OutArgs)
	{
		if (!In.StartsWith(T.Literals[0], ESearchCase::CaseSensitive) || !In.EndsWith(T.Literals.Last(), ESearchCase::CaseSensitive)) { return false; }
		if (!T.Literals[T.LongestLiteral].IsEmpty() && !In.Contains(T.Literals[T.LongestLiteral], ESearchCase::CaseSensitive)) { return false; }
		int32 MaxSlot = 0;
		for (int32 S : T.Slots) { MaxSlot = FMath::Max(MaxSlot, S); }
		OutArgs.SetNum(MaxSlot + 1);
		int32 Pos = T.Literals[0].Len();
		const int32 End = In.Len() - T.Literals.Last().Len();
		if (End < Pos) { return false; }
		for (int32 k = 0; k < T.Slots.Num(); ++k)
		{
			const FString& Next = T.Literals[k + 1];
			int32 CapEnd;
			if (k + 1 == T.Slots.Num()) { CapEnd = End; }
			else
			{
				if (Next.IsEmpty()) { return false; }   // two placeholders back to back are ambiguous
				CapEnd = In.Find(Next, ESearchCase::CaseSensitive, ESearchDir::FromStart, Pos + 1);
				if (CapEnd == INDEX_NONE || CapEnd > End) { return false; }
			}
			if (CapEnd <= Pos) { return false; }
			OutArgs[T.Slots[k]] = In.Mid(Pos, CapEnd - Pos);
			Pos = CapEnd + Next.Len();
		}
		return true;
	}

	/** "Rare Helmet", "Rusty Iron Sword": up to two known adjectives in front of a known noun phrase. */
	bool TryAdjectiveNoun(const FString& In, int32 Depth, FString& Out, int32* OutGender)
	{
		const FDictionary& D = Dict();
		if (D.Adjectives.Num() == 0) { return false; }
		int32 Space = In.Find(TEXT(" "));
		if (Space <= 0) { return false; }
		const FAdjective* A = D.Adjectives.Find(In.Left(Space));
		if (!A) { return false; }
		const FString Rest = In.Mid(Space + 1);
		int32 Gender = -1;
		FString RestTr;
		if (const FNoun* N = D.Nouns.Find(Rest)) { RestTr = N->Text; Gender = N->Gender; }
		else
		{
			RestTr = TranslateInner(Rest, Depth + 1, &Gender);
			if (RestTr == Rest && Gender < 0) { return false; }
			if (Gender < 0) { Gender = GenderOf(Rest); }
		}
		if (Gender < 0) { Gender = 0; }
		if (OutGender) { *OutGender = Gender; }
		// Slovak keeps the noun lower-case after an adjective ("Vzácna prilba").
		FString Noun = RestTr;
		if (Noun.Len() > 1 && FChar::IsUpper(Noun[0]) && !FChar::IsUpper(Noun[1]) && !D.Exact.Contains(Rest + TEXT("#keepcase")))
		{
			Noun[0] = FChar::ToLower(Noun[0]);
		}
		Out = A->Forms[Gender] + TEXT(" ") + Noun;
		return true;
	}

	FString TranslateInner(const FString& In, int32 Depth, int32* OutGender)
	{
		FDictionary& D = Dict();
		if (In.IsEmpty() || Depth > 4) { return In; }
		if (const FString* E = D.Exact.Find(In))
		{
			if (OutGender && *OutGender < 0) { *OutGender = GenderOf(In); }
			return *E;
		}
		// Keep the player's upper-case styling: "SETTINGS" -> look up "Settings" and upper-case the result.
		bool bAllCaps = false;
		for (TCHAR C : In) { if (FChar::IsLower(C)) { bAllCaps = false; break; } if (FChar::IsUpper(C)) { bAllCaps = true; } }
		if (bAllCaps && Depth == 0)
		{
			FString Lower = In.ToLower();
			if (Lower.Len()) { Lower[0] = FChar::ToUpper(Lower[0]); }
			const FString* E = D.Exact.Find(Lower);
			if (E) { return E->ToUpper(); }
		}
		// Leading / trailing whitespace and multi-line text: translate the parts.
		const FString Trimmed = In.TrimStartAndEnd();
		if (Trimmed.Len() != In.Len() && Trimmed.Len() > 0)
		{
			const int32 Lead = In.Find(Trimmed, ESearchCase::CaseSensitive);
			return In.Left(Lead) + TranslateInner(Trimmed, Depth + 1, OutGender) + In.Mid(Lead + Trimmed.Len());
		}
		if (In.Contains(TEXT("\n")))
		{
			TArray<FString> Parts;
			In.ParseIntoArray(Parts, TEXT("\n"), false);
			for (FString& P : Parts) { P = TranslateInner(P, Depth + 1, nullptr); }
			return FString::Join(Parts, TEXT("\n"));
		}
		TArray<FString> Args;
		for (const FTemplate& T : D.Templates)
		{
			if (MatchTemplate(T, In, Args)) { return Fill(T, Args, Depth); }
		}
		FString AdjOut;
		if (TryAdjectiveNoun(In, Depth, AdjOut, OutGender)) { return AdjOut; }
		return In;
	}

	bool IsWorthLooking(const FString& In)
	{
		// Numbers, timers and symbols only: nothing to translate.
		for (TCHAR C : In) { if (FChar::IsAlpha(C)) { return true; } }
		return false;
	}

	static FAutoConsoleCommand CmdReload(TEXT("dl.Loc.Reload"), TEXT("Reload the .dltext dictionary for the current language."),
		FConsoleCommandDelegate::CreateLambda([]() { Load(CurrentCode()); }));

	static FAutoConsoleCommand CmdMissing(TEXT("dl.Loc.Missing"), TEXT("Write the UI strings seen without a translation to Saved/Logs/DLLoc_Missing_<lang>.txt."),
		FConsoleCommandDelegate::CreateLambda([]()
		{
			const FDictionary& D = Dict();
			TArray<FString> Lines = D.Missing.Array();
			Lines.Sort();
			const FString Path = FPaths::ProjectLogDir() / FString::Printf(TEXT("DLLoc_Missing_%s.txt"), *CurrentCode());
			FFileHelper::SaveStringArrayToFile(Lines, *Path, FFileHelper::EEncodingOptions::ForceUTF8);
			UE_LOG(LogDLLoc, Display, TEXT("%d missing strings -> %s"), Lines.Num(), *Path);
		}));
}

namespace DLLoc
{
	FString S(const FString& English)
	{
		using namespace DLLocPrivate;
		if (English.IsEmpty() || !IsInGameThread() || CVarLocEnable.GetValueOnGameThread() == 0) { return English; }
		EnsureLoaded();
		FDictionary& D = Dict();
		if (D.Language.IsEmpty() || !IsWorthLooking(English)) { return English; }
		if (const FString* Hit = D.Cache.Find(English)) { return *Hit; }
		const FString Out = TranslateInner(English, 0, nullptr);
		if (D.Cache.Num() >= MaxCache) { D.Cache.Reset(); }
		D.Cache.Add(English, Out);
		if (Out == English && D.Missing.Num() < MaxMissing) { D.Missing.Add(English); }
		return Out;
	}

	FText T(const FString& English)
	{
		return FText::FromString(S(English));
	}

	FText T(const FText& Text)
	{
		if (Text.IsEmpty() || !IsActive()) { return Text; }
		const FString& Display = Text.ToString();
		if (const FString* Source = FTextInspector::GetSourceString(Text))
		{
			if (!Source->Equals(Display, ESearchCase::CaseSensitive)) { return Text; }   // already localized natively
		}
		const FString Out = S(Display);
		return Out.Equals(Display, ESearchCase::CaseSensitive) ? Text : FText::FromString(Out);
	}

	FString English(const FString& Display)
	{
		using namespace DLLocPrivate;
		if (!IsActive()) { return Display; }
		const FString* En = Dict().Reverse.Find(Display);
		return En ? *En : Display;
	}

	bool IsActive()
	{
		using namespace DLLocPrivate;
		if (!IsInGameThread() || CVarLocEnable.GetValueOnGameThread() == 0) { return false; }
		EnsureLoaded();
		return !Dict().Language.IsEmpty();
	}

	FString CurrentLanguage()
	{
		return DLLocPrivate::CurrentCode();
	}

	const TArray<TPair<FString, FString>>& AvailableLanguages()
	{
		static const TArray<TPair<FString, FString>> Langs = {
			TPair<FString, FString>(TEXT("en"), TEXT("English")),
			TPair<FString, FString>(TEXT("sk"), TEXT("Slovenčina")),
		};
		return Langs;
	}

	void SetLanguage(const FString& Code)
	{
		if (Code.IsEmpty() || Code == CurrentLanguage()) { return; }
		// Saves [Internationalization] Language + Locale in GameUserSettings.ini, read again at the next start.
		UKismetInternationalizationLibrary::SetCurrentLanguageAndLocale(Code, /*SaveToConfig*/ true);
		// OnCultureChanged reloads the dictionary (hook in EnsureLoaded).
	}

	FText LanguagePickerLabel()
	{
		const TArray<TPair<FString, FString>>& Langs = AvailableLanguages();
		const FString Cur = CurrentLanguage();
		FString Native = Cur;
		for (const TPair<FString, FString>& L : Langs) { if (L.Key == Cur) { Native = L.Value; break; } }
		// FText::ToUpper is culture aware (Slovenčina -> SLOVENČINA).
		return FText::Format(NSLOCTEXT("DLLoc", "LanguagePicker", "LANGUAGE  ‹ {0} ›"), FText::AsCultureInvariant(Native).ToUpper());
	}

	void CycleLanguage(int32 Direction)
	{
		const TArray<TPair<FString, FString>>& Langs = AvailableLanguages();
		if (Langs.Num() < 2) { return; }
		const FString Cur = CurrentLanguage();
		int32 Index = 0;
		for (int32 i = 0; i < Langs.Num(); ++i) { if (Langs[i].Key == Cur) { Index = i; break; } }
		Index = (Index + (Direction < 0 ? Langs.Num() - 1 : 1)) % Langs.Num();
		SetLanguage(Langs[Index].Key);
	}
}

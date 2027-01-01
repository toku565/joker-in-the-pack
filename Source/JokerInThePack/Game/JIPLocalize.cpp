#include "Game/JIPLocalize.h"

namespace
{
	struct FZhRow { const TCHAR* Ja; const TCHAR* Zh; };
	const FZhRow ZhRows[] = {
#include "Game/JIPLocalizeZhData.inl"
	};

	bool GChinese = false;

	struct FToken { bool bPlaceholder = false; bool bNumeric = false; FString Text; };

	// "%d個 %s %.1f %%" のような書式を、文字と差し込み口に分ける
	void Tokenize(const FString& F, TArray<FToken>& Out)
	{
		FString Lit;
		for (int32 I = 0; I < F.Len(); ++I)
		{
			if (F[I] != TEXT('%')) { Lit.AppendChar(F[I]); continue; }
			if (I + 1 < F.Len() && F[I + 1] == TEXT('%')) { Lit.AppendChar(TEXT('%')); ++I; continue; }
			int32 J = I + 1;
			while (J < F.Len() && (F[J] == TEXT('.') || FChar::IsDigit(F[J]))) { ++J; }
			if (J >= F.Len()) { Lit.AppendChar(F[I]); continue; }
			const TCHAR Conv = F[J];
			// 効果の「+15%」など、書式でない % は本文に残す
			if (Conv != TEXT('d') && Conv != TEXT('f') && Conv != TEXT('s')) { Lit.AppendChar(F[I]); continue; }
			if (!Lit.IsEmpty()) { FToken T; T.Text = Lit; Out.Add(T); Lit.Reset(); }
			FToken P;
			P.bPlaceholder = true;
			P.bNumeric = Conv != TEXT('s');
			Out.Add(P);
			I = J;
		}
		if (!Lit.IsEmpty()) { FToken T; T.Text = Lit; Out.Add(T); }
	}

	struct FTemplate { TArray<FToken> JaTokens; TArray<FToken> ZhTokens; };

	struct FTables
	{
		TMap<FString, FString> Exact;
		TArray<FTemplate> Templates;
		TMap<FString, FString> Cache;
		TSet<FString> Reported;
		TSet<FString> Done;                         // すでに中国語にした文字列 (もう一度通っても、そのまま)
		TArray<TPair<FString, FString>> ByLength;   // 部分置き換え用 (長い順)
		FTables()
		{
			for (const FZhRow& R : ZhRows)
			{
				const FString Ja = R.Ja, Zh = R.Zh;
				if (Ja.Contains(TEXT("%")))
				{
					FTemplate T;
					Tokenize(Ja, T.JaTokens);
					if (T.JaTokens.Num() != 1 || T.JaTokens[0].bPlaceholder)
					{
						Tokenize(Zh, T.ZhTokens);
						Templates.Add(MoveTemp(T));
						continue;
					}
				}
				Exact.Add(Ja, Zh);
				if (Ja.Len() >= 2) { ByLength.Add(TPair<FString, FString>(Ja, Zh)); }
			}
			ByLength.Sort([](const TPair<FString, FString>& A, const TPair<FString, FString>& B) { return A.Key.Len() > B.Key.Len(); });
		}
	};

	FTables& Tables() { static FTables T; return T; }

	bool HasJa(const FString& S)
	{
		for (TCHAR C : S) { if ((C >= 0x3040 && C <= 0x30FF) || (C >= 0x4E00 && C <= 0x9FFF)) { return true; } }
		return false;
	}

	bool Match(const FString& S, const TArray<FToken>& Toks, TArray<FString>& Caps)
	{
		int32 Pos = 0;
		for (int32 I = 0; I < Toks.Num(); ++I)
		{
			const FToken& T = Toks[I];
			if (!T.bPlaceholder)
			{
				if (S.Mid(Pos, T.Text.Len()) != T.Text) { return false; }
				Pos += T.Text.Len();
				continue;
			}
			int32 End;
			if (T.bNumeric)
			{
				End = Pos;
				while (End < S.Len() && (FChar::IsDigit(S[End]) || S[End] == TEXT('-') || S[End] == TEXT('+') || S[End] == TEXT('.') || S[End] == TEXT(','))) { ++End; }
				if (End == Pos) { return false; }
			}
			else if (I + 1 < Toks.Num() && !Toks[I + 1].bPlaceholder)
			{
				End = S.Find(Toks[I + 1].Text, ESearchCase::CaseSensitive, ESearchDir::FromStart, Pos);
				if (End == INDEX_NONE) { return false; }
			}
			else if (I + 1 < Toks.Num()) { return false; }   // 差し込み口が続く形は扱わない
			else { End = S.Len(); }
			Caps.Add(S.Mid(Pos, End - Pos));
			Pos = End;
		}
		return Pos == S.Len();
	}

	FString Translate(const FString& S, int32 Depth)
	{
		if (S.IsEmpty() || !HasJa(S)) { return S; }
		FTables& T = Tables();
		if (const FString* Hit = T.Exact.Find(S)) { return *Hit; }
		for (const FTemplate& Tp : T.Templates)
		{
			TArray<FString> Caps;
			if (!Match(S, Tp.JaTokens, Caps)) { continue; }
			FString Out;
			int32 Ci = 0;
			for (const FToken& Z : Tp.ZhTokens)
			{
				if (!Z.bPlaceholder) { Out += Z.Text; }
				else if (Ci < Caps.Num()) { Out += (Depth < 3 && !Z.bNumeric) ? Translate(Caps[Ci], Depth + 1) : Caps[Ci]; ++Ci; }
			}
			return Out;
		}
		// 複数行・複数の文に分けて訳せるか
		if (S.Contains(TEXT("\n")))
		{
			TArray<FString> Lines;
			S.ParseIntoArray(Lines, TEXT("\n"), false);
			FString Out;
			for (int32 I = 0; I < Lines.Num(); ++I) { Out += (I ? TEXT("\n") : TEXT("")) + Translate(Lines[I], Depth + 1); }
			return Out;
		}
		// 最後の手段: 表の言葉が文の中にあれば、その部分だけ置き換える ("ステップ 1 / 10" など)
		FString Out = S;
		for (const TPair<FString, FString>& P : T.ByLength) { if (Out.Contains(P.Key)) { Out = Out.Replace(*P.Key, *P.Value); } }
		return Out;
	}
}

void JIPLoc::SetChinese(bool bChinese) { GChinese = bChinese; }
bool JIPLoc::IsChinese() { return GChinese; }

FString JIPLoc::Localize(const FString& Ja)
{
	if (!GChinese || Ja.IsEmpty()) { return Ja; }
	FTables& T = Tables();
	if (const FString* C = T.Cache.Find(Ja)) { return *C; }
	if (T.Done.Contains(Ja)) { return Ja; }
	if (!HasJa(Ja)) { return Ja; }
	const FString Out = Translate(Ja, 0);
	if (T.Cache.Num() > 3000) { T.Cache.Reset(); }
	T.Cache.Add(Ja, Out);
	if (T.Done.Num() > 6000) { T.Done.Reset(); }
	T.Done.Add(Out);
	bool bKana = false;
	for (TCHAR C : Out) { if (C >= 0x3040 && C <= 0x30FF) { bKana = true; break; } }
	if (bKana && !T.Exact.Contains(Ja) && !T.Reported.Contains(Ja) && T.Reported.Num() < 200)
	{
		T.Reported.Add(Ja);
		UE_LOG(LogTemp, Warning, TEXT("JIPLoc: no Chinese translation: %s"), *Ja);
	}
	return Out;
}

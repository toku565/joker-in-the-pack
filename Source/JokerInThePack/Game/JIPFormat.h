#pragma once

#include "CoreMinimal.h"

// 画面表示用の書式 (ユニティビルドで重複しないよう共通ヘッダーに置く)
namespace JIPFormat
{
	// セント -> "$1,234.56"
	inline FString Money(int64 Cents)
	{
		const bool bNeg = Cents < 0;
		const int64 Abs = bNeg ? -Cents : Cents;
		FString Whole = FString::Printf(TEXT("%lld"), static_cast<long long>(Abs / 100));
		for (int32 I = Whole.Len() - 3; I > 0; I -= 3)
		{
			Whole.InsertAt(I, TEXT(","));
		}
		return FString::Printf(TEXT("%s$%s.%02lld"), bNeg ? TEXT("-") : TEXT(""), *Whole, static_cast<long long>(Abs % 100));
	}

	// 秒 -> "01:02:03"
	inline FString Clock(float Seconds)
	{
		const int32 Sec = FMath::Max(0, FMath::FloorToInt(Seconds));
		return FString::Printf(TEXT("%02d:%02d:%02d"), Sec / 3600, (Sec / 60) % 60, Sec % 60);
	}

	inline FString Num(int64 V)
	{
		return FText::AsNumber(V).ToString();
	}
}

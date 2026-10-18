#pragma once

#include "CoreMinimal.h"

/**
 * 中国語 (簡体字) 表示。ソースコードの文字列は日本語と英語だけで、中国語のときは、日本語の文字列 (jip::IsJapanese() は真のまま) を、
 * 文字を描く直前に、表 (Tools/zh_hans.tsv → JIPLocalizeZhData.inl) で中国語に置き換える。
 * 表に「%d」「%s」などの書式を含む文字列は、型 (テンプレート) として照合し、数字や名前の部分を、その場で (名前は訳しながら) 差し込む。
 * 表に無い文字列は、日本語のまま出る (ログに一度だけ出す)。
 */
namespace JIPLoc
{
	void SetChinese(bool bChinese);
	bool IsChinese();
	// 中国語のときだけ変換する。それ以外は、そのまま返す
	FString Localize(const FString& Ja);
}

#pragma once

#include "CoreMinimal.h"

class UStaticMesh;
class UMaterialInterface;
struct FMeshDescription;

// カード1枚のメッシュを実行時に作る (角丸・厚みあり)。
// 頂点カラーで面を区別する: R=表, G=裏, B=縁。UV0 は各面で 0..1。
// 寸法はポーカーサイズ 6.3 x 8.8cm。X が幅、Y が長さ、Z が厚み (表が +Z)。
namespace JIPCardMesh
{
	constexpr float HalfWidth = 3.15f;
	constexpr float HalfLength = 4.4f;
	constexpr float HalfThickness = 0.03f; // 見た目の厚み (当たり判定は別)

	// 実行時に作る (Nanite なし。アセット SM_Card が無いときの予備)
	UStaticMesh* CreateCardMesh(UObject* Outer, UMaterialInterface* Material);
	// メッシュの中身だけ作る (エディタで Nanite 付きアセットを作るときにも使う)
	void BuildCardDescription(FMeshDescription& Desc);
	// 影専用の板 (2 三角形)。影を落とすカードに使う
	void BuildShadowDescription(FMeshDescription& Desc);
	UStaticMesh* CreateShadowMesh(UObject* Outer, UMaterialInterface* Material);
}

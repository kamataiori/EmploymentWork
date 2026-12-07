#pragma once
#include "../Core/EmitterAsset.h"

#include <string>
#include <vector>

namespace jparticle::editor {

// ===============================================
// 新規作成用のエミッタのひな形
// 「作った瞬間に見た目が出ている」状態から調整を始められるようにする。
// ここにあるのは見た目の出発点となるデータだけ（JSON の形式は通常のエミッタと同じ）
// ===============================================
// 一緒に作る補助の Emitter（花火の尾や火花など）
struct EmitterTemplateHelper {
	std::string suffix;      // 名前の後ろに付ける（NE_<名前>_<suffix>）
	EmitterAsset asset;
	// false: サブエミッタの出す先として作るだけ / true: System にも並べて一緒に再生する（回復のリングなど）
	bool addAsSlot = false;
};

struct EmitterTemplate {
	std::string id;          // 名前の元（NE_<id>）
	std::string label;       // 一覧に出す名前
	std::string description; // 一覧に出す説明
	EmitterAsset asset;      // 中身（name は作成時に決める）
	// 一緒に作る Emitter。asset（と helpers）の subEmitters では emitterName に suffix を書いておき、
	// 作成時に実際の名前へ置き換える
	std::vector<EmitterTemplateHelper> helpers;
};

// textureDirectory：テクスチャのフォルダ（"<フォルダ>/circle.png" のように参照する）
std::vector<EmitterTemplate> MakeEmitterTemplates(const std::string& textureDirectory);

} // namespace jparticle::editor

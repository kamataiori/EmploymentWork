#pragma once
#include "../Core/EmitterAsset.h"

#include <vector>

namespace jparticle::editor {

// ===============================================
// 右側のセクション（モジュール）と、そこへ「+ 機能を追加」で付け外しする追加機能の一覧。
// 新しい機能を足すときは Feature に1つ足し、EmitterFeatures.cpp の表と
// ParticleEditor::DrawFeatureBody に中身を書く。
// ===============================================
enum class ModuleSection {
	Spawn,     // 発生
	Initial,   // 出た瞬間の状態
	Motion,    // 動き
	Look,      // 見た目
	Lifetime,  // 寿命と変化
};

enum class Feature {
	Drag,      // 空気抵抗
	CurlNoise, // カールノイズ
	SpawnShape,      // 発生の形
	SpawnByDistance, // 移動距離ごとに発生
	ColorRandom,     // 色ランダム
	Vortex,          // 渦・引き寄せ
	FloorCollision,  // 地面で跳ねる
	SubEmitters,     // サブエミッタ
	TimedBursts,     // 決まった時刻に出す
	SpawnRateCurve,  // 時間で発生量を変える
	Prewarm,         // 最初から満ちた状態で始める
	Notify,          // ゲームに知らせる
	Ribbon,          // 帯でつなぐ（トレイル）
	Count,
};

struct FeatureInfo {
	ModuleSection section;
	const char* id;          // ImGui の ID 用（ASCII）
	const char* label;       // 表示名
	const char* description; // 追加メニューに出す説明
};

const FeatureInfo& GetFeatureInfo(Feature feature);

// section に属する機能（表の順）
std::vector<Feature> FeaturesIn(ModuleSection section);

bool IsFeatureEnabled(const EmitterAsset& emitter, Feature feature);

// GPU で計算するときは効かない機能（粒ごとのできごとを CPU に返せないもの）
bool IsFeatureCpuOnly(Feature feature);

// 既定値で付ける / 外す（外すと設定も既定値に戻る）
void AddFeature(EmitterAsset& emitter, Feature feature);
void RemoveFeature(EmitterAsset& emitter, Feature feature);

} // namespace jparticle::editor

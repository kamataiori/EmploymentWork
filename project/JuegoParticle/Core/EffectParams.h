#pragma once
#include "EffectHandle.h"
#include "ParticleMath.h"

#include <string>

namespace jparticle {

// ===============================================
// 再生ごとの上書き値（ゲームから Play / SetParams で渡す）
// 同じアセットを「色だけ変える」「ボスのときだけ大きく」のように使い分けるためのもの。
// すべて倍率。既定値（1）なら何も変わらない。サブエミッタにも同じ値が伝わる
// ===============================================
struct EffectParams {
	Vec4  color{ 1.0f, 1.0f, 1.0f, 1.0f }; // 色に掛ける（α も）
	float size = 1.0f;                     // 粒の大きさ
	float speed = 1.0f;                    // 出たときの速さ（重力などはそのまま）
	float count = 1.0f;                    // 出す数（端数は確率で丸める）
};

// ===============================================
// ゲームへ知らせるできごと（ParticleWorld::GetEvents）
// ===============================================
enum class EffectEventType {
	Finished,         // エフェクトが終わって片付けられた（AutoRelease のみ）
	ParticleSpawned,  // 「ゲームに知らせる」を付けた Emitter の粒が生まれた
	ParticleDied,     // 同じく、粒が消えた
	ParticleHitFloor, // 同じく、粒が床に当たった
};

struct EffectEvent {
	EffectHandle    handle;
	EffectEventType type = EffectEventType::Finished;
	std::string     effectName; // 再生した System（単体再生なら Emitter）の名前
	std::string     tag;        // 「ゲームに知らせる」のタグ（Finished では空）
	Vec3            position{}; // ワールド座標（Finished ではエフェクトの位置）
	Vec3            velocity{};
};

} // namespace jparticle

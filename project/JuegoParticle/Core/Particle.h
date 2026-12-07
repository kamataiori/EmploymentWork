#pragma once
#include "ParticleMath.h"

#include <cstdint>

namespace jparticle {

// ===============================================
// 粒子1個の実行時状態
// ・EmitterInstance がこの配列を持つ
// ・useLocalSpace のエミッタでは position はエミッタ基準の相対座標
// ===============================================
struct Particle {
	Vec3 position{};
	Vec3 velocity{};

	Vec3 rotation{};
	Vec3 rotationSpeed{};

	Vec3 scale{ 1.0f, 1.0f, 1.0f };
	Vec3 scaleSpeed{};
	Vec3 initialScale{ 1.0f, 1.0f, 1.0f }; // カーブ適用前の基準スケール

	Vec4 color{ 1.0f, 1.0f, 1.0f, 1.0f };
	Vec4 initialColor{ 1.0f, 1.0f, 1.0f, 1.0f }; // カーブ適用前の基準色

	// 帯でつなぐ（トレイル）でエミッタの軸に広げるとき、生まれた瞬間のその軸の向き（ワールド）
	Vec3 ribbonAxis{ 0.0f, 1.0f, 0.0f };
	// 帯の区切り。発生を止めて再開するたびに変わり、値が違う粒どうしはつながない（剣の1振りごとに別の帯にする）
	uint32_t ribbonStrip = 0;

	uint32_t id = 0;      // エミッタ内で一意（サブエミッタが「どの粒についていくか」に使う）

	float life = 0.0f;    // 生存している時間
	float maxLife = 1.0f; // 寿命
	bool  active = false;

	// 0〜1 の正規化された年齢
	float NormalizedAge() const { return maxLife > 0.0f ? life / maxLife : 1.0f; }
};

} // namespace jparticle

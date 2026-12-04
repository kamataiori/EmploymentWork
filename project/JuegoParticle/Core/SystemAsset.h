#pragma once

#include <string>
#include <vector>

namespace jparticle {

// ===============================================
// System の中の1スロット：どのエミッタを、いつから何秒鳴らすか
// ===============================================
struct EmitterSlot {
	// duration にこの値以下を入れると「自動停止しない」
	static constexpr float kNoDuration = -1.0f;

	std::string emitterName;            // 参照する EmitterAsset 名
	float startTime = 0.0f;             // System 再生開始から何秒後に Play するか
	float duration = kNoDuration;       // Play してから何秒で Stop するか
	bool  autoPlay = true;              // startTime に達したら自動で Play するか

	bool HasDuration() const { return duration > 0.0f; }
};

// ===============================================
// SystemAsset（旧 ParticleSystem の「設定」部分）
// 複数エミッタを束ねた1つのエフェクトの「設計図」。実行時の状態は持たない。
// Resources/ParticleSystem/<name>.json に対応する。
// ===============================================
struct SystemAsset {
	std::string name;
	float duration = 0.0f; // 0 以下なら長さ未設定（ループ判定しない）
	bool  loop = false;
	std::vector<EmitterSlot> emitters;

	bool HasDuration() const { return duration > 0.0f; }
};

} // namespace jparticle

#pragma once
#include <cstdint>

namespace jparticle {

// 再生中エフェクトを指すハンドル。インスタンスが消えると ParticleWorld::Find が nullptr を返す。
// ゲーム側のヘッダはこのファイルだけ include すれば持てるよう分けてある
struct EffectHandle {
	uint32_t id = 0;
	bool IsValid() const { return id != 0; }
	bool operator==(const EffectHandle& other) const { return id == other.id; }
};

} // namespace jparticle

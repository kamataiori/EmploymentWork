#pragma once
#include "ParticleMath.h"

#include <cstdint>

namespace jparticle {

// ===============================================
// ノイズ（パーティクルの動き用）
// 乱数表を持たず、格子点の座標と seed からハッシュで勾配を決める（状態なし・スレッド安全）。
// ===============================================

// 3D グラディエントノイズ（Perlin 方式）。値はおよそ -1〜1。
// gradient が非 null なら p に対する勾配（解析解）も返す
float GradientNoise(const Vec3& p, uint32_t seed, Vec3* gradient);

// 3つのノイズをベクトルポテンシャルとみなした回転（curl）。
// 発散 0 の流れ場なので、粒子が1点に集まったり散らばりすぎたりせず、渦を巻いて流れる。
// 大きさはおおむね 1 前後になるよう正規化してある。
Vec3 CurlNoise(const Vec3& p, uint32_t seed);

} // namespace jparticle

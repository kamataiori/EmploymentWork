#pragma once
#include <cstddef>

// ===============================================
// CPU（EmitterInstance）と GPU（JParticleSim.CS.hlsl に渡す定数）で同じ値を使うための定数
// ===============================================
namespace jparticle::sim {

// 重力加速度（m/秒^2、下向き）
inline constexpr float kGravity = -9.81f;
// 「ランダムな位置」を付けたときの散らばり（±m）
inline constexpr float kRandomPositionExtent = 1.0f;
// 円すいの広がりの上限（度）
inline constexpr float kMaxConeAngle = 180.0f;

// GPU で計算するときのカーブ・グラデーションの点の上限（これより多いと等間隔に取り直す）
inline constexpr size_t kMaxGpuCurveKeys = 8;

} // namespace jparticle::sim

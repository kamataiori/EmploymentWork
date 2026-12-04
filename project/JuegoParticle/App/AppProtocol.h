#pragma once
// ===============================================
// 単体エディタ（ParticleEditorApp）と外部（ゲームなど）の取り決め
// ・ウィンドウクラス名で起動中のエディタを探せる
// ・WM_COPYDATA（dwData = kCopyDataOpenAsset, 中身 = UTF-8 のアセット名）で
//   起動中のエディタにアセットを開かせられる
// ===============================================
#include <cstdint>

namespace jparticle::app {

inline constexpr const wchar_t* kWindowClassName = L"JuegoParticleEditor";

// WM_COPYDATA の種類（"JPOA" = JuegoParticle Open Asset）
inline constexpr std::uintptr_t kCopyDataOpenAsset = 0x4A504F41;

} // namespace jparticle::app

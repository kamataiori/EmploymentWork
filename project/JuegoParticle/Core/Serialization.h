#pragma once
#include "EmitterAsset.h"
#include "SystemAsset.h"

#include <string>

// ===============================================
// アセット <-> JSON 文字列 の変換
//
// ・JSON ライブラリ（nlohmann）は .cpp 内に閉じ込め、ヘッダには出さない
// ・旧 ParticlePresetLibrary / ParticleSystemManager が書いた JSON をそのまま読める
// ・書き出すキーも旧形式と同じ（旧コードでも読める）。"version" を追加している
// ===============================================
namespace jparticle {

// 現在の書き出しフォーマットのバージョン
inline constexpr int kAssetFormatVersion = 1;

std::string SerializeEmitter(const EmitterAsset& asset);
// 失敗時は false を返し、error にメッセージを入れる（nullptr 可）
bool DeserializeEmitter(const std::string& text, EmitterAsset& out, std::string* error = nullptr);

std::string SerializeSystem(const SystemAsset& asset);
bool DeserializeSystem(const std::string& text, SystemAsset& out, std::string* error = nullptr);

} // namespace jparticle

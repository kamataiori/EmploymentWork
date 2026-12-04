#pragma once
#include "ParticleMath.h"
#include "Curve.h"

#include <cstdint>
#include <string>

namespace jparticle {

// ===============================================
// 列挙型
// ※ JSON には整数で保存されるため、値の並びは旧 VertexDataType / BlendMode と一致させている。
//    並びを変えると既存アセットが壊れるので、追加は必ず末尾に。
// ===============================================

// 粒子1個の形状
enum class MeshShape : int {
	Plane = 0,
	Ring = 1,
	Cylinder = 2,
};

// ブレンドモード
enum class BlendMode : int {
	None = 0,     // ブレンドなし
	Normal = 1,   // 通常αブレンド
	Add = 2,      // 加算
	Subtract = 3, // 減算
	Multiply = 4, // 乗算
	Screen = 5,   // スクリーン
	Count,        // 個数（値として使わない）
};

// ===============================================
// ランダム範囲
// ===============================================
struct RandomRange3 {
	bool useRandom = false;
	Vec3 minValue{};
	Vec3 maxValue{};
};

struct RandomRange1 {
	bool useRandom = false;
	float minValue = 0.0f;
	float maxValue = 0.0f;
};

// ===============================================
// 追加機能（エディタの「+ 機能を追加」で付け外しするもの）
// ・enabled == false のときは何もしない（JSON にも書き出さない）
// ・既定値は「付けた直後にそれらしく効く」値にしてある
// ===============================================

// 空気抵抗：速度が毎秒 exp(-strength) 倍に減っていく
struct DragFeature {
	static constexpr float kDefaultStrength = 2.0f;

	bool  enabled = false;
	float strength = kDefaultStrength; // 1/秒
};

// カールノイズ：渦を巻く流れに乗せる（発散しないので粒子が1点に集まらない）
struct CurlNoiseFeature {
	static constexpr float kDefaultStrength = 1.5f;
	static constexpr float kDefaultFrequency = 0.6f;
	static constexpr float kDefaultScrollSpeed = 0.3f;

	bool  enabled = false;
	float strength = kDefaultStrength;       // 流れの速さ（m/秒）。asForce のときは加速度（m/秒^2）
	float frequency = kDefaultFrequency;     // 細かさ（1m あたりの渦の数の目安）
	float scrollSpeed = kDefaultScrollSpeed; // 渦の模様が時間で変わる速さ
	bool  asForce = false;                   // false: 流れに乗る（位置に足す） / true: 速度に足していく
	Curve1D strengthCurve;                   // NormalizedAge に対する強さの倍率
};

// ===============================================
// 各モジュール（Niagara のモジュール相当）
// ===============================================

// --- Emitter Settings ---
struct EmitterSettingsModule {
	MeshShape   vertexType = MeshShape::Plane;
	std::string textureFilePath;
	BlendMode   blendMode = BlendMode::Normal;
};

// --- Emitter Spawn ---
struct EmitterSpawnModule {
	uint32_t count = 10;            // 1回の発生数
	float    frequency = 1.0f;      // 発生間隔(秒)。0 以下なら毎フレーム発生
	bool     repeat = false;        // 繰り返し発生するか
	bool     useRandomPosition = false;
	bool     useLocalSpace = false; // true: 粒子座標をエミッタ基準の相対座標で持つ
};

// --- Particle Spawn ---
struct ParticleSpawnModule {
	Vec3 initialScale{ 1.0f, 1.0f, 1.0f };
	RandomRange3 initialScaleRandom;

	Vec3 initialRotate{};
	RandomRange3 initialRotateRandom;

	Vec3 initialOffset{};
	RandomRange3 initialOffsetRandom; // エミッタからの相対オフセット
};

// --- Particle Update ---
struct ParticleUpdateModule {
	float lifeTime = 1.0f;
	RandomRange1 lifeTimeRandom;
	Vec3 velocity{};
	RandomRange3 velocityRandom;
	Vec3 rotationSpeed{};
	RandomRange3 rotationRandom;
	Vec3 scaleSpeed{};
	RandomRange3 scaleRandom;
	bool useGravity = false;

	// NormalizedAge に対するスケール倍率
	Curve1D scaleCurve;

	// 追加機能
	DragFeature drag;
	CurlNoiseFeature curlNoise;
};

// --- Render ---
struct RenderModule {
	Vec4 color{ 1.0f, 1.0f, 1.0f, 1.0f };
	bool useBillboard = true;
	bool flipY = false;

	// 色の強さ / α の倍率カーブ
	Curve1D colorCurve;
	// 色そのものを変えるグラデーション
	ColorGradient colorGradient;
	// age(0〜1) → グラデーションの t(0〜1)
	Curve1D gradientTimeCurve;
};

// ===============================================
// EmitterAsset（旧 ParticlePreset）
// 1種類のエミッタの「設計図」。実行時の状態は持たない。
// Resources/Particle/<name>.json に対応する。
// ===============================================
struct EmitterAsset {
	std::string name;

	EmitterSettingsModule emitterSettings;
	EmitterSpawnModule    emitterSpawn;
	ParticleSpawnModule   particleSpawn;
	ParticleUpdateModule  particleUpdate;
	RenderModule          render;
};

} // namespace jparticle

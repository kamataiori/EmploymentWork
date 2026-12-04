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

// 発生の形（値は JSON に整数で保存される。追加は末尾に）
enum class SpawnShape : int {
	Sphere = 0,        // 球の中
	SphereSurface = 1, // 球の表面
	Disc = 2,          // 円（面）
	Circle = 3,        // 円周（リング）
	Cone = 4,          // 円すい
	Count,
};

// 発生の形：形の中から出し、中心から外向きに飛ばす
// ・円と円すいは「上（+Y）」が基準の向き。rotate で傾ける
// ・エミッタの回転にも合わせる（銃口・剣の向きなど）
struct SpawnShapeFeature {
	static constexpr float kDefaultRadius = 0.5f;
	static constexpr float kDefaultConeAngle = 30.0f;
	static constexpr float kDefaultOutwardSpeed = 3.0f;

	bool enabled = false;
	SpawnShape shape = SpawnShape::SphereSurface;
	float radius = kDefaultRadius;
	float coneAngle = kDefaultConeAngle;       // 円すいの広がり（中心からの角度・度）
	Vec3  rotate{};                            // 形の傾き（度）
	float outwardSpeed = kDefaultOutwardSpeed; // 外向きの速さ（m/秒）。マイナスで内向き
	RandomRange1 outwardSpeedRandom;
};

// 移動距離ごとに発生：エミッタが spacing 進むごとに1個出す（弾・剣の軌跡）
struct SpawnByDistanceFeature {
	static constexpr float kDefaultSpacing = 0.2f;

	bool  enabled = false;
	float spacing = kDefaultSpacing; // 何 m ごとに出すか
	bool  distanceOnly = true;       // true: 時間では出さない（移動したときだけ）
};

// 色ランダム：「色」と otherColor の間でランダムに決める
struct ColorRandomFeature {
	bool enabled = false;
	Vec4 otherColor{ 1.0f, 1.0f, 1.0f, 1.0f };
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

	// 追加機能
	SpawnShapeFeature shape;
	SpawnByDistanceFeature byDistance;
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

	// 追加機能
	ColorRandomFeature colorRandom;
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

#pragma once
#include "ParticleMath.h"
#include "Curve.h"

#include <cstdint>
#include <string>
#include <vector>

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
	Arc = 3,      // 弧（三日月形の板。斬撃）。太さと角度は EmitterSettingsModule::arc
};

// 弧（斬撃）の形。XY 面に置かれ、外側の半径は 1。+Y を中心に左右へ angle 度ひらく。
// テクスチャの U は左端 0 → 右端 1（右端が振りの先頭）、V は外側 0 → 内側 1
struct ArcShapeSettings {
	static constexpr float kDefaultAngle = 150.0f;
	static constexpr float kMinAngle = 10.0f;
	static constexpr float kMaxAngle = 360.0f;
	static constexpr float kDefaultThickness = 0.35f;
	static constexpr float kMinThickness = 0.02f;
	static constexpr float kMaxThickness = 1.0f;

	float angle = kDefaultAngle;         // ひらく角度（度）
	float thickness = kDefaultThickness; // 一番太いところの幅（外側の半径に対する割合）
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

// 決まった時刻に一度に出す（複数回）。付けている間は「一度に / 出し続ける / 間隔をあけて」の発生は使わない。
// 最後の時刻を過ぎたら発生を終える
struct TimedBurst {
	static constexpr uint32_t kDefaultCount = 10;
	float    time = 0.0f;           // 再生開始からの秒数
	uint32_t count = kDefaultCount; // その時刻に出す数
};
struct TimedBurstsFeature {
	bool enabled = false;
	std::vector<TimedBurst> bursts;
};

// 時間で発生量を変える：再生開始からの時間（duration 秒を 0〜1 とみなす）→ 1回に出す数の倍率
struct SpawnRateCurveFeature {
	static constexpr float kDefaultDuration = 2.0f;
	bool    enabled = false;
	float   duration = kDefaultDuration; // カーブの横軸 0〜1 が何秒か
	bool    loop = false;                // duration ごとにカーブを最初から繰り返す
	Curve1D curve;
};

// 最初から満ちた状態で始める：再生開始時に time 秒ぶん先に進めておく（煙・オーラなど）
struct PrewarmFeature {
	static constexpr float kDefaultTime = 2.0f;
	bool  enabled = false;
	float time = kDefaultTime;
};

// 帯でつなぐ（トレイル）：粒を生まれた順につないで帯として描く（剣の軌跡・弾の尾）
//  幅は粒の大きさの X、色・透明度は粒の色。テクスチャの U は新しい側 1 → 古い側 0、V は帯の向きの + 側 0 → - 側 1
//  CPU で計算するときだけ使える
enum class RibbonFacing : int {
	Camera = 0,   // いつもカメラの方を向く（弾の尾・光の筋）
	EmitterX = 1, // 生まれたときのエミッタの X 軸の向きに広げる（剣の刃の向き）
	EmitterY = 2,
	EmitterZ = 3,
	Count,
};

struct RibbonFeature {
	bool enabled = false;
	RibbonFacing facing = RibbonFacing::Camera;
};

// 色ランダム：「色」と otherColor の間でランダムに決める
struct ColorRandomFeature {
	bool enabled = false;
	Vec4 otherColor{ 1.0f, 1.0f, 1.0f, 1.0f };
};

// 渦・引き寄せ：中心（エミッタ位置＋ずれ）のまわりを回し、中心へ引き寄せる（チャージ・竜巻・オーラ）
struct VortexFeature {
	static constexpr float kDefaultOrbitSpeed = 0.5f;

	bool  enabled = false;
	Vec3  centerOffset{};                   // 中心のエミッタからのずれ（m）
	Vec3  axisTilt{};                       // 回る軸の傾き（度）。基準は上（+Y）
	float orbitSpeed = kDefaultOrbitSpeed;  // 回る速さ（周/秒）。マイナスで逆回り
	float pullSpeed = 0.0f;                 // 中心へ向かう速さ（m/秒）。マイナスで外へ押し出す
	bool  killAtCenter = false;             // 中心に着いたら消す
};

// 地面で跳ねる：床（水平面）より下に行かないようにし、当たったら跳ね返す
struct FloorCollisionFeature {
	static constexpr float kDefaultBounce = 0.5f;
	static constexpr float kDefaultFriction = 0.2f;

	bool  enabled = false;
	float height = 0.0f;                  // 床の高さ（m）
	bool  relativeToEmitter = false;      // true: エミッタの高さからの相対 / false: ワールドの高さ
	float bounce = kDefaultBounce;        // 跳ね返り（0 = 跳ねない、1 = 同じ速さで跳ねる）
	float friction = kDefaultFriction;    // 当たるたびに横の速さを減らす割合（0〜1）
	bool  killOnHit = false;              // 当たったら消す
};

// サブエミッタを出すきっかけ（値は JSON に整数で保存される。追加は末尾に）
enum class SubEmitterTrigger : int {
	OnDeath = 0,    // 粒が消えたとき、その場所で
	WhileAlive = 1, // 粒が出ている間、粒についていく（粒が消えたら発生を止める）
	OnFloorHit = 2, // 粒が床に当たったとき（「地面で跳ねる」が必要）
	Count,
};

struct SubEmitterEntry {
	static constexpr float kDefaultEmitDuration = 0.3f;

	std::string emitterName;                        // 出す Emitter
	SubEmitterTrigger trigger = SubEmitterTrigger::OnDeath;
	float chance = 1.0f;                            // 出す確率（0〜1）
	float inheritVelocity = 0.0f;                   // 粒の速度をどれだけ引き継ぐか（0〜1）
	// 「出し続ける」Emitter をその場で出すときに発生を続ける時間（秒）。ついていく場合は使わない
	float emitDuration = kDefaultEmitDuration;
};

// サブエミッタ：粒のできごと（消えた・床に当たった）や粒の位置で、別の Emitter を出す（花火・着弾後の煙）
// ゲームに知らせる：粒のできごとを ParticleWorld::GetEvents でゲームへ渡す（着地音・効果音など）
struct NotifyFeature {
	static constexpr float kDefaultMinInterval = 0.05f;
	bool        enabled = false;
	std::string tag;                            // ゲーム側で見分ける名前
	bool        onSpawn = false;                // 粒が生まれたとき
	bool        onDeath = true;                 // 粒が消えたとき
	bool        onFloorHit = false;             // 粒が床に当たったとき
	float       minInterval = kDefaultMinInterval; // 同じ Emitter から続けて知らせる最短の間隔（秒）
};

struct SubEmitterFeature {
	bool enabled = false;
	std::vector<SubEmitterEntry> entries;
};

// ===============================================
// 各モジュール（Niagara のモジュール相当）
// ===============================================

// 粒の計算をどこで行うか（UE5 Niagara の CPU / GPU シミュレーションと同じ考え方）
//  CPU: すべての機能が使える。粒の数は数千程度まで
//  GPU: 何万〜何十万の粒を出せる。粒ごとのできごとを CPU に返せないので、
//       サブエミッタ（出す側）と「ゲームに知らせる」は使えない
enum class SimTarget : int { CPU = 0, GPU = 1, Count };

// --- Emitter Settings ---
struct EmitterSettingsModule {
	static constexpr uint32_t kDefaultGpuMaxParticles = 16384;
	static constexpr uint32_t kMinGpuMaxParticles = 256;
	static constexpr uint32_t kMaxGpuMaxParticles = 1u << 20; // 約100万

	MeshShape   vertexType = MeshShape::Plane;
	std::string textureFilePath;
	BlendMode   blendMode = BlendMode::Normal;
	SimTarget   simTarget = SimTarget::CPU;
	uint32_t    gpuMaxParticles = kDefaultGpuMaxParticles; // GPU のとき同時に存在できる粒の上限（超えた分は出ない）
	ArcShapeSettings arc;                                  // vertexType が Arc のときの形
};

// --- Emitter Spawn ---
struct EmitterSpawnModule {
	uint32_t count = 10;            // 1回の発生数
	float    frequency = 1.0f;      // 発生間隔(秒)。0 以下なら毎フレーム発生
	bool     repeat = false;        // 繰り返し発生するか
	bool     useRandomPosition = false;
	bool     useLocalSpace = false; // true: 粒子座標をエミッタ基準の相対座標で持つ
	// エミッタの向きに合わせる：出る位置のずれ・速度・粒の向きをエミッタの回転で回す（敵の向きにビームを撃つ など）。
	// useLocalSpace と一緒なら、出た後の粒もエミッタの回転についていく
	bool     followEmitterRotation = false;

	// 追加機能
	SpawnShapeFeature shape;
	SpawnByDistanceFeature byDistance;
	TimedBurstsFeature bursts;
	SpawnRateCurveFeature rateCurve;
	PrewarmFeature prewarm;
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
	// NormalizedAge に対する動きの速さの倍率（速度そのものは変えず、進む量に掛ける）
	Curve1D speedCurve;

	// 追加機能
	DragFeature drag;
	CurlNoiseFeature curlNoise;
	VortexFeature vortex;
	FloorCollisionFeature floor;
};

// --- Render ---
struct RenderModule {
	Vec4 color{ 1.0f, 1.0f, 1.0f, 1.0f };
	bool useBillboard = true;
	bool flipY = false;
	// カメラを向かないとき、粒の「向き」の回転のあとにエミッタの回転も掛ける（斬撃をキャラの向きに合わせる）
	bool alignToEmitter = false;

	// 色の強さ / α の倍率カーブ
	Curve1D colorCurve;
	// 色そのものを変えるグラデーション
	ColorGradient colorGradient;
	// age(0〜1) → グラデーションの t(0〜1)
	Curve1D gradientTimeCurve;

	// 追加機能
	ColorRandomFeature colorRandom;
	RibbonFeature ribbon;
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

	// 追加機能
	SubEmitterFeature     subEmitters;
	NotifyFeature         notify;
};

// ----- エミッタの回転の扱い（CPU の計算・GPU の計算・描画で同じ判断をするための共通の決まり） -----

// ローカル空間で回転にもついていくか。そのとき粒はエミッタの回転を含まない座標で持ち、描くときに回す
inline bool RotatesInLocalSpace(const EmitterSpawnModule& spawn)
{
	return spawn.useLocalSpace && spawn.followEmitterRotation;
}

// 発生・計算に使うエミッタの回転（ローカル空間で回転についていくときは、描くときに回すので 0）
inline Vec3 SimulationRotation(const EmitterSpawnModule& spawn, const Vec3& emitterRotate)
{
	return RotatesInLocalSpace(spawn) ? Vec3{} : emitterRotate;
}

// 粒の向きにエミッタの回転を掛けるか（カメラを向く粒には掛けない）
inline bool AlignsToEmitter(const EmitterAsset& asset)
{
	return !asset.render.useBillboard && (asset.render.alignToEmitter || asset.emitterSpawn.followEmitterRotation);
}

} // namespace jparticle

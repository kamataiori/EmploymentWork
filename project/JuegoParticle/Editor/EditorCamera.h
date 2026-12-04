#pragma once
#include "../Core/ParticleMath.h"

#include <algorithm>
#include <cmath>

namespace jparticle::editor {

// ===============================================
// プレビュー用のオービットカメラ
// 注視点のまわりを回る。回転の規約は JuegoEngine の Camera と同じ
// （rotate.x = ピッチ(正で下向き), rotate.y = ヨー, R = X * Y * Z）。
// ===============================================
struct EditorCamera {
	static constexpr float kPitchLimit = 1.5f;     // 真上/真下を向き過ぎない
	static constexpr float kMinDistance = 0.5f;
	static constexpr float kMaxDistance = 500.0f;

	// 初期値：旧エディタのカメラ（(0,0,-20) から +Z を見る）と同じ距離で、床が見えるよう少し見下ろす
	static constexpr float kDefaultDistance = 20.0f;
	static constexpr float kDefaultPitch = 0.35f;

	Vec3  target{};
	float yaw = 0.0f;
	float pitch = kDefaultPitch;
	float distance = kDefaultDistance;
	float fovY = 0.45f; // ホストが自前で投影行列を作る場合に使う（ラジアン）

	void Reset() { *this = EditorCamera{}; }

	// カメラの前方向（ワールド）
	Vec3 Forward() const
	{
		return { std::cos(pitch) * std::sin(yaw), -std::sin(pitch), std::cos(pitch) * std::cos(yaw) };
	}
	Vec3 Right() const { return { std::cos(yaw), 0.0f, -std::sin(yaw) }; }
	Vec3 Up() const
	{
		// 左手系なので Forward × Right が上方向
		const Vec3 f = Forward();
		const Vec3 r = Right();
		return { f.y * r.z - f.z * r.y, f.z * r.x - f.x * r.z, f.x * r.y - f.y * r.x };
	}

	// エンジンの Camera に渡す姿勢
	Transform ToTransform() const
	{
		Transform t;
		t.rotate = { pitch, yaw, 0.0f };
		t.translate = target - Forward() * distance;
		return t;
	}

	// ----- 操作 -----
	void Orbit(float deltaYaw, float deltaPitch)
	{
		yaw += deltaYaw;
		pitch = std::clamp(pitch + deltaPitch, -kPitchLimit, kPitchLimit);
	}
	void Pan(float dx, float dy)
	{
		// 距離に比例して動かすと、遠くても近くても同じ手触りになる
		target += Right() * (-dx * distance) + Up() * (dy * distance);
	}
	void Zoom(float steps)
	{
		constexpr float kZoomRate = 0.9f;
		distance = std::clamp(distance * std::pow(kZoomRate, steps), kMinDistance, kMaxDistance);
	}
};

} // namespace jparticle::editor

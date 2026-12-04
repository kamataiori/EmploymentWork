#pragma once
// ===============================================
// JuegoEngine 用の IParticleGfx 実装（アダプタ）と型変換ヘルパー
//
// ここだけが JuegoEngine に依存する。JuegoParticle 本体（Core / Render）は
// このファイルを知らない。他エンジンへ持ち込む場合は、このフォルダの代わりに
// そのエンジン用のアダプタを書く。
//
// ※ゲームプロジェクト側でコンパイルする（エンジンのヘッダが必要なため）
// ===============================================
#include "../../Render/IParticleGfx.h"
#include "../../Render/ParticleRendererDX12.h"
#include "../../Core/ParticleMath.h"

#include "Transform.h"
#include "Vector3.h"
#include "Vector4.h"

class Camera;
class DirectXCommon;
class SrvManager;
class TextureManager;

namespace jparticle::juego {

class JuegoEngineParticleGfx final : public dx12::IParticleGfx {
public:
	JuegoEngineParticleGfx(DirectXCommon& dxCommon, SrvManager& srvManager, TextureManager& textureManager);

	ID3D12Device* GetDevice() override;
	ID3D12GraphicsCommandList* GetCommandList() override;
	dx12::SrvHandle AllocateSrv() override;
	D3D12_GPU_DESCRIPTOR_HANDLE LoadTexture(const std::string& path) override;
	std::vector<uint8_t> CompileShader(const std::wstring& path, const wchar_t* profile) override;
	void Log(const std::string& message) override;

private:
	DirectXCommon& dxCommon_;
	SrvManager& srvManager_;
	TextureManager& textureManager_;
};

// ----- エンジン型 <-> JuegoParticle 型 -----
inline Vec3 ToJp(const Vector3& v) { return { v.x, v.y, v.z }; }
inline Vec4 ToJp(const Vector4& v) { return { v.x, v.y, v.z, v.w }; }
inline Transform ToJp(const ::Transform& t) { return { ToJp(t.scale), ToJp(t.rotate), ToJp(t.translate) }; }
inline Vector3 ToEngine(const Vec3& v) { return { v.x, v.y, v.z }; }

// エンジンの Camera から描画用カメラ情報を作る
dx12::CameraParams MakeCameraParams(const Camera& camera);

} // namespace jparticle::juego

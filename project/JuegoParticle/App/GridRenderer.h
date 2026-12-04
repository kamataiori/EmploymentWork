#pragma once
#include "StandaloneGfx.h"
#include "../Render/RenderMath.h"

#include <wrl/client.h>

namespace jparticle::app {

// ===============================================
// プレビュー用の床グリッド（XZ 平面の線分）
// X 軸を赤、Z 軸を青で描く
// ===============================================
class GridRenderer {
public:
	bool Initialize(StandaloneGfx& gfx, DXGI_FORMAT rtvFormat, DXGI_FORMAT dsvFormat);
	void Draw(ID3D12GraphicsCommandList* commandList, const Mat4& viewProjection);

private:
	Microsoft::WRL::ComPtr<ID3D12RootSignature> rootSignature_;
	Microsoft::WRL::ComPtr<ID3D12PipelineState> pipeline_;
	Microsoft::WRL::ComPtr<ID3D12Resource> vertexBuffer_;
	D3D12_VERTEX_BUFFER_VIEW vertexView_{};
	UINT vertexCount_ = 0;
};

} // namespace jparticle::app

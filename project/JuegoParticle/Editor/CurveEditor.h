#pragma once
#include "../Core/Curve.h"
#include "imgui.h"

namespace jparticle::editor {

// ===============================================
// Curve1D のグラフ編集ウィジェット（旧 DrawCurve1DEditor を移植）
// ・左：グラフ（キーをドラッグで移動）
// ・右：キーの数値編集
// ドラッグ状態を static ではなくメンバに持つので、複数置いても干渉しない
// ===============================================
class CurveEditor {
public:
	// 縦軸の範囲
	struct Range {
		float minValue = 0.0f;
		float maxValue = 5.0f;
	};

	// 編集したら true
	bool Draw(const char* id, Curve1D& curve, const Range& range);

	// ドラッグ中のキーを解除（編集対象を切り替えたとき用）
	void ResetInteraction() { activeKey_ = -1; dragging_ = false; }

private:
	int  activeKey_ = -1;
	bool dragging_ = false;
};

// 色グラデーション（キー列）の編集。編集したら true
bool DrawColorGradient(const char* id, ColorGradient& gradient, const Vec4& baseColor);

} // namespace jparticle::editor

#pragma once
#include "../Core/Curve.h"
#include "imgui.h"

namespace jparticle::editor {

// ===============================================
// Curve1D の編集ウィジェット（縦並び：上にグラフ、下にキーの数値）
// ・グラフ上のキーはドラッグで動かせる
// ・ドラッグ状態を static ではなくメンバに持つので、複数置いても干渉しない
// ・表示するだけではデータを変えない（未保存マークが付かないように）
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

// カーブの小さなプレビュー。クリックされたら true（無効なカーブは点線の 1.0 一定で描く）
bool DrawCurvePreview(const char* id, const Curve1D& curve, const CurveEditor::Range& range, const ImVec2& size);

// 色グラデーション（キー列）の編集。編集したら true
bool DrawColorGradient(const char* id, ColorGradient& gradient, const Vec4& baseColor);

} // namespace jparticle::editor

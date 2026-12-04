#include "CurveEditor.h"

#include <algorithm>
#include <cstdio>

namespace jparticle::editor {

namespace {

// 見た目の定数
constexpr int   kVerticalGridCount = 10;
constexpr int   kHorizontalGridCount = 5;
constexpr int   kCurveSampleCount = 64;
constexpr float kKeyRadius = 5.0f;
constexpr float kActiveKeyRadius = 7.0f;
constexpr float kKeyPickRadiusScale = 2.0f;   // 見た目の半径の何倍までクリックを拾うか
constexpr float kMinGraphHeight = 80.0f;
constexpr float kKeyMinGap = 0.001f;           // 隣のキーと t が重ならない最小間隔
constexpr float kAddKeyStep = 0.1f;
constexpr size_t kMinKeyCount = 2;
constexpr float kGraphWidthRatio = 1.0f / 3.0f;
constexpr float kKeyFieldWidthRatio = 0.4f;
constexpr float kCurveLineThickness = 2.0f;
constexpr int   kKeyCircleSegments = 16;

const ImU32 kGraphBgColor = IM_COL32(30, 30, 30, 255);
const ImU32 kGraphBorderColor = IM_COL32(100, 100, 100, 255);
const ImU32 kGridColor = IM_COL32(60, 60, 60, 255);
const ImU32 kCurveColor = IM_COL32(255, 200, 50, 255);
const ImU32 kKeyColor = IM_COL32(200, 200, 255, 255);
const ImU32 kActiveKeyColor = IM_COL32(255, 255, 100, 255);

float Lerp(float a, float b, float t) { return a + (b - a) * t; }

void SortKeys(Curve1D& curve)
{
	std::sort(curve.keys.begin(), curve.keys.end(),
		[](const CurveKey& a, const CurveKey& b) { return a.t < b.t; });
}

} // namespace

bool CurveEditor::Draw(const char* id, Curve1D& curve, const Range& range)
{
	bool changed = false;
	ImGui::PushID(id);

	// 表示するだけではデータを変えない（未保存マークが付かないように）。
	// キーが足りないときは、ユーザーが有効にした / ボタンを押したときだけ作る
	const bool toggled = ImGui::Checkbox("カーブを有効にする", &curve.enabled);
	changed |= toggled;
	if (toggled && curve.enabled && curve.keys.size() < kMinKeyCount) {
		curve.keys = { { 0.0f, 1.0f }, { 1.0f, 1.0f } };
	}
	if (!curve.enabled) {
		ImGui::TextUnformatted("有効にすると、NormalizedAge(0〜1)に応じて値を補間します。");
		ImGui::PopID();
		return changed;
	}
	if (curve.keys.size() < kMinKeyCount) {
		ImGui::TextDisabled("キーがありません");
		if (ImGui::Button("キーを作成 (1.0 一定)")) {
			curve.keys = { { 0.0f, 1.0f }, { 1.0f, 1.0f } };
			changed = true;
		}
		ImGui::PopID();
		return changed;
	}

	const float valueSpan = range.maxValue - range.minValue;
	const ImVec2 avail = ImGui::GetContentRegionAvail();
	const float graphWidth = avail.x * kGraphWidthRatio;
	const float fieldsWidth = avail.x - graphWidth;
	const float graphHeight = (std::max)(kMinGraphHeight, avail.y - ImGui::GetTextLineHeightWithSpacing());

	// ===== 左：グラフ =====
	ImGui::BeginGroup();
	ImGui::InvisibleButton("Canvas", ImVec2(graphWidth, graphHeight));
	const ImVec2 cMin = ImGui::GetItemRectMin();
	const ImVec2 cMax = ImGui::GetItemRectMax();
	const bool canvasHovered = ImGui::IsItemHovered();
	ImDrawList* dl = ImGui::GetWindowDrawList();

	auto toScreen = [&](float t, float v) {
		const float nv = std::clamp((v - range.minValue) / valueSpan, 0.0f, 1.0f);
		return ImVec2(Lerp(cMin.x, cMax.x, t), Lerp(cMax.y, cMin.y, nv));
	};

	dl->PushClipRect(cMin, cMax, true);
	dl->AddRectFilled(cMin, cMax, kGraphBgColor);
	dl->AddRect(cMin, cMax, kGraphBorderColor);
	for (int i = 0; i <= kVerticalGridCount; ++i) {
		const float x = Lerp(cMin.x, cMax.x, static_cast<float>(i) / kVerticalGridCount);
		dl->AddLine(ImVec2(x, cMin.y), ImVec2(x, cMax.y), kGridColor);
	}
	for (int i = 0; i <= kHorizontalGridCount; ++i) {
		const float y = Lerp(cMax.y, cMin.y, static_cast<float>(i) / kHorizontalGridCount);
		dl->AddLine(ImVec2(cMin.x, y), ImVec2(cMax.x, y), kGridColor);
	}
	for (int i = 0; i + 1 < kCurveSampleCount; ++i) {
		const float t0 = static_cast<float>(i) / (kCurveSampleCount - 1);
		const float t1 = static_cast<float>(i + 1) / (kCurveSampleCount - 1);
		dl->AddLine(toScreen(t0, curve.Evaluate(t0)), toScreen(t1, curve.Evaluate(t1)), kCurveColor, kCurveLineThickness);
	}

	const ImGuiIO& io = ImGui::GetIO();
	for (size_t i = 0; i < curve.keys.size(); ++i) {
		const ImVec2 p = toScreen(curve.keys[i].t, curve.keys[i].v);
		const bool active = static_cast<int>(i) == activeKey_;
		const float radius = active ? kActiveKeyRadius : kKeyRadius;
		dl->AddCircleFilled(p, radius, active ? kActiveKeyColor : kKeyColor, kKeyCircleSegments);

		if (canvasHovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
			const float dx = io.MousePos.x - p.x;
			const float dy = io.MousePos.y - p.y;
			const float pick = radius * kKeyPickRadiusScale;
			if (dx * dx + dy * dy <= pick * pick) {
				activeKey_ = static_cast<int>(i);
				dragging_ = true;
			}
		}
	}

	if (dragging_ && activeKey_ >= 0 && activeKey_ < static_cast<int>(curve.keys.size())) {
		if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
			float t = std::clamp((io.MousePos.x - cMin.x) / (cMax.x - cMin.x), 0.0f, 1.0f);
			const float nv = std::clamp((io.MousePos.y - cMax.y) / (cMin.y - cMax.y), 0.0f, 1.0f);

			// 隣のキーを追い越さない
			const float tMin = activeKey_ > 0 ? curve.keys[activeKey_ - 1].t + kKeyMinGap : 0.0f;
			const float tMax = activeKey_ + 1 < static_cast<int>(curve.keys.size())
				? curve.keys[activeKey_ + 1].t - kKeyMinGap : 1.0f;
			t = std::clamp(t, tMin, tMax);

			curve.keys[activeKey_].t = t;
			curve.keys[activeKey_].v = range.minValue + valueSpan * nv;
			changed = true;
		}
		else {
			ResetInteraction();
		}
	}
	dl->PopClipRect();
	ImGui::EndGroup();

	// ===== 右：キーの数値 =====
	ImGui::SameLine();
	ImGui::BeginGroup();
	ImGui::SeparatorText("Key Data (t, v)");

	if (ImGui::Button("キーを追加")) {
		CurveKey key = curve.keys.back();
		key.t = (std::min)(1.0f, key.t + kAddKeyStep);
		curve.keys.push_back(key);
		changed = true;
	}
	ImGui::SameLine();
	if (ImGui::Button("最後のキーを削除") && curve.keys.size() > kMinKeyCount) {
		curve.keys.pop_back();
		changed = true;
	}

	const float fieldWidth = fieldsWidth * kKeyFieldWidthRatio;
	for (size_t i = 0; i < curve.keys.size(); ++i) {
		ImGui::PushID(static_cast<int>(i));
		ImGui::Text("%d", static_cast<int>(i));
		ImGui::SameLine();
		ImGui::SetNextItemWidth(fieldWidth);
		changed |= ImGui::DragFloat("##t", &curve.keys[i].t, 0.01f, 0.0f, 1.0f, "t=%.2f");
		ImGui::SameLine();
		ImGui::SetNextItemWidth(fieldWidth);
		changed |= ImGui::DragFloat("##v", &curve.keys[i].v, 0.01f, range.minValue, range.maxValue, "v=%.2f");
		ImGui::PopID();
	}
	// ドラッグ中に並べ替えるとアクティブキーがずれるので、ドラッグしていないときだけ整列
	// （整列済みなら触らない＝未保存マークを付けない）
	if (!dragging_ && !std::is_sorted(curve.keys.begin(), curve.keys.end(),
		[](const CurveKey& a, const CurveKey& b) { return a.t < b.t; })) {
		SortKeys(curve);
		changed = true;
	}

	ImGui::EndGroup();
	ImGui::PopID();
	return changed;
}

bool DrawColorGradient(const char* id, ColorGradient& gradient, const Vec4& baseColor)
{
	bool changed = false;
	ImGui::PushID(id);

	// 表示するだけではデータを変えない。キーはユーザー操作のときだけ作る
	const bool toggled = ImGui::Checkbox("グラデーションを使う", &gradient.enabled);
	changed |= toggled;
	if (toggled && gradient.enabled && gradient.keys.size() < kMinKeyCount) {
		gradient.keys = { { 0.0f, baseColor }, { 1.0f, baseColor } };
	}
	if (gradient.keys.size() < kMinKeyCount) {
		if (ImGui::Button("ベース色でキーを作成")) {
			gradient.keys = { { 0.0f, baseColor }, { 1.0f, baseColor } };
			changed = true;
		}
		ImGui::PopID();
		return changed;
	}

	// プレビューバー
	{
		constexpr int kPreviewSegments = 32;
		constexpr float kPreviewHeight = 14.0f;
		const ImVec2 p0 = ImGui::GetCursorScreenPos();
		const float width = ImGui::GetContentRegionAvail().x;
		ImDrawList* dl = ImGui::GetWindowDrawList();
		ColorGradient preview = gradient;
		preview.enabled = true;
		for (int i = 0; i < kPreviewSegments; ++i) {
			const float t0 = static_cast<float>(i) / kPreviewSegments;
			const float t1 = static_cast<float>(i + 1) / kPreviewSegments;
			const Vec4 c0 = preview.Evaluate(t0);
			const Vec4 c1 = preview.Evaluate(t1);
			const ImU32 u0 = ImGui::ColorConvertFloat4ToU32(ImVec4(c0.x, c0.y, c0.z, 1.0f));
			const ImU32 u1 = ImGui::ColorConvertFloat4ToU32(ImVec4(c1.x, c1.y, c1.z, 1.0f));
			dl->AddRectFilledMultiColor(ImVec2(p0.x + width * t0, p0.y), ImVec2(p0.x + width * t1, p0.y + kPreviewHeight),
				u0, u1, u1, u0);
		}
		ImGui::Dummy(ImVec2(width, kPreviewHeight));
	}

	int removeIndex = -1;
	for (size_t i = 0; i < gradient.keys.size(); ++i) {
		ImGui::PushID(static_cast<int>(i));
		ColorKey& key = gradient.keys[i];
		ImGui::SetNextItemWidth(ImGui::GetFontSize() * 4.0f);
		changed |= ImGui::DragFloat("##t", &key.t, 0.01f, 0.0f, 1.0f, "t=%.2f");
		ImGui::SameLine();
		changed |= ImGui::ColorEdit4("##color", &key.color.x, ImGuiColorEditFlags_NoInputs);
		if (gradient.keys.size() > kMinKeyCount) {
			ImGui::SameLine();
			if (ImGui::SmallButton("x")) { removeIndex = static_cast<int>(i); }
		}
		ImGui::PopID();
	}
	if (removeIndex >= 0) {
		gradient.keys.erase(gradient.keys.begin() + removeIndex);
		changed = true;
	}
	if (ImGui::Button("キーを追加")) {
		gradient.keys.push_back({ 1.0f, gradient.keys.back().color });
		changed = true;
	}
	ImGui::SameLine();
	if (ImGui::Button("ベース色でリセット")) {
		gradient.keys = { { 0.0f, baseColor }, { 1.0f, baseColor } };
		changed = true;
	}

	auto byT = [](const ColorKey& a, const ColorKey& b) { return a.t < b.t; };
	if (!ImGui::IsAnyItemActive() && !std::is_sorted(gradient.keys.begin(), gradient.keys.end(), byT)) {
		std::sort(gradient.keys.begin(), gradient.keys.end(), byT);
		changed = true;
	}

	ImGui::PopID();
	return changed;
}

} // namespace jparticle::editor

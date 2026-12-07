// ParticleEditor のうち、左（エフェクトの木）・中央下（タイムライン）・右（設定のスタック）
#include "ParticleEditor.h"
#include "../Core/SimConstants.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <filesystem>
#include <system_error>

namespace jparticle::editor {

namespace {

const ImGuiWindowFlags kPanelFlags =
	ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse |
	ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoSavedSettings;

// ----- 発生のしかた -----
constexpr float kImmediateDelay = 0.001f;        // 「すぐ出す」ときの frequency（1フレームより短い）
constexpr float kFrameInterval = 1.0f / 60.0f;   // 毎フレーム相当の間隔
constexpr float kRateModeMaxInterval = 1.0f / 30.0f; // これ以下の間隔なら「出し続ける」とみなす
constexpr float kDefaultRate = 30.0f;            // 「出し続ける」に切り替えたときの毎秒の数
constexpr float kDefaultInterval = 0.5f;         // 「間隔をあけて出す」に切り替えたときの間隔
constexpr float kDelayHintThreshold = 0.1f;      // これ以上遅れて出るなら注意を出す
// 「1秒あたりの数」「一度に出す数」の上限。GPU は粒を GPU 側で作るので桁違いに出せる
constexpr float kMaxRate = 3000.0f;
constexpr float kMaxGpuRate = 200000.0f;
constexpr float kRateDragSpeed = 0.5f;
constexpr float kGpuRateDragSpeed = 20.0f;
constexpr int   kMaxSpawnCount = 10000;
constexpr int   kMaxGpuSpawnCount = static_cast<int>(EmitterSettingsModule::kMaxGpuMaxParticles);

// ----- 数値入力の範囲 -----
constexpr float kMaxTime = 60.0f;
constexpr float kMaxLife = 100.0f;
constexpr float kLargeRange = 1000.0f;
constexpr float kAngleRange = 6.28f;
constexpr float kSpeedRange = 50.0f;

// ----- 追加機能の入力範囲 -----
constexpr float kMaxDrag = 50.0f;
constexpr float kStrongDragHint = 15.0f;        // これ以上なら「ほぼすぐ止まる」と注意を出す
constexpr float kMaxCurlStrength = 50.0f;
constexpr float kMinCurlFrequency = 0.01f;
constexpr float kMaxCurlFrequency = 10.0f;
constexpr float kMaxCurlScroll = 10.0f;
constexpr float kPercent = 100.0f;
constexpr float kMaxShapeRadius = 100.0f;
constexpr float kMaxConeAngle = 180.0f;
constexpr float kMaxShapeTilt = 360.0f;
constexpr float kArcAngleDragSpeed = 1.0f;
constexpr float kArcThicknessDragSpeed = 0.005f;
constexpr float kMinSpawnSpacing = 0.01f;
constexpr float kMaxSpawnSpacing = 10.0f;
constexpr float kFeatureMenuGap = 16.0f;   // 追加メニューの名前と説明の間
// 計算する場所（GPU）の最大数の入力欄
constexpr float kGpuMaxParticlesWidth = 120.0f;
constexpr float kGpuMaxParticlesDragSpeed = 64.0f;
// 「毎フレーム出す」ときの粒の数の見積もりに使うフレームレート
constexpr float kAssumedFramesPerSecond = 60.0f;
constexpr size_t kMaxGpuCurveKeys = jparticle::sim::kMaxGpuCurveKeys;
constexpr float kMaxOrbitSpeed = 20.0f;    // 周/秒
constexpr float kMaxPullSpeed = 100.0f;    // m/秒
constexpr float kMaxSubEmitDuration = 10.0f;
constexpr float kBurstTimeStep = 0.3f;     // 「時刻を追加」で前の時刻から空ける秒数
constexpr float kMaxRateCurveDuration = 60.0f;
constexpr float kMaxRateCurveValue = 2.0f;  // 発生量カーブの縦軸の上（2倍まで）
constexpr float kMaxPrewarmTime = 20.0f;   // Core 側の上限（1/30 秒 × 600 歩）に合わせる
constexpr float kMaxNotifyInterval = 5.0f;
constexpr size_t kNotifyTagSize = 64;

// ----- タイムライン -----
constexpr float kTimelineRowHeight = 22.0f;
constexpr float kTimelineDefaultLength = 2.0f;
constexpr float kTimelineUnboundedBar = 1.0f;  // 長さ無制限スロットを全体長の計算に入れるときの長さ
constexpr float kTimelineHueStep = 0.15f;
constexpr float kNameColumnWidth = 150.0f;
constexpr float kSpeedSliderWidth = 110.0f;
constexpr float kMaxPreviewSpeed = 4.0f;
const ImU32 kTimelineBgColor = IM_COL32(40, 40, 50, 255);
const ImU32 kTimelineTickColor = IM_COL32(80, 80, 90, 255);
const ImU32 kTimelineTickTextColor = IM_COL32(160, 160, 170, 255);
const ImU32 kTimelineCursorColor = IM_COL32(255, 80, 80, 255);
const ImU32 kTimelineTextColor = IM_COL32(255, 255, 255, 255);

// ----- 右の設定 -----
constexpr float kCurvePreviewHeight = 34.0f;
constexpr float kTexturePreviewSize = 40.0f;
constexpr float kThumbnailSize = 128.0f;
constexpr float kTemplateDescriptionOffset = 110.0f;

// セクション（モジュール）の色
const ImVec4 kSpawnColor = ImVec4(0.55f, 0.32f, 0.12f, 1.0f);
const ImVec4 kInitialColor = ImVec4(0.22f, 0.42f, 0.18f, 1.0f);
const ImVec4 kMotionColor = ImVec4(0.18f, 0.38f, 0.30f, 1.0f);
const ImVec4 kLookColor = ImVec4(0.50f, 0.18f, 0.20f, 1.0f);
const ImVec4 kLifetimeColor = ImVec4(0.35f, 0.22f, 0.50f, 1.0f);
const ImVec4 kTimingColor = ImVec4(0.18f, 0.30f, 0.50f, 1.0f);
const ImVec4 kHintColor = ImVec4(1.0f, 0.82f, 0.35f, 1.0f);
const ImVec4 kAccentButtonColor = ImVec4(0.85f, 0.55f, 0.15f, 1.0f);
const ImVec4 kFeatureTitleColor = ImVec4(0.55f, 0.85f, 1.0f, 1.0f);
const ImVec4 kIssueTextColor = ImVec4(1.0f, 0.55f, 0.3f, 1.0f);

const char* const kShapeNames[] = { "四角（板）", "リング", "円柱", "弧（斬撃）" };
const char* const kRibbonFacingNames[] = { "カメラの方を向く", "エミッタの X 軸に広げる", "エミッタの Y 軸に広げる", "エミッタの Z 軸に広げる" };
const char* const kSubTriggerNames[] = { "粒が消えたとき", "粒が出ている間ついていく", "粒が床に当たったとき" };
const char* const kSpawnShapeNames[] = { "球の中", "球の表面", "円（面）", "円周（ふち）", "円すい" };
const char* const kBlendNames[] = { "なし（不透明）", "通常（半透明）", "加算（光る）", "減算", "乗算", "スクリーン" };

enum class SpawnMode { Burst, Rate, Interval };

// 計算する場所（CPU / GPU）ごとの発生数の入力範囲
struct SpawnLimits {
	float maxRate;
	float rateDragSpeed;
	int maxCount;
};

SpawnLimits GetSpawnLimits(const EmitterAsset& emitter)
{
	if (emitter.emitterSettings.simTarget == SimTarget::GPU) {
		return { kMaxGpuRate, kGpuRateDragSpeed, kMaxGpuSpawnCount };
	}
	return { kMaxRate, kRateDragSpeed, kMaxSpawnCount };
}

std::string Fmt(const char* format, ...)
{
	char buffer[256];
	va_list args;
	va_start(args, format);
	std::vsnprintf(buffer, sizeof(buffer), format, args);
	va_end(args);
	return buffer;
}

bool MatchesFilter(const std::string& name, const char* filter)
{
	if (!filter || filter[0] == '\0') { return true; }
	std::string a = name;
	std::string b = filter;
	auto lower = [](std::string& s) {
		std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
	};
	lower(a);
	lower(b);
	return a.find(b) != std::string::npos;
}

// データ（count / frequency / repeat）から見せ方を決める
SpawnMode GetSpawnMode(const EmitterSpawnModule& s)
{
	if (!s.repeat && s.frequency > 0.0f) { return SpawnMode::Burst; }
	if (s.frequency <= kRateModeMaxInterval) { return SpawnMode::Rate; } // 0 以下（毎フレーム）も含む
	return SpawnMode::Interval;
}

float GetSpawnRate(const EmitterSpawnModule& s)
{
	const float interval = s.frequency > 0.0f ? s.frequency : kFrameInterval;
	return static_cast<float>(s.count) / interval;
}

void SetSpawnRate(EmitterSpawnModule& s, float rate, float maxRate)
{
	rate = std::clamp(rate, 1.0f, maxRate);
	const float framesPerSecond = 1.0f / kFrameInterval;
	if (rate <= framesPerSecond) {
		s.frequency = 1.0f / rate;
		s.count = 1;
	}
	else {
		s.frequency = kFrameInterval;
		s.count = static_cast<uint32_t>(std::lround(rate / framesPerSecond));
	}
	s.repeat = true;
}

std::string SpawnSummary(const EmitterSpawnModule& s)
{
	switch (GetSpawnMode(s)) {
	case SpawnMode::Burst:
		return s.frequency >= kDelayHintThreshold ? Fmt("一度に%u個（%.2f秒後）", s.count, s.frequency) : Fmt("一度に%u個", s.count);
	case SpawnMode::Rate:
		return Fmt("毎秒%.0f個", GetSpawnRate(s));
	default:
		return Fmt("%.2f秒ごとに%u個", s.frequency, s.count);
	}
}

uint32_t TotalBurstCount(const TimedBurstsFeature& f)
{
	uint32_t total = 0;
	for (const TimedBurst& b : f.bursts) { total += b.count; }
	return total;
}

std::string Vec3Summary(const char* name, const Vec3& value, const RandomRange3& random)
{
	if (random.useRandom) { return Fmt("%s %.2f〜%.2f", name, random.minValue.x, random.maxValue.x); }
	return Fmt("%s %.2f", name, value.x);
}

bool IsZero(const Vec3& v) { return v.x == 0.0f && v.y == 0.0f && v.z == 0.0f; }

// ラベルと「範囲」ボタン（固定値 ⇔ ランダム範囲）。押されたら true
bool RangeToggle(const char* label, const char* help, bool& useRandom)
{
	ImGui::AlignTextToFramePadding();
	ImGui::TextUnformatted(label);
	if (help && ImGui::IsItemHovered()) { ImGui::SetTooltip("%s", help); }
	ImGui::SameLine();
	const bool wasRandom = useRandom;
	if (wasRandom) {
		ImGui::PushStyleColor(ImGuiCol_Button, kAccentButtonColor);
	}
	const bool pressed = ImGui::SmallButton("範囲");
	if (pressed) { useRandom = !useRandom; }
	if (wasRandom) {
		ImGui::PopStyleColor();
	}
	if (ImGui::IsItemHovered()) {
		ImGui::SetTooltip(useRandom ? "いまは「最小〜最大」の間でランダム。押すと固定値に戻す" : "押すと「最小〜最大」の間でランダムにする");
	}
	return pressed;
}

// 「固定値 / ランダム範囲」を切り替えられる float 入力
bool DrawFloatParam(const char* label, float& value, RandomRange1& random, float speed, float minV, float maxV, const char* help)
{
	bool changed = false;
	ImGui::PushID(label);
	if (RangeToggle(label, help, random.useRandom)) {
		// 初めて範囲にするときは今の値から始める
		if (random.useRandom && random.minValue == 0.0f && random.maxValue == 0.0f) {
			random.minValue = value;
			random.maxValue = value;
		}
		changed = true;
	}
	if (random.useRandom) {
		changed |= ImGui::DragFloatRange2("##range", &random.minValue, &random.maxValue, speed, minV, maxV, "最小 %.2f", "最大 %.2f");
	}
	else {
		changed |= ImGui::DragFloat("##value", &value, speed, minV, maxV, "%.2f");
	}
	ImGui::PopID();
	return changed;
}

// 「固定値 / ランダム範囲」を切り替えられる Vec3 入力
bool DrawVec3Param(const char* label, Vec3& value, RandomRange3& random, float speed, float minV, float maxV, const char* help)
{
	bool changed = false;
	ImGui::PushID(label);
	if (RangeToggle(label, help, random.useRandom)) {
		// 初めて範囲にするときは今の値から始める
		if (random.useRandom && IsZero(random.minValue) && IsZero(random.maxValue)) {
			random.minValue = value;
			random.maxValue = value;
		}
		changed = true;
	}
	if (random.useRandom) {
		changed |= ImGui::DragFloat3("最小", &random.minValue.x, speed, minV, maxV, "%.2f");
		changed |= ImGui::DragFloat3("最大", &random.maxValue.x, speed, minV, maxV, "%.2f");
	}
	else {
		changed |= ImGui::DragFloat3("##value", &value.x, speed, minV, maxV, "%.2f");
	}
	ImGui::PopID();
	return changed;
}

// 付いている追加機能を「 / 名前」でつなげる（見出しの要約用）
std::string FeatureSummary(ModuleSection section, const EmitterAsset& emitter)
{
	std::string text;
	for (const Feature f : FeaturesIn(section)) {
		if (IsFeatureEnabled(emitter, f)) {
			text += std::string(" / ") + GetFeatureInfo(f).label;
		}
	}
	return text;
}

// 色付きの折りたたみ見出し（閉じていても要約が読める）
bool SectionHeader(const char* title, const std::string& summary, const char* id, const ImVec4& color, bool defaultOpen)
{
	ImGui::PushStyleColor(ImGuiCol_Header, color);
	ImGui::PushStyleColor(ImGuiCol_HeaderHovered, ImVec4(color.x * 1.25f, color.y * 1.25f, color.z * 1.25f, 1.0f));
	ImGui::PushStyleColor(ImGuiCol_HeaderActive, ImVec4(color.x * 1.4f, color.y * 1.4f, color.z * 1.4f, 1.0f));
	const std::string label = std::string(title) + "　　" + summary + "###" + id;
	const bool open = ImGui::CollapsingHeader(label.c_str(), defaultOpen ? ImGuiTreeNodeFlags_DefaultOpen : 0);
	ImGui::PopStyleColor(3);
	return open;
}

// 名前入力欄（Enter で確定）。syncedKey が変わった（＝選択が変わった）ときだけ現在名で上書きする
bool DrawRenameField(char* buffer, size_t bufferSize, std::string& syncedKey, const std::string& key, const std::string& currentName)
{
	if (syncedKey != key) {
		std::snprintf(buffer, bufferSize, "%s", currentName.c_str());
		syncedKey = key;
	}
	return ImGui::InputText("名前 (Enterで確定)", buffer, bufferSize, ImGuiInputTextFlags_EnterReturnsTrue);
}

} // namespace

// ===============================================
// 左：エフェクト（System）の木と、Emitter 素材の一覧
// ===============================================
void ParticleEditor::DrawBrowserPanel(const ImVec2& pos, const ImVec2& size)
{
	ImGui::SetNextWindowPos(pos);
	ImGui::SetNextWindowSize(size);
	if (!ImGui::Begin("エフェクト###JPAssets", nullptr, kPanelFlags)) {
		ImGui::End();
		return;
	}

	ImGui::PushStyleColor(ImGuiCol_Button, kAccentButtonColor);
	if (ImGui::Button("+ 新規エフェクト", ImVec2(-1.0f, 0.0f))) { requestNewEffect_ = true; }
	ImGui::PopStyleColor();
	if (ImGui::Button("すべて保存")) { SaveAll(); }
	if (ImGui::IsItemHovered()) { ImGui::SetTooltip("Ctrl+S"); }
	ImGui::SameLine();
	if (ImGui::Button("読み直す")) { requestReloadConfirm_ = true; }
	ImGui::SameLine();
	{
		const bool hasIssues = issueCount_ > 0;
		if (hasIssues) { ImGui::PushStyleColor(ImGuiCol_Text, kIssueTextColor); }
		const std::string label = hasIssues ? Fmt("問題 %zu###issues", issueCount_) : std::string("問題チェック###issues");
		if (ImGui::Button(label.c_str())) { requestIssues_ = true; }
		if (hasIssues) { ImGui::PopStyleColor(); }
		if (ImGui::IsItemHovered()) { ImGui::SetTooltip("無い Emitter を使っているエフェクトや、見つからないテクスチャを一覧にする"); }
	}
	ImGui::SetNextItemWidth(-1.0f);
	ImGui::InputTextWithHint("##filter", "検索", browserFilter_, sizeof(browserFilter_));

	ImGui::BeginChild("AssetTree");

	// ----- エフェクト（System）：開くと中の Emitter が並ぶ -----
	ImGui::SeparatorText("エフェクト");
	for (const std::string& systemName : library_.GetSystemNames()) {
		const auto system = library_.FindSystem(systemName);
		bool match = MatchesFilter(systemName, browserFilter_);
		for (const EmitterSlot& slot : system->emitters) { match = match || MatchesFilter(slot.emitterName, browserFilter_); }
		if (!match) { continue; }

		const bool isOpened = openedKind_ == AssetKind::System && openedName_ == systemName;
		const auto dirty = dirtyCache_.find("S:" + systemName);
		const bool isDirty = dirty != dirtyCache_.end() && dirty->second;
		ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_SpanAvailWidth;
		if (isOpened && selectedKind_ == AssetKind::System) { flags |= ImGuiTreeNodeFlags_Selected; }
		if (isOpened) { ImGui::SetNextItemOpen(true, ImGuiCond_Appearing); }
		const std::string label = (isDirty ? "* " : "") + systemName + "##S" + systemName;
		const bool nodeOpen = ImGui::TreeNodeEx(label.c_str(), flags);
		if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen()) {
			Open(AssetKind::System, systemName);
		}
		if (ImGui::BeginPopupContextItem()) {
			if (ImGui::MenuItem("開く")) { Open(AssetKind::System, systemName); }
			if (ImGui::MenuItem("保存")) { SaveSystem(systemName); }
			if (ImGui::MenuItem("削除...")) {
				pendingDeleteKind_ = AssetKind::System;
				pendingDeleteName_ = systemName;
			}
			ImGui::EndPopup();
		}
		if (nodeOpen) {
			for (int i = 0; i < static_cast<int>(system->emitters.size()); ++i) {
				const std::string& emitterName = system->emitters[i].emitterName;
				const auto eDirty = dirtyCache_.find("E:" + emitterName);
				const bool emitterDirty = eDirty != dirtyCache_.end() && eDirty->second;
				const bool selected = isOpened && selectedKind_ == AssetKind::Emitter && selectedSlot_ == i;
				const std::string childLabel = (emitterDirty ? "* " : "") + emitterName + "##" + systemName + std::to_string(i);
				ImGui::TreeNodeEx(childLabel.c_str(),
					ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen | ImGuiTreeNodeFlags_SpanAvailWidth |
					(selected ? ImGuiTreeNodeFlags_Selected : 0));
				if (ImGui::IsItemClicked()) {
					if (!isOpened) { Open(AssetKind::System, systemName); }
					SelectSlot(i);
				}
			}
			ImGui::TreePop();
		}
	}

	// ----- Emitter 素材：単体で開いて調整できる。複数のエフェクトで使い回せる -----
	ImGui::Spacing();
	ImGui::SeparatorText("Emitter（素材）");
	if (ImGui::SmallButton("+ Emitter を作る")) { ImGui::OpenPopup("JPNewStandaloneEmitter"); }
	DrawTemplatePicker("JPNewStandaloneEmitter", false);
	for (const std::string& name : library_.GetEmitterNames()) {
		if (!MatchesFilter(name, browserFilter_)) { continue; }
		const auto dirty = dirtyCache_.find("E:" + name);
		const bool isDirty = dirty != dirtyCache_.end() && dirty->second;
		const bool isOpen = openedKind_ == AssetKind::Emitter && openedName_ == name;
		const std::string label = (isDirty ? "* " : "  ") + name + "##E" + name;
		if (ImGui::Selectable(label.c_str(), isOpen)) {
			Open(AssetKind::Emitter, name);
		}
		if (ImGui::BeginPopupContextItem()) {
			if (ImGui::MenuItem("単体で開く")) { Open(AssetKind::Emitter, name); }
			if (ImGui::MenuItem("保存")) { SaveEmitter(name); }
			if (ImGui::MenuItem("複製")) { DuplicateEmitter(name); }
			if (OpenedSystem() && ImGui::MenuItem("開いているエフェクトに追加")) { AddEmitterToOpenedSystem(name); }
			if (ImGui::MenuItem("削除...")) {
				pendingDeleteKind_ = AssetKind::Emitter;
				pendingDeleteName_ = name;
			}
			ImGui::EndPopup();
		}
	}
	ImGui::EndChild();
	ImGui::End();
}

// ===============================================
// ひな形の選択（ポップアップ）
// ===============================================
void ParticleEditor::DrawTemplatePicker(const char* popupId, bool addToOpenedSystem)
{
	if (!ImGui::BeginPopup(popupId)) { return; }

	ImGui::TextDisabled("ひな形から作る（あとから自由に変えられます）");
	for (size_t i = 0; i < templates_.size(); ++i) {
		const EmitterTemplate& t = templates_[i];
		ImGui::PushID(static_cast<int>(i));
		if (ImGui::Selectable(t.label.c_str(), false, ImGuiSelectableFlags_None, ImVec2(kTemplateDescriptionOffset, 0.0f))) {
			std::vector<std::string> slotEmitters;
			const std::string name = CreateEmitterFromTemplate(i, t.id, &slotEmitters);
			if (addToOpenedSystem) {
				// 補助の Emitter（回復のリングなど）も一緒に並べ、本体を選んだ状態にする
				for (const std::string& helper : slotEmitters) { AddEmitterToOpenedSystem(helper); }
				AddEmitterToOpenedSystem(name);
			}
			else {
				Open(AssetKind::Emitter, name);
			}
			SetStatus("Emitter を作成しました（未保存）: " + name);
			ImGui::CloseCurrentPopup();
		}
		ImGui::SameLine();
		ImGui::TextDisabled("%s", t.description.c_str());
		ImGui::PopID();
	}

	if (addToOpenedSystem) {
		ImGui::Separator();
		if (ImGui::BeginMenu("既存の Emitter を使う")) {
			for (const std::string& name : library_.GetEmitterNames()) {
				if (ImGui::MenuItem(name.c_str())) {
					AddEmitterToOpenedSystem(name);
					ImGui::CloseCurrentPopup();
				}
			}
			ImGui::EndMenu();
		}
	}
	ImGui::EndPopup();
}

// ===============================================
// 新規エフェクト（System ＋ 最初の Emitter をまとめて作る）
// ===============================================
void ParticleEditor::DrawNewEffectPopup()
{
	const char* popupId = "新しいエフェクト###JPNewEffect";
	if (requestNewEffect_) {
		std::snprintf(newEffectName_, sizeof(newEffectName_), "%s", MakeUniqueSystemName("NS_New").c_str());
		ImGui::OpenPopup(popupId);
		requestNewEffect_ = false;
	}
	if (!ImGui::BeginPopupModal(popupId, nullptr, ImGuiWindowFlags_AlwaysAutoResize)) { return; }

	ImGui::InputText("名前", newEffectName_, sizeof(newEffectName_));
	ImGui::TextDisabled("ゲームからはこの名前で再生します（「NS_」が付いていなければ自動で付けます）");
	ImGui::Spacing();
	ImGui::TextUnformatted("最初の見た目");
	for (size_t i = 0; i < templates_.size(); ++i) {
		ImGui::PushID(static_cast<int>(i));
		if (ImGui::Selectable(templates_[i].label.c_str(), newEffectTemplate_ == static_cast<int>(i),
			ImGuiSelectableFlags_DontClosePopups, ImVec2(kTemplateDescriptionOffset, 0.0f))) {
			newEffectTemplate_ = static_cast<int>(i);
		}
		ImGui::SameLine();
		ImGui::TextDisabled("%s", templates_[i].description.c_str());
		ImGui::PopID();
	}
	ImGui::Spacing();
	ImGui::PushStyleColor(ImGuiCol_Button, kAccentButtonColor);
	if (ImGui::Button("作成")) {
		CreateEffectFromTemplate(newEffectName_, static_cast<size_t>(newEffectTemplate_));
		ImGui::CloseCurrentPopup();
	}
	ImGui::PopStyleColor();
	ImGui::SameLine();
	if (ImGui::Button("キャンセル")) { ImGui::CloseCurrentPopup(); }
	ImGui::EndPopup();
}

// ===============================================
// 中央下：タイムライン（再生操作・Emitter の一覧・表示切り替え）
// ===============================================
void ParticleEditor::DrawTimelinePanel(const ImVec2& pos, const ImVec2& size)
{
	ImGui::SetNextWindowPos(pos);
	ImGui::SetNextWindowSize(size);
	if (!ImGui::Begin("タイムライン###JPTimeline", nullptr, kPanelFlags)) {
		ImGui::End();
		return;
	}

	// ----- 再生操作 -----
	if (ImGui::Button(previewPaused_ ? "再生" : "一時停止")) { previewPaused_ = !previewPaused_; }
	ImGui::SameLine();
	if (ImGui::Button("最初から")) { RestartPreview(); }
	ImGui::SameLine();
	ImGui::SetNextItemWidth(kSpeedSliderWidth);
	ImGui::SliderFloat("##speed", &previewSpeed_, 0.0f, kMaxPreviewSpeed, "速度 x%.2f");
	ImGui::SameLine();
	if (ImGui::Button("表示設定")) { ImGui::OpenPopup("JPPreviewSettings"); }
	DrawPreviewSettingsPopup();
	const SystemInstance* instance = world_->Find(previewHandle_);
	ImGui::SameLine();
	ImGui::TextDisabled("%.2f 秒", instance ? instance->GetTime() : 0.0f);

	if (openedKind_ == AssetKind::None) {
		ImGui::Separator();
		ImGui::TextDisabled("左の一覧からエフェクトを選ぶか、「+ 新規エフェクト」で作成してください");
		ImGui::End();
		return;
	}

	// ----- 行（System なら中の Emitter、単体ならその Emitter だけ） -----
	struct Row {
		std::string name;
		int slot = -1;
		float start = 0.0f;
		float duration = EmitterSlot::kNoDuration;
	};
	std::vector<Row> rows;
	SystemAsset* system = OpenedSystem();
	float length = 0.0f;
	if (system) {
		for (int i = 0; i < static_cast<int>(system->emitters.size()); ++i) {
			const EmitterSlot& s = system->emitters[i];
			rows.push_back({ s.emitterName, i, s.startTime, s.duration });
			length = (std::max)(length, s.startTime + (s.HasDuration() ? s.duration : kTimelineUnboundedBar));
		}
		if (system->HasDuration()) { length = system->duration; }
	}
	else {
		rows.push_back({ openedName_, -1, 0.0f, EmitterSlot::kNoDuration });
	}
	// 長さを決めていない場合は、再生が進むのに合わせて目盛りを伸ばす（カーソルが端に張り付かないように）
	const bool hasFixedLength = system && system->HasDuration();
	if (!hasFixedLength) {
		length = (std::max)(length, kTimelineDefaultLength);
		if (instance) { length = (std::min)((std::max)(length, std::ceil(instance->GetTime())), kMaxTime); }
	}

	if (ImGui::BeginTable("TimelineRows", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV)) {
		ImGui::TableSetupColumn("表示", ImGuiTableColumnFlags_WidthFixed);
		ImGui::TableSetupColumn("Emitter", ImGuiTableColumnFlags_WidthFixed, kNameColumnWidth);
		ImGui::TableSetupColumn("時間", ImGuiTableColumnFlags_WidthStretch);

		// 目盛り
		ImGui::TableNextRow();
		ImGui::TableSetColumnIndex(0);
		ImGui::TextDisabled("表示");
		ImGui::TableSetColumnIndex(1);
		ImGui::TextDisabled("Emitter");
		ImGui::TableSetColumnIndex(2);
		const float barX0 = ImGui::GetCursorScreenPos().x;
		const float barWidth = ImGui::GetContentRegionAvail().x;
		const float pixelPerSec = barWidth / length;
		{
			ImDrawList* dl = ImGui::GetWindowDrawList();
			const float y = ImGui::GetCursorScreenPos().y;
			for (int sec = 0; static_cast<float>(sec) <= length; ++sec) {
				const float x = barX0 + sec * pixelPerSec;
				dl->AddText(ImVec2(x + 2.0f, y), kTimelineTickTextColor, Fmt("%d秒", sec).c_str());
			}
			ImGui::Dummy(ImVec2(barWidth, ImGui::GetTextLineHeight()));
		}

		for (size_t r = 0; r < rows.size(); ++r) {
			const Row& row = rows[r];
			ImGui::PushID(static_cast<int>(r));
			ImGui::TableNextRow();

			// 表示 / ソロ
			ImGui::TableSetColumnIndex(0);
			bool shown = hiddenEmitters_.count(row.name) == 0;
			if (ImGui::Checkbox("##visible", &shown)) {
				if (shown) { hiddenEmitters_.erase(row.name); } else { hiddenEmitters_.insert(row.name); }
			}
			if (ImGui::IsItemHovered()) { ImGui::SetTooltip("ビューポートに表示する"); }
			ImGui::SameLine();
			const bool solo = soloEmitter_ == row.name;
			if (solo) { ImGui::PushStyleColor(ImGuiCol_Button, kAccentButtonColor); }
			if (ImGui::SmallButton("ソロ")) { soloEmitter_ = solo ? std::string() : row.name; }
			if (solo) { ImGui::PopStyleColor(); }
			if (ImGui::IsItemHovered()) { ImGui::SetTooltip("この Emitter だけ表示する（もう一度押すと解除）"); }

			// 名前（クリックで選択）
			ImGui::TableSetColumnIndex(1);
			const bool selected = selectedKind_ == AssetKind::Emitter &&
				(row.slot >= 0 ? selectedSlot_ == row.slot : selectedName_ == row.name);
			const auto dirty = dirtyCache_.find("E:" + row.name);
			const bool isDirty = dirty != dirtyCache_.end() && dirty->second;
			const auto rowAsset = library_.FindEmitter(row.name);
			const bool rowGpu = rowAsset && rowAsset->emitterSettings.simTarget == SimTarget::GPU;
			const std::string nameLabel = (isDirty ? "* " : "") + row.name + (rowGpu ? "  [GPU]" : "");
			if (ImGui::Selectable(nameLabel.c_str(), selected)) {
				if (row.slot >= 0) { SelectSlot(row.slot); }
				else {
					selectedKind_ = AssetKind::Emitter;
					selectedName_ = row.name;
					selectedSlot_ = -1;
				}
			}

			// 時間の帯
			ImGui::TableSetColumnIndex(2);
			const ImVec2 p0 = ImGui::GetCursorScreenPos();
			if (ImGui::InvisibleButton("bar", ImVec2(barWidth, kTimelineRowHeight)) && row.slot >= 0) {
				SelectSlot(row.slot);
			}
			ImDrawList* dl = ImGui::GetWindowDrawList();
			dl->AddRectFilled(p0, ImVec2(p0.x + barWidth, p0.y + kTimelineRowHeight), kTimelineBgColor);
			for (int sec = 0; static_cast<float>(sec) <= length; ++sec) {
				const float x = p0.x + sec * pixelPerSec;
				dl->AddLine(ImVec2(x, p0.y), ImVec2(x, p0.y + kTimelineRowHeight), kTimelineTickColor);
			}
			const float maxX = p0.x + barWidth;
			const float start = (std::min)(p0.x + row.start * pixelPerSec, maxX);
			const float end = (std::min)(p0.x + (row.duration > 0.0f ? row.start + row.duration : length) * pixelPerSec, maxX);
			const ImU32 color = ImColor::HSV(kTimelineHueStep * static_cast<float>(r), 0.55f, IsEmitterShown(row.name) ? 0.8f : 0.35f);
			dl->AddRectFilled(ImVec2(start, p0.y + 2.0f), ImVec2((std::max)(end, start + 4.0f), p0.y + kTimelineRowHeight - 2.0f), color, 3.0f);
			if (row.duration <= 0.0f) {
				const char* endless = "止めない >>";
				dl->AddText(ImVec2(end - ImGui::CalcTextSize(endless).x - 4.0f, p0.y + 3.0f), kTimelineTextColor, endless);
			}
			if (instance) {
				const float cx = p0.x + (std::min)(instance->GetTime(), length) * pixelPerSec;
				dl->AddLine(ImVec2(cx, p0.y), ImVec2(cx, p0.y + kTimelineRowHeight), kTimelineCursorColor, 2.0f);
			}
			ImGui::PopID();
		}
		ImGui::EndTable();
	}

	// ----- Emitter の追加 -----
	if (system) {
		if (ImGui::Button("+ Emitter を追加")) { ImGui::OpenPopup("JPAddEmitter"); }
		DrawTemplatePicker("JPAddEmitter", true);
		ImGui::SameLine();
		ImGui::TextDisabled("1つのエフェクトに複数の Emitter（火花＋煙＋光 など）を重ねられます");
	}
	else {
		ImGui::TextDisabled("Emitter を単体で開いています。");
		ImGui::SameLine();
		if (ImGui::SmallButton("この Emitter でエフェクトを作る")) {
			std::string base = openedName_;
			if (base.rfind("NE_", 0) == 0) { base = base.substr(3); }
			SystemAsset asset;
			asset.name = MakeUniqueSystemName("NS_" + base);
			EmitterSlot slot;
			slot.emitterName = openedName_;
			asset.emitters.push_back(slot);
			library_.AddSystem(asset);
			Open(AssetKind::System, asset.name);
			SelectSlot(0);
			SetStatus("エフェクトを作成しました（未保存）: " + asset.name);
		}
	}
	ImGui::End();
}

// ===============================================
// 右：設定（System 全体 / Emitter のモジュールのスタック）
// ===============================================
void ParticleEditor::DrawInspectorPanel(const ImVec2& pos, const ImVec2& size)
{
	ImGui::SetNextWindowPos(pos);
	ImGui::SetNextWindowSize(size);
	if (!ImGui::Begin("設定###JPInspector", nullptr, kPanelFlags)) {
		ImGui::End();
		return;
	}

	if (selectedKind_ == AssetKind::System) {
		if (SystemAsset* system = library_.FindSystemMutable(selectedName_)) {
			DrawSystemInspector(*system);
		}
	}
	else if (selectedKind_ == AssetKind::Emitter) {
		// System 内の Emitter を選んでいる場合は、スロットの中身に合わせる（差し替えられても追従）
		if (const EmitterSlot* slot = SelectedSlot()) { selectedName_ = slot->emitterName; }
		if (EmitterAsset* emitter = library_.FindEmitterMutable(selectedName_)) {
			DrawEmitterInspector(*emitter);
		}
		else {
			ImGui::TextColored(kHintColor, "Emitter \"%s\" が見つかりません", selectedName_.c_str());
		}
	}
	else {
		ImGui::TextWrapped("左の一覧からエフェクトを選ぶか、「+ 新規エフェクト」で作成してください。");
		ImGui::Spacing();
		ImGui::TextDisabled("エフェクト（System）… ゲームから再生する単位。複数の Emitter を重ねたもの");
		ImGui::TextDisabled("Emitter … 粒子の出方・動き・見た目の設定ひとまとまり");
		ImGui::Spacing();
		ImGui::TextDisabled("Ctrl+Z: 元に戻す　Ctrl+Y: やり直す　Ctrl+S: すべて保存");
	}

	ImGui::End();
}

void ParticleEditor::DrawSystemInspector(SystemAsset& system)
{
	ImGui::TextColored(ImVec4(0.7f, 0.9f, 1.0f, 1.0f), "エフェクト（System）");
	ImGui::Separator();

	if (DrawRenameField(renameBuffer_, sizeof(renameBuffer_), renameTargetName_, "S:" + system.name, system.name)) {
		if (RenameSystem(system.name, renameBuffer_)) { return; }
		renameTargetName_.clear();
	}
	const bool dirty = IsDirty(AssetKind::System, system.name);
	if (ImGui::Button(dirty ? "保存 *" : "保存")) { SaveSystem(system.name); }
	ImGui::SameLine();
	if (ImGui::Button("削除...")) {
		pendingDeleteKind_ = AssetKind::System;
		pendingDeleteName_ = system.name;
	}

	ImGui::SeparatorText("全体");
	ImGui::Checkbox("ループ再生", &system.loop);
	if (ImGui::IsItemHovered()) { ImGui::SetTooltip("「長さ」に達したら最初からやり直す"); }
	ImGui::DragFloat("長さ (秒, 0=決めない)", &system.duration, 0.05f, 0.0f, kMaxTime, "%.2f");

	ImGui::SeparatorText("中の Emitter（クリックで設定を開く）");
	int moveUp = -1;
	int moveDown = -1;
	int removeIndex = -1;
	for (int i = 0; i < static_cast<int>(system.emitters.size()); ++i) {
		const EmitterSlot& slot = system.emitters[i];
		ImGui::PushID(i);
		const bool missing = !library_.FindEmitter(slot.emitterName);
		const std::string label = missing ? "(見つからない) " + slot.emitterName : slot.emitterName;
		if (ImGui::Selectable(label.c_str(), false, ImGuiSelectableFlags_AllowOverlap,
			ImVec2(ImGui::GetContentRegionAvail().x * 0.45f, 0.0f))) {
			SelectSlot(i);
		}
		ImGui::SameLine();
		const std::string timing = Fmt("%.2f秒〜", slot.startTime) + (slot.HasDuration() ? Fmt("%.2f秒間", slot.duration) : std::string("止めない"));
		ImGui::TextDisabled("%s", timing.c_str());
		ImGui::SameLine();
		if (ImGui::ArrowButton("up", ImGuiDir_Up)) { moveUp = i; }
		ImGui::SameLine();
		if (ImGui::ArrowButton("down", ImGuiDir_Down)) { moveDown = i; }
		ImGui::SameLine();
		if (ImGui::SmallButton("外す")) { removeIndex = i; }
		ImGui::PopID();
	}
	auto& slots = system.emitters;
	bool structureChanged = false;
	if (moveUp > 0) { std::swap(slots[moveUp], slots[moveUp - 1]); structureChanged = true; }
	if (moveDown >= 0 && moveDown + 1 < static_cast<int>(slots.size())) { std::swap(slots[moveDown], slots[moveDown + 1]); structureChanged = true; }
	if (removeIndex >= 0) { slots.erase(slots.begin() + removeIndex); structureChanged = true; }
	if (structureChanged && openedKind_ == AssetKind::System && openedName_ == system.name) { pendingRestart_ = true; }

	if (openedKind_ == AssetKind::System && openedName_ == system.name) {
		if (ImGui::Button("+ Emitter を追加")) { ImGui::OpenPopup("JPAddEmitterInspector"); }
		DrawTemplatePicker("JPAddEmitterInspector", true);
	}
}

void ParticleEditor::DrawSlotTiming(EmitterSlot& slot)
{
	bool changed = false;
	changed |= ImGui::DragFloat("開始 (秒)", &slot.startTime, 0.01f, 0.0f, kMaxTime, "%.2f");
	if (ImGui::IsItemHovered()) { ImGui::SetTooltip("エフェクトの再生開始から何秒後に出し始めるか"); }
	bool hasDuration = slot.HasDuration();
	if (ImGui::Checkbox("途中で止める", &hasDuration)) {
		slot.duration = hasDuration ? 1.0f : EmitterSlot::kNoDuration;
		changed = true;
	}
	if (hasDuration) {
		ImGui::SameLine();
		ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x * 0.5f);
		changed |= ImGui::DragFloat("秒後に止める", &slot.duration, 0.05f, 0.01f, kMaxTime, "%.2f");
	}
	changed |= ImGui::Checkbox("自動で出し始める", &slot.autoPlay);
	if (ImGui::IsItemHovered()) { ImGui::SetTooltip("オフにすると、開始時刻になっても出さない（ゲーム側から出す用）"); }
	if (changed) { pendingRestart_ = true; }
}

void ParticleEditor::DrawEmitterInspector(EmitterAsset& emitter)
{
	EmitterSlot* slot = SelectedSlot();
	ImGui::TextColored(ImVec4(1.0f, 0.75f, 0.5f, 1.0f), "Emitter");
	if (slot) {
		ImGui::SameLine();
		ImGui::TextDisabled("（エフェクト %s の %d 番目）", openedName_.c_str(), selectedSlot_ + 1);
		if (ImGui::SmallButton("< エフェクト全体の設定へ")) {
			SelectSystemRoot();
			return;
		}
	}
	ImGui::Separator();

	if (DrawRenameField(renameBuffer_, sizeof(renameBuffer_), renameTargetName_, "E:" + emitter.name, emitter.name)) {
		if (RenameEmitter(emitter.name, renameBuffer_)) { return; }
		renameTargetName_.clear();
	}
	const bool dirty = IsDirty(AssetKind::Emitter, emitter.name);
	if (ImGui::Button(dirty ? "保存 *" : "保存")) { SaveEmitter(emitter.name); }
	ImGui::SameLine();
	if (ImGui::Button("複製")) {
		DuplicateEmitter(emitter.name);
		return;
	}
	ImGui::SameLine();
	if (ImGui::Button("削除...")) {
		pendingDeleteKind_ = AssetKind::Emitter;
		pendingDeleteName_ = emitter.name;
	}
	const std::vector<std::string> users = SystemsUsingEmitter(emitter.name);
	if (users.size() > 1) {
		std::string list;
		for (const std::string& u : users) { list += (list.empty() ? "" : ", ") + u; }
		ImGui::PushStyleColor(ImGuiCol_Text, kHintColor);
		ImGui::TextWrapped("複数のエフェクトで共有中: %s（変更はすべてに効きます）", list.c_str());
		ImGui::PopStyleColor();
	}

	// System 内のタイミング（このスロットだけの設定）
	if (slot) {
		const std::string summary = Fmt("%.2f秒から", slot->startTime) + (slot->HasDuration() ? Fmt(" %.2f秒間", slot->duration) : std::string(" 止めない"));
		if (SectionHeader("エフェクト内のタイミング", summary, "timing", kTimingColor, false)) {
			DrawSlotTiming(*slot);
		}
	}

	DrawHints(emitter);

	DrawSimTarget(emitter);
	DrawSectionSpawn(emitter);
	DrawSectionInitial(emitter);
	DrawSectionMotion(emitter);
	DrawSectionLook(emitter);
	DrawSectionLifetime(emitter);
}

// ===============================================
// 注意表示：「見えない」「動かない」になりやすい設定を知らせる
// ===============================================
void ParticleEditor::DrawHints(const EmitterAsset& emitter)
{
	std::vector<std::string> hints;
	const EmitterSpawnModule& spawn = emitter.emitterSpawn;
	const bool timingUnused = spawn.bursts.enabled || (spawn.byDistance.enabled && spawn.byDistance.distanceOnly);
	if (!timingUnused && GetSpawnMode(spawn) == SpawnMode::Burst && spawn.frequency >= kDelayHintThreshold) {
		hints.push_back(Fmt("最初に出るまで %.2f 秒あります（「発生」の遅れ）", spawn.frequency));
	}
	const RandomRange1& lifeRandom = emitter.particleUpdate.lifeTimeRandom;
	const float longestLife = lifeRandom.useRandom ? (std::max)(lifeRandom.minValue, lifeRandom.maxValue) : emitter.particleUpdate.lifeTime;
	if (longestLife <= 0.0f) {
		hints.push_back("寿命が 0 のため表示されません（「寿命と変化」）");
	}
	if (emitter.render.color.w <= 0.0f && !emitter.render.colorGradient.IsActive()) {
		hints.push_back("色の不透明度（A）が 0 のため見えません（「見た目」）");
	}
	const std::string& texture = emitter.emitterSettings.textureFilePath;
	std::error_code ec;
	if (texture.empty()) {
		hints.push_back("テクスチャが未設定です（既定の煙テクスチャを使います）");
	}
	else if (!std::filesystem::exists(texture, ec)) {
		hints.push_back("テクスチャが見つかりません: " + texture);
	}
	const ParticleUpdateModule& u = emitter.particleUpdate;
	const bool noMotion = IsZero(u.velocity) && !u.velocityRandom.useRandom && !u.useGravity &&
		IsZero(u.rotationSpeed) && !u.rotationRandom.useRandom &&
		IsZero(u.scaleSpeed) && !u.scaleRandom.useRandom && !u.scaleCurve.IsActive() &&
		!emitter.emitterSpawn.useRandomPosition && !emitter.particleSpawn.initialOffsetRandom.useRandom &&
		!u.curlNoise.enabled && !(u.vortex.enabled && (u.vortex.orbitSpeed != 0.0f || u.vortex.pullSpeed != 0.0f)) &&
		!(emitter.emitterSpawn.shape.enabled && (emitter.emitterSpawn.shape.outwardSpeed != 0.0f || emitter.emitterSpawn.shape.outwardSpeedRandom.useRandom));
	if (noMotion) {
		hints.push_back("動きがありません（その場に出て消えます）。「動き」で速度を付けられます");
	}
	if (u.drag.enabled && u.drag.strength >= kStrongDragHint) {
		hints.push_back("空気抵抗が強く、出た直後にほぼ止まります（「動き」の空気抵抗）");
	}
	if (emitter.emitterSpawn.byDistance.enabled && emitter.emitterSpawn.byDistance.distanceOnly && !previewMove_) {
		hints.push_back("移動距離ごとに発生：エミッタが止まっているので出ません（「表示設定」でエミッタを動かせます）");
	}
	if (emitter.render.colorRandom.enabled && emitter.render.colorGradient.IsActive()) {
		hints.push_back("「時間で色を変える」を使っている間は、色ランダムは効きません");
	}
	if (u.vortex.enabled && u.vortex.orbitSpeed == 0.0f && u.vortex.pullSpeed == 0.0f) {
		hints.push_back("渦・引き寄せの「回る速さ」と「中心へ向かう速さ」が両方 0 のため効いていません");
	}
	if (u.floor.enabled) {
		const float emitterY = previewTransform_.translate.y;
		const float floorY = u.floor.height + (u.floor.relativeToEmitter ? emitterY : 0.0f);
		if (floorY > emitterY) {
			hints.push_back("床がエミッタより上にあります。出た瞬間に床の上へ押し上げられます（「地面で跳ねる」の床の高さ）");
		}
	}
	if (emitter.subEmitters.enabled) {
		const std::vector<SubEmitterEntry>& entries = emitter.subEmitters.entries;
		for (size_t i = 0; i < entries.size(); ++i) {
			const SubEmitterEntry& e = entries[i];
			const int number = static_cast<int>(i) + 1;
			if (e.emitterName.empty()) {
				hints.push_back(Fmt("サブエミッタ %d の「出す Emitter」が選ばれていません", number));
			}
			else if (!library_.FindEmitter(e.emitterName)) {
				hints.push_back(Fmt("サブエミッタ %d の Emitter が見つかりません: %s", number, e.emitterName.c_str()));
			}
			else if (e.emitterName == emitter.name) {
				hints.push_back(Fmt("サブエミッタ %d は自分自身を出します（%d 段まで繰り返して止まります）", number, SystemInstance::kMaxSubEmitterDepth));
			}
			if (e.trigger == SubEmitterTrigger::OnFloorHit && !u.floor.enabled) {
				hints.push_back(Fmt("サブエミッタ %d は「床に当たったとき」ですが、「動き」に「地面で跳ねる」が付いていません", number));
			}
			if (e.trigger != SubEmitterTrigger::WhileAlive && e.emitDuration <= 0.0f) {
				const auto subAsset = library_.FindEmitter(e.emitterName);
				if (subAsset && subAsset->emitterSpawn.repeat && !subAsset->emitterSpawn.byDistance.enabled) {
					hints.push_back(Fmt("サブエミッタ %d は「出し続ける時間」が 0 なので何も出ません", number));
				}
			}
			// 同時に生きている粒 ≒ 同時に動くサブエミッタの数（ざっくり見積もる）
			const float aliveParticles = spawn.repeat && spawn.frequency > 0.0f
				? static_cast<float>(spawn.count) / spawn.frequency * u.lifeTime
				: static_cast<float>(spawn.count);
			if (aliveParticles * e.chance > static_cast<float>(SystemInstance::kMaxSubEmitters)) {
				hints.push_back(Fmt("サブエミッタ %d は同時に %d 個を超えそうです（超えた分は出ません）。粒の数か「出す確率」を下げてください",
					number, static_cast<int>(SystemInstance::kMaxSubEmitters)));
			}
		}
	}
	if (u.curlNoise.enabled && u.curlNoise.strength <= 0.0f) {
		hints.push_back("カールノイズの強さが 0 のため効いていません");
	}
	if (spawn.bursts.enabled) {
		if (spawn.byDistance.enabled && spawn.byDistance.distanceOnly) {
			hints.push_back("「移動距離ごとに発生」が移動したときだけ出す設定のため、決まった時刻には出ません");
		}
		else if (spawn.bursts.bursts.empty()) {
			hints.push_back("「決まった時刻に出す」に時刻がありません");
		}
	}
	if (spawn.rateCurve.enabled) {
		float highest = 0.0f;
		for (const CurveKey& k : spawn.rateCurve.curve.keys) { highest = (std::max)(highest, k.v); }
		if (spawn.rateCurve.curve.IsActive() && highest <= 0.0f) {
			hints.push_back("「時間で発生量を変える」のカーブがずっと 0 のため、何も出ません");
		}
	}
	if (spawn.prewarm.enabled && !spawn.repeat && !spawn.bursts.enabled && !spawn.byDistance.enabled &&
		spawn.prewarm.time >= longestLife + spawn.frequency) {
		hints.push_back("一度に出す設定で「最初から満ちた状態」が寿命より長いため、粒は始まる前に消えています");
	}
	if (emitter.notify.enabled) {
		const NotifyFeature& n = emitter.notify;
		if (!n.onSpawn && !n.onDeath && !n.onFloorHit) {
			hints.push_back("「ゲームに知らせる」のきっかけが1つも選ばれていません");
		}
		if (n.tag.empty()) {
			hints.push_back("「ゲームに知らせる」のタグが空です（ゲーム側で見分けられません）");
		}
		if (n.onFloorHit && !u.floor.enabled) {
			hints.push_back("「ゲームに知らせる」の「床に当たったとき」は、「動き」に「地面で跳ねる」が無いと届きません");
		}
	}
	// ----- 帯でつなぐ（トレイル） -----
	if (emitter.render.ribbon.enabled) {
		const bool distanceOnly = spawn.byDistance.enabled && spawn.byDistance.distanceOnly;
		if (!distanceOnly && !spawn.bursts.enabled && spawn.count > 1) {
			hints.push_back("帯は粒を生まれた順につなぎます。1回に2個以上出すと同じ場所の点が重なって折れやすいので、1個ずつ出すか「移動距離ごとに発生」にしてください");
		}
		if (!spawn.byDistance.enabled && !previewMove_) {
			hints.push_back("帯はエミッタが動かないと1点に重なって見えません（「移動距離ごとに発生」を付けるか、プレビューでエミッタを動かす）");
		}
	}
	// ----- GPU で計算するとき -----
	const bool gpu = emitter.emitterSettings.simTarget == SimTarget::GPU;
	if (gpu) {
		if (emitter.subEmitters.enabled) {
			hints.push_back("GPU で計算しているため、サブエミッタは出ません（「計算する場所」を CPU にすると使えます）");
		}
		if (emitter.notify.enabled) {
			hints.push_back("GPU で計算しているため、「ゲームに知らせる」は届きません（CPU にすると使えます）");
		}
		if (emitter.render.ribbon.enabled) {
			hints.push_back("GPU で計算しているため、「帯でつなぐ」は使えず粒のまま描きます（CPU にすると使えます）");
		}
		// 同時に生きている粒の見積もり（毎フレーム出すときは 60fps とみなす）
		const float perSecond = spawn.frequency > 0.0f ? static_cast<float>(spawn.count) / spawn.frequency
			: static_cast<float>(spawn.count) * kAssumedFramesPerSecond;
		const float alive = spawn.repeat ? perSecond * longestLife : static_cast<float>(spawn.count);
		if (alive > static_cast<float>(emitter.emitterSettings.gpuMaxParticles)) {
			hints.push_back(Fmt("同時に約 %d 個になりそうですが、GPU の上限は %u 個です（超えた分は出ません。「計算する場所」で上限を変えられます）",
				static_cast<int>(alive), emitter.emitterSettings.gpuMaxParticles));
		}
		const auto tooManyKeys = [](size_t count) { return count > kMaxGpuCurveKeys; };
		const RenderModule& r = emitter.render;
		if ((u.scaleCurve.IsActive() && tooManyKeys(u.scaleCurve.keys.size())) ||
			(u.speedCurve.IsActive() && tooManyKeys(u.speedCurve.keys.size())) ||
			(u.curlNoise.enabled && u.curlNoise.strengthCurve.IsActive() && tooManyKeys(u.curlNoise.strengthCurve.keys.size())) ||
			(r.colorCurve.IsActive() && tooManyKeys(r.colorCurve.keys.size())) ||
			(r.gradientTimeCurve.IsActive() && tooManyKeys(r.gradientTimeCurve.keys.size())) ||
			(r.colorGradient.IsActive() && tooManyKeys(r.colorGradient.keys.size()))) {
			hints.push_back(Fmt("GPU ではカーブ・グラデーションの点を %d 個に取り直します（形が少し変わることがあります）", static_cast<int>(kMaxGpuCurveKeys)));
		}
		if (!EmittersUsingAsSub(emitter.name).empty()) {
			hints.push_back("この Emitter はサブエミッタとして使われています。サブエミッタとして出るときは CPU で計算します");
		}
	}
	else if (spawn.repeat && GetSpawnMode(spawn) == SpawnMode::Rate && GetSpawnRate(spawn) > kMaxRate) {
		// GPU で大きくした数のまま CPU に戻したとき
		hints.push_back(Fmt("CPU で毎秒 %.0f 個は重すぎます（CPU は毎秒 %.0f 個まで。多く出すなら「計算する場所」を GPU に）",
			GetSpawnRate(spawn), kMaxRate));
	}

	if (hints.empty()) { return; }

	ImGui::PushStyleColor(ImGuiCol_Text, kHintColor);
	for (const std::string& h : hints) {
		ImGui::TextWrapped("! %s", h.c_str());
	}
	ImGui::PopStyleColor();
}

// ===============================================
// セクション（モジュール）
// ===============================================
namespace {

// 発生のしかた（一度に / 出し続ける / 間隔をあけて）
bool DrawSpawnTiming(EmitterSpawnModule& s, const SpawnLimits& limits)
{
	bool changed = false;
	const SpawnMode mode = GetSpawnMode(s);
	int m = static_cast<int>(mode);
	ImGui::RadioButton("一度に出す", &m, static_cast<int>(SpawnMode::Burst));
	ImGui::SameLine();
	ImGui::RadioButton("出し続ける", &m, static_cast<int>(SpawnMode::Rate));
	ImGui::SameLine();
	ImGui::RadioButton("間隔をあけて", &m, static_cast<int>(SpawnMode::Interval));
	if (m != static_cast<int>(mode)) {
		switch (static_cast<SpawnMode>(m)) {
		case SpawnMode::Burst:
			s.repeat = false;
			s.frequency = kImmediateDelay;
			break;
		case SpawnMode::Rate:
			SetSpawnRate(s, kDefaultRate, limits.maxRate);
			break;
		case SpawnMode::Interval:
			s.repeat = true;
			s.frequency = kDefaultInterval;
			break;
		}
		changed = true;
	}

	switch (static_cast<SpawnMode>(m)) {
	case SpawnMode::Burst: {
		int count = static_cast<int>(s.count);
		if (ImGui::DragInt("数", &count, 1.0f, 1, limits.maxCount)) {
			s.count = static_cast<uint32_t>(std::clamp(count, 1, limits.maxCount));
			changed = true;
		}
		float delay = s.frequency <= kImmediateDelay * 2.0f ? 0.0f : s.frequency;
		if (ImGui::DragFloat("出るまでの遅れ (秒)", &delay, 0.01f, 0.0f, kMaxTime, "%.2f")) {
			s.frequency = (std::max)(kImmediateDelay, delay);
			changed = true;
		}
		break;
	}
	case SpawnMode::Rate: {
		float rate = GetSpawnRate(s);
		if (ImGui::DragFloat("1秒あたりの数", &rate, limits.rateDragSpeed, 1.0f, limits.maxRate, "%.0f")) {
			SetSpawnRate(s, rate, limits.maxRate);
			changed = true;
		}
		break;
	}
	case SpawnMode::Interval: {
		changed |= ImGui::DragFloat("間隔 (秒)", &s.frequency, 0.01f, kRateModeMaxInterval, kMaxTime, "%.2f");
		int count = static_cast<int>(s.count);
		if (ImGui::DragInt("1回の数", &count, 1.0f, 1, limits.maxCount)) {
			s.count = static_cast<uint32_t>(std::clamp(count, 1, limits.maxCount));
			changed = true;
		}
		break;
	}
	}

	return changed;
}

} // namespace

// 計算する場所（CPU / GPU）。Niagara の Sim Target と同じ
bool ParticleEditor::DrawSimTarget(EmitterAsset& emitter)
{
	EmitterSettingsModule& es = emitter.emitterSettings;
	bool changed = false;
	ImGui::AlignTextToFramePadding();
	ImGui::TextUnformatted("計算する場所");
	if (ImGui::IsItemHovered()) {
		ImGui::SetTooltip("CPU: すべての機能が使える。粒は数千個まで\n"
			"GPU: 何万個もの粒を出せる。サブエミッタ・ゲームに知らせるは使えない");
	}
	ImGui::SameLine();
	// 選ばれている方をもう一度押しても変更にしない（プレビューが流し直されないように）
	if (ImGui::RadioButton("CPU", es.simTarget == SimTarget::CPU) && es.simTarget != SimTarget::CPU) {
		es.simTarget = SimTarget::CPU;
		changed = true;
	}
	ImGui::SameLine();
	if (ImGui::RadioButton("GPU", es.simTarget == SimTarget::GPU) && es.simTarget != SimTarget::GPU) {
		es.simTarget = SimTarget::GPU;
		changed = true;
	}
	if (es.simTarget == SimTarget::GPU) {
		ImGui::SameLine();
		ImGui::SetNextItemWidth(kGpuMaxParticlesWidth);
		int maxParticles = static_cast<int>(es.gpuMaxParticles);
		if (ImGui::DragInt("同時に出せる最大数", &maxParticles, kGpuMaxParticlesDragSpeed,
			static_cast<int>(EmitterSettingsModule::kMinGpuMaxParticles), static_cast<int>(EmitterSettingsModule::kMaxGpuMaxParticles))) {
			es.gpuMaxParticles = static_cast<uint32_t>(std::clamp(maxParticles,
				static_cast<int>(EmitterSettingsModule::kMinGpuMaxParticles), static_cast<int>(EmitterSettingsModule::kMaxGpuMaxParticles)));
			changed = true;
		}
		if (ImGui::IsItemHovered()) {
			ImGui::SetTooltip("GPU に用意しておく粒の数。超えた分は出ない。\n大きくするとメモリを使う（1万個で約 1.5MB）");
		}
	}
	// 切り替えると今の粒は消えるので、プレビューを最初から流し直して違いが分かるようにする
	if (changed) { pendingRestart_ = true; }
	return changed;
}

bool ParticleEditor::DrawSectionSpawn(EmitterAsset& emitter)
{
	EmitterSpawnModule& s = emitter.emitterSpawn;
	const std::string spawnSummary = (s.byDistance.enabled && s.byDistance.distanceOnly)
		? Fmt("移動 %.2fm ごとに1個", s.byDistance.spacing)
		: s.bursts.enabled ? Fmt("合計 %u 個", TotalBurstCount(s.bursts))
		: SpawnSummary(s);
	if (!SectionHeader("発生", spawnSummary + FeatureSummary(ModuleSection::Spawn, emitter), "spawn", kSpawnColor, true)) { return false; }

	bool changed = false;
	if (s.byDistance.enabled && s.byDistance.distanceOnly) {
		ImGui::TextDisabled("時間では出さず、エミッタが動いたときだけ出します");
		ImGui::TextDisabled("（下の「移動距離ごとに発生」）");
	}
	else if (s.bursts.enabled) {
		ImGui::TextDisabled("下の「決まった時刻に出す」の時刻に出します");
	}
	else {
		changed |= DrawSpawnTiming(s, GetSpawnLimits(emitter));
	}

	ImGui::Spacing();
	changed |= ImGui::Checkbox("出る位置を ±1 の範囲でばらつかせる", &s.useRandomPosition);
	changed |= ImGui::Checkbox("出た後もエミッタの移動についていく", &s.useLocalSpace);
	if (ImGui::IsItemHovered()) { ImGui::SetTooltip("オン: 剣先のオーラのように持ち主と一緒に動く\nオフ: 出た場所に残る（足跡・煙など）"); }
	changed |= ImGui::Checkbox("エミッタの向きに合わせる", &s.followEmitterRotation);
	if (ImGui::IsItemHovered()) {
		ImGui::SetTooltip("オン: 「動き」の速度・「出る位置のずれ」・粒の向きを、ゲームで再生したときの向きで回す。\n"
			"エディタで +Z（正面）に作れば、敵やキャラの向いている方へ出る（ビーム・突き・吐く息など）\n"
			"上と両方オンにすると、出た後の粒も持ち主の回転についていく（持ち主が前後・左右に傾くと重力と地面も一緒に傾く）\n"
			"オフ: 向きはワールドのまま（雨・煙など向きに関係ないもの）");
	}
	changed |= DrawFeatures(ModuleSection::Spawn, emitter);
	return changed;
}

bool ParticleEditor::DrawSectionInitial(EmitterAsset& emitter)
{
	ParticleSpawnModule& p = emitter.particleSpawn;
	if (!SectionHeader("出た瞬間の状態", Vec3Summary("大きさ", p.initialScale, p.initialScaleRandom), "initial", kInitialColor, false)) {
		return false;
	}
	bool changed = false;
	changed |= DrawVec3Param("大きさ", p.initialScale, p.initialScaleRandom, 0.01f, -kLargeRange, kLargeRange, "1.0 で板 1 枚が 2m 四方");
	changed |= DrawVec3Param("向き（回転・ラジアン）", p.initialRotate, p.initialRotateRandom, 0.01f, -kAngleRange, kAngleRange,
		"カメラの方を向く設定のときは Z だけが効く");
	changed |= DrawVec3Param("出る位置のずれ", p.initialOffset, p.initialOffsetRandom, 0.01f, -kLargeRange, kLargeRange,
		"エミッタの位置からどれだけずらして出すか");
	return changed;
}

bool ParticleEditor::DrawSectionMotion(EmitterAsset& emitter)
{
	ParticleUpdateModule& u = emitter.particleUpdate;
	std::string summary;
	if (u.velocityRandom.useRandom) { summary = "速度ランダム"; }
	else if (IsZero(u.velocity)) { summary = "速度なし"; }
	else { summary = Fmt("速度 (%.1f, %.1f, %.1f)", u.velocity.x, u.velocity.y, u.velocity.z); }
	if (u.useGravity) { summary += " / 重力"; }
	summary += FeatureSummary(ModuleSection::Motion, emitter);
	if (!SectionHeader("動き", summary, "motion", kMotionColor, true)) { return false; }

	bool changed = false;
	changed |= DrawVec3Param("速度 (m/秒)", u.velocity, u.velocityRandom, 0.05f, -kLargeRange, kLargeRange, "Y が上方向");
	changed |= ImGui::Checkbox("重力で落ちる", &u.useGravity);
	changed |= DrawVec3Param("回る速さ (ラジアン/秒)", u.rotationSpeed, u.rotationRandom, 0.01f, -kSpeedRange, kSpeedRange, nullptr);
	changed |= DrawVec3Param("大きくなる速さ (/秒)", u.scaleSpeed, u.scaleRandom, 0.01f, -kSpeedRange, kSpeedRange,
		"マイナスで縮む。「寿命と変化」の大きさカーブを使うとそちらが優先");
	changed |= DrawFeatures(ModuleSection::Motion, emitter);
	return changed;
}

bool ParticleEditor::DrawSectionLook(EmitterAsset& emitter)
{
	EmitterSettingsModule& es = emitter.emitterSettings;
	RenderModule& r = emitter.render;
	const std::string& path = es.textureFilePath;
	const std::string textureName = path.empty() ? "テクスチャなし" : std::filesystem::path(path).filename().string();
	const int blendIndex = std::clamp(static_cast<int>(es.blendMode), 0, static_cast<int>(IM_ARRAYSIZE(kBlendNames)) - 1);
	if (!SectionHeader("見た目", std::string(kBlendNames[blendIndex]) + " / " + textureName + FeatureSummary(ModuleSection::Look, emitter),
		"look", kLookColor, true)) {
		return false;
	}

	bool changed = false;
	changed |= DrawTextureCombo(emitter);
	changed |= ImGui::ColorEdit4("色", &r.color.x);
	int blend = static_cast<int>(es.blendMode);
	if (ImGui::Combo("重ね方", &blend, kBlendNames, IM_ARRAYSIZE(kBlendNames))) {
		es.blendMode = static_cast<BlendMode>(blend);
		changed = true;
	}
	if (ImGui::IsItemHovered()) { ImGui::SetTooltip("光・炎・火花は「加算」、煙・土ぼこりは「通常」が目安"); }
	int shape = static_cast<int>(es.vertexType);
	if (ImGui::Combo("形", &shape, kShapeNames, IM_ARRAYSIZE(kShapeNames))) {
		es.vertexType = static_cast<MeshShape>(shape);
		changed = true;
	}
	if (es.vertexType == MeshShape::Arc) {
		ImGui::Indent();
		changed |= ImGui::DragFloat("弧の角度 (度)", &es.arc.angle, kArcAngleDragSpeed,
			ArcShapeSettings::kMinAngle, ArcShapeSettings::kMaxAngle, "%.0f");
		if (ImGui::IsItemHovered()) { ImGui::SetTooltip("上（+Y）を中心に左右へひらく角度。大きいほど大振り"); }
		changed |= ImGui::DragFloat("弧の太さ", &es.arc.thickness, kArcThicknessDragSpeed,
			ArcShapeSettings::kMinThickness, ArcShapeSettings::kMaxThickness, "%.2f");
		if (ImGui::IsItemHovered()) { ImGui::SetTooltip("一番太いところの幅（外側の半径に対する割合）。両端は細くなる"); }
		ImGui::TextDisabled("テクスチャは左端が振り始め、右端が振りの先頭（slash.png が合う）");
		ImGui::Unindent();
	}
	changed |= ImGui::Checkbox("いつもカメラの方を向く", &r.useBillboard);
	if (ImGui::IsItemHovered()) { ImGui::SetTooltip("オフにすると「向き」の回転どおりに置かれる（地面に沿うリングなど）"); }
	if (!r.useBillboard) {
		changed |= ImGui::Checkbox("エミッタの向きに合わせて回す", &r.alignToEmitter);
		if (ImGui::IsItemHovered()) {
			ImGui::SetTooltip("「向き」の回転のあとに、エミッタ（ゲームで再生するときの回転）の向きも掛ける。\n"
				"斬撃をキャラの向きに合わせるときに使う");
		}
	}
	changed |= ImGui::Checkbox("テクスチャを上下反転", &r.flipY);
	changed |= DrawFeatures(ModuleSection::Look, emitter);
	return changed;
}

bool ParticleEditor::DrawSectionLifetime(EmitterAsset& emitter)
{
	ParticleUpdateModule& u = emitter.particleUpdate;
	RenderModule& r = emitter.render;
	int curves = 0;
	curves += u.scaleCurve.IsActive() ? 1 : 0;
	curves += u.speedCurve.IsActive() ? 1 : 0;
	curves += r.colorCurve.IsActive() ? 1 : 0;
	curves += r.colorGradient.IsActive() ? 1 : 0;
	const std::string life = u.lifeTimeRandom.useRandom
		? Fmt("寿命 %.2f〜%.2f秒", u.lifeTimeRandom.minValue, u.lifeTimeRandom.maxValue)
		: Fmt("寿命 %.2f秒", u.lifeTime);
	const std::string summary = life + (curves > 0 ? Fmt(" / 変化 %d 個", curves) : std::string()) + FeatureSummary(ModuleSection::Lifetime, emitter);
	// 変化や追加機能が入っているときは最初から開いておく（閉じていると設定されていることに気づきにくい）
	const bool hasContent = curves > 0 || !FeatureSummary(ModuleSection::Lifetime, emitter).empty();
	if (!SectionHeader("寿命と変化", summary, "lifetime", kLifetimeColor, hasContent)) { return false; }

	bool changed = false;
	changed |= DrawFloatParam("寿命 (秒)", u.lifeTime, u.lifeTimeRandom, 0.01f, 0.0f, kMaxLife,
		"「範囲」にすると粒ごとに寿命がばらつき、消え方が自然になる");
	ImGui::TextDisabled("下のカーブの横軸は「生まれてから消えるまで」(0〜1)");

	const CurveEditor::Range multiplier;
	changed |= DrawCurveField("大きさの変化（倍率）", emitter, u.scaleCurve, "scale", multiplier);
	changed |= DrawCurveField("明るさ・不透明度の変化（倍率）", emitter, r.colorCurve, "color", multiplier);
	changed |= DrawCurveField("動きの速さの変化（倍率）", emitter, u.speedCurve, "speed", multiplier);
	if (ImGui::IsItemHovered()) { ImGui::SetTooltip("速く出て途中でぴたっと止まる、ためてから動き出す、など。1 で元の速さ、0 で止まる"); }

	ImGui::Spacing();
	changed |= DrawColorGradient("gradient", r.colorGradient, r.color);
	if (r.colorGradient.enabled) {
		CurveEditor::Range unit;
		unit.maxValue = 1.0f;
		changed |= DrawCurveField("色の変わり方（進み具合）", emitter, r.gradientTimeCurve, "gradtime", unit);
	}
	ImGui::TextDisabled("寿命に応じて自動でも薄くなります（1 - 経過割合）");
	changed |= DrawFeatures(ModuleSection::Lifetime, emitter);
	return changed;
}

// ===============================================
// 追加機能：付いているものだけを出し、最後に「+ 機能を追加」
// ===============================================
bool ParticleEditor::DrawFeatures(ModuleSection section, EmitterAsset& emitter)
{
	const std::vector<Feature> features = FeaturesIn(section);
	if (features.empty()) { return false; }

	bool changed = false;
	bool anyAvailable = false;
	const bool gpu = emitter.emitterSettings.simTarget == SimTarget::GPU;
	for (const Feature feature : features) {
		if (!IsFeatureEnabled(emitter, feature)) {
			anyAvailable = true;
			continue;
		}
		const FeatureInfo& info = GetFeatureInfo(feature);
		ImGui::PushID(info.id);
		ImGui::Spacing();
		ImGui::Separator();
		ImGui::AlignTextToFramePadding();
		ImGui::TextColored(kFeatureTitleColor, "%s", info.label);
		if (ImGui::IsItemHovered()) { ImGui::SetTooltip("%s", info.description); }
		if (gpu && IsFeatureCpuOnly(feature)) {
			ImGui::SameLine();
			ImGui::TextColored(kHintColor, "（GPU では効きません）");
		}
		ImGui::SameLine();
		if (ImGui::SmallButton("外す")) {
			RemoveFeature(emitter, feature);
			changed = true;
		}
		else {
			ImGui::Indent();
			changed |= DrawFeatureBody(feature, emitter);
			ImGui::Unindent();
		}
		ImGui::PopID();
	}

	ImGui::Spacing();
	const std::string popupId = std::string("AddFeature##") + std::to_string(static_cast<int>(section));
	ImGui::BeginDisabled(!anyAvailable);
	if (ImGui::Button(("+ 機能を追加##" + popupId).c_str())) {
		ImGui::OpenPopup(popupId.c_str());
	}
	ImGui::EndDisabled();
	if (ImGui::BeginPopup(popupId.c_str())) {
		float labelWidth = 0.0f;
		for (const Feature feature : features) {
			labelWidth = (std::max)(labelWidth, ImGui::CalcTextSize(GetFeatureInfo(feature).label).x);
		}
		for (const Feature feature : features) {
			if (IsFeatureEnabled(emitter, feature)) { continue; }
			const FeatureInfo& info = GetFeatureInfo(feature);
			const bool unavailable = gpu && IsFeatureCpuOnly(feature);
			const ImGuiSelectableFlags flags = unavailable ? ImGuiSelectableFlags_Disabled : 0;
			if (ImGui::Selectable(info.label, false, flags, ImVec2(labelWidth + kFeatureMenuGap, 0.0f))) {
				AddFeature(emitter, feature);
				OnFeatureAdded(feature);
				changed = true;
			}
			ImGui::SameLine();
			ImGui::TextDisabled("%s%s", unavailable ? "（CPU のみ）" : "", info.description);
		}
		ImGui::EndPopup();
	}
	return changed;
}

bool ParticleEditor::DrawFeatureBody(Feature feature, EmitterAsset& emitter)
{
	bool changed = false;
	ParticleUpdateModule& u = emitter.particleUpdate;
	switch (feature) {
	case Feature::Drag: {
		DragFeature& d = u.drag;
		changed |= ImGui::DragFloat("強さ (/秒)", &d.strength, 0.05f, 0.0f, kMaxDrag, "%.2f");
		if (ImGui::IsItemHovered()) { ImGui::SetTooltip("大きいほど早く止まる。重力で落ちるときは落ちる速さの上限にもなる"); }
		ImGui::TextDisabled("1秒後に速さが %.0f%% になる", std::exp(-d.strength) * kPercent);
		break;
	}
	case Feature::CurlNoise: {
		CurlNoiseFeature& c = u.curlNoise;
		changed |= ImGui::DragFloat("強さ", &c.strength, 0.05f, 0.0f, kMaxCurlStrength, "%.2f");
		if (ImGui::IsItemHovered()) { ImGui::SetTooltip("流される速さ (m/秒)。「勢いをためる」がオンのときは加速度"); }
		changed |= ImGui::DragFloat("細かさ", &c.frequency, 0.01f, kMinCurlFrequency, kMaxCurlFrequency, "%.2f");
		if (ImGui::IsItemHovered()) { ImGui::SetTooltip("小さい: ゆったり大きくうねる\n大きい: 細かい渦がたくさんできる"); }
		changed |= ImGui::DragFloat("模様の流れる速さ", &c.scrollSpeed, 0.01f, 0.0f, kMaxCurlScroll, "%.2f");
		if (ImGui::IsItemHovered()) { ImGui::SetTooltip("渦の模様そのものが時間で変わる速さ。0 だと同じ場所では毎回同じ向きに流れる"); }
		changed |= ImGui::Checkbox("勢いをためる（力として加える）", &c.asForce);
		if (ImGui::IsItemHovered()) {
			ImGui::SetTooltip("オフ: 流れに乗って動く（煙向き。暴れにくい）\nオン: 速度に足していく（荒々しい。空気抵抗と一緒に使うと安定する）");
		}
		const CurveEditor::Range multiplier;
		changed |= DrawCurveField("強さの変化（倍率）", emitter, c.strengthCurve, "curlstrength", multiplier);
		break;
	}
	case Feature::SpawnShape: {
		SpawnShapeFeature& f = emitter.emitterSpawn.shape;
		int shape = static_cast<int>(f.shape);
		if (ImGui::Combo("形##spawnshape", &shape, kSpawnShapeNames, IM_ARRAYSIZE(kSpawnShapeNames))) {
			f.shape = static_cast<SpawnShape>(shape);
			changed = true;
		}
		changed |= ImGui::DragFloat("半径 (m)", &f.radius, 0.01f, 0.0f, kMaxShapeRadius, "%.2f");
		if (f.shape == SpawnShape::Cone) {
			changed |= ImGui::DragFloat("広がる角度 (度)", &f.coneAngle, 0.5f, 0.0f, kMaxConeAngle, "%.0f");
			if (ImGui::IsItemHovered()) { ImGui::SetTooltip("まっすぐ上から何度まで広がるか。90 で半球、180 で全方向"); }
		}
		changed |= ImGui::DragFloat3("傾き (度)", &f.rotate.x, 0.5f, -kMaxShapeTilt, kMaxShapeTilt, "%.0f");
		if (ImGui::IsItemHovered()) { ImGui::SetTooltip("円・円すいは上向き（地面と平行な円）が基準。X を 90 にすると横向き"); }
		changed |= DrawFloatParam("外向きの速さ (m/秒)", f.outwardSpeed, f.outwardSpeedRandom, 0.05f, -kLargeRange, kLargeRange,
			"形の中心から外へ（円すいは開いている方へ）飛ばす。マイナスで内向き。「動き」の速度に足される");
		break;
	}
	case Feature::SpawnByDistance: {
		SpawnByDistanceFeature& f = emitter.emitterSpawn.byDistance;
		changed |= ImGui::DragFloat("間隔 (m)", &f.spacing, 0.005f, kMinSpawnSpacing, kMaxSpawnSpacing, "%.3f");
		if (ImGui::IsItemHovered()) { ImGui::SetTooltip("エミッタが何 m 進むごとに1個出すか。小さいほど密な軌跡"); }
		changed |= ImGui::Checkbox("時間では出さない（動いたときだけ）", &f.distanceOnly);
		if (ImGui::IsItemHovered()) { ImGui::SetTooltip("オフにすると、上の「発生のしかた」とあわせて両方で出す"); }
		ImGui::Checkbox("プレビューでエミッタを動かす", &previewMove_);
		if (ImGui::IsItemHovered()) { ImGui::SetTooltip("プレビューだけの設定（保存されない）。「表示設定」でも変えられる"); }
		break;
	}
	case Feature::Ribbon: {
		RibbonFeature& f = emitter.render.ribbon;
		int facing = static_cast<int>(f.facing);
		if (ImGui::Combo("帯の向き", &facing, kRibbonFacingNames, IM_ARRAYSIZE(kRibbonFacingNames))) {
			f.facing = static_cast<RibbonFacing>(facing);
			changed = true;
		}
		if (ImGui::IsItemHovered()) {
			ImGui::SetTooltip("カメラ：どこから見ても同じ太さ（弾の尾・光の筋）\n"
				"エミッタの軸：粒が生まれたときのエミッタの向きに広げる（剣の刃に合わせると剣の軌跡になる）");
		}
		ImGui::TextDisabled("幅は「大きさ」の X、色と透明度は粒の色");
		ImGui::TextDisabled("テクスチャは右端が新しい側、左端が古い側");
		break;
	}
	case Feature::ColorRandom: {
		ColorRandomFeature& f = emitter.render.colorRandom;
		changed |= ImGui::ColorEdit4("もう一方の色", &f.otherColor.x);
		if (ImGui::IsItemHovered()) { ImGui::SetTooltip("上の「色」とこの色の間で、粒ごとにランダムな色になる"); }
		break;
	}
	case Feature::Vortex: {
		VortexFeature& v = u.vortex;
		changed |= ImGui::DragFloat("回る速さ (周/秒)", &v.orbitSpeed, 0.01f, -kMaxOrbitSpeed, kMaxOrbitSpeed, "%.2f");
		if (ImGui::IsItemHovered()) { ImGui::SetTooltip("中心のまわりを1秒に何周するか。マイナスで逆回り。0 で回らない"); }
		changed |= ImGui::DragFloat("中心へ向かう速さ (m/秒)", &v.pullSpeed, 0.05f, -kMaxPullSpeed, kMaxPullSpeed, "%.2f");
		if (ImGui::IsItemHovered()) { ImGui::SetTooltip("プラスで中心へ吸い込む（チャージ）、マイナスで外へ押し出す"); }
		changed |= ImGui::Checkbox("中心に着いたら消す", &v.killAtCenter);
		if (ImGui::IsItemHovered()) { ImGui::SetTooltip("吸い込まれた粒を中心で消す（チャージ演出向き）"); }
		changed |= ImGui::DragFloat3("中心のずれ (m)", &v.centerOffset.x, 0.01f, -kLargeRange, kLargeRange, "%.2f");
		if (ImGui::IsItemHovered()) { ImGui::SetTooltip("中心はエミッタの位置。ここでずらせる（エミッタの回転にもついていく）"); }
		changed |= ImGui::DragFloat3("軸の傾き (度)", &v.axisTilt.x, 0.5f, -kMaxShapeTilt, kMaxShapeTilt, "%.0f");
		if (ImGui::IsItemHovered()) { ImGui::SetTooltip("回る軸は上向き（地面と平行に回る）が基準。X を 90 にすると縦に回る"); }
		break;
	}
	case Feature::FloorCollision: {
		FloorCollisionFeature& f = u.floor;
		changed |= ImGui::DragFloat("床の高さ (m)", &f.height, 0.01f, -kLargeRange, kLargeRange, "%.2f");
		changed |= ImGui::Checkbox("エミッタの高さを基準にする", &f.relativeToEmitter);
		if (ImGui::IsItemHovered()) { ImGui::SetTooltip("オフ: ワールドの高さ（地面が Y=0 ならそのまま 0）\nオン:エミッタの位置からの高さ（-1 ならエミッタの 1m 下）"); }
		changed |= ImGui::SliderFloat("跳ね返り", &f.bounce, 0.0f, 1.0f, "%.2f");
		if (ImGui::IsItemHovered()) { ImGui::SetTooltip("0: 跳ねずに床に止まる / 1: 同じ速さで跳ね返る"); }
		changed |= ImGui::SliderFloat("床との摩擦", &f.friction, 0.0f, 1.0f, "%.2f");
		if (ImGui::IsItemHovered()) { ImGui::SetTooltip("当たるたびに横の速さをどれだけ減らすか。1 でぴたっと止まる"); }
		changed |= ImGui::Checkbox("床に当たったら消す", &f.killOnHit);
		break;
	}
	case Feature::SubEmitters: {
		SubEmitterFeature& f = emitter.subEmitters;
		const std::vector<std::string> names = library_.GetEmitterNames();
		int removeIndex = -1;
		for (int i = 0; i < static_cast<int>(f.entries.size()); ++i) {
			SubEmitterEntry& e = f.entries[i];
			ImGui::PushID(i);
			ImGui::SeparatorText(Fmt("サブエミッタ %d", i + 1).c_str());
			const std::string preview = e.emitterName.empty() ? std::string("（選んでください）") : e.emitterName;
			if (ImGui::BeginCombo("出す Emitter", preview.c_str())) {
				for (const std::string& n : names) {
					const std::string label = n == emitter.name ? n + "（自分自身）" : n;
					if (ImGui::Selectable(label.c_str(), n == e.emitterName)) {
						e.emitterName = n;
						changed = true;
					}
				}
				ImGui::EndCombo();
			}
			int trigger = static_cast<int>(e.trigger);
			if (ImGui::Combo("きっかけ", &trigger, kSubTriggerNames, IM_ARRAYSIZE(kSubTriggerNames))) {
				e.trigger = static_cast<SubEmitterTrigger>(trigger);
				changed = true;
			}
			if (ImGui::IsItemHovered()) {
				ImGui::SetTooltip("ついていく: 粒1個ごとに Emitter が付いて一緒に動く（花火の尾・弾の軌跡）。粒が消えると止まる");
			}
			float percent = e.chance * kPercent;
			if (ImGui::SliderFloat("出す確率 (%)", &percent, 0.0f, kPercent, "%.0f")) {
				e.chance = percent / kPercent;
				changed = true;
			}
			changed |= ImGui::SliderFloat("粒の速度を引き継ぐ", &e.inheritVelocity, 0.0f, 1.0f, "%.2f");
			if (ImGui::IsItemHovered()) { ImGui::SetTooltip("1 で粒と同じ速さで流れる（飛んでいる途中で弾ける花火など）"); }
			if (e.trigger != SubEmitterTrigger::WhileAlive) {
				const auto subAsset = library_.FindEmitter(e.emitterName);
				if (subAsset && (subAsset->emitterSpawn.repeat || subAsset->emitterSpawn.byDistance.enabled)) {
					changed |= ImGui::DragFloat("出し続ける時間 (秒)", &e.emitDuration, 0.01f, 0.0f, kMaxSubEmitDuration, "%.2f");
					if (ImGui::IsItemHovered()) { ImGui::SetTooltip("出す Emitter が「出し続ける」設定なので、この時間だけ出して止める"); }
				}
			}
			if (ImGui::SmallButton("この行を外す")) { removeIndex = i; }
			ImGui::PopID();
		}
		if (removeIndex >= 0) {
			f.entries.erase(f.entries.begin() + removeIndex);
			changed = true;
		}
		if (ImGui::Button("+ もう1つ追加")) {
			f.entries.push_back({});
			changed = true;
		}
		break;
	}
	case Feature::TimedBursts: {
		TimedBurstsFeature& f = emitter.emitterSpawn.bursts;
		ImGui::TextDisabled("再生してからの時刻と、その時刻に一度に出す数");
		int removeIndex = -1;
		const float itemWidth = ImGui::GetContentRegionAvail().x * 0.3f;
		for (int i = 0; i < static_cast<int>(f.bursts.size()); ++i) {
			TimedBurst& b = f.bursts[i];
			ImGui::PushID(i);
			ImGui::SetNextItemWidth(itemWidth);
			changed |= ImGui::DragFloat("秒", &b.time, 0.01f, 0.0f, kMaxTime, "%.2f");
			ImGui::SameLine();
			ImGui::SetNextItemWidth(itemWidth);
			int count = static_cast<int>(b.count);
			const int maxCount = GetSpawnLimits(emitter).maxCount;
			if (ImGui::DragInt("個", &count, 1.0f, 0, maxCount)) {
				b.count = static_cast<uint32_t>(std::clamp(count, 0, maxCount));
				changed = true;
			}
			ImGui::SameLine();
			if (ImGui::SmallButton("外す")) { removeIndex = i; }
			ImGui::PopID();
		}
		if (removeIndex >= 0) {
			f.bursts.erase(f.bursts.begin() + removeIndex);
			changed = true;
		}
		if (ImGui::Button("+ 時刻を追加")) {
			TimedBurst b;
			if (!f.bursts.empty()) {
				float last = 0.0f;
				for (const TimedBurst& existing : f.bursts) { last = (std::max)(last, existing.time); }
				b.time = last + kBurstTimeStep;
				b.count = f.bursts.back().count;
			}
			f.bursts.push_back(b);
			changed = true;
		}
		break;
	}
	case Feature::SpawnRateCurve: {
		SpawnRateCurveFeature& f = emitter.emitterSpawn.rateCurve;
		changed |= ImGui::DragFloat("カーブの長さ (秒)", &f.duration, 0.05f, kFrameInterval, kMaxRateCurveDuration, "%.2f");
		if (ImGui::IsItemHovered()) { ImGui::SetTooltip("下のカーブの横軸 0〜1 が、再生してから何秒にあたるか"); }
		changed |= ImGui::Checkbox("繰り返す", &f.loop);
		if (ImGui::IsItemHovered()) { ImGui::SetTooltip("オン: 長さごとにカーブの最初に戻る（脈打つ炎など）\nオフ: 最後の値のまま続ける"); }
		CurveEditor::Range range;
		range.maxValue = kMaxRateCurveValue;
		changed |= DrawCurveField("出す数の倍率", emitter, f.curve, "ratecurve", range);
		break;
	}
	case Feature::Prewarm: {
		PrewarmFeature& f = emitter.emitterSpawn.prewarm;
		changed |= ImGui::DragFloat("進めておく時間 (秒)", &f.time, 0.05f, 0.0f, kMaxPrewarmTime, "%.2f");
		if (ImGui::IsItemHovered()) { ImGui::SetTooltip("粒の寿命くらいにすると、出し続けた後と同じ見た目で始まる"); }
		break;
	}
	case Feature::Notify: {
		NotifyFeature& f = emitter.notify;
		char tag[kNotifyTagSize];
		std::snprintf(tag, sizeof(tag), "%s", f.tag.c_str());
		if (ImGui::InputText("タグ", tag, sizeof(tag))) {
			f.tag = tag;
			changed = true;
		}
		if (ImGui::IsItemHovered()) { ImGui::SetTooltip("ゲーム側ではこの名前で見分ける（EffectEvent::tag）"); }
		changed |= ImGui::Checkbox("粒が生まれたとき", &f.onSpawn);
		changed |= ImGui::Checkbox("粒が消えたとき", &f.onDeath);
		changed |= ImGui::Checkbox("粒が床に当たったとき", &f.onFloorHit);
		changed |= ImGui::DragFloat("最短の間隔 (秒)", &f.minInterval, 0.01f, 0.0f, kMaxNotifyInterval, "%.2f");
		if (ImGui::IsItemHovered()) { ImGui::SetTooltip("同時にたくさん起きても、この間隔に1回だけ知らせる（効果音が重なりすぎないように）"); }
		ImGui::TextDisabled("プレビューで届いたものは、左上に表示されます");
		break;
	}
	case Feature::Count:
		break;
	}
	return changed;
}

void ParticleEditor::OnFeatureAdded(Feature feature)
{
	// 移動距離ごとの発生は、エミッタが動かないとプレビューで何も出ない
	if (feature == Feature::SpawnByDistance && !previewMove_) {
		previewMove_ = true;
		SetStatus("プレビューでエミッタを動かしています（「表示設定」で止められます）");
	}
}

bool ParticleEditor::DrawCurveField(const char* label, EmitterAsset& emitter, Curve1D& curve, const char* key, const CurveEditor::Range& range)
{
	bool changed = false;
	ImGui::PushID(key);
	ImGui::TextUnformatted(label);
	ImGui::SameLine();
	ImGui::TextDisabled(curve.IsActive() ? "（使用中）" : "（未使用）");

	const std::string fullKey = emitter.name + "|" + key;
	const bool expanded = expandedCurve_ == fullKey;
	if (DrawCurvePreview("##preview", curve, range, ImVec2(ImGui::GetContentRegionAvail().x, kCurvePreviewHeight))) {
		expandedCurve_ = expanded ? std::string() : fullKey;
		curveEditor_.ResetInteraction();
	}
	if (expandedCurve_ == fullKey) {
		ImGui::Indent();
		changed |= curveEditor_.Draw("editor", curve, range);
		if (ImGui::SmallButton("閉じる")) { expandedCurve_.clear(); }
		ImGui::Unindent();
	}
	ImGui::PopID();
	return changed;
}

bool ParticleEditor::DrawTextureCombo(EmitterAsset& emitter)
{
	bool changed = false;
	std::string& path = emitter.emitterSettings.textureFilePath;
	const std::string prefix = config_.textureDirectory + "/";
	const std::string current = path.empty() ? "(未設定: 既定テクスチャ)"
		: (path.rfind(prefix, 0) == 0 ? path.substr(prefix.size()) : path);

	// 今のテクスチャを小さく見せる
	if (!path.empty()) {
		if (const ImTextureID thumbnail = host_.GetTextureThumbnail(path)) {
			ImGui::Image(thumbnail, ImVec2(kTexturePreviewSize, kTexturePreviewSize));
			ImGui::SameLine();
		}
	}
	ImGui::BeginGroup();
	if (ImGui::BeginCombo("テクスチャ", current.c_str())) {
		if (ImGui::Selectable("(未設定: 既定テクスチャ)", path.empty())) {
			path.clear();
			changed = true;
		}
		for (const std::string& file : textureFiles_) {
			const std::string fullPath = prefix + file;
			if (ImGui::Selectable(file.c_str(), fullPath == path)) {
				path = fullPath;
				changed = true;
			}
			if (ImGui::IsItemHovered()) {
				if (const ImTextureID thumbnail = host_.GetTextureThumbnail(fullPath)) {
					ImGui::BeginTooltip();
					ImGui::Image(thumbnail, ImVec2(kThumbnailSize, kThumbnailSize));
					ImGui::EndTooltip();
				}
			}
		}
		ImGui::EndCombo();
	}
	if (ImGui::SmallButton("一覧を更新")) { RefreshTextureList(); }
	ImGui::EndGroup();
	return changed;
}

} // namespace jparticle::editor

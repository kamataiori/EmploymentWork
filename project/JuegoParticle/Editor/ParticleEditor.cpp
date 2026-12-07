#include "ParticleEditor.h"
#include "../Core/Serialization.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace jparticle::editor {

namespace {

// ----- レイアウト -----
constexpr float kMinPanelRatio = 0.08f;
constexpr float kMaxPanelRatio = 0.6f;
constexpr float kSplitterThickness = 6.0f;
const ImU32 kSplitterColor = IM_COL32(180, 180, 180, 160);
const ImU32 kSplitterHoverColor = IM_COL32(255, 255, 255, 255);

// ----- ビューポート操作 -----
constexpr float kOrbitSpeed = 0.008f;   // ラジアン / ピクセル
constexpr float kPanSpeed = 1.0f;       // ビューポート高さ 1 枚分ドラッグで distance 分動く

// ----- 時間 -----
constexpr float kDirtyRefreshInterval = 0.5f;
constexpr float kStatusDisplayTime = 4.0f;

// ----- Undo -----
constexpr size_t kMaxUndoEntries = 100;

// プレビューでエミッタを動かすとき
constexpr float kTwoPi = kPi * 2.0f;
constexpr float kMaxPreviewMoveRadius = 50.0f;
constexpr float kMaxPreviewMoveSpeed = 5.0f;

// ゲームからの上書き値のお試し
constexpr float kMaxPreviewMultiplier = 10.0f;
// プレビューで届いた通知の表示
constexpr float kNoticeDisplayTime = 1.5f;
constexpr size_t kMaxNotices = 6;
const ImU32 kNoticeColor = IM_COL32(120, 230, 255, 255);
// 問題チェックの件数表示
const ImVec4 kIssueColor = ImVec4(1.0f, 0.55f, 0.3f, 1.0f);
// ビューポート右上の FPS 表示（ImGui が直近のフレームから平均した値）
constexpr float kFpsGoodThreshold = 55.0f;   // これ以上は緑
constexpr float kFpsWarnThreshold = 30.0f;   // これ以上は黄、未満は赤
constexpr float kMillisecondsPerSecond = 1000.0f;
constexpr float kOverlayMargin = 8.0f;
constexpr float kOverlayTopMargin = 6.0f;
constexpr float kFpsPadding = 4.0f;          // FPS 文字の下敷きの余白
const ImU32 kFpsGoodColor = IM_COL32(120, 255, 120, 255);
const ImU32 kFpsWarnColor = IM_COL32(255, 220, 90, 255);
const ImU32 kFpsBadColor = IM_COL32(255, 100, 100, 255);
const ImU32 kFpsBackColor = IM_COL32(0, 0, 0, 150);

// エミッタの向きの矢印（ビューポート）
constexpr float kRadToDeg = 180.0f / kPi;
constexpr float kAxisLengthPerDistance = 0.12f; // カメラ距離に対する矢印の長さ（ズームしても画面上でほぼ同じ大きさ）
constexpr float kAxisNearClip = 0.05f;          // カメラからこれより手前（後ろ）の点は描かない
constexpr float kAxisThickness = 2.5f;
constexpr float kAxisHeadLength = 10.0f;        // 矢じりの長さ（ピクセル）
constexpr float kAxisHeadHalfWidth = 5.0f;      // 矢じりの幅の半分（ピクセル）
constexpr float kAxisMinScreenLength = 1.0f;    // これより短く見える矢印は矢じりを付けない
constexpr float kAxisLabelOffset = 4.0f;
constexpr float kAxisOriginRadius = 3.0f;
const ImU32 kAxisForwardColor = IM_COL32(90, 160, 255, 255);
const ImU32 kAxisUpColor = IM_COL32(110, 230, 110, 255);
const ImU32 kAxisOriginColor = IM_COL32(255, 255, 255, 220);
const ImU32 kAxisLabelBackColor = IM_COL32(0, 0, 0, 140);

// 「向きを試す」ボタン（プレビューの回転を一発で変える。度）
constexpr float kQuarterTurnDeg = 90.0f;
constexpr float kHalfTurnDeg = 180.0f;
struct PreviewFacing {
	const char* label;
	Vec3 rotateDeg;
};
constexpr PreviewFacing kPreviewFacings[] = {
	{ "正面", { 0.0f, 0.0f, 0.0f } },
	{ "右", { 0.0f, kQuarterTurnDeg, 0.0f } },
	{ "後ろ", { 0.0f, kHalfTurnDeg, 0.0f } },
	{ "左", { 0.0f, -kQuarterTurnDeg, 0.0f } },
	{ "真上", { -kQuarterTurnDeg, 0.0f, 0.0f } },
	{ "真下", { kQuarterTurnDeg, 0.0f, 0.0f } },
};

const char* const kSystemPrefix = "S:";
const char* const kEmitterPrefix = "E:";

const ImGuiWindowFlags kPanelFlags =
	ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse |
	ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoSavedSettings;

} // namespace

// ===============================================
// 生成・更新
// ===============================================
ParticleEditor::ParticleEditor(IEditorHost& host, EditorConfig config)
	: host_(host)
	, config_(std::move(config))
	, library_(config_.assetPaths)
{
	library_.SetLogHandler([this](const std::string& message) { host_.Log(message); });
	library_.LoadAll();
	for (const std::string& name : library_.GetEmitterNames()) { TakeSnapshot(AssetKind::Emitter, name); }
	for (const std::string& name : library_.GetSystemNames()) { TakeSnapshot(AssetKind::System, name); }

	world_ = std::make_unique<ParticleWorld>(library_);
	templates_ = MakeEmitterTemplates(config_.textureDirectory);
	RefreshTextureList();
	RefreshDirtyCache();
}

ParticleEditor::~ParticleEditor() = default;

void ParticleEditor::Update(float dt)
{
	// ----- プレビュー -----
	if (!previewPaused_) {
		const float previewDt = dt * previewSpeed_;
		if (previewMove_) {
			previewMoveAngle_ = std::fmod(previewMoveAngle_ + previewDt * previewMoveSpeed_ * kTwoPi, kTwoPi);
			if (SystemInstance* instance = world_->Find(previewHandle_)) {
				instance->SetTransform(CurrentPreviewTransform());
			}
		}
		world_->Update(previewDt);
		CollectPreviewNotices();
	}
	for (PreviewNotice& n : previewNotices_) { n.timer -= dt; }
	previewNotices_.erase(std::remove_if(previewNotices_.begin(), previewNotices_.end(),
		[](const PreviewNotice& n) { return n.timer <= 0.0f; }), previewNotices_.end());

	// 終わったら少し待って再生し直す
	if (autoReplay_ && openedKind_ != AssetKind::None && !world_->Find(previewHandle_)) {
		replayTimer_ += dt;
		if (replayTimer_ >= replayDelay_) {
			RestartPreview();
		}
	}

	// 編集中（ドラッグ中など）は再起動を待つ
	if (pendingRestart_ && !ImGui::IsAnyItemActive()) {
		pendingRestart_ = false;
		RestartPreview();
	}

	ApplyEmitterVisibility();

	previewParticleCount_ = 0;
	previewHasGpu_ = false;
	world_->ForEachEmitter([this](const EmitterInstance& e, const SystemInstance&) {
		previewParticleCount_ += e.GetParticles().size();
		previewHasGpu_ |= e.IsGpu();
	});

	// ----- 表示用タイマー -----
	if (statusTimer_ > 0.0f) { statusTimer_ -= dt; }
	dirtyRefreshTimer_ -= dt;
	if (dirtyRefreshTimer_ <= 0.0f) {
		RefreshDirtyCache();
		issueCount_ = FindAssetIssues().size();
		dirtyRefreshTimer_ = kDirtyRefreshInterval;
	}
}

void ParticleEditor::CollectPreviewNotices()
{
	for (const EffectEvent& e : world_->GetEvents()) {
		const char* what = nullptr;
		switch (e.type) {
		case EffectEventType::ParticleSpawned:  what = "生まれた"; break;
		case EffectEventType::ParticleDied:     what = "消えた"; break;
		case EffectEventType::ParticleHitFloor: what = "床に当たった"; break;
		case EffectEventType::Finished:         break; // 再生し直すたびに出るので表示しない
		}
		if (!what) { continue; }
		previewNotices_.push_back({ "ゲームに知らせる: \"" + e.tag + "\"（" + what + "）", kNoticeDisplayTime });
	}
	if (previewNotices_.size() > kMaxNotices) {
		previewNotices_.erase(previewNotices_.begin(), previewNotices_.end() - kMaxNotices);
	}
}

void ParticleEditor::DrawUI(const ImVec2& pos, const ImVec2& size)
{
	browserRatio_ = std::clamp(browserRatio_, kMinPanelRatio, kMaxPanelRatio);
	inspectorRatio_ = std::clamp(inspectorRatio_, kMinPanelRatio, kMaxPanelRatio);
	viewportRatio_ = std::clamp(viewportRatio_, kMinPanelRatio, 1.0f - kMinPanelRatio);

	const float leftW = size.x * browserRatio_;
	const float rightW = size.x * inspectorRatio_;
	const float centerW = size.x - leftW - rightW;
	const float viewportH = size.y * viewportRatio_;

	HandleShortcuts();

	ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
	DrawBrowserPanel(pos, ImVec2(leftW, size.y));
	DrawViewportPanel(ImVec2(pos.x + leftW, pos.y), ImVec2(centerW, viewportH));
	DrawTimelinePanel(ImVec2(pos.x + leftW, pos.y + viewportH), ImVec2(centerW, size.y - viewportH));
	DrawInspectorPanel(ImVec2(pos.x + leftW + centerW, pos.y), ImVec2(rightW, size.y));
	ImGui::PopStyleVar();

	DrawSplitters(pos, size);
	DrawStatusAndPopups();

	// 編集が確定したら Undo に記録する（毎フレームの最後）
	TrackUndo();
}

void ParticleEditor::HandleShortcuts()
{
	const ImGuiIO& io = ImGui::GetIO();
	if (io.WantTextInput || !io.KeyCtrl) { return; }
	if (ImGui::IsKeyPressed(ImGuiKey_Z, false)) {
		if (io.KeyShift) { Redo(); } else { Undo(); }
	}
	else if (ImGui::IsKeyPressed(ImGuiKey_Y, false)) {
		Redo();
	}
	else if (ImGui::IsKeyPressed(ImGuiKey_S, false)) {
		SaveAll();
	}
}

// ===============================================
// スプリッタ（パネル境界のドラッグ）
// ===============================================
void ParticleEditor::DrawSplitters(const ImVec2& pos, const ImVec2& size)
{
	const float leftW = size.x * browserRatio_;
	const float rightW = size.x * inspectorRatio_;
	const float centerW = size.x - leftW - rightW;
	const float viewportH = size.y * viewportRatio_;

	struct Splitter {
		ImVec2 a, b;      // 線分
		bool vertical;
		float* ratio;
		float scale;      // マウス移動量 → 比率 の換算（符号込み）
	};
	const Splitter splitters[] = {
		{ { pos.x + leftW, pos.y }, { pos.x + leftW, pos.y + size.y }, true, &browserRatio_, 1.0f / size.x },
		{ { pos.x + leftW + centerW, pos.y }, { pos.x + leftW + centerW, pos.y + size.y }, true, &inspectorRatio_, -1.0f / size.x },
		{ { pos.x + leftW, pos.y + viewportH }, { pos.x + leftW + centerW, pos.y + viewportH }, false, &viewportRatio_, 1.0f / size.y },
	};

	const ImGuiIO& io = ImGui::GetIO();
	ImDrawList* dl = ImGui::GetForegroundDrawList();
	const float half = kSplitterThickness * 0.5f;

	if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) { draggingSplitter_ = -1; }

	for (int i = 0; i < static_cast<int>(std::size(splitters)); ++i) {
		const Splitter& s = splitters[i];
		const bool hovered = s.vertical
			? (std::abs(io.MousePos.x - s.a.x) <= half && io.MousePos.y >= s.a.y && io.MousePos.y <= s.b.y)
			: (std::abs(io.MousePos.y - s.a.y) <= half && io.MousePos.x >= s.a.x && io.MousePos.x <= s.b.x);

		if (hovered && draggingSplitter_ < 0 && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
			draggingSplitter_ = i;
		}
		const bool active = draggingSplitter_ == i;
		if (hovered || active) {
			ImGui::SetMouseCursor(s.vertical ? ImGuiMouseCursor_ResizeEW : ImGuiMouseCursor_ResizeNS);
		}
		if (active) {
			*s.ratio += (s.vertical ? io.MouseDelta.x : io.MouseDelta.y) * s.scale;
		}
		dl->AddLine(s.a, s.b, (hovered || active) ? kSplitterHoverColor : kSplitterColor, 1.0f);
	}
}

// ===============================================
// 中央上：ビューポート
// ===============================================
void ParticleEditor::DrawViewportPanel(const ImVec2& pos, const ImVec2& size)
{
	ImGui::SetNextWindowPos(pos);
	ImGui::SetNextWindowSize(size);
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
	const bool visible = ImGui::Begin("プレビュー###JPViewport", nullptr, kPanelFlags | ImGuiWindowFlags_NoScrollbar);
	ImGui::PopStyleVar();
	if (!visible) {
		ImGui::End();
		return;
	}

	// ホストの画面をアスペクト比を保って中央に表示
	const ImVec2 avail = ImGui::GetContentRegionAvail();
	const ImVec2 origin = ImGui::GetCursorScreenPos();
	const float aspect = host_.GetViewportAspect();
	ImVec2 imageSize = avail;
	if (avail.x / (std::max)(avail.y, 1.0f) > aspect) {
		imageSize.x = avail.y * aspect;
	}
	else {
		imageSize.y = avail.x / aspect;
	}
	const ImVec2 imageMin(origin.x + (avail.x - imageSize.x) * 0.5f, origin.y + (avail.y - imageSize.y) * 0.5f);
	const ImVec2 imageMax(imageMin.x + imageSize.x, imageMin.y + imageSize.y);

	// 操作を受けるための透明ボタン（左右中ボタン）
	ImGui::InvisibleButton("ViewportInput", ImVec2((std::max)(avail.x, 1.0f), (std::max)(avail.y, 1.0f)),
		ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle);
	const bool hovered = ImGui::IsItemHovered();
	const bool active = ImGui::IsItemActive();

	ImDrawList* dl = ImGui::GetWindowDrawList();
	const ImTextureID texture = host_.GetViewportTexture();
	if (texture) {
		dl->AddImage(texture, imageMin, imageMax);
		if (showEmitterAxes_ && !openedName_.empty()) {
			DrawEmitterAxes(dl, imageMin, imageMax);
		}
	}
	else {
		dl->AddText(ImVec2(imageMin.x + 8.0f, imageMin.y + 8.0f), IM_COL32(255, 120, 120, 255), "No viewport texture");
	}

	// ----- カメラ操作：左ドラッグ=回転 / 右・中ドラッグ=移動 / ホイール=ズーム -----
	const ImGuiIO& io = ImGui::GetIO();
	if (active) {
		if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
			camera_.Orbit(io.MouseDelta.x * kOrbitSpeed, io.MouseDelta.y * kOrbitSpeed);
		}
		else if (ImGui::IsMouseDown(ImGuiMouseButton_Right) || ImGui::IsMouseDown(ImGuiMouseButton_Middle)) {
			const float scale = kPanSpeed / (std::max)(imageSize.y, 1.0f);
			camera_.Pan(io.MouseDelta.x * scale, io.MouseDelta.y * scale);
		}
	}
	if (hovered && io.MouseWheel != 0.0f) {
		camera_.Zoom(io.MouseWheel);
	}

	// ----- 情報オーバーレイ -----
	char info[256];
	// GPU の粒は GPU から読み戻した数（数フレーム遅れ）
	const std::string gpuInfo = previewHasGpu_ ? "  （GPU " + std::to_string(gpuParticleCount_) + " 個）" : std::string();
	std::snprintf(info, sizeof(info), "%s   粒子 %zu 個%s%s",
		openedName_.empty() ? "（左からエフェクトを選ぶか「新規エフェクト」で作成）" : openedName_.c_str(),
		previewParticleCount_ + (previewHasGpu_ ? gpuParticleCount_ : 0u), gpuInfo.c_str(), previewPaused_ ? "   [一時停止中]" : "");
	dl->AddText(ImVec2(imageMin.x + 8.0f, imageMin.y + 6.0f), IM_COL32(255, 255, 255, 220), info);

	// FPS（常に右上に出す。重さを見比べるため 1 フレームの時間も添える）
	const float fps = io.Framerate;
	char fpsText[64];
	std::snprintf(fpsText, sizeof(fpsText), "%.0f FPS  (%.2f ms)", fps, fps > 0.0f ? kMillisecondsPerSecond / fps : 0.0f);
	const ImVec2 fpsSize = ImGui::CalcTextSize(fpsText);
	const ImVec2 fpsPos(imageMax.x - fpsSize.x - kOverlayMargin, imageMin.y + kOverlayTopMargin);
	const ImU32 fpsColor = fps >= kFpsGoodThreshold ? kFpsGoodColor : fps >= kFpsWarnThreshold ? kFpsWarnColor : kFpsBadColor;
	dl->AddRectFilled(ImVec2(fpsPos.x - kFpsPadding, fpsPos.y - kFpsPadding),
		ImVec2(fpsPos.x + fpsSize.x + kFpsPadding, fpsPos.y + fpsSize.y + kFpsPadding), kFpsBackColor);
	dl->AddText(fpsPos, fpsColor, fpsText);
	float noticeY = imageMin.y + 6.0f + ImGui::GetTextLineHeightWithSpacing();
	for (const PreviewNotice& n : previewNotices_) {
		dl->AddText(ImVec2(imageMin.x + 8.0f, noticeY), kNoticeColor, n.text.c_str());
		noticeY += ImGui::GetTextLineHeightWithSpacing();
	}
	dl->AddText(ImVec2(imageMin.x + 8.0f, imageMax.y - ImGui::GetTextLineHeight() - 6.0f), IM_COL32(200, 200, 200, 160),
		"左ドラッグ: 回転   右ドラッグ: 移動   ホイール: ズーム");

	ImGui::End();
}

// ===============================================
// ステータス表示・確認ダイアログ
// ===============================================
void ParticleEditor::DrawStatusAndPopups()
{
	// ステータスメッセージ（画面下中央）
	if (statusTimer_ > 0.0f && !statusMessage_.empty()) {
		const ImGuiViewport* vp = ImGui::GetMainViewport();
		ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x + vp->WorkSize.x * 0.5f, vp->WorkPos.y + vp->WorkSize.y - 40.0f),
			ImGuiCond_Always, ImVec2(0.5f, 1.0f));
		ImGui::SetNextWindowBgAlpha(0.85f);
		ImGui::Begin("##JPStatus", nullptr,
			ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoInputs |
			ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoDocking);
		ImGui::TextUnformatted(statusMessage_.c_str());
		ImGui::End();
	}

	DrawNewEffectPopup();
	DrawIssuesPopup();

	// 再読み込み確認
	if (requestReloadConfirm_) {
		ImGui::OpenPopup("ファイルから読み直す###JPReload");
		requestReloadConfirm_ = false;
	}
	if (ImGui::BeginPopupModal("ファイルから読み直す###JPReload", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
		ImGui::TextUnformatted("ファイルから全アセットを読み込み直します。\n未保存の変更と、保存していない新規アセットは破棄されます。");
		if (ImGui::Button("読み直す")) {
			ReloadAll();
			ImGui::CloseCurrentPopup();
		}
		ImGui::SameLine();
		if (ImGui::Button("キャンセル")) { ImGui::CloseCurrentPopup(); }
		ImGui::EndPopup();
	}

	// 削除確認
	const char* deletePopup = "削除の確認###JPDelete";
	if (!pendingDeleteName_.empty() && !ImGui::IsPopupOpen(deletePopup)) {
		ImGui::OpenPopup(deletePopup);
	}
	if (ImGui::BeginPopupModal(deletePopup, nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
		const bool isEmitter = pendingDeleteKind_ == AssetKind::Emitter;
		std::vector<std::string> users = isEmitter ? SystemsUsingEmitter(pendingDeleteName_) : std::vector<std::string>{};
		if (isEmitter) {
			for (const std::string& user : EmittersUsingAsSub(pendingDeleteName_)) {
				if (user != pendingDeleteName_) { users.push_back(user + "（サブエミッタとして）"); }
			}
		}
		ImGui::Text("%s \"%s\" を削除します。JSON ファイルも削除されます。", isEmitter ? "Emitter" : "エフェクト", pendingDeleteName_.c_str());
		if (!users.empty()) {
			ImGui::TextColored(ImVec4(1.0f, 0.5f, 0.3f, 1.0f), "次のエフェクト / Emitter が使用中のため削除できません：");
			for (const std::string& u : users) { ImGui::BulletText("%s", u.c_str()); }
		}
		ImGui::BeginDisabled(!users.empty());
		if (ImGui::Button("削除する")) {
			if (isEmitter) { DeleteEmitter(pendingDeleteName_); } else { DeleteSystem(pendingDeleteName_); }
			pendingDeleteName_.clear();
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndDisabled();
		ImGui::SameLine();
		if (ImGui::Button("キャンセル")) {
			pendingDeleteName_.clear();
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndPopup();
	}
}

void ParticleEditor::DrawIssuesPopup()
{
	const char* popupId = "問題チェック###JPIssues";
	if (requestIssues_) {
		ImGui::OpenPopup(popupId);
		requestIssues_ = false;
	}
	if (!ImGui::BeginPopup(popupId)) { return; }

	const std::vector<AssetIssue> issues = FindAssetIssues();
	issueCount_ = issues.size();
	if (issues.empty()) {
		ImGui::TextUnformatted("問題は見つかりませんでした");
	}
	else {
		ImGui::TextColored(kIssueColor, "%zu 件の問題があります（クリックで開く）", issues.size());
		for (size_t i = 0; i < issues.size(); ++i) {
			const AssetIssue& issue = issues[i];
			ImGui::PushID(static_cast<int>(i));
			const std::string label = std::string(issue.kind == AssetKind::System ? "エフェクト " : "Emitter ") + issue.name;
			if (ImGui::Selectable(label.c_str())) {
				Open(issue.kind, issue.name);
				ImGui::CloseCurrentPopup();
			}
			ImGui::SameLine();
			ImGui::TextDisabled("%s", issue.message.c_str());
			ImGui::PopID();
		}
	}
	ImGui::EndPopup();
}

void ParticleEditor::DrawPreviewSettingsPopup()
{
	if (!ImGui::BeginPopup("JPPreviewSettings")) { return; }

	ImGui::SeparatorText("発生位置（プレビュー用）");
	bool moved = false;
	moved |= ImGui::DragFloat3("位置", &previewTransform_.translate.x, 0.1f);
	// 回転は度で編集する（ゲームの Transform.rotate はラジアン。中身は同じ向き）
	Vec3 rotateDeg = previewTransform_.rotate * kRadToDeg;
	if (ImGui::DragFloat3("回転 (度)", &rotateDeg.x, 1.0f, 0.0f, 0.0f, "%.0f")) {
		previewTransform_.rotate = rotateDeg * kDegToRad;
		moved = true;
	}
	if (ImGui::IsItemHovered()) {
		ImGui::SetTooltip("X: 上下を向く（正で下向き）   Y: 左右を向く（正で右）   Z: 正面を軸に傾ける\n"
			"ゲームの Transform.rotate と同じ向き（ゲームではラジアンで渡す）");
	}
	ImGui::TextUnformatted("向きを試す:");
	for (const PreviewFacing& facing : kPreviewFacings) {
		ImGui::SameLine();
		if (ImGui::SmallButton(facing.label)) {
			previewTransform_.rotate = facing.rotateDeg * kDegToRad;
			moved = true;
		}
	}
	ImGui::Checkbox("エミッタの向きを矢印で表示（青: 正面 +Z   緑: 上 +Y）", &showEmitterAxes_);
	ImGui::TextDisabled("ゲームでは rotate.y = atan2(向き.x, 向き.z) か\n"
		"MakeEffectTransform(位置, 向き) で、青い矢印がその向きになります");
	ImGui::Checkbox("エミッタを動かす（円を描いて回る）", &previewMove_);
	if (ImGui::IsItemHovered()) { ImGui::SetTooltip("移動距離ごとの発生や「エミッタの移動についていく」の確認用"); }
	if (previewMove_) {
		moved |= ImGui::DragFloat("回る半径 (m)", &previewMoveRadius_, 0.05f, 0.0f, kMaxPreviewMoveRadius, "%.2f");
		moved |= ImGui::DragFloat("回る速さ (周/秒)", &previewMoveSpeed_, 0.01f, 0.0f, kMaxPreviewMoveSpeed, "%.2f");
	}
	if (moved) {
		if (SystemInstance* instance = world_->Find(previewHandle_)) {
			instance->SetTransform(CurrentPreviewTransform());
		}
	}
	ImGui::SeparatorText("ゲームからの上書きを試す（保存されない）");
	bool paramsChanged = false;
	paramsChanged |= ImGui::ColorEdit4("色に掛ける", &previewParams_.color.x, ImGuiColorEditFlags_NoInputs);
	paramsChanged |= ImGui::DragFloat("粒の大きさ (倍)", &previewParams_.size, 0.01f, 0.0f, kMaxPreviewMultiplier, "%.2f");
	paramsChanged |= ImGui::DragFloat("出たときの速さ (倍)", &previewParams_.speed, 0.01f, 0.0f, kMaxPreviewMultiplier, "%.2f");
	paramsChanged |= ImGui::DragFloat("出す数 (倍)", &previewParams_.count, 0.01f, 0.0f, kMaxPreviewMultiplier, "%.2f");
	if (ImGui::Button("上書きを元に戻す")) {
		previewParams_ = {};
		paramsChanged = true;
	}
	if (ImGui::IsItemHovered()) {
		ImGui::SetTooltip("ゲームでは PlaySystem / PlayEmitter の EffectParams、\n再生中は SetParams で同じことができます");
	}
	if (paramsChanged) {
		if (SystemInstance* instance = world_->Find(previewHandle_)) {
			instance->SetParams(previewParams_);
		}
	}
	ImGui::SeparatorText("繰り返し");
	ImGui::Checkbox("終わったら最初から再生", &autoReplay_);
	ImGui::DragFloat("再生までの待ち (秒)", &replayDelay_, 0.05f, 0.0f, 10.0f, "%.2f");
	ImGui::SeparatorText("カメラ");
	ImGui::DragFloat3("注視点", &camera_.target.x, 0.1f);
	ImGui::DragFloat("距離", &camera_.distance, 0.1f, EditorCamera::kMinDistance, EditorCamera::kMaxDistance);
	if (ImGui::Button("カメラを初期位置に戻す")) { camera_.Reset(); }
	ImGui::EndPopup();
}

// ===============================================
// 開く・選択・プレビュー
// ===============================================
bool ParticleEditor::OpenSystem(const std::string& name)
{
	if (!library_.FindSystem(name)) { return false; }
	Open(AssetKind::System, name);
	return true;
}

bool ParticleEditor::OpenEmitter(const std::string& name)
{
	if (!library_.FindEmitter(name)) { return false; }
	Open(AssetKind::Emitter, name);
	return true;
}

void ParticleEditor::Open(AssetKind kind, const std::string& name)
{
	const bool changed = kind != openedKind_ || name != openedName_;
	openedKind_ = kind;
	openedName_ = name;
	if (changed) {
		hiddenEmitters_.clear();
		soloEmitter_.clear();
		expandedCurve_.clear();
	}
	if (kind == AssetKind::System) {
		SelectSystemRoot();
	}
	else {
		selectedKind_ = kind;
		selectedName_ = name;
		selectedSlot_ = -1;
	}
	RestartPreview();
}

void ParticleEditor::SelectSystemRoot()
{
	selectedKind_ = AssetKind::System;
	selectedName_ = openedName_;
	selectedSlot_ = -1;
}

void ParticleEditor::SelectSlot(int slotIndex)
{
	SystemAsset* system = OpenedSystem();
	if (!system || slotIndex < 0 || slotIndex >= static_cast<int>(system->emitters.size())) { return; }
	selectedKind_ = AssetKind::Emitter;
	selectedName_ = system->emitters[slotIndex].emitterName;
	selectedSlot_ = slotIndex;
}

void ParticleEditor::RestartPreview()
{
	world_->Clear();
	replayTimer_ = 0.0f;
	previewHandle_ = {};
	if (openedKind_ == AssetKind::System) {
		previewHandle_ = world_->PlaySystem(openedName_, CurrentPreviewTransform(), Lifetime::AutoRelease, previewParams_);
	}
	else if (openedKind_ == AssetKind::Emitter) {
		previewHandle_ = world_->PlayEmitter(openedName_, CurrentPreviewTransform(), Lifetime::AutoRelease, previewParams_);
	}
	ApplyEmitterVisibility();
}

void ParticleEditor::DrawEmitterAxes(ImDrawList* dl, const ImVec2& imageMin, const ImVec2& imageMax) const
{
	const float width = imageMax.x - imageMin.x;
	const float height = imageMax.y - imageMin.y;
	if (width <= 0.0f || height <= 0.0f) { return; }

	// プレビューのカメラ（オービットカメラ、左手系）でワールド座標 → 画面座標
	const Vec3 forward = camera_.Forward();
	const Vec3 right = camera_.Right();
	const Vec3 up = camera_.Up();
	const Vec3 cameraPos = camera_.target - forward * camera_.distance;
	const float tanHalfFov = std::tan(camera_.fovY * 0.5f);
	const float aspect = width / height;
	auto project = [&](const Vec3& world, ImVec2& out) {
		const Vec3 d = world - cameraPos;
		const float depth = Dot(d, forward);
		if (depth < kAxisNearClip) { return false; }
		const float ndcX = Dot(d, right) / (depth * tanHalfFov * aspect);
		const float ndcY = Dot(d, up) / (depth * tanHalfFov);
		out = ImVec2(imageMin.x + (ndcX + 1.0f) * 0.5f * width, imageMin.y + (1.0f - ndcY) * 0.5f * height);
		return true;
	};

	const Transform t = CurrentPreviewTransform();
	ImVec2 origin;
	if (!project(t.translate, origin)) { return; }
	const float length = camera_.distance * kAxisLengthPerDistance;

	dl->PushClipRect(imageMin, imageMax, true);
	auto arrow = [&](const Vec3& localAxis, ImU32 color, const char* label) {
		ImVec2 tip;
		if (!project(t.translate + RotateEuler(localAxis, t.rotate) * length, tip)) { return; }
		const float dx = tip.x - origin.x;
		const float dy = tip.y - origin.y;
		const float screenLength = std::sqrt(dx * dx + dy * dy);
		ImVec2 lineEnd = tip;
		if (screenLength > kAxisMinScreenLength) {
			const ImVec2 dir(dx / screenLength, dy / screenLength);
			const float head = (std::min)(kAxisHeadLength, screenLength);
			const ImVec2 base(tip.x - dir.x * head, tip.y - dir.y * head);
			const ImVec2 side(-dir.y * kAxisHeadHalfWidth, dir.x * kAxisHeadHalfWidth);
			dl->AddTriangleFilled(tip, ImVec2(base.x + side.x, base.y + side.y), ImVec2(base.x - side.x, base.y - side.y), color);
			lineEnd = base;
		}
		dl->AddLine(origin, lineEnd, color, kAxisThickness);
		const ImVec2 labelSize = ImGui::CalcTextSize(label);
		const ImVec2 labelPos(tip.x + kAxisLabelOffset, tip.y - labelSize.y * 0.5f);
		dl->AddRectFilled(labelPos, ImVec2(labelPos.x + labelSize.x, labelPos.y + labelSize.y), kAxisLabelBackColor);
		dl->AddText(labelPos, color, label);
	};
	arrow({ 0.0f, 1.0f, 0.0f }, kAxisUpColor, "上 +Y");
	arrow({ 0.0f, 0.0f, 1.0f }, kAxisForwardColor, "正面 +Z");
	dl->AddCircleFilled(origin, kAxisOriginRadius, kAxisOriginColor);
	dl->PopClipRect();
}

Transform ParticleEditor::CurrentPreviewTransform() const
{
	Transform t = previewTransform_;
	if (previewMove_) {
		t.translate.x += std::cos(previewMoveAngle_) * previewMoveRadius_;
		t.translate.z += std::sin(previewMoveAngle_) * previewMoveRadius_;
		// 進む向き（円の接線）を向かせる：剣先・銃口のように向きを持つ形の確認用
		t.rotate.y = previewTransform_.rotate.y - previewMoveAngle_;
	}
	return t;
}

bool ParticleEditor::IsEmitterShown(const std::string& emitterName) const
{
	if (!soloEmitter_.empty()) { return emitterName == soloEmitter_; }
	return hiddenEmitters_.count(emitterName) == 0;
}

void ParticleEditor::ApplyEmitterVisibility()
{
	SystemInstance* instance = world_->Find(previewHandle_);
	if (!instance) { return; }
	for (size_t i = 0; i < instance->GetEmitterCount(); ++i) {
		EmitterInstance& emitter = instance->GetEmitter(i);
		const EmitterAsset* asset = emitter.GetAsset();
		emitter.SetVisible(asset ? IsEmitterShown(asset->name) : true);
	}
}

// ===============================================
// Undo / Redo
// 「操作中でないフレーム」の状態を基準として覚えておき、基準から変わっていたら
// その前後を1回の編集として記録する。ドラッグ中は記録しないので、1回のドラッグ＝1回の Undo。
// ===============================================
std::string ParticleEditor::Serialize(AssetKind kind, const std::string& name) const
{
	if (kind == AssetKind::Emitter) {
		const auto asset = library_.FindEmitter(name);
		return asset ? SerializeEmitter(*asset) : std::string();
	}
	const auto asset = library_.FindSystem(name);
	return asset ? SerializeSystem(*asset) : std::string();
}

void ParticleEditor::Restore(AssetKind kind, const std::string& name, const std::string& text)
{
	if (kind == AssetKind::Emitter) {
		EmitterAsset asset;
		if (DeserializeEmitter(text, asset) && asset.name == name) { library_.AddEmitter(asset); }
	}
	else {
		SystemAsset asset;
		if (DeserializeSystem(text, asset) && asset.name == name) { library_.AddSystem(asset); }
	}
}

void ParticleEditor::TrackUndo()
{
	if (ImGui::IsAnyItemActive()) { return; }

	// 記録の対象：開いているもの（System ならその中の Emitter 全部）と、右で選んでいるもの
	std::vector<std::pair<AssetKind, std::string>> tracked;
	if (openedKind_ != AssetKind::None) { tracked.emplace_back(openedKind_, openedName_); }
	if (const SystemAsset* system = OpenedSystem()) {
		for (const EmitterSlot& slot : system->emitters) { tracked.emplace_back(AssetKind::Emitter, slot.emitterName); }
	}
	if (selectedKind_ != AssetKind::None) { tracked.emplace_back(selectedKind_, selectedName_); }

	UndoEntry entry;
	for (const auto& [kind, name] : tracked) {
		const std::string key = (kind == AssetKind::System ? kSystemPrefix : kEmitterPrefix) + name;
		const std::string current = Serialize(kind, name);
		if (current.empty()) { continue; }
		auto it = undoBaseline_.find(key);
		if (it != undoBaseline_.end() && it->second != current) {
			const bool already = std::any_of(entry.begin(), entry.end(),
				[&](const AssetChange& c) { return c.kind == kind && c.name == name; });
			if (!already) { entry.push_back({ kind, name, it->second, current }); }
		}
		undoBaseline_[key] = current;
	}
	if (!entry.empty()) {
		undoStack_.push_back(std::move(entry));
		if (undoStack_.size() > kMaxUndoEntries) { undoStack_.erase(undoStack_.begin()); }
		redoStack_.clear();
	}
}

void ParticleEditor::Undo()
{
	if (undoStack_.empty()) {
		SetStatus("元に戻せる操作はありません");
		return;
	}
	UndoEntry entry = std::move(undoStack_.back());
	undoStack_.pop_back();
	for (const AssetChange& c : entry) {
		Restore(c.kind, c.name, c.before);
		undoBaseline_[(c.kind == AssetKind::System ? kSystemPrefix : kEmitterPrefix) + c.name] = c.before;
		if (c.kind == AssetKind::System) { pendingRestart_ = true; }
	}
	redoStack_.push_back(std::move(entry));
	SetStatus("元に戻しました");
}

void ParticleEditor::Redo()
{
	if (redoStack_.empty()) {
		SetStatus("やり直せる操作はありません");
		return;
	}
	UndoEntry entry = std::move(redoStack_.back());
	redoStack_.pop_back();
	for (const AssetChange& c : entry) {
		Restore(c.kind, c.name, c.after);
		undoBaseline_[(c.kind == AssetKind::System ? kSystemPrefix : kEmitterPrefix) + c.name] = c.after;
		if (c.kind == AssetKind::System) { pendingRestart_ = true; }
	}
	undoStack_.push_back(std::move(entry));
	SetStatus("やり直しました");
}

void ParticleEditor::ResetUndoBaseline()
{
	undoBaseline_.clear();
}

void ParticleEditor::SetStatus(const std::string& message)
{
	statusMessage_ = message;
	statusTimer_ = kStatusDisplayTime;
	host_.Log("[ParticleEditor] " + message);
}

} // namespace jparticle::editor

#include "ParticleEditor.h"
#include "../Core/Serialization.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <system_error>

namespace jparticle::editor {

namespace fs = std::filesystem;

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
constexpr float kMaxPreviewSpeed = 4.0f;

const char* const kSystemPrefix = "S:";
const char* const kEmitterPrefix = "E:";

const ImGuiWindowFlags kPanelFlags =
	ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse |
	ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoSavedSettings;

// フィルタ文字列を含むか（大文字小文字を区別しない）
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
	RefreshTextureList();
	RefreshDirtyCache();
}

ParticleEditor::~ParticleEditor() = default;

void ParticleEditor::Update(float dt)
{
	// ----- プレビュー -----
	if (!previewPaused_) {
		world_->Update(dt * previewSpeed_);
	}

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

	previewParticleCount_ = 0;
	world_->ForEachEmitter([this](const EmitterInstance& e, const SystemInstance&) {
		previewParticleCount_ += e.GetParticles().size();
	});

	// ----- 表示用タイマー -----
	if (statusTimer_ > 0.0f) { statusTimer_ -= dt; }
	dirtyRefreshTimer_ -= dt;
	if (dirtyRefreshTimer_ <= 0.0f) {
		RefreshDirtyCache();
		dirtyRefreshTimer_ = kDirtyRefreshInterval;
	}
}

void ParticleEditor::DrawUI(const ImVec2& pos, const ImVec2& size)
{
	browserRatio_ = std::clamp(browserRatio_, kMinPanelRatio, kMaxPanelRatio);
	inspectorRatio_ = std::clamp(inspectorRatio_, kMinPanelRatio, kMaxPanelRatio);
	viewportRatio_ = std::clamp(viewportRatio_, kMinPanelRatio, 1.0f - kMinPanelRatio);
	bottomRatio_ = std::clamp(bottomRatio_, kMinPanelRatio, kMaxPanelRatio);

	const float leftW = size.x * browserRatio_;
	const float rightW = size.x * inspectorRatio_;
	const float centerW = size.x - leftW - rightW;
	const float bottomH = size.y * bottomRatio_;
	const float topH = size.y - bottomH;
	const float viewportH = topH * viewportRatio_;

	ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
	DrawBrowserPanel(pos, ImVec2(leftW, topH));
	DrawViewportPanel(ImVec2(pos.x + leftW, pos.y), ImVec2(centerW, viewportH));
	DrawOverviewPanel(ImVec2(pos.x + leftW, pos.y + viewportH), ImVec2(centerW, topH - viewportH));
	DrawInspectorPanel(ImVec2(pos.x + leftW + centerW, pos.y), ImVec2(rightW, size.y));
	DrawBottomPanel(ImVec2(pos.x, pos.y + topH), ImVec2(leftW + centerW, bottomH));
	ImGui::PopStyleVar();

	DrawSplitters(pos, size);
	DrawStatusAndPopups();
}

// ===============================================
// スプリッタ（パネル境界のドラッグ）
// ===============================================
void ParticleEditor::DrawSplitters(const ImVec2& pos, const ImVec2& size)
{
	const float leftW = size.x * browserRatio_;
	const float rightW = size.x * inspectorRatio_;
	const float centerW = size.x - leftW - rightW;
	const float topH = size.y * (1.0f - bottomRatio_);

	struct Splitter {
		ImVec2 a, b;      // 線分
		bool vertical;
		float* ratio;
		float scale;      // マウス移動量 → 比率 の換算（符号込み）
	};
	const Splitter splitters[] = {
		{ { pos.x + leftW, pos.y }, { pos.x + leftW, pos.y + topH }, true, &browserRatio_, 1.0f / size.x },
		{ { pos.x + leftW + centerW, pos.y }, { pos.x + leftW + centerW, pos.y + size.y }, true, &inspectorRatio_, -1.0f / size.x },
		{ { pos.x + leftW, pos.y + topH * viewportRatio_ }, { pos.x + leftW + centerW, pos.y + topH * viewportRatio_ }, false, &viewportRatio_, 1.0f / topH },
		{ { pos.x, pos.y + topH }, { pos.x + leftW + centerW, pos.y + topH }, false, &bottomRatio_, -1.0f / size.y },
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
// 左：アセットブラウザ
// ===============================================
void ParticleEditor::DrawBrowserPanel(const ImVec2& pos, const ImVec2& size)
{
	ImGui::SetNextWindowPos(pos);
	ImGui::SetNextWindowSize(size);
	if (!ImGui::Begin("JP Assets", nullptr, kPanelFlags)) {
		ImGui::End();
		return;
	}

	if (ImGui::Button("+ System")) { CreateSystem(); }
	ImGui::SameLine();
	if (ImGui::Button("+ Emitter")) { CreateEmitter(); }
	if (ImGui::Button("Save All")) { SaveAll(); }
	ImGui::SameLine();
	if (ImGui::Button("Reload")) { requestReloadConfirm_ = true; }

	ImGui::SetNextItemWidth(-1.0f);
	ImGui::InputTextWithHint("##filter", "検索", browserFilter_, sizeof(browserFilter_));
	ImGui::Separator();

	auto drawList = [this](AssetKind kind, const std::vector<std::string>& names) {
		for (const std::string& name : names) {
			if (!MatchesFilter(name, browserFilter_)) { continue; }
			const std::string key = (kind == AssetKind::System ? kSystemPrefix : kEmitterPrefix) + name;
			auto dirty = dirtyCache_.find(key);
			const bool isDirty = dirty != dirtyCache_.end() && dirty->second;
			const std::string label = (isDirty ? "* " : "  ") + name + "##" + key;
			const bool isOpen = openedKind_ == kind && openedName_ == name;
			if (ImGui::Selectable(label.c_str(), isOpen)) {
				Open(kind, name);
			}
			if (ImGui::BeginPopupContextItem()) {
				if (ImGui::MenuItem("開く")) { Open(kind, name); }
				if (ImGui::MenuItem("保存")) {
					if (kind == AssetKind::System) { SaveSystem(name); } else { SaveEmitter(name); }
				}
				if (kind == AssetKind::Emitter && ImGui::MenuItem("複製")) { DuplicateEmitter(name); }
				if (ImGui::MenuItem("削除...")) {
					pendingDeleteKind_ = kind;
					pendingDeleteName_ = name;
				}
				ImGui::EndPopup();
			}
		}
	};

	ImGui::BeginChild("AssetList");
	if (ImGui::CollapsingHeader("Systems", ImGuiTreeNodeFlags_DefaultOpen)) {
		drawList(AssetKind::System, library_.GetSystemNames());
	}
	if (ImGui::CollapsingHeader("Emitters", ImGuiTreeNodeFlags_DefaultOpen)) {
		drawList(AssetKind::Emitter, library_.GetEmitterNames());
	}
	ImGui::EndChild();

	ImGui::End();
}

// ===============================================
// 中央上：ビューポート
// ===============================================
void ParticleEditor::DrawViewportPanel(const ImVec2& pos, const ImVec2& size)
{
	ImGui::SetNextWindowPos(pos);
	ImGui::SetNextWindowSize(size);
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
	const bool visible = ImGui::Begin("JP Viewport", nullptr, kPanelFlags | ImGuiWindowFlags_NoScrollbar);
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
	const char* kindLabel = openedKind_ == AssetKind::System ? "System" : (openedKind_ == AssetKind::Emitter ? "Emitter" : "-");
	std::snprintf(info, sizeof(info), "%s: %s   particles: %zu%s", kindLabel,
		openedName_.empty() ? "(none)" : openedName_.c_str(), previewParticleCount_, previewPaused_ ? "   [PAUSED]" : "");
	dl->AddText(ImVec2(imageMin.x + 8.0f, imageMin.y + 6.0f), IM_COL32(255, 255, 255, 220), info);
	dl->AddText(ImVec2(imageMin.x + 8.0f, imageMax.y - ImGui::GetTextLineHeight() - 6.0f), IM_COL32(200, 200, 200, 160),
		"LMB: orbit  RMB/MMB: pan  Wheel: zoom");

	ImGui::End();
}

// ===============================================
// 下：プレビュー設定 / タイムライン / カーブ
// ===============================================
void ParticleEditor::DrawBottomPanel(const ImVec2& pos, const ImVec2& size)
{
	ImGui::SetNextWindowPos(pos);
	ImGui::SetNextWindowSize(size);
	if (!ImGui::Begin("JP Bottom", nullptr, kPanelFlags | ImGuiWindowFlags_NoTitleBar)) {
		ImGui::End();
		return;
	}

	if (ImGui::BeginTabBar("BottomTabs")) {
		auto tabFlags = [this](BottomTab tab) {
			return (tabRequestPending_ && requestedTab_ == tab) ? ImGuiTabItemFlags_SetSelected : ImGuiTabItemFlags_None;
		};
		if (ImGui::BeginTabItem("Preview", nullptr, tabFlags(BottomTab::Preview))) {
			DrawPreviewSettings();
			ImGui::EndTabItem();
		}
		if (ImGui::BeginTabItem("Timeline", nullptr, tabFlags(BottomTab::Timeline))) {
			const SystemAsset* system = openedKind_ == AssetKind::System ? library_.FindSystemMutable(openedName_) : nullptr;
			if (system) {
				DrawTimeline(*system);
			}
			else {
				ImGui::TextDisabled("System を開くとタイムラインが表示されます");
			}
			ImGui::EndTabItem();
		}
		if (ImGui::BeginTabItem("Curve", nullptr, tabFlags(BottomTab::Curve))) {
			DrawCurveTab();
			ImGui::EndTabItem();
		}
		tabRequestPending_ = false;
		ImGui::EndTabBar();
	}
	ImGui::End();
}

void ParticleEditor::DrawPreviewSettings()
{
	if (ImGui::Button(previewPaused_ ? "Resume" : "Pause")) { previewPaused_ = !previewPaused_; }
	ImGui::SameLine();
	if (ImGui::Button("Restart")) { RestartPreview(); }
	ImGui::SameLine();
	if (ImGui::Button("Clear")) { world_->Clear(); }
	ImGui::SameLine();
	ImGui::Checkbox("自動リプレイ", &autoReplay_);
	ImGui::SameLine();
	ImGui::SetNextItemWidth(ImGui::GetFontSize() * 6.0f);
	ImGui::DragFloat("待ち(秒)", &replayDelay_, 0.05f, 0.0f, 10.0f, "%.2f");

	ImGui::SetNextItemWidth(ImGui::GetFontSize() * 10.0f);
	ImGui::SliderFloat("再生速度", &previewSpeed_, 0.0f, kMaxPreviewSpeed, "x%.2f");
	ImGui::Text("instances: %zu   particles: %zu", world_->GetInstanceCount(), previewParticleCount_);

	ImGui::SeparatorText("発生位置（プレビュー用）");
	bool moved = false;
	moved |= ImGui::DragFloat3("位置", &previewTransform_.translate.x, 0.1f);
	moved |= ImGui::DragFloat3("回転", &previewTransform_.rotate.x, 0.01f);
	moved |= ImGui::DragFloat3("スケール", &previewTransform_.scale.x, 0.01f, 0.0f, 100.0f);
	if (moved) {
		if (SystemInstance* instance = world_->Find(previewHandle_)) {
			instance->SetTransform(previewTransform_);
		}
	}

	ImGui::SeparatorText("カメラ");
	ImGui::DragFloat3("注視点", &camera_.target.x, 0.1f);
	ImGui::DragFloat("距離", &camera_.distance, 0.1f, EditorCamera::kMinDistance, EditorCamera::kMaxDistance);
	ImGui::DragFloat("ヨー", &camera_.yaw, 0.01f);
	ImGui::DragFloat("ピッチ", &camera_.pitch, 0.01f, -EditorCamera::kPitchLimit, EditorCamera::kPitchLimit);
	if (ImGui::Button("カメラをリセット")) { camera_.Reset(); }
}

void ParticleEditor::DrawCurveTab()
{
	Curve1D* curve = FindCurveTarget();
	if (!curve) {
		ImGui::TextDisabled("Inspector の「カーブで編集...」ボタンで編集するカーブを選んでください");
		return;
	}

	const char* title = "";
	CurveEditor::Range range;
	switch (curveTarget_.kind) {
	case CurveTarget::Kind::Scale:
		title = "Scale Over Life";
		break;
	case CurveTarget::Kind::ColorIntensity:
		title = "Color Intensity / Alpha Over Life";
		break;
	case CurveTarget::Kind::GradientTime:
		title = "Gradient Time (Age -> Gradient t)";
		range.maxValue = 1.0f;
		break;
	default:
		break;
	}
	ImGui::Text("%s  [%s]", title, curveTarget_.emitterName.c_str());
	ImGui::SameLine();
	if (ImGui::SmallButton("閉じる")) {
		curveTarget_ = {};
		return;
	}
	curveEditor_.Draw("CurveEditor", *curve, range);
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

	// 再読み込み確認
	if (requestReloadConfirm_) {
		ImGui::OpenPopup("JP Reload");
		requestReloadConfirm_ = false;
	}
	if (ImGui::BeginPopupModal("JP Reload", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
		ImGui::TextUnformatted("ファイルから全アセットを読み込み直します。\n未保存の変更と、保存していない新規アセットは破棄されます。");
		if (ImGui::Button("再読み込み")) {
			ReloadAll();
			ImGui::CloseCurrentPopup();
		}
		ImGui::SameLine();
		if (ImGui::Button("キャンセル")) { ImGui::CloseCurrentPopup(); }
		ImGui::EndPopup();
	}

	// 削除確認
	if (!pendingDeleteName_.empty() && !ImGui::IsPopupOpen("JP Delete")) {
		ImGui::OpenPopup("JP Delete");
	}
	if (ImGui::BeginPopupModal("JP Delete", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
		const bool isEmitter = pendingDeleteKind_ == AssetKind::Emitter;
		const std::vector<std::string> users = isEmitter ? SystemsUsingEmitter(pendingDeleteName_) : std::vector<std::string>{};
		ImGui::Text("%s \"%s\" を削除します。JSON ファイルも削除されます。", isEmitter ? "Emitter" : "System", pendingDeleteName_.c_str());
		if (!users.empty()) {
			ImGui::TextColored(ImVec4(1.0f, 0.5f, 0.3f, 1.0f), "次の System が使用中のため削除できません：");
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

// ===============================================
// 開く・選択・プレビュー
// ===============================================
void ParticleEditor::Open(AssetKind kind, const std::string& name)
{
	openedKind_ = kind;
	openedName_ = name;
	selectedKind_ = kind;
	selectedName_ = name;
	if (kind == AssetKind::System) {
		requestedTab_ = BottomTab::Timeline;
		tabRequestPending_ = true;
	}
	RestartPreview();
}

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

void ParticleEditor::SelectEmitter(const std::string& name, Module module)
{
	selectedKind_ = AssetKind::Emitter;
	selectedName_ = name;
	selectedModule_ = module;
}

void ParticleEditor::RestartPreview()
{
	world_->Clear();
	replayTimer_ = 0.0f;
	previewHandle_ = {};
	if (openedKind_ == AssetKind::System) {
		previewHandle_ = world_->PlaySystem(openedName_, previewTransform_);
	}
	else if (openedKind_ == AssetKind::Emitter) {
		previewHandle_ = world_->PlayEmitter(openedName_, previewTransform_);
	}
}

void ParticleEditor::OpenCurve(const std::string& emitterName, CurveTarget::Kind kind)
{
	curveTarget_.emitterName = emitterName;
	curveTarget_.kind = kind;
	curveEditor_.ResetInteraction();
	requestedTab_ = BottomTab::Curve;
	tabRequestPending_ = true;
}

Curve1D* ParticleEditor::FindCurveTarget()
{
	EmitterAsset* emitter = library_.FindEmitterMutable(curveTarget_.emitterName);
	if (!emitter) { return nullptr; }
	switch (curveTarget_.kind) {
	case CurveTarget::Kind::Scale: return &emitter->particleUpdate.scaleCurve;
	case CurveTarget::Kind::ColorIntensity: return &emitter->render.colorCurve;
	case CurveTarget::Kind::GradientTime: return &emitter->render.gradientTimeCurve;
	default: return nullptr;
	}
}

// ===============================================
// アセット操作
// ===============================================
std::string ParticleEditor::MakeUniqueEmitterName(const std::string& base) const
{
	if (!library_.FindEmitter(base)) { return base; }
	for (int i = 1;; ++i) {
		const std::string name = base + "_" + std::to_string(i);
		if (!library_.FindEmitter(name)) { return name; }
	}
}

std::string ParticleEditor::MakeUniqueSystemName(const std::string& base) const
{
	if (!library_.FindSystem(base)) { return base; }
	for (int i = 1;; ++i) {
		const std::string name = base + "_" + std::to_string(i);
		if (!library_.FindSystem(name)) { return name; }
	}
}

std::vector<std::string> ParticleEditor::SystemsUsingEmitter(const std::string& emitterName) const
{
	std::vector<std::string> result;
	for (const std::string& name : library_.GetSystemNames()) {
		const auto system = library_.FindSystem(name);
		for (const EmitterSlot& slot : system->emitters) {
			if (slot.emitterName == emitterName) {
				result.push_back(name);
				break;
			}
		}
	}
	return result;
}

void ParticleEditor::CreateEmitter()
{
	EmitterAsset asset;
	asset.name = MakeUniqueEmitterName("NE_New");
	library_.AddEmitter(asset);
	Open(AssetKind::Emitter, asset.name);
	SetStatus("Emitter を作成しました（未保存）: " + asset.name);
}

void ParticleEditor::CreateSystem()
{
	SystemAsset asset;
	asset.name = MakeUniqueSystemName("NS_New");
	library_.AddSystem(asset);
	Open(AssetKind::System, asset.name);
	SetStatus("System を作成しました（未保存）: " + asset.name);
}

void ParticleEditor::DuplicateEmitter(const std::string& name)
{
	const auto source = library_.FindEmitter(name);
	if (!source) { return; }
	EmitterAsset copy = *source;
	copy.name = MakeUniqueEmitterName(name + "_Copy");
	library_.AddEmitter(copy);
	Open(AssetKind::Emitter, copy.name);
	SetStatus("複製しました（未保存）: " + copy.name);
}

bool ParticleEditor::RenameEmitter(const std::string& oldName, const std::string& newName)
{
	if (newName.empty() || newName == oldName) { return false; }
	if (library_.FindEmitter(newName)) {
		SetStatus("同じ名前の Emitter が既にあります: " + newName);
		return false;
	}

	std::error_code ec;
	const fs::path oldPath = library_.EmitterPath(oldName);
	const bool hadFile = fs::exists(oldPath, ec);

	if (!library_.RenameEmitter(oldName, newName)) { return false; }

	// ファイル名とJSON内の名前を揃えるため、保存済みだったものは新しい名前で保存し直して旧ファイルを消す
	// （名前変更は現在の内容の保存も兼ねる）
	ForgetSnapshot(AssetKind::Emitter, oldName);
	if (hadFile && SaveEmitter(newName)) {
		fs::remove(oldPath, ec);
	}

	// 参照している System の名前も書き換わったので保存し直す
	for (const std::string& systemName : SystemsUsingEmitter(newName)) {
		if (fs::exists(library_.SystemPath(systemName), ec)) {
			SaveSystem(systemName);
		}
	}

	if (openedKind_ == AssetKind::Emitter && openedName_ == oldName) { openedName_ = newName; }
	if (selectedKind_ == AssetKind::Emitter && selectedName_ == oldName) { selectedName_ = newName; }
	if (curveTarget_.emitterName == oldName) { curveTarget_.emitterName = newName; }
	SetStatus("名前を変更しました: " + oldName + " -> " + newName);
	return true;
}

bool ParticleEditor::RenameSystem(const std::string& oldName, const std::string& newName)
{
	if (newName.empty() || newName == oldName) { return false; }
	if (library_.FindSystem(newName)) {
		SetStatus("同じ名前の System が既にあります: " + newName);
		return false;
	}

	std::error_code ec;
	const fs::path oldPath = library_.SystemPath(oldName);
	const bool hadFile = fs::exists(oldPath, ec);

	if (!library_.RenameSystem(oldName, newName)) { return false; }

	// Emitter と同じく、保存済みだったものは新しい名前で保存し直して旧ファイルを消す
	ForgetSnapshot(AssetKind::System, oldName);
	if (hadFile && SaveSystem(newName)) {
		fs::remove(oldPath, ec);
	}

	if (openedKind_ == AssetKind::System && openedName_ == oldName) { openedName_ = newName; }
	if (selectedKind_ == AssetKind::System && selectedName_ == oldName) { selectedName_ = newName; }
	SetStatus("名前を変更しました: " + oldName + " -> " + newName);
	return true;
}

void ParticleEditor::DeleteEmitter(const std::string& name)
{
	if (!SystemsUsingEmitter(name).empty()) { return; }
	std::error_code ec;
	fs::remove(library_.EmitterPath(name), ec);
	library_.RemoveEmitter(name);
	ForgetSnapshot(AssetKind::Emitter, name);

	if (openedKind_ == AssetKind::Emitter && openedName_ == name) {
		openedKind_ = AssetKind::None;
		openedName_.clear();
		world_->Clear();
	}
	if (selectedKind_ == AssetKind::Emitter && selectedName_ == name) {
		selectedKind_ = AssetKind::None;
		selectedName_.clear();
	}
	if (curveTarget_.emitterName == name) { curveTarget_ = {}; }
	SetStatus("削除しました: " + name);
}

void ParticleEditor::DeleteSystem(const std::string& name)
{
	std::error_code ec;
	fs::remove(library_.SystemPath(name), ec);
	library_.RemoveSystem(name);
	ForgetSnapshot(AssetKind::System, name);

	if (openedKind_ == AssetKind::System && openedName_ == name) {
		openedKind_ = AssetKind::None;
		openedName_.clear();
		world_->Clear();
	}
	if (selectedKind_ == AssetKind::System && selectedName_ == name) {
		selectedKind_ = AssetKind::None;
		selectedName_.clear();
	}
	SetStatus("削除しました: " + name);
}

bool ParticleEditor::SaveEmitter(const std::string& name)
{
	if (!library_.SaveEmitter(name)) {
		SetStatus("保存に失敗しました: " + name);
		return false;
	}
	TakeSnapshot(AssetKind::Emitter, name);
	SetStatus("保存しました: " + library_.EmitterPath(name).generic_string());
	return true;
}

bool ParticleEditor::SaveSystem(const std::string& name)
{
	if (!library_.SaveSystem(name)) {
		SetStatus("保存に失敗しました: " + name);
		return false;
	}
	TakeSnapshot(AssetKind::System, name);
	SetStatus("保存しました: " + library_.SystemPath(name).generic_string());
	return true;
}

void ParticleEditor::SaveAll()
{
	int saved = 0;
	for (const std::string& name : library_.GetEmitterNames()) {
		if (IsDirty(AssetKind::Emitter, name) && SaveEmitter(name)) { ++saved; }
	}
	for (const std::string& name : library_.GetSystemNames()) {
		if (IsDirty(AssetKind::System, name) && SaveSystem(name)) { ++saved; }
	}
	RefreshDirtyCache();
	SetStatus(std::to_string(saved) + " 件保存しました");
}

void ParticleEditor::ReloadAll()
{
	world_->Clear();

	// ファイルの無い（未保存の新規）アセットを取り除く
	std::error_code ec;
	for (const std::string& name : library_.GetEmitterNames()) {
		if (!fs::exists(library_.EmitterPath(name), ec)) { library_.RemoveEmitter(name); }
	}
	for (const std::string& name : library_.GetSystemNames()) {
		if (!fs::exists(library_.SystemPath(name), ec)) { library_.RemoveSystem(name); }
	}

	library_.LoadAll();
	savedSnapshots_.clear();
	for (const std::string& name : library_.GetEmitterNames()) { TakeSnapshot(AssetKind::Emitter, name); }
	for (const std::string& name : library_.GetSystemNames()) { TakeSnapshot(AssetKind::System, name); }
	RefreshDirtyCache();
	RefreshTextureList();

	// 開いていたものが消えていたら閉じる
	const bool stillExists = (openedKind_ == AssetKind::System && library_.FindSystem(openedName_))
		|| (openedKind_ == AssetKind::Emitter && library_.FindEmitter(openedName_));
	if (!stillExists) {
		openedKind_ = AssetKind::None;
		openedName_.clear();
	}
	RestartPreview();
	SetStatus("再読み込みしました");
}

// ===============================================
// 未保存チェック
// ===============================================
void ParticleEditor::TakeSnapshot(AssetKind kind, const std::string& name)
{
	if (kind == AssetKind::Emitter) {
		if (const auto asset = library_.FindEmitter(name)) {
			savedSnapshots_[kEmitterPrefix + name] = SerializeEmitter(*asset);
		}
	}
	else if (kind == AssetKind::System) {
		if (const auto asset = library_.FindSystem(name)) {
			savedSnapshots_[kSystemPrefix + name] = SerializeSystem(*asset);
		}
	}
}

void ParticleEditor::ForgetSnapshot(AssetKind kind, const std::string& name)
{
	savedSnapshots_.erase((kind == AssetKind::System ? kSystemPrefix : kEmitterPrefix) + name);
}

bool ParticleEditor::IsDirty(AssetKind kind, const std::string& name) const
{
	const std::string key = (kind == AssetKind::System ? kSystemPrefix : kEmitterPrefix) + name;
	auto it = savedSnapshots_.find(key);
	if (it == savedSnapshots_.end()) { return true; } // 一度も保存していない
	if (kind == AssetKind::Emitter) {
		const auto asset = library_.FindEmitter(name);
		return !asset || SerializeEmitter(*asset) != it->second;
	}
	const auto asset = library_.FindSystem(name);
	return !asset || SerializeSystem(*asset) != it->second;
}

void ParticleEditor::RefreshDirtyCache()
{
	dirtyCache_.clear();
	for (const std::string& name : library_.GetEmitterNames()) {
		dirtyCache_[kEmitterPrefix + name] = IsDirty(AssetKind::Emitter, name);
	}
	for (const std::string& name : library_.GetSystemNames()) {
		dirtyCache_[kSystemPrefix + name] = IsDirty(AssetKind::System, name);
	}
}

bool ParticleEditor::HasUnsavedChanges() const
{
	for (const std::string& name : library_.GetEmitterNames()) {
		if (IsDirty(AssetKind::Emitter, name)) { return true; }
	}
	for (const std::string& name : library_.GetSystemNames()) {
		if (IsDirty(AssetKind::System, name)) { return true; }
	}
	return false;
}

// ===============================================
// その他
// ===============================================
void ParticleEditor::RefreshTextureList()
{
	textureFiles_.clear();
	std::error_code ec;
	if (!fs::is_directory(config_.textureDirectory, ec)) { return; }
	for (const fs::directory_entry& entry : fs::directory_iterator(config_.textureDirectory, ec)) {
		if (!entry.is_regular_file()) { continue; }
		std::string ext = entry.path().extension().string();
		std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
		if (ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".dds") {
			textureFiles_.push_back(entry.path().filename().string());
		}
	}
	std::sort(textureFiles_.begin(), textureFiles_.end());
}

void ParticleEditor::SetStatus(const std::string& message)
{
	statusMessage_ = message;
	statusTimer_ = kStatusDisplayTime;
	host_.Log("[ParticleEditor] " + message);
}

} // namespace jparticle::editor

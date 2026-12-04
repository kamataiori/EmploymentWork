// ParticleEditor のうち、Overview（カード表示）と Inspector（各モジュールの編集）
#include "ParticleEditor.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace jparticle::editor {

namespace {

const ImGuiWindowFlags kPanelFlags =
	ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse |
	ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoSavedSettings;

// ----- カードの寸法 -----
constexpr float kCardPadding = 12.0f;
constexpr float kCardGap = 16.0f;
constexpr float kSystemCardWidth = 170.0f;
constexpr float kEmitterCardWidth = 180.0f;
constexpr float kCardHeaderHeight = 26.0f;
constexpr float kModuleRowHeight = 22.0f;
constexpr float kCardRounding = 6.0f;
constexpr float kRowRounding = 4.0f;
constexpr float kRowInset = 6.0f;
constexpr float kRowIconWidth = 10.0f;
constexpr float kRowIconInset = 3.0f;
constexpr float kTextInset = 8.0f;

const ImU32 kSystemCardColor = IM_COL32(25, 50, 85, 255);
const ImU32 kSystemCardSelectedColor = IM_COL32(35, 85, 150, 255);
const ImU32 kEmitterCardColor = IM_COL32(90, 50, 20, 255);
const ImU32 kEmitterCardSelectedColor = IM_COL32(150, 85, 30, 255);
const ImU32 kMissingCardColor = IM_COL32(90, 25, 25, 255);
const ImU32 kCardBorderColor = IM_COL32(255, 255, 255, 255);
const ImU32 kCardHoverBorderColor = IM_COL32(255, 255, 0, 255);
const ImU32 kRowColor = IM_COL32(25, 25, 25, 255);
const ImU32 kRowHoverColor = IM_COL32(45, 45, 45, 255);
const ImU32 kRowSelectedColor = IM_COL32(70, 70, 70, 255); // 選択行
const ImU32 kTextColor = IM_COL32(255, 255, 255, 255);
const ImU32 kSubTextColor = IM_COL32(220, 220, 220, 255);

// モジュールの表示名と色（ParticleEditor::Module の順）
struct ModuleInfo {
	const char* label;
	const char* shortLabel; // Inspector の切り替えボタン用
	ImU32 color;
};
const ModuleInfo kModules[] = {
	{ "Emitter Settings", "Settings", IM_COL32(255, 150, 70, 255) },
	{ "Emitter Spawn",    "E.Spawn",  IM_COL32(255, 120, 40, 255) },
	{ "Particle Spawn",   "P.Spawn",  IM_COL32(120, 220, 80, 255) },
	{ "Particle Update",  "P.Update", IM_COL32(120, 220, 80, 255) },
	{ "Render",           "Render",   IM_COL32(220, 80, 80, 255) },
};

// ----- 数値入力の範囲 -----
constexpr int   kMaxSpawnCount = 10000;
constexpr float kMaxTime = 60.0f;
constexpr float kMaxLife = 100.0f;
constexpr float kLargeRange = 1000.0f;
constexpr float kAngleRange = 6.28f;
constexpr float kSpeedRange = 10.0f;
constexpr float kMaxScale = 100.0f;

// ----- タイムライン -----
constexpr float kTimelineRowHeight = 22.0f;
constexpr float kTimelineRulerHeight = 22.0f;
constexpr float kTimelineBarPadding = 2.0f;
constexpr float kTimelineDefaultLength = 2.0f;
constexpr float kTimelineUnboundedBar = 1.0f;   // 長さ無制限スロットを全体長の計算に入れるときの長さ
constexpr float kTimelineHueStep = 0.15f;
const ImU32 kTimelineBgColor = IM_COL32(40, 40, 50, 255);
const ImU32 kTimelineTickColor = IM_COL32(80, 80, 90, 255);
const ImU32 kTimelineTickTextColor = IM_COL32(160, 160, 170, 255);
const ImU32 kTimelineCursorColor = IM_COL32(255, 80, 80, 255);

const char* const kShapeNames[] = { "Plane", "Ring", "Cylinder" };
const char* const kBlendNames[] = { "None", "Normal", "Add", "Subtract", "Multiply", "Screen" };

bool IsInside(const ImVec2& p, const ImVec2& a, const ImVec2& b)
{
	return p.x >= a.x && p.x <= b.x && p.y >= a.y && p.y <= b.y;
}

// Vec3 の「固定値 + ランダム範囲」をまとめて編集
bool DrawVec3WithRandom(const char* label, Vec3& value, RandomRange3& random, float speed, float minV, float maxV)
{
	bool changed = false;
	ImGui::PushID(label);
	ImGui::BeginDisabled(random.useRandom);
	changed |= ImGui::DragFloat3(label, &value.x, speed, minV, maxV);
	ImGui::EndDisabled();
	changed |= ImGui::Checkbox("ランダム", &random.useRandom);
	if (random.useRandom) {
		ImGui::Indent();
		changed |= ImGui::DragFloat3("Min", &random.minValue.x, speed, minV, maxV);
		changed |= ImGui::DragFloat3("Max", &random.maxValue.x, speed, minV, maxV);
		ImGui::Unindent();
	}
	ImGui::PopID();
	return changed;
}

// 名前入力欄（Enter で確定）。確定したら true
// syncedKey が変わった（＝選択が変わった）ときだけバッファを現在名で上書きする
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
// 中央下：Overview（System / Emitter のカード）
// ===============================================
void ParticleEditor::DrawOverviewPanel(const ImVec2& pos, const ImVec2& size)
{
	ImGui::SetNextWindowPos(pos);
	ImGui::SetNextWindowSize(size);
	if (!ImGui::Begin("JP Overview", nullptr, kPanelFlags | ImGuiWindowFlags_HorizontalScrollbar)) {
		ImGui::End();
		return;
	}

	if (openedKind_ == AssetKind::None) {
		ImGui::TextDisabled("左の Assets から System / Emitter を開いてください");
		ImGui::End();
		return;
	}

	ImDrawList* dl = ImGui::GetWindowDrawList();
	const ImVec2 origin = ImGui::GetCursorScreenPos();
	const ImVec2 mouse = ImGui::GetIO().MousePos;
	const float moduleCount = static_cast<float>(static_cast<int>(Module::Count));
	const float cardHeight = kCardHeaderHeight + kModuleRowHeight * moduleCount + kRowInset;
	float x = origin.x + kCardPadding;
	const float y = origin.y + kCardPadding;

	SystemAsset* system = openedKind_ == AssetKind::System ? library_.FindSystemMutable(openedName_) : nullptr;
	int slotToRemove = -1;

	// ----- System カード -----
	if (system) {
		const ImVec2 p0(x, y);
		const ImVec2 p1(x + kSystemCardWidth, y + cardHeight);
		ImGui::SetCursorScreenPos(p0);
		ImGui::InvisibleButton("SystemCard", ImVec2(kSystemCardWidth, cardHeight));
		if (ImGui::IsItemClicked()) {
			selectedKind_ = AssetKind::System;
			selectedName_ = system->name;
		}
		const bool selected = selectedKind_ == AssetKind::System && selectedName_ == system->name;
		dl->AddRectFilled(p0, p1, selected ? kSystemCardSelectedColor : kSystemCardColor, kCardRounding);
		dl->AddRect(p0, p1, ImGui::IsItemHovered() ? kCardHoverBorderColor : kCardBorderColor, kCardRounding);

		char text[256];
		std::snprintf(text, sizeof(text), "%s%s", IsDirty(AssetKind::System, system->name) ? "* " : "", system->name.c_str());
		dl->AddText(ImVec2(p0.x + kTextInset, p0.y + kTextInset), kTextColor, text);
		std::snprintf(text, sizeof(text), "emitters: %zu\nloop: %s\nduration: %s",
			system->emitters.size(), system->loop ? "on" : "off",
			system->HasDuration() ? (std::to_string(system->duration).substr(0, 5) + " s").c_str() : "none");
		dl->AddText(ImVec2(p0.x + kTextInset, p0.y + kCardHeaderHeight + kTextInset), kSubTextColor, text);
		if (const SystemInstance* instance = world_->Find(previewHandle_)) {
			std::snprintf(text, sizeof(text), "time: %.2f s", instance->GetTime());
			dl->AddText(ImVec2(p0.x + kTextInset, p1.y - kCardHeaderHeight), kSubTextColor, text);
		}
		x += kSystemCardWidth + kCardGap;
	}

	// ----- Emitter カード -----
	auto drawEmitterCard = [&](const std::string& name, int slotIndex) {
		ImGui::PushID(slotIndex);
		const ImVec2 p0(x, y);
		const ImVec2 p1(x + kEmitterCardWidth, y + cardHeight);
		ImGui::SetCursorScreenPos(p0);
		ImGui::InvisibleButton("EmitterCard", ImVec2(kEmitterCardWidth, cardHeight));
		const bool hovered = ImGui::IsItemHovered();

		EmitterAsset* asset = library_.FindEmitterMutable(name);
		if (!asset) {
			dl->AddRectFilled(p0, p1, kMissingCardColor, kCardRounding);
			dl->AddText(ImVec2(p0.x + kTextInset, p0.y + kTextInset), kTextColor, ("(missing) " + name).c_str());
		}
		else {
			const bool selected = selectedKind_ == AssetKind::Emitter && selectedName_ == name;
			dl->AddRectFilled(p0, p1, selected ? kEmitterCardSelectedColor : kEmitterCardColor, kCardRounding);
			const std::string title = (IsDirty(AssetKind::Emitter, name) ? "* " : "") + name;
			dl->AddText(ImVec2(p0.x + kTextInset, p0.y + kTextInset), kTextColor, title.c_str());

			// ヘッダをクリックしたらエミッタを選択（モジュールはそのまま）
			if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && mouse.y < p0.y + kCardHeaderHeight) {
				SelectEmitter(name, selectedModule_);
			}

			for (int m = 0; m < static_cast<int>(Module::Count); ++m) {
				const ImVec2 r0(p0.x + kRowInset, p0.y + kCardHeaderHeight + kModuleRowHeight * m);
				const ImVec2 r1(p1.x - kRowInset, r0.y + kModuleRowHeight - 2.0f);
				const bool rowHover = hovered && IsInside(mouse, r0, r1);
				const bool rowSelected = selected && static_cast<int>(selectedModule_) == m;
				dl->AddRectFilled(r0, r1, rowSelected ? kRowSelectedColor : (rowHover ? kRowHoverColor : kRowColor), kRowRounding);
				dl->AddRectFilled(ImVec2(r0.x + kRowIconInset, r0.y + kRowIconInset),
					ImVec2(r0.x + kRowIconInset + kRowIconWidth, r1.y - kRowIconInset), kModules[m].color, 2.0f);
				dl->AddText(ImVec2(r0.x + kRowIconInset * 2.0f + kRowIconWidth + 4.0f, r0.y + 4.0f), kSubTextColor, kModules[m].label);
				if (rowHover && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
					SelectEmitter(name, static_cast<Module>(m));
				}
			}
		}
		dl->AddRect(p0, p1, hovered ? kCardHoverBorderColor : kCardBorderColor, kCardRounding);

		if (ImGui::BeginPopupContextItem("EmitterCardMenu")) {
			if (ImGui::MenuItem("単体で開く", nullptr, false, asset != nullptr)) { Open(AssetKind::Emitter, name); }
			if (ImGui::MenuItem("複製", nullptr, false, asset != nullptr)) { DuplicateEmitter(name); }
			if (slotIndex >= 0 && ImGui::MenuItem("System から外す")) { slotToRemove = slotIndex; }
			ImGui::EndPopup();
		}
		ImGui::PopID();
		x += kEmitterCardWidth + kCardGap;
	};

	if (system) {
		for (int i = 0; i < static_cast<int>(system->emitters.size()); ++i) {
			drawEmitterCard(system->emitters[i].emitterName, i);
		}
	}
	else if (openedKind_ == AssetKind::Emitter) {
		drawEmitterCard(openedName_, -1);
	}

	// スクロール範囲を確保
	ImGui::SetCursorScreenPos(origin);
	ImGui::Dummy(ImVec2(x - origin.x, cardHeight + kCardPadding * 2.0f));

	// ----- 背景の右クリック：System にエミッタを追加 -----
	if (system && ImGui::BeginPopupContextWindow("OverviewMenu", ImGuiPopupFlags_MouseButtonRight | ImGuiPopupFlags_NoOpenOverItems)) {
		if (ImGui::BeginMenu("既存の Emitter を追加")) {
			for (const std::string& name : library_.GetEmitterNames()) {
				if (ImGui::MenuItem(name.c_str())) {
					EmitterSlot slot;
					slot.emitterName = name;
					system->emitters.push_back(slot);
					pendingRestart_ = true;
				}
			}
			ImGui::EndMenu();
		}
		if (ImGui::MenuItem("新規 Emitter を作って追加")) {
			EmitterAsset asset;
			asset.name = MakeUniqueEmitterName("NE_New");
			library_.AddEmitter(asset);
			EmitterSlot slot;
			slot.emitterName = asset.name;
			system->emitters.push_back(slot);
			SelectEmitter(asset.name, Module::Settings);
			pendingRestart_ = true;
		}
		ImGui::EndPopup();
	}

	if (system && slotToRemove >= 0 && slotToRemove < static_cast<int>(system->emitters.size())) {
		system->emitters.erase(system->emitters.begin() + slotToRemove);
		pendingRestart_ = true;
	}

	ImGui::End();
}

// ===============================================
// 右：Inspector
// ===============================================
void ParticleEditor::DrawInspectorPanel(const ImVec2& pos, const ImVec2& size)
{
	ImGui::SetNextWindowPos(pos);
	ImGui::SetNextWindowSize(size);
	if (!ImGui::Begin("JP Inspector", nullptr, kPanelFlags)) {
		ImGui::End();
		return;
	}

	if (selectedKind_ == AssetKind::System) {
		if (SystemAsset* system = library_.FindSystemMutable(selectedName_)) {
			DrawSystemInspector(*system);
		}
	}
	else if (selectedKind_ == AssetKind::Emitter) {
		if (EmitterAsset* emitter = library_.FindEmitterMutable(selectedName_)) {
			DrawEmitterInspector(*emitter);
		}
	}
	else {
		ImGui::TextDisabled("System / Emitter を選択してください");
	}

	ImGui::End();
}

void ParticleEditor::DrawSystemInspector(SystemAsset& system)
{
	ImGui::TextColored(ImVec4(0.7f, 0.9f, 1.0f, 1.0f), "System");
	ImGui::Separator();

	if (DrawRenameField(renameBuffer_, sizeof(renameBuffer_), renameTargetName_, "S:" + system.name, system.name)) {
		const std::string oldName = system.name;
		if (RenameSystem(oldName, renameBuffer_)) { return; } // system の参照先が変わったので次フレームで描き直す
		renameTargetName_.clear();
	}

	const bool dirty = IsDirty(AssetKind::System, system.name);
	if (ImGui::Button(dirty ? "保存 *" : "保存")) { SaveSystem(system.name); }
	ImGui::SameLine();
	if (ImGui::Button("プレビュー再生")) {
		if (openedKind_ == AssetKind::System && openedName_ == system.name) { RestartPreview(); }
		else { Open(AssetKind::System, system.name); }
	}
	ImGui::SameLine();
	if (ImGui::Button("削除...")) {
		pendingDeleteKind_ = AssetKind::System;
		pendingDeleteName_ = system.name;
	}

	ImGui::SeparatorText("System 全体");
	ImGui::Checkbox("ループ再生", &system.loop);
	ImGui::DragFloat("長さ (秒, 0=無制限)", &system.duration, 0.05f, 0.0f, kMaxTime, "%.2f");

	ImGui::SeparatorText("Emitters");
	const std::vector<std::string> emitterNames = library_.GetEmitterNames();
	int moveUp = -1;
	int moveDown = -1;
	int removeIndex = -1;
	bool changed = false;

	for (int i = 0; i < static_cast<int>(system.emitters.size()); ++i) {
		EmitterSlot& slot = system.emitters[i];
		ImGui::PushID(i);

		const bool missing = !library_.FindEmitter(slot.emitterName);
		ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x * 0.5f);
		if (ImGui::BeginCombo("##emitter", slot.emitterName.c_str())) {
			for (const std::string& name : emitterNames) {
				if (ImGui::Selectable(name.c_str(), name == slot.emitterName)) {
					slot.emitterName = name;
					changed = true;
				}
			}
			ImGui::EndCombo();
		}
		ImGui::SameLine();
		if (ImGui::SmallButton("編集")) { SelectEmitter(slot.emitterName, selectedModule_); }
		ImGui::SameLine();
		if (ImGui::ArrowButton("up", ImGuiDir_Up)) { moveUp = i; }
		ImGui::SameLine();
		if (ImGui::ArrowButton("down", ImGuiDir_Down)) { moveDown = i; }
		ImGui::SameLine();
		if (ImGui::SmallButton("x")) { removeIndex = i; }
		if (missing) {
			ImGui::TextColored(ImVec4(1.0f, 0.4f, 0.4f, 1.0f), "Emitter が見つかりません");
		}

		changed |= ImGui::DragFloat("開始 (秒)", &slot.startTime, 0.01f, 0.0f, kMaxTime, "%.2f");
		bool hasDuration = slot.HasDuration();
		if (ImGui::Checkbox("自動停止", &hasDuration)) {
			slot.duration = hasDuration ? 1.0f : EmitterSlot::kNoDuration;
			changed = true;
		}
		if (hasDuration) {
			ImGui::SameLine();
			ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x * 0.5f);
			changed |= ImGui::DragFloat("秒後##duration", &slot.duration, 0.05f, 0.01f, kMaxTime, "%.2f");
		}
		changed |= ImGui::Checkbox("自動再生", &slot.autoPlay);
		ImGui::Separator();
		ImGui::PopID();
	}

	auto& slots = system.emitters;
	if (moveUp > 0) { std::swap(slots[moveUp], slots[moveUp - 1]); changed = true; }
	if (moveDown >= 0 && moveDown + 1 < static_cast<int>(slots.size())) { std::swap(slots[moveDown], slots[moveDown + 1]); changed = true; }
	if (removeIndex >= 0) { slots.erase(slots.begin() + removeIndex); changed = true; }

	if (ImGui::BeginCombo("##add", "+ Emitter を追加")) {
		for (const std::string& name : emitterNames) {
			if (ImGui::Selectable(name.c_str())) {
				EmitterSlot slot;
				slot.emitterName = name;
				slots.push_back(slot);
				changed = true;
			}
		}
		ImGui::EndCombo();
	}

	ImGui::TextDisabled("開始: System 再生からこの時間後に発生開始\n自動停止: 発生開始から指定秒数で停止");

	// スロット構成は再生中のインスタンスにコピーされているので、作り直して反映する
	if (changed && openedKind_ == AssetKind::System && openedName_ == system.name) {
		pendingRestart_ = true;
	}
}

void ParticleEditor::DrawEmitterInspector(EmitterAsset& emitter)
{
	ImGui::TextColored(ImVec4(1.0f, 0.75f, 0.5f, 1.0f), "Emitter");
	ImGui::Separator();

	if (DrawRenameField(renameBuffer_, sizeof(renameBuffer_), renameTargetName_, "E:" + emitter.name, emitter.name)) {
		const std::string oldName = emitter.name;
		if (RenameEmitter(oldName, renameBuffer_)) { return; }
		renameTargetName_.clear();
	}

	const bool dirty = IsDirty(AssetKind::Emitter, emitter.name);
	if (ImGui::Button(dirty ? "保存 *" : "保存")) { SaveEmitter(emitter.name); }
	ImGui::SameLine();
	if (ImGui::Button("単体プレビュー")) { Open(AssetKind::Emitter, emitter.name); }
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
	if (!users.empty()) {
		std::string list;
		for (const std::string& u : users) { list += (list.empty() ? "" : ", ") + u; }
		ImGui::TextDisabled("使用中の System: %s", list.c_str());
	}

	// モジュール切り替え（Overview のカードの行と同じ）
	ImGui::Separator();
	for (int m = 0; m < static_cast<int>(Module::Count); ++m) {
		if (m > 0) { ImGui::SameLine(); }
		const ImU32 color = kModules[m].color;
		const ImVec4 c = ImGui::ColorConvertU32ToFloat4(color);
		const bool selected = static_cast<int>(selectedModule_) == m;
		ImGui::PushStyleColor(ImGuiCol_Button, selected ? ImVec4(c.x * 0.7f, c.y * 0.7f, c.z * 0.7f, 1.0f) : ImVec4(0.25f, 0.25f, 0.25f, 1.0f));
		// 幅が足りないので短い名前のボタンにしてツールチップで正式名を出す
		if (ImGui::Button(kModules[m].shortLabel)) { selectedModule_ = static_cast<Module>(m); }
		ImGui::PopStyleColor();
		if (ImGui::IsItemHovered()) { ImGui::SetTooltip("%s", kModules[m].label); }
	}
	ImGui::SeparatorText(kModules[static_cast<int>(selectedModule_)].label);

	switch (selectedModule_) {
	case Module::Settings: DrawModuleSettings(emitter); break;
	case Module::EmitterSpawn: DrawModuleEmitterSpawn(emitter); break;
	case Module::ParticleSpawn: DrawModuleParticleSpawn(emitter); break;
	case Module::ParticleUpdate: DrawModuleParticleUpdate(emitter); break;
	case Module::Render: DrawModuleRender(emitter); break;
	default: break;
	}
}

// ===============================================
// モジュール
// ===============================================
bool ParticleEditor::DrawModuleSettings(EmitterAsset& emitter)
{
	bool changed = false;
	int shape = static_cast<int>(emitter.emitterSettings.vertexType);
	if (ImGui::Combo("形状", &shape, kShapeNames, IM_ARRAYSIZE(kShapeNames))) {
		emitter.emitterSettings.vertexType = static_cast<MeshShape>(shape);
		changed = true;
	}
	int blend = static_cast<int>(emitter.emitterSettings.blendMode);
	if (ImGui::Combo("ブレンドモード", &blend, kBlendNames, IM_ARRAYSIZE(kBlendNames))) {
		emitter.emitterSettings.blendMode = static_cast<BlendMode>(blend);
		changed = true;
	}
	changed |= DrawTextureCombo(emitter);
	return changed;
}

bool ParticleEditor::DrawModuleEmitterSpawn(EmitterAsset& emitter)
{
	bool changed = false;
	EmitterSpawnModule& spawn = emitter.emitterSpawn;

	int count = static_cast<int>(spawn.count);
	if (ImGui::DragInt("発生数", &count, 1.0f, 1, kMaxSpawnCount)) {
		spawn.count = static_cast<uint32_t>(std::clamp(count, 1, kMaxSpawnCount));
		changed = true;
	}
	changed |= ImGui::DragFloat("発生間隔(秒)", &spawn.frequency, 0.01f, 0.0f, kMaxTime, "%.3f");
	if (ImGui::IsItemHovered()) {
		ImGui::SetTooltip("最初の発生もこの秒数後。0 にすると毎フレーム発生（繰り返し設定に関係なく出続ける）");
	}
	changed |= ImGui::Checkbox("繰り返し", &spawn.repeat);
	changed |= ImGui::Checkbox("ランダム位置 (+-1)", &spawn.useRandomPosition);
	changed |= ImGui::Checkbox("ローカル空間", &spawn.useLocalSpace);
	if (ImGui::IsItemHovered()) {
		ImGui::SetTooltip("ON: 発生後も粒子がエミッタの移動についていく");
	}
	return changed;
}

bool ParticleEditor::DrawModuleParticleSpawn(EmitterAsset& emitter)
{
	bool changed = false;
	ParticleSpawnModule& ps = emitter.particleSpawn;
	changed |= DrawVec3WithRandom("初期スケール", ps.initialScale, ps.initialScaleRandom, 0.01f, -kLargeRange, kLargeRange);
	ImGui::Separator();
	changed |= DrawVec3WithRandom("初期回転", ps.initialRotate, ps.initialRotateRandom, 0.01f, -kAngleRange, kAngleRange);
	ImGui::Separator();
	changed |= DrawVec3WithRandom("初期オフセット", ps.initialOffset, ps.initialOffsetRandom, 0.01f, -kLargeRange, kLargeRange);
	return changed;
}

bool ParticleEditor::DrawModuleParticleUpdate(EmitterAsset& emitter)
{
	bool changed = false;
	ParticleUpdateModule& pu = emitter.particleUpdate;
	changed |= ImGui::DragFloat("寿命(秒)", &pu.lifeTime, 0.01f, 0.0f, kMaxLife, "%.2f");
	changed |= ImGui::Checkbox("重力", &pu.useGravity);
	ImGui::Separator();
	changed |= DrawVec3WithRandom("速度", pu.velocity, pu.velocityRandom, 0.01f, -kLargeRange, kLargeRange);
	ImGui::Separator();
	changed |= DrawVec3WithRandom("回転速度", pu.rotationSpeed, pu.rotationRandom, 0.01f, -kSpeedRange, kSpeedRange);
	ImGui::Separator();
	changed |= DrawVec3WithRandom("スケール速度", pu.scaleSpeed, pu.scaleRandom, 0.01f, -kSpeedRange, kSpeedRange);
	ImGui::Separator();
	if (ImGui::Button(pu.scaleCurve.enabled ? "スケールカーブを編集... (有効)" : "スケールカーブを編集...")) {
		OpenCurve(emitter.name, CurveTarget::Kind::Scale);
	}
	return changed;
}

bool ParticleEditor::DrawModuleRender(EmitterAsset& emitter)
{
	bool changed = false;
	RenderModule& r = emitter.render;
	changed |= ImGui::ColorEdit4("ベース色", &r.color.x);
	changed |= ImGui::Checkbox("ビルボード", &r.useBillboard);
	ImGui::SameLine();
	changed |= ImGui::Checkbox("上下反転 (Flip Y)", &r.flipY);

	ImGui::SeparatorText("カラーグラデーション");
	changed |= DrawColorGradient("gradient", r.colorGradient, r.color);
	if (ImGui::Button(r.gradientTimeCurve.enabled ? "グラデーション時間カーブ... (有効)" : "グラデーション時間カーブ...")) {
		OpenCurve(emitter.name, CurveTarget::Kind::GradientTime);
	}

	ImGui::SeparatorText("強さ / アルファ");
	if (ImGui::Button(r.colorCurve.enabled ? "カラー強度/アルファ カーブ... (有効)" : "カラー強度/アルファ カーブ...")) {
		OpenCurve(emitter.name, CurveTarget::Kind::ColorIntensity);
	}
	ImGui::TextDisabled("注: 描画時に寿命に応じてアルファが (1 - age) 倍される（旧仕様）");

	ImGui::SeparatorText("テクスチャ");
	changed |= DrawTextureCombo(emitter);
	return changed;
}

bool ParticleEditor::DrawTextureCombo(EmitterAsset& emitter)
{
	bool changed = false;
	std::string& path = emitter.emitterSettings.textureFilePath;
	const std::string prefix = config_.textureDirectory + "/";
	const std::string current = path.empty() ? "(未設定: 既定テクスチャ)"
		: (path.rfind(prefix, 0) == 0 ? path.substr(prefix.size()) : path);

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
				const ImTextureID thumbnail = host_.GetTextureThumbnail(fullPath);
				if (thumbnail) {
					constexpr float kThumbnailSize = 128.0f;
					ImGui::BeginTooltip();
					ImGui::Image(thumbnail, ImVec2(kThumbnailSize, kThumbnailSize));
					ImGui::EndTooltip();
				}
			}
		}
		ImGui::EndCombo();
	}
	ImGui::SameLine();
	if (ImGui::SmallButton("更新")) { RefreshTextureList(); }
	return changed;
}

// ===============================================
// 下：タイムライン
// ===============================================
void ParticleEditor::DrawTimeline(const SystemAsset& system)
{
	// 全体の長さ：System の長さ。未設定ならスロットの終了時刻の最大
	float length = system.duration;
	if (!system.HasDuration()) {
		length = 0.0f;
		for (const EmitterSlot& s : system.emitters) {
			length = (std::max)(length, s.startTime + (s.HasDuration() ? s.duration : kTimelineUnboundedBar));
		}
		if (length <= 0.0f) { length = kTimelineDefaultLength; }
	}

	const SystemInstance* instance =
		(openedKind_ == AssetKind::System && openedName_ == system.name) ? world_->Find(previewHandle_) : nullptr;
	ImGui::Text("%s   全体 %.2f 秒   現在 %.2f 秒", system.name.c_str(), length, instance ? instance->GetTime() : 0.0f);

	const ImVec2 p0 = ImGui::GetCursorScreenPos();
	const float width = ImGui::GetContentRegionAvail().x;
	const float height = kTimelineRulerHeight + kTimelineRowHeight * static_cast<float>(system.emitters.size());
	ImGui::Dummy(ImVec2(width, height));
	const bool hovered = ImGui::IsItemHovered();
	const ImVec2 mouse = ImGui::GetIO().MousePos;

	ImDrawList* dl = ImGui::GetWindowDrawList();
	dl->AddRectFilled(p0, ImVec2(p0.x + width, p0.y + height), kTimelineBgColor, kRowRounding);

	const float pixelPerSec = width / length;
	for (int sec = 0; static_cast<float>(sec) <= length; ++sec) {
		const float tx = p0.x + sec * pixelPerSec;
		dl->AddLine(ImVec2(tx, p0.y), ImVec2(tx, p0.y + height), kTimelineTickColor);
		char label[16];
		std::snprintf(label, sizeof(label), "%ds", sec);
		dl->AddText(ImVec2(tx + 2.0f, p0.y + 2.0f), kTimelineTickTextColor, label);
	}

	const float maxX = p0.x + width;
	for (size_t i = 0; i < system.emitters.size(); ++i) {
		const EmitterSlot& s = system.emitters[i];
		const float start = (std::min)(p0.x + s.startTime * pixelPerSec, maxX);
		const float end = (std::min)(p0.x + (s.HasDuration() ? s.startTime + s.duration : length) * pixelPerSec, maxX);
		const float top = p0.y + kTimelineRulerHeight + kTimelineRowHeight * i + kTimelineBarPadding;
		const float bottom = top + kTimelineRowHeight - kTimelineBarPadding * 2.0f;
		const ImU32 color = ImColor::HSV(kTimelineHueStep * static_cast<float>(i), 0.6f, 0.8f);
		dl->AddRectFilled(ImVec2(start, top), ImVec2((std::max)(end, start + 4.0f), bottom), color, 3.0f);
		dl->AddText(ImVec2(start + 4.0f, top + 2.0f), kTextColor, s.emitterName.c_str());

		// 行クリックでそのエミッタを選択
		if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && mouse.y >= top && mouse.y <= bottom) {
			SelectEmitter(s.emitterName, selectedModule_);
		}
	}

	if (instance) {
		const float cx = p0.x + (std::min)(instance->GetTime(), length) * pixelPerSec;
		dl->AddLine(ImVec2(cx, p0.y), ImVec2(cx, p0.y + height), kTimelineCursorColor, 2.0f);
	}
}

} // namespace jparticle::editor

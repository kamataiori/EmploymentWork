// ParticleEditor のうち、アセットの作成・保存・名前変更・削除と未保存チェック
#include "ParticleEditor.h"
#include "../Core/Serialization.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <system_error>

namespace jparticle::editor {

namespace fs = std::filesystem;

namespace {

const char* const kSystemPrefix = "S:";
const char* const kEmitterPrefix = "E:";
const char* const kSystemNamePrefix = "NS_";
const char* const kEmitterNamePrefix = "NE_";
const char* const kBasicTemplateId = "Basic";

std::string KeyOf(bool isSystem, const std::string& name)
{
	return (isSystem ? kSystemPrefix : kEmitterPrefix) + name;
}

} // namespace

// ===============================================
// 作成
// ===============================================
std::string ParticleEditor::CreateEmitterFromTemplate(size_t templateIndex, const std::string& baseName)
{
	if (templateIndex >= templates_.size()) { return {}; }
	EmitterAsset asset = templates_[templateIndex].asset;
	asset.name = MakeUniqueEmitterName(kEmitterNamePrefix + baseName);
	library_.AddEmitter(asset);
	return asset.name;
}

void ParticleEditor::CreateEmitter()
{
	// 白紙は「シンプル」のひな形（何も見えない状態から始めないため）
	size_t basic = 0;
	for (size_t i = 0; i < templates_.size(); ++i) {
		if (templates_[i].id == kBasicTemplateId) { basic = i; }
	}
	EmitterAsset asset = templates_.empty() ? EmitterAsset{} : templates_[basic].asset;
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

void ParticleEditor::CreateEffectFromTemplate(const std::string& requestedName, size_t templateIndex)
{
	if (templateIndex >= templates_.size()) { return; }

	// System 名は「NS_」付きにそろえる
	std::string systemName = requestedName.empty() ? std::string("NS_New") : requestedName;
	if (systemName.rfind(kSystemNamePrefix, 0) != 0) { systemName = kSystemNamePrefix + systemName; }
	systemName = MakeUniqueSystemName(systemName);

	// 最初の Emitter は System 名の「NS_」を「NE_」にした名前
	const std::string base = systemName.substr(std::string(kSystemNamePrefix).size());
	const std::string emitterName = CreateEmitterFromTemplate(templateIndex, base);

	SystemAsset system;
	system.name = systemName;
	EmitterSlot slot;
	slot.emitterName = emitterName;
	system.emitters.push_back(slot);
	library_.AddSystem(system);

	Open(AssetKind::System, systemName);
	SelectSlot(0);
	SetStatus("エフェクトを作成しました（未保存）: " + systemName);
}

void ParticleEditor::AddEmitterToOpenedSystem(const std::string& emitterName)
{
	SystemAsset* system = OpenedSystem();
	if (!system || emitterName.empty()) { return; }
	EmitterSlot slot;
	slot.emitterName = emitterName;
	system->emitters.push_back(slot);
	pendingRestart_ = true;
	SelectSlot(static_cast<int>(system->emitters.size()) - 1);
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

// ===============================================
// 名前変更・削除
// ===============================================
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
	if (hiddenEmitters_.erase(oldName) != 0) { hiddenEmitters_.insert(newName); }
	if (soloEmitter_ == oldName) { soloEmitter_ = newName; }
	expandedCurve_.clear();

	// Undo は名前で記録しているので、名前が変わったら履歴を切る
	undoStack_.clear();
	redoStack_.clear();
	ResetUndoBaseline();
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

	undoStack_.clear();
	redoStack_.clear();
	ResetUndoBaseline();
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
	hiddenEmitters_.erase(name);
	if (soloEmitter_ == name) { soloEmitter_.clear(); }

	if (openedKind_ == AssetKind::Emitter && openedName_ == name) {
		openedKind_ = AssetKind::None;
		openedName_.clear();
		world_->Clear();
	}
	if (selectedKind_ == AssetKind::Emitter && selectedName_ == name) {
		selectedKind_ = AssetKind::None;
		selectedName_.clear();
		selectedSlot_ = -1;
	}
	expandedCurve_.clear();
	undoStack_.clear();
	redoStack_.clear();
	ResetUndoBaseline();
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
		selectedKind_ = AssetKind::None;
		selectedName_.clear();
		selectedSlot_ = -1;
	}
	undoStack_.clear();
	redoStack_.clear();
	ResetUndoBaseline();
	SetStatus("削除しました: " + name);
}

// ===============================================
// 保存・再読み込み
// ===============================================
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
		selectedKind_ = AssetKind::None;
		selectedName_.clear();
		selectedSlot_ = -1;
	}
	undoStack_.clear();
	redoStack_.clear();
	ResetUndoBaseline();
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
			savedSnapshots_[KeyOf(false, name)] = SerializeEmitter(*asset);
		}
	}
	else if (kind == AssetKind::System) {
		if (const auto asset = library_.FindSystem(name)) {
			savedSnapshots_[KeyOf(true, name)] = SerializeSystem(*asset);
		}
	}
}

void ParticleEditor::ForgetSnapshot(AssetKind kind, const std::string& name)
{
	savedSnapshots_.erase(KeyOf(kind == AssetKind::System, name));
}

bool ParticleEditor::IsDirty(AssetKind kind, const std::string& name) const
{
	auto it = savedSnapshots_.find(KeyOf(kind == AssetKind::System, name));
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
		dirtyCache_[KeyOf(false, name)] = IsDirty(AssetKind::Emitter, name);
	}
	for (const std::string& name : library_.GetSystemNames()) {
		dirtyCache_[KeyOf(true, name)] = IsDirty(AssetKind::System, name);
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
// 補助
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

SystemAsset* ParticleEditor::OpenedSystem()
{
	return openedKind_ == AssetKind::System ? library_.FindSystemMutable(openedName_) : nullptr;
}

EmitterSlot* ParticleEditor::SelectedSlot()
{
	SystemAsset* system = OpenedSystem();
	if (!system || selectedSlot_ < 0 || selectedSlot_ >= static_cast<int>(system->emitters.size())) {
		return nullptr;
	}
	return &system->emitters[selectedSlot_];
}

} // namespace jparticle::editor

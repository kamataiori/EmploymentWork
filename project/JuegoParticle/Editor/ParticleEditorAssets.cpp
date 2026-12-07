// ParticleEditor のうち、アセットの作成・保存・名前変更・削除と未保存チェック
#include "ParticleEditor.h"
#include "../Core/Serialization.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <map>
#include <set>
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
std::string ParticleEditor::CreateEmitterFromTemplate(size_t templateIndex, const std::string& baseName,
	std::vector<std::string>* slotEmitters)
{
	if (templateIndex >= templates_.size()) { return {}; }
	const EmitterTemplate& source = templates_[templateIndex];

	// 一緒に作る Emitter の名前を先に決める（suffix → 実際の名前）
	std::map<std::string, std::string> helperNames;
	for (const EmitterTemplateHelper& helper : source.helpers) {
		const std::string name = MakeUniqueEmitterName(kEmitterNamePrefix + baseName + "_" + helper.suffix);
		helperNames[helper.suffix] = name;
		EmitterAsset reserved;
		reserved.name = name;
		library_.AddEmitter(reserved); // 次の名前決めで重ならないよう先に場所を取る
	}
	const auto resolve = [&](EmitterAsset& asset) {
		for (SubEmitterEntry& entry : asset.subEmitters.entries) {
			auto it = helperNames.find(entry.emitterName);
			if (it != helperNames.end()) { entry.emitterName = it->second; }
		}
	};
	for (const EmitterTemplateHelper& helper : source.helpers) {
		EmitterAsset asset = helper.asset;
		asset.name = helperNames[helper.suffix];
		resolve(asset);
		library_.AddEmitter(asset);
		if (helper.addAsSlot && slotEmitters) { slotEmitters->push_back(asset.name); }
	}

	EmitterAsset asset = source.asset;
	asset.name = MakeUniqueEmitterName(kEmitterNamePrefix + baseName);
	resolve(asset);
	library_.AddEmitter(asset);

	// 移動距離だけで出すひな形は、エミッタが動かないとプレビューに何も出ない
	if (asset.emitterSpawn.byDistance.enabled && asset.emitterSpawn.byDistance.distanceOnly) {
		OnFeatureAdded(Feature::SpawnByDistance);
	}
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
	std::vector<std::string> slotEmitters;
	const std::string emitterName = CreateEmitterFromTemplate(templateIndex, base, &slotEmitters);

	SystemAsset system;
	system.name = systemName;
	slotEmitters.insert(slotEmitters.begin(), emitterName);
	for (const std::string& name : slotEmitters) {
		EmitterSlot slot;
		slot.emitterName = name;
		system.emitters.push_back(slot);
	}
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
	// サブエミッタとして参照している Emitter も同じく
	for (const std::string& emitterName : EmittersUsingAsSub(newName)) {
		if (emitterName != newName && fs::exists(library_.EmitterPath(emitterName), ec)) {
			SaveEmitter(emitterName);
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
	for (const std::string& user : EmittersUsingAsSub(name)) {
		if (user != name) { return; } // 自分自身を出しているだけなら消してよい
	}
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
	const int extra = SaveUnsavedDependencies({ name });
	SetStatus("保存しました: " + library_.EmitterPath(name).generic_string() + DependencySuffix(extra));
	return true;
}

bool ParticleEditor::SaveSystem(const std::string& name)
{
	if (!library_.SaveSystem(name)) {
		SetStatus("保存に失敗しました: " + name);
		return false;
	}
	TakeSnapshot(AssetKind::System, name);
	std::vector<std::string> slots;
	if (const auto system = library_.FindSystem(name)) {
		for (const EmitterSlot& slot : system->emitters) { slots.push_back(slot.emitterName); }
	}
	const int extra = SaveUnsavedDependencies(slots, true);
	SetStatus("保存しました: " + library_.SystemPath(name).generic_string() + DependencySuffix(extra));
	return true;
}

int ParticleEditor::SaveUnsavedDependencies(const std::vector<std::string>& roots, bool includeRoots)
{
	// たどった Emitter（System のスロット・サブエミッタの先）のうち、
	// まだファイルが無いもの（作ったばかり）だけ保存する。
	// ファイルがあるものは編集途中かもしれないので勝手に上書きしない
	std::set<std::string> visited;
	std::vector<std::pair<std::string, bool>> stack;
	for (const std::string& root : roots) { stack.push_back({ root, includeRoots }); }

	int saved = 0;
	std::error_code ec;
	while (!stack.empty()) {
		const auto [name, saveThis] = stack.back();
		stack.pop_back();
		if (!visited.insert(name).second) { continue; }
		const auto emitter = library_.FindEmitter(name);
		if (!emitter) { continue; }
		if (saveThis && !fs::exists(library_.EmitterPath(name), ec) && library_.SaveEmitter(name)) {
			TakeSnapshot(AssetKind::Emitter, name);
			++saved;
		}
		if (emitter->subEmitters.enabled) {
			for (const SubEmitterEntry& entry : emitter->subEmitters.entries) {
				stack.push_back({ entry.emitterName, true });
			}
		}
	}
	return saved;
}

std::string ParticleEditor::DependencySuffix(int savedCount)
{
	return savedCount > 0 ? "（使っている新しい Emitter " + std::to_string(savedCount) + " 件も保存）" : std::string();
}

void ParticleEditor::SaveAll()
{
	// 1件の保存で使っている Emitter も一緒に保存されることがあるので、件数は前後の差で数える
	const auto countDirty = [this]() {
		int count = 0;
		for (const std::string& name : library_.GetEmitterNames()) { count += IsDirty(AssetKind::Emitter, name) ? 1 : 0; }
		for (const std::string& name : library_.GetSystemNames()) { count += IsDirty(AssetKind::System, name) ? 1 : 0; }
		return count;
	};
	const int dirtyBefore = countDirty();
	for (const std::string& name : library_.GetEmitterNames()) {
		if (IsDirty(AssetKind::Emitter, name)) { SaveEmitter(name); }
	}
	for (const std::string& name : library_.GetSystemNames()) {
		if (IsDirty(AssetKind::System, name)) { SaveSystem(name); }
	}
	const int saved = dirtyBefore - countDirty();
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

std::vector<ParticleEditor::AssetIssue> ParticleEditor::FindAssetIssues() const
{
	std::vector<AssetIssue> issues;
	for (const std::string& name : library_.GetSystemNames()) {
		const auto system = library_.FindSystem(name);
		if (system->emitters.empty()) {
			issues.push_back({ AssetKind::System, name, "Emitter が1つもありません（何も出ません）" });
		}
		for (const EmitterSlot& slot : system->emitters) {
			if (!library_.FindEmitter(slot.emitterName)) {
				issues.push_back({ AssetKind::System, name, "使っている Emitter が見つかりません: " + slot.emitterName });
			}
		}
	}
	std::error_code ec;
	for (const std::string& name : library_.GetEmitterNames()) {
		const auto emitter = library_.FindEmitter(name);
		if (emitter->subEmitters.enabled) {
			for (const SubEmitterEntry& entry : emitter->subEmitters.entries) {
				if (entry.emitterName.empty()) {
					issues.push_back({ AssetKind::Emitter, name, "サブエミッタの「出す Emitter」が選ばれていません" });
				}
				else if (!library_.FindEmitter(entry.emitterName)) {
					issues.push_back({ AssetKind::Emitter, name, "サブエミッタの Emitter が見つかりません: " + entry.emitterName });
				}
			}
		}
		const std::string& texture = emitter->emitterSettings.textureFilePath;
		if (!texture.empty() && !fs::exists(texture, ec)) {
			issues.push_back({ AssetKind::Emitter, name, "テクスチャが見つかりません: " + texture });
		}
	}
	return issues;
}

std::vector<std::string> ParticleEditor::EmittersUsingAsSub(const std::string& emitterName) const
{
	std::vector<std::string> result;
	for (const std::string& name : library_.GetEmitterNames()) {
		const auto emitter = library_.FindEmitter(name);
		if (!emitter->subEmitters.enabled) { continue; }
		for (const SubEmitterEntry& entry : emitter->subEmitters.entries) {
			if (entry.emitterName == emitterName) {
				result.push_back(name);
				break;
			}
		}
	}
	return result;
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

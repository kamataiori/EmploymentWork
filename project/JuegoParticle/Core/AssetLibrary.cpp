#include "AssetLibrary.h"
#include "Serialization.h"

#include <fstream>
#include <iterator>
#include <system_error>

namespace jparticle {

namespace fs = std::filesystem;

namespace {

const char* const kJsonExtension = ".json";

bool ReadTextFile(const fs::path& path, std::string& out)
{
	std::ifstream ifs(path, std::ios::binary);
	if (!ifs) { return false; }
	out.assign(std::istreambuf_iterator<char>(ifs), std::istreambuf_iterator<char>());
	return true;
}

bool WriteTextFile(const fs::path& path, const std::string& text)
{
	std::error_code ec;
	if (path.has_parent_path()) {
		fs::create_directories(path.parent_path(), ec);
	}
	std::ofstream ofs(path, std::ios::binary | std::ios::trunc);
	if (!ofs) { return false; }
	ofs << text;
	return static_cast<bool>(ofs);
}

// ファイルを識別するキー（"a/./b.json" と "a/b.json" を同じに扱う）
std::string StampKey(const fs::path& path)
{
	return path.lexically_normal().generic_string();
}

// ディレクトリ内の *.json を列挙する
std::vector<fs::path> ListJsonFiles(const fs::path& directory)
{
	std::vector<fs::path> files;
	std::error_code ec;
	if (!fs::is_directory(directory, ec)) { return files; }
	for (const fs::directory_entry& entry : fs::directory_iterator(directory, ec)) {
		if (entry.is_regular_file() && entry.path().extension() == kJsonExtension) {
			files.push_back(entry.path());
		}
	}
	return files;
}

// map に同名があれば中身を書き換え、無ければ新規作成する
template <class Asset>
Asset& Upsert(std::map<std::string, std::shared_ptr<Asset>>& map, const Asset& asset)
{
	auto it = map.find(asset.name);
	if (it != map.end()) {
		*it->second = asset;
		return *it->second;
	}
	auto ptr = std::make_shared<Asset>(asset);
	Asset& ref = *ptr;
	map.emplace(asset.name, std::move(ptr));
	return ref;
}

template <class Asset>
std::vector<std::string> KeysOf(const std::map<std::string, std::shared_ptr<Asset>>& map)
{
	std::vector<std::string> names;
	names.reserve(map.size());
	for (const auto& kv : map) { names.push_back(kv.first); }
	return names;
}

template <class Asset>
bool RenameKey(std::map<std::string, std::shared_ptr<Asset>>& map,
	const std::string& oldName, const std::string& newName)
{
	if (oldName.empty() || newName.empty() || oldName == newName) { return false; }
	if (map.count(newName) != 0) { return false; }
	auto node = map.extract(oldName);
	if (node.empty()) { return false; }
	node.key() = newName;
	node.mapped()->name = newName;
	map.insert(std::move(node));
	return true;
}

} // namespace

AssetLibrary::AssetLibrary(AssetPaths paths)
	: paths_(std::move(paths))
{
}

void AssetLibrary::Log(const std::string& message) const
{
	if (logHandler_) { logHandler_(message); }
}

// ===============================================
// 読込（一括）
// ===============================================
std::optional<std::string> AssetLibrary::LoadEmitterFile(const fs::path& path, const std::string& fallbackName)
{
	std::string text;
	if (!ReadTextFile(path, text)) {
		Log("[jparticle] failed to open: " + path.string());
		return std::nullopt;
	}
	EmitterAsset asset;
	std::string error;
	if (!DeserializeEmitter(text, asset, &error)) {
		Log("[jparticle] failed to parse emitter: " + path.string() + " : " + error);
		return std::nullopt;
	}
	// JSON 内に名前が無ければファイル名を使う
	if (asset.name.empty()) { asset.name = fallbackName; }
	Upsert(emitters_, asset);
	return asset.name;
}

std::optional<std::string> AssetLibrary::LoadSystemFile(const fs::path& path, const std::string& fallbackName)
{
	std::string text;
	if (!ReadTextFile(path, text)) {
		Log("[jparticle] failed to open: " + path.string());
		return std::nullopt;
	}
	SystemAsset asset;
	std::string error;
	if (!DeserializeSystem(text, asset, &error)) {
		Log("[jparticle] failed to parse system: " + path.string() + " : " + error);
		return std::nullopt;
	}
	if (asset.name.empty()) { asset.name = fallbackName; }
	Upsert(systems_, asset);
	return asset.name;
}

void AssetLibrary::RecordStamp(const fs::path& path) const
{
	std::error_code ec;
	const fs::file_time_type stamp = fs::last_write_time(path, ec);
	if (!ec) { fileStamps_[StampKey(path)] = stamp; }
}

size_t AssetLibrary::LoadAllEmitters()
{
	size_t loaded = 0;
	for (const fs::path& path : ListJsonFiles(paths_.emitterDirectory)) {
		if (LoadEmitterFile(path, path.stem().string())) {
			RecordStamp(path);
			++loaded;
		}
	}
	return loaded;
}

size_t AssetLibrary::LoadAllSystems()
{
	size_t loaded = 0;
	for (const fs::path& path : ListJsonFiles(paths_.systemDirectory)) {
		if (LoadSystemFile(path, path.stem().string())) {
			RecordStamp(path);
			++loaded;
		}
	}
	return loaded;
}

AssetLibrary::ReloadReport AssetLibrary::ReloadModified()
{
	ReloadReport report;
	auto scan = [&](const fs::path& directory, bool isEmitter) {
		for (const fs::path& path : ListJsonFiles(directory)) {
			std::error_code ec;
			const fs::file_time_type stamp = fs::last_write_time(path, ec);
			if (ec) { continue; }
			const std::string key = StampKey(path);

			auto loaded = fileStamps_.find(key);
			if (loaded != fileStamps_.end() && loaded->second == stamp) { continue; } // 変わっていない
			auto failed = failedStamps_.find(key);
			if (failed != failedStamps_.end() && failed->second == stamp) { continue; } // 失敗済みの同じ版

			const std::optional<std::string> name = isEmitter
				? LoadEmitterFile(path, path.stem().string())
				: LoadSystemFile(path, path.stem().string());
			if (name) {
				fileStamps_[key] = stamp;
				failedStamps_.erase(key);
				(isEmitter ? report.emitters : report.systems).push_back(*name);
			}
			else {
				// 書き込み途中などで読めなかった。前の内容のまま使い、ファイルが更新されたら再挑戦する
				failedStamps_[key] = stamp;
				++report.failed;
			}
		}
	};
	scan(paths_.emitterDirectory, true);
	scan(paths_.systemDirectory, false);
	return report;
}

void AssetLibrary::LoadAll()
{
	LoadAllEmitters();
	LoadAllSystems();
}

// ===============================================
// 読込/保存（1件）
// ===============================================
bool AssetLibrary::LoadEmitter(const std::string& name)
{
	const fs::path path = EmitterPath(name);
	if (!LoadEmitterFile(path, name)) { return false; }
	RecordStamp(path);
	return true;
}

bool AssetLibrary::LoadSystem(const std::string& name)
{
	const fs::path path = SystemPath(name);
	if (!LoadSystemFile(path, name)) { return false; }
	RecordStamp(path);
	return true;
}

bool AssetLibrary::SaveEmitter(const std::string& name) const
{
	auto it = emitters_.find(name);
	if (it == emitters_.end()) {
		Log("[jparticle] save failed, emitter not found: " + name);
		return false;
	}
	const fs::path path = EmitterPath(name);
	if (!WriteTextFile(path, SerializeEmitter(*it->second))) {
		Log("[jparticle] failed to write: " + path.string());
		return false;
	}
	RecordStamp(path); // 自分で書いた版はホットリロードで読み直さない
	return true;
}

bool AssetLibrary::SaveSystem(const std::string& name) const
{
	auto it = systems_.find(name);
	if (it == systems_.end()) {
		Log("[jparticle] save failed, system not found: " + name);
		return false;
	}
	const fs::path path = SystemPath(name);
	if (!WriteTextFile(path, SerializeSystem(*it->second))) {
		Log("[jparticle] failed to write: " + path.string());
		return false;
	}
	RecordStamp(path); // 自分で書いた版はホットリロードで読み直さない
	return true;
}

// ===============================================
// 登録・削除・名前変更
// ===============================================
EmitterAsset& AssetLibrary::AddEmitter(const EmitterAsset& asset)
{
	return Upsert(emitters_, asset);
}

SystemAsset& AssetLibrary::AddSystem(const SystemAsset& asset)
{
	return Upsert(systems_, asset);
}

bool AssetLibrary::RemoveEmitter(const std::string& name)
{
	return emitters_.erase(name) != 0;
}

bool AssetLibrary::RemoveSystem(const std::string& name)
{
	return systems_.erase(name) != 0;
}

bool AssetLibrary::RenameEmitter(const std::string& oldName, const std::string& newName)
{
	if (!RenameKey(emitters_, oldName, newName)) {
		Log("[jparticle] rename emitter failed: " + oldName + " -> " + newName);
		return false;
	}
	// System 内の参照も追従させる
	for (auto& kv : systems_) {
		for (EmitterSlot& slot : kv.second->emitters) {
			if (slot.emitterName == oldName) { slot.emitterName = newName; }
		}
	}
	// サブエミッタとしての参照も
	for (auto& kv : emitters_) {
		for (SubEmitterEntry& entry : kv.second->subEmitters.entries) {
			if (entry.emitterName == oldName) { entry.emitterName = newName; }
		}
	}
	return true;
}

bool AssetLibrary::RenameSystem(const std::string& oldName, const std::string& newName)
{
	if (!RenameKey(systems_, oldName, newName)) {
		Log("[jparticle] rename system failed: " + oldName + " -> " + newName);
		return false;
	}
	return true;
}

// ===============================================
// 検索・一覧
// ===============================================
std::shared_ptr<const EmitterAsset> AssetLibrary::FindEmitter(const std::string& name) const
{
	auto it = emitters_.find(name);
	return it != emitters_.end() ? it->second : nullptr;
}

std::shared_ptr<const SystemAsset> AssetLibrary::FindSystem(const std::string& name) const
{
	auto it = systems_.find(name);
	return it != systems_.end() ? it->second : nullptr;
}

EmitterAsset* AssetLibrary::FindEmitterMutable(const std::string& name)
{
	auto it = emitters_.find(name);
	return it != emitters_.end() ? it->second.get() : nullptr;
}

SystemAsset* AssetLibrary::FindSystemMutable(const std::string& name)
{
	auto it = systems_.find(name);
	return it != systems_.end() ? it->second.get() : nullptr;
}

std::vector<std::string> AssetLibrary::GetEmitterNames() const
{
	return KeysOf(emitters_);
}

std::vector<std::string> AssetLibrary::GetSystemNames() const
{
	return KeysOf(systems_);
}

fs::path AssetLibrary::EmitterPath(const std::string& name) const
{
	return paths_.emitterDirectory / (name + kJsonExtension);
}

fs::path AssetLibrary::SystemPath(const std::string& name) const
{
	return paths_.systemDirectory / (name + kJsonExtension);
}

} // namespace jparticle

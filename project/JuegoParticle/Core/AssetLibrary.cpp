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
size_t AssetLibrary::LoadAllEmitters()
{
	size_t loaded = 0;
	for (const fs::path& path : ListJsonFiles(paths_.emitterDirectory)) {
		std::string text;
		if (!ReadTextFile(path, text)) {
			Log("[jparticle] failed to open: " + path.string());
			continue;
		}
		EmitterAsset asset;
		std::string error;
		if (!DeserializeEmitter(text, asset, &error)) {
			Log("[jparticle] failed to parse emitter: " + path.string() + " : " + error);
			continue;
		}
		// JSON 内に名前が無ければファイル名を使う
		if (asset.name.empty()) { asset.name = path.stem().string(); }
		Upsert(emitters_, asset);
		++loaded;
	}
	return loaded;
}

size_t AssetLibrary::LoadAllSystems()
{
	size_t loaded = 0;
	for (const fs::path& path : ListJsonFiles(paths_.systemDirectory)) {
		std::string text;
		if (!ReadTextFile(path, text)) {
			Log("[jparticle] failed to open: " + path.string());
			continue;
		}
		SystemAsset asset;
		std::string error;
		if (!DeserializeSystem(text, asset, &error)) {
			Log("[jparticle] failed to parse system: " + path.string() + " : " + error);
			continue;
		}
		if (asset.name.empty()) { asset.name = path.stem().string(); }
		Upsert(systems_, asset);
		++loaded;
	}
	return loaded;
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
	std::string text;
	if (!ReadTextFile(path, text)) {
		Log("[jparticle] emitter file not found: " + path.string());
		return false;
	}
	EmitterAsset asset;
	std::string error;
	if (!DeserializeEmitter(text, asset, &error)) {
		Log("[jparticle] failed to parse emitter: " + path.string() + " : " + error);
		return false;
	}
	if (asset.name.empty()) { asset.name = name; }
	Upsert(emitters_, asset);
	return true;
}

bool AssetLibrary::LoadSystem(const std::string& name)
{
	const fs::path path = SystemPath(name);
	std::string text;
	if (!ReadTextFile(path, text)) {
		Log("[jparticle] system file not found: " + path.string());
		return false;
	}
	SystemAsset asset;
	std::string error;
	if (!DeserializeSystem(text, asset, &error)) {
		Log("[jparticle] failed to parse system: " + path.string() + " : " + error);
		return false;
	}
	if (asset.name.empty()) { asset.name = name; }
	Upsert(systems_, asset);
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

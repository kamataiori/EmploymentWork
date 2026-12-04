#pragma once
#include "EmitterAsset.h"
#include "SystemAsset.h"

#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace jparticle {

// アセットの置き場所。ホスト（ゲーム / エディタ / 他エンジン）が指定する
struct AssetPaths {
	std::filesystem::path emitterDirectory = "Resources/Particle";
	std::filesystem::path systemDirectory = "Resources/ParticleSystem";
};

// ログ出力先。未設定なら何も出さない
using LogHandler = std::function<void(const std::string&)>;

// ===============================================
// AssetLibrary
// EmitterAsset / SystemAsset の保有・検索・JSON 保存/読込を担当。
// 旧 ParticlePresetLibrary と ParticleSystemManager の「設定」部分を統合したもの。
//
// アセットは shared_ptr で保有し、インスタンスと共有する。
// 上書き（Add / Load）時は同じオブジェクトの中身を書き換えるので、
// 再生中のインスタンスにもそのまま反映される。
// ===============================================
class AssetLibrary {
public:
	explicit AssetLibrary(AssetPaths paths = {});

	// ----- 設定 -----
	void SetPaths(const AssetPaths& paths) { paths_ = paths; }
	const AssetPaths& GetPaths() const { return paths_; }
	void SetLogHandler(LogHandler handler) { logHandler_ = std::move(handler); }
	void Log(const std::string& message) const;

	// ----- 読込（ディレクトリ一括） -----
	// 読み込めた件数を返す。既存の同名アセットは上書きされる
	size_t LoadAllEmitters();
	size_t LoadAllSystems();
	void LoadAll();

	// ----- 読込/保存（1件） -----
	// name.json を読む / 書く
	bool LoadEmitter(const std::string& name);
	bool LoadSystem(const std::string& name);
	bool SaveEmitter(const std::string& name) const;
	bool SaveSystem(const std::string& name) const;

	// ----- 登録・削除 -----
	// 同名があれば中身を上書きする（共有中のインスタンスにも反映）
	EmitterAsset& AddEmitter(const EmitterAsset& asset);
	SystemAsset& AddSystem(const SystemAsset& asset);
	bool RemoveEmitter(const std::string& name);
	bool RemoveSystem(const std::string& name);

	// エミッタ名変更。System 内の参照名も合わせて書き換える
	bool RenameEmitter(const std::string& oldName, const std::string& newName);
	bool RenameSystem(const std::string& oldName, const std::string& newName);

	// ----- 検索 -----
	std::shared_ptr<const EmitterAsset> FindEmitter(const std::string& name) const;
	std::shared_ptr<const SystemAsset> FindSystem(const std::string& name) const;
	// 編集用（エディタ向け）
	EmitterAsset* FindEmitterMutable(const std::string& name);
	SystemAsset* FindSystemMutable(const std::string& name);

	// ----- 一覧（名前順） -----
	std::vector<std::string> GetEmitterNames() const;
	std::vector<std::string> GetSystemNames() const;

	// ----- 保存先ファイルのパス（name.json） -----
	std::filesystem::path EmitterPath(const std::string& name) const;
	std::filesystem::path SystemPath(const std::string& name) const;

private:
	AssetPaths paths_;
	LogHandler logHandler_;

	// 名前順で列挙できるよう std::map を使う
	std::map<std::string, std::shared_ptr<EmitterAsset>> emitters_;
	std::map<std::string, std::shared_ptr<SystemAsset>> systems_;
};

} // namespace jparticle

#pragma once
#include "EmitterAsset.h"
#include "SystemAsset.h"

#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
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

	// ----- ホットリロード -----
	struct ReloadReport {
		std::vector<std::string> emitters; // 読み直した（または新しく増えた）エミッタ名
		std::vector<std::string> systems;  // 同じく System 名
		size_t failed = 0;                 // 読めなかったファイル数（前の内容のまま使い続ける）
		bool Empty() const { return emitters.empty() && systems.empty() && failed == 0; }
	};
	// 前回読んだ時から更新された / 新しく増えた JSON だけ読み直す。
	// 既存のアセットは同じオブジェクトの中身を書き換えるので、再生中のインスタンスにも即反映される。
	// 読めなかったファイル（書き込み途中など）は前の内容のまま残し、ファイルが更新されたら再挑戦する。
	// ファイルが消えてもメモリ上のアセットは残す（再生中のものを壊さないため）。
	ReloadReport ReloadModified();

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

	// エミッタ名変更。System 内の参照名と、他のエミッタのサブエミッタ参照も合わせて書き換える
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
	// 1ファイル読込。成功したら読み込んだアセット名を返す（JSON に名前が無ければ fallbackName）
	std::optional<std::string> LoadEmitterFile(const std::filesystem::path& path, const std::string& fallbackName);
	std::optional<std::string> LoadSystemFile(const std::filesystem::path& path, const std::string& fallbackName);
	// ファイルの更新時刻を「読んだ版」として記録する
	void RecordStamp(const std::filesystem::path& path) const;

	AssetPaths paths_;
	LogHandler logHandler_;

	// ホットリロード用：ファイル → 最後に読んだ（または書いた）時点の更新時刻
	mutable std::map<std::string, std::filesystem::file_time_type> fileStamps_;
	// 読み込みに失敗した版（同じ版を何度も読み直してログを溢れさせないため）
	std::map<std::string, std::filesystem::file_time_type> failedStamps_;

	// 名前順で列挙できるよう std::map を使う
	std::map<std::string, std::shared_ptr<EmitterAsset>> emitters_;
	std::map<std::string, std::shared_ptr<SystemAsset>> systems_;
};

} // namespace jparticle

#pragma once
#include "IEditorHost.h"
#include "EditorCamera.h"
#include "CurveEditor.h"
#include "../Core/AssetLibrary.h"
#include "../Core/ParticleWorld.h"

#include "imgui.h"

#include <map>
#include <memory>
#include <string>
#include <vector>

namespace jparticle::editor {

struct EditorConfig {
	AssetPaths assetPaths;
	// テクスチャ選択リストに出すフォルダ（保存されるパスは "<このフォルダ>/<ファイル名>"）
	std::string textureDirectory = "Resources/ParticleTexture";
};

// ===============================================
// ParticleEditor
// Niagara 風のパーティクルエディタ本体（ImGui）。シーンにもエンジンにも依存しない。
//
// ホストの毎フレームの流れ：
//   editor.Update(dt);
//   ホストのカメラに editor.GetCameraTransform() を反映
//   editor.GetPreviewWorld() をホストのレンダラで描画
//   editor.DrawUI(pos, size);   // ImGui フレーム内で
// ===============================================
class ParticleEditor {
public:
	ParticleEditor(IEditorHost& host, EditorConfig config = {});
	~ParticleEditor();

	ParticleEditor(const ParticleEditor&) = delete;
	ParticleEditor& operator=(const ParticleEditor&) = delete;

	void Update(float dt);

	// エディタ全体を (pos, size) の矩形に描く
	void DrawUI(const ImVec2& pos, const ImVec2& size);

	// ----- ホスト向け -----
	const ParticleWorld& GetPreviewWorld() const { return *world_; }
	Transform GetCameraTransform() const { return camera_.ToTransform(); }
	const EditorCamera& GetCamera() const { return camera_; }
	AssetLibrary& GetLibrary() { return library_; }

	// 未保存の変更があるか（終了確認用）
	bool HasUnsavedChanges() const;

	// ホストから開く（起動引数で指定された / ゲームから「このエフェクトを編集」など）
	// 見つからなければ false
	bool OpenSystem(const std::string& name);
	bool OpenEmitter(const std::string& name);

	// 未保存のアセットをすべて保存する（終了時の確認などから呼ぶ）
	void SaveAll();

private:
	// 自動テストから内部操作（保存・名前変更など）を直接呼ぶための窓口。製品コードでは使わない
	friend class ParticleEditorTestAccess;

	// 何を開いて / 選んでいるか
	enum class AssetKind { None, System, Emitter };

	// エミッタのモジュール（カードの行と Inspector の切り替えに使う）
	enum class Module {
		Settings,       // Emitter Settings（形状・ブレンド・テクスチャ）
		EmitterSpawn,
		ParticleSpawn,
		ParticleUpdate,
		Render,
		Count,
	};

	enum class BottomTab { Preview, Timeline, Curve };

	// 編集中のカーブ
	struct CurveTarget {
		std::string emitterName;
		enum class Kind { None, Scale, ColorIntensity, GradientTime } kind = Kind::None;
	};

	// ----- パネル -----
	void DrawBrowserPanel(const ImVec2& pos, const ImVec2& size);
	void DrawViewportPanel(const ImVec2& pos, const ImVec2& size);
	void DrawOverviewPanel(const ImVec2& pos, const ImVec2& size);
	void DrawInspectorPanel(const ImVec2& pos, const ImVec2& size);
	void DrawBottomPanel(const ImVec2& pos, const ImVec2& size);
	void DrawSplitters(const ImVec2& pos, const ImVec2& size);
	void DrawStatusAndPopups();

	// ----- Inspector の中身 -----
	void DrawSystemInspector(SystemAsset& system);
	void DrawEmitterInspector(EmitterAsset& emitter);
	bool DrawModuleSettings(EmitterAsset& emitter);
	bool DrawModuleEmitterSpawn(EmitterAsset& emitter);
	bool DrawModuleParticleSpawn(EmitterAsset& emitter);
	bool DrawModuleParticleUpdate(EmitterAsset& emitter);
	bool DrawModuleRender(EmitterAsset& emitter);
	bool DrawTextureCombo(EmitterAsset& emitter);
	void DrawTimeline(const SystemAsset& system);
	void DrawPreviewSettings();
	void DrawCurveTab();

	// ----- 操作 -----
	void Open(AssetKind kind, const std::string& name);
	void SelectEmitter(const std::string& name, Module module);
	void RestartPreview();
	void CreateEmitter();
	void CreateSystem();
	void DuplicateEmitter(const std::string& name);
	bool RenameEmitter(const std::string& oldName, const std::string& newName);
	bool RenameSystem(const std::string& oldName, const std::string& newName);
	void DeleteEmitter(const std::string& name);
	void DeleteSystem(const std::string& name);
	bool SaveEmitter(const std::string& name);
	bool SaveSystem(const std::string& name);
	void ReloadAll();
	void OpenCurve(const std::string& emitterName, CurveTarget::Kind kind);
	Curve1D* FindCurveTarget();

	// ----- 未保存チェック -----
	void TakeSnapshot(AssetKind kind, const std::string& name);
	void ForgetSnapshot(AssetKind kind, const std::string& name);
	bool IsDirty(AssetKind kind, const std::string& name) const;
	void RefreshDirtyCache();

	std::string MakeUniqueEmitterName(const std::string& base) const;
	std::string MakeUniqueSystemName(const std::string& base) const;
	std::vector<std::string> SystemsUsingEmitter(const std::string& emitterName) const;
	void RefreshTextureList();
	void SetStatus(const std::string& message);

	IEditorHost& host_;
	EditorConfig config_;
	AssetLibrary library_;
	std::unique_ptr<ParticleWorld> world_;
	EditorCamera camera_;
	CurveEditor curveEditor_;

	// ----- 開いているもの / 選択 -----
	AssetKind openedKind_ = AssetKind::None;
	std::string openedName_;
	AssetKind selectedKind_ = AssetKind::None;
	std::string selectedName_;
	Module selectedModule_ = Module::Settings;
	CurveTarget curveTarget_;
	BottomTab requestedTab_ = BottomTab::Preview;
	bool tabRequestPending_ = false;

	// ----- プレビュー再生 -----
	EffectHandle previewHandle_;
	Transform previewTransform_{};
	bool autoReplay_ = true;
	float replayDelay_ = 0.5f;
	float replayTimer_ = 0.0f;
	bool previewPaused_ = false;
	float previewSpeed_ = 1.0f;
	bool pendingRestart_ = false;      // System 設定の変更後、編集が終わったら再生し直す
	size_t previewParticleCount_ = 0;

	// ----- 未保存チェック用（"E:name" / "S:name" → 保存時の JSON） -----
	std::map<std::string, std::string> savedSnapshots_;
	std::map<std::string, bool> dirtyCache_;
	float dirtyRefreshTimer_ = 0.0f;

	// ----- 入力欄・ポップアップ -----
	char browserFilter_[64] = {};
	char renameBuffer_[128] = {};
	std::string renameTargetName_;
	std::string pendingDeleteName_;
	AssetKind pendingDeleteKind_ = AssetKind::None;
	bool requestReloadConfirm_ = false;
	std::string statusMessage_;
	float statusTimer_ = 0.0f;

	std::vector<std::string> textureFiles_;

	// ----- レイアウト比率（スプリッタで変わる） -----
	float browserRatio_ = 0.16f;     // 全幅に対する左（ブラウザ）の幅
	float inspectorRatio_ = 0.26f;   // 全幅に対する右（インスペクタ）の幅
	float viewportRatio_ = 0.62f;    // 中央列の上（ビューポート）の高さ
	float bottomRatio_ = 0.30f;      // 全高に対する下パネルの高さ
	int draggingSplitter_ = -1;
};

} // namespace jparticle::editor

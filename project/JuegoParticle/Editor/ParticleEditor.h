#pragma once
#include "IEditorHost.h"
#include "EditorCamera.h"
#include "CurveEditor.h"
#include "EmitterTemplates.h"
#include "EmitterFeatures.h"
#include "../Core/AssetLibrary.h"
#include "../Core/ParticleWorld.h"

#include "imgui.h"

#include <map>
#include <memory>
#include <set>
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
// Niagara 風（System / Emitter / Module）のパーティクルエディタ本体（ImGui）。
// シーンにもエンジンにも依存しない。
//
// 画面構成：
//   左   … エフェクト（System）の木と、素材（Emitter 単体）の一覧
//   中央 … ビューポート（上）とタイムライン（下：Emitter の一覧・表示切り替え・再生操作）
//   右   … 選んだものの設定。Emitter はモジュールを縦に並べて全部見せる（要約つき）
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

	// GPU で計算している粒の数（ホストのレンダラから毎フレーム渡す。表示用）
	void SetGpuParticleCount(uint32_t count) { gpuParticleCount_ = count; }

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

	enum class AssetKind { None, System, Emitter };

	// Undo の1単位（1回の編集で変わったアセットの前後）
	struct AssetChange {
		AssetKind kind = AssetKind::None;
		std::string name;
		std::string before;
		std::string after;
	};
	using UndoEntry = std::vector<AssetChange>;

	// ----- パネル（ParticleEditorPanels.cpp） -----
	void DrawBrowserPanel(const ImVec2& pos, const ImVec2& size);
	void DrawTimelinePanel(const ImVec2& pos, const ImVec2& size);
	void DrawInspectorPanel(const ImVec2& pos, const ImVec2& size);
	void DrawSystemInspector(SystemAsset& system);
	void DrawEmitterInspector(EmitterAsset& emitter);
	void DrawSlotTiming(EmitterSlot& slot);
	void DrawHints(const EmitterAsset& emitter);
	bool DrawSimTarget(EmitterAsset& emitter);
	bool DrawSectionSpawn(EmitterAsset& emitter);
	bool DrawSectionInitial(EmitterAsset& emitter);
	bool DrawSectionMotion(EmitterAsset& emitter);
	bool DrawSectionLook(EmitterAsset& emitter);
	bool DrawSectionLifetime(EmitterAsset& emitter);
	bool DrawFeatures(ModuleSection section, EmitterAsset& emitter);  // 付いている追加機能と「+ 機能を追加」
	bool DrawFeatureBody(Feature feature, EmitterAsset& emitter);
	void OnFeatureAdded(Feature feature);  // 付けた直後にプレビュー側で合わせること（エミッタを動かす等）
	bool DrawCurveField(const char* label, EmitterAsset& emitter, Curve1D& curve, const char* key, const CurveEditor::Range& range);
	bool DrawTextureCombo(EmitterAsset& emitter);
	void DrawTemplatePicker(const char* popupId, bool addToOpenedSystem);
	void DrawNewEffectPopup();

	// ----- 画面全体（ParticleEditor.cpp） -----
	void DrawViewportPanel(const ImVec2& pos, const ImVec2& size);
	void DrawSplitters(const ImVec2& pos, const ImVec2& size);
	void DrawStatusAndPopups();
	void DrawPreviewSettingsPopup();
	void DrawIssuesPopup();
	void HandleShortcuts();
	// プレビューで届いた「ゲームに知らせる」のできごとを、ビューポートに少しの間出す
	void CollectPreviewNotices();

	// ----- 開く・選ぶ・プレビュー -----
	void Open(AssetKind kind, const std::string& name);
	void SelectSystemRoot();
	void SelectSlot(int slotIndex);
	void RestartPreview();
	Transform CurrentPreviewTransform() const;  // 「エミッタを動かす」を反映した発生位置
	// ビューポートにエミッタの正面（+Z）と上（+Y）の矢印を描く（ゲームでどちらへ出るかの目安）
	void DrawEmitterAxes(ImDrawList* dl, const ImVec2& imageMin, const ImVec2& imageMax) const;
	void ApplyEmitterVisibility();
	bool IsEmitterShown(const std::string& emitterName) const;

	// ----- アセット操作（ParticleEditorAssets.cpp） -----
	void CreateEmitter();                   // 白紙（シンプル）のエミッタを単体で作る
	void CreateSystem();                    // 空の System を作る
	// 戻り値は本体の Emitter 名。slotEmitters には System にも並べる補助 Emitter の名前を入れる
	std::string CreateEmitterFromTemplate(size_t templateIndex, const std::string& baseName,
		std::vector<std::string>* slotEmitters = nullptr);
	void CreateEffectFromTemplate(const std::string& systemName, size_t templateIndex);
	void AddEmitterToOpenedSystem(const std::string& emitterName);
	void DuplicateEmitter(const std::string& name);
	bool RenameEmitter(const std::string& oldName, const std::string& newName);
	bool RenameSystem(const std::string& oldName, const std::string& newName);
	void DeleteEmitter(const std::string& name);
	void DeleteSystem(const std::string& name);
	bool SaveEmitter(const std::string& name);
	bool SaveSystem(const std::string& name);
	void ReloadAll();

	// ----- 未保存チェック（ParticleEditorAssets.cpp） -----
	void TakeSnapshot(AssetKind kind, const std::string& name);
	void ForgetSnapshot(AssetKind kind, const std::string& name);
	bool IsDirty(AssetKind kind, const std::string& name) const;
	void RefreshDirtyCache();

	// ----- Undo / Redo（ParticleEditor.cpp） -----
	void TrackUndo();          // 編集が確定したら（操作中でなければ）差分を記録する
	void Undo();
	void Redo();
	void ResetUndoBaseline();  // 名前変更・削除・再読み込みなどの後に、差分の基準を取り直す
	std::string Serialize(AssetKind kind, const std::string& name) const;
	void Restore(AssetKind kind, const std::string& name, const std::string& text);

	// ----- 問題チェック（ParticleEditorAssets.cpp） -----
	// 壊れた参照（無い Emitter を使っている System・サブエミッタ）や見つからないテクスチャ
	struct AssetIssue {
		AssetKind kind = AssetKind::None;
		std::string name;    // 問題のあるアセット（クリックで開く）
		std::string message;
	};
	std::vector<AssetIssue> FindAssetIssues() const;

	// ----- 補助 -----
	SystemAsset* OpenedSystem();
	EmitterSlot* SelectedSlot();
	std::string MakeUniqueEmitterName(const std::string& base) const;
	std::string MakeUniqueSystemName(const std::string& base) const;
	std::vector<std::string> SystemsUsingEmitter(const std::string& emitterName) const;
	std::vector<std::string> EmittersUsingAsSub(const std::string& emitterName) const;  // サブエミッタとして使っている Emitter
	// roots から使われている Emitter（スロット・サブエミッタの先）のうち、まだファイルが無いものを保存する。
	// includeRoots = false なら roots 自身は保存しない。保存した件数を返す
	int SaveUnsavedDependencies(const std::vector<std::string>& roots, bool includeRoots = false);
	static std::string DependencySuffix(int savedCount);
	void RefreshTextureList();
	void SetStatus(const std::string& message);

	IEditorHost& host_;
	EditorConfig config_;
	AssetLibrary library_;
	std::unique_ptr<ParticleWorld> world_;
	EditorCamera camera_;
	CurveEditor curveEditor_;
	std::vector<EmitterTemplate> templates_;

	// ----- 開いているもの / 選択 -----
	AssetKind openedKind_ = AssetKind::None;  // System を開いているか、Emitter を単体で開いているか
	std::string openedName_;
	AssetKind selectedKind_ = AssetKind::None; // 右に出しているもの
	std::string selectedName_;
	int selectedSlot_ = -1;                    // System 内の何番目の Emitter か（-1 = System 外 / System 本体）
	std::string expandedCurve_;                // 右で大きく開いているカーブ（"<emitter>|<種類>"）

	// ----- タイムラインの表示切り替え（エミッタ名単位） -----
	std::set<std::string> hiddenEmitters_;
	std::string soloEmitter_;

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
	uint32_t gpuParticleCount_ = 0;
	bool previewHasGpu_ = false; // プレビューに GPU で計算するエミッタがあるか
	// エミッタを円を描いて動かす（移動距離ごとの発生・ついていく設定の確認用。保存しない）
	bool previewMove_ = false;
	bool showEmitterAxes_ = true;      // ビューポートにエミッタの向きの矢印を出す（保存しない）
	float previewMoveRadius_ = 2.0f;   // m
	float previewMoveSpeed_ = 0.5f;    // 周/秒
	float previewMoveAngle_ = 0.0f;    // ラジアン
	// ゲームからの上書き値のお試し（保存しない）
	EffectParams previewParams_;
	struct PreviewNotice {
		std::string text;
		float timer = 0.0f; // 残り表示時間（秒）
	};
	std::vector<PreviewNotice> previewNotices_;

	// ----- 未保存チェック用（"E:name" / "S:name" → 保存時の JSON） -----
	std::map<std::string, std::string> savedSnapshots_;
	std::map<std::string, bool> dirtyCache_;
	float dirtyRefreshTimer_ = 0.0f;
	size_t issueCount_ = 0;            // 問題チェックの件数（未保存チェックと同じ間隔で数え直す）
	bool requestIssues_ = false;

	// ----- Undo / Redo -----
	std::vector<UndoEntry> undoStack_;
	std::vector<UndoEntry> redoStack_;
	std::map<std::string, std::string> undoBaseline_; // 最後に確定した状態（"E:name" / "S:name" → JSON）

	// ----- 入力欄・ポップアップ -----
	char browserFilter_[64] = {};
	char renameBuffer_[128] = {};
	std::string renameTargetName_;
	char newEffectName_[128] = {};
	int newEffectTemplate_ = 0;
	bool requestNewEffect_ = false;
	std::string pendingDeleteName_;
	AssetKind pendingDeleteKind_ = AssetKind::None;
	bool requestReloadConfirm_ = false;
	std::string statusMessage_;
	float statusTimer_ = 0.0f;

	std::vector<std::string> textureFiles_;

	// ----- レイアウト比率（スプリッタで変わる） -----
	float browserRatio_ = 0.17f;     // 全幅に対する左（ブラウザ）の幅
	float inspectorRatio_ = 0.30f;   // 全幅に対する右（インスペクタ）の幅
	float viewportRatio_ = 0.66f;    // 中央列の上（ビューポート）の高さ
	int draggingSplitter_ = -1;
};

} // namespace jparticle::editor

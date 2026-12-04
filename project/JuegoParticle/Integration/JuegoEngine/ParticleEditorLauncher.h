#pragma once
// ===============================================
// ゲーム（JuegoEngine のエディタ画面）から単体パーティクルエディタを起動する
//
// ・ParticleEditorApp.exe はゲームの exe と同じフォルダにある前提（同じ出力先にビルドされる）
// ・アセットのルートはゲームのカレントフォルダ（Resources を含むフォルダ）を渡す
// ・既に起動していれば新しく起動せず、そのウィンドウを前面に出して開くアセットだけ伝える
// ===============================================
#include <string>

namespace jparticle::juego {

struct LaunchResult {
	bool succeeded = false;
	std::string message; // 画面に出す説明
};

// openAsset が空でなければ、その System / Emitter を開いた状態にする
LaunchResult LaunchParticleEditor(const std::string& openAsset = {});

// 起動中のエディタがあるか
bool IsParticleEditorRunning();

} // namespace jparticle::juego

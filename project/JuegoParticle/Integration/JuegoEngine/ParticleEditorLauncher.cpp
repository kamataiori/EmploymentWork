#include "ParticleEditorLauncher.h"
#include "../../App/AppProtocol.h"

#include <windows.h>

#include <filesystem>
#include <system_error>

namespace jparticle::juego {

namespace fs = std::filesystem;

namespace {

const wchar_t* const kEditorExeName = L"ParticleEditorApp.exe";

std::wstring ToWide(const std::string& s)
{
	if (s.empty()) { return {}; }
	const int len = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
	std::wstring w(static_cast<size_t>(len), L'\0');
	MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), len);
	return w;
}

HWND FindEditorWindow()
{
	return FindWindowW(app::kWindowClassName, nullptr);
}

void BringToFront(HWND hwnd)
{
	if (IsIconic(hwnd)) { ShowWindow(hwnd, SW_RESTORE); }
	SetForegroundWindow(hwnd);
}

// 起動中のエディタに「このアセットを開いて」と伝える
void SendOpenRequest(HWND hwnd, const std::string& asset)
{
	COPYDATASTRUCT data{};
	data.dwData = app::kCopyDataOpenAsset;
	data.cbData = static_cast<DWORD>(asset.size());
	data.lpData = const_cast<char*>(asset.data());
	SendMessageW(hwnd, WM_COPYDATA, 0, reinterpret_cast<LPARAM>(&data));
}

} // namespace

bool IsParticleEditorRunning()
{
	return FindEditorWindow() != nullptr;
}

LaunchResult LaunchParticleEditor(const std::string& openAsset)
{
	// ----- 既に起動していれば前面に出すだけ -----
	if (HWND hwnd = FindEditorWindow()) {
		if (!openAsset.empty()) { SendOpenRequest(hwnd, openAsset); }
		BringToFront(hwnd);
		return { true, openAsset.empty() ? "Particle Editor を前面に表示しました" : "Particle Editor で開きました: " + openAsset };
	}

	// ----- exe はゲームと同じフォルダ -----
	wchar_t selfPath[MAX_PATH]{};
	GetModuleFileNameW(nullptr, selfPath, MAX_PATH);
	const fs::path exePath = fs::path(selfPath).parent_path() / kEditorExeName;
	std::error_code ec;
	if (!fs::exists(exePath, ec)) {
		return { false, "ParticleEditorApp.exe が見つかりません（ソリューションをビルドしてください）" };
	}

	// アセットのルート = ゲームのカレントフォルダ
	const fs::path root = fs::current_path(ec);

	std::wstring commandLine = L"\"" + exePath.wstring() + L"\" --root \"" + root.wstring() + L"\"";
	if (!openAsset.empty()) {
		commandLine += L" --open \"" + ToWide(openAsset) + L"\"";
	}

	STARTUPINFOW startup{};
	startup.cb = sizeof(startup);
	PROCESS_INFORMATION process{};
	// CreateProcessW はコマンドライン文字列を書き換えることがあるので書き込み可能なバッファで渡す
	std::wstring mutableCommandLine = commandLine;
	if (!CreateProcessW(exePath.c_str(), mutableCommandLine.data(), nullptr, nullptr, FALSE, 0, nullptr,
		root.c_str(), &startup, &process)) {
		return { false, "Particle Editor の起動に失敗しました (error " + std::to_string(GetLastError()) + ")" };
	}
	// 起動したら切り離す（ゲームとエディタは独立して動く）
	CloseHandle(process.hThread);
	CloseHandle(process.hProcess);
	return { true, "Particle Editor を起動しました" };
}

} // namespace jparticle::juego

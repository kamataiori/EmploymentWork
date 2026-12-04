// ===============================================
// JuegoParticle Editor（単体起動アプリ）のエントリーポイント
//
// 使い方:
//   ParticleEditorApp.exe [--root <アセットのルート>] [--open <System/Emitter 名>] [--debug]
//     --root  : Resources/Particle を含むフォルダ。省略時はカレント → exe の上位フォルダの順に探す
//     --open  : 起動時に開くアセット名
//     --debug : D3D12 デバッグレイヤーを有効にする
// ===============================================
#include "EditorApp.h"

#include <objbase.h>
#include <shellapi.h>

#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "ole32.lib")

namespace {

std::string ToUtf8(const std::wstring& w)
{
	if (w.empty()) { return {}; }
	const int len = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
	std::string s(static_cast<size_t>(len), '\0');
	WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), s.data(), len, nullptr, nullptr);
	return s;
}

jparticle::app::AppOptions ParseCommandLine()
{
	jparticle::app::AppOptions options;
#ifdef _DEBUG
	options.debugLayer = true;
#endif
	int argc = 0;
	LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
	for (int i = 1; i < argc; ++i) {
		const std::wstring arg = argv[i];
		if (arg == L"--root" && i + 1 < argc) {
			options.rootDirectory = argv[++i];
		}
		else if (arg == L"--open" && i + 1 < argc) {
			options.openAsset = ToUtf8(argv[++i]);
		}
		else if (arg == L"--debug") {
			options.debugLayer = true;
		}
	}
	LocalFree(argv);
	return options;
}

} // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, LPWSTR, int)
{
	// DirectXTex の WIC 読み込みに COM が必要
	if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) { return 1; }

	int result = 0;
	{
		jparticle::app::EditorApp app;
		result = app.Run(ParseCommandLine());
	}

	CoUninitialize();
	return result;
}

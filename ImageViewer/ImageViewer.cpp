#include "ImageViewerApp.h"
#include "Naga/Utf8Util.h"
#include <windows.h>
#include <shellapi.h>

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
	int argc = 0;
	auto args = CommandLineToArgvW(GetCommandLineW(), &argc);
	std::string initialFile;
	if (args && argc > 1) initialFile = Utf8Util::toutf8(args[1]);
	LocalFree(args);
	runImageViewer(initialFile);
	return 0;
}

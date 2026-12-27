#include <windows.h>

#include <objbase.h>
#include <shellapi.h>

#include "ui/app.h"
#include "ui/update.h"

// Encre.exe [fichier.pdf]
int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    std::wstring file = argc > 1 ? argv[1] : L"";
    LocalFree(argv);
    int code = encre::ui::Run(file);
    update::LaunchInstaller();
    CoUninitialize();
    return code;
}

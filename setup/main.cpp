// The setup for Little guy in Rocksmith 2014, and the listener that runs beside the game. One file.
//   (no words)            a window: install or uninstall
//   --add FOLDER          the same without a window      --remove FOLDER
//   --listen PID          started by the mod inside the game (listen.h)
#include <windows.h>
#include <commctrl.h>
#include <commdlg.h>
#include <shellapi.h>
#include "app/ears.h"
#include "listen.h"
#include "rocksmith.h"
#pragma comment(lib, "comctl32")
#pragma comment(lib, "comdlg32")
#pragma comment(lib, "advapi32")
#pragma comment(lib, "shell32")
#pragma comment(lib, "user32")

static const wchar_t* const kTitle = L"Little guy for Rocksmith 2014";
static void tell(const std::wstring& head, const std::wstring& text, PCWSTR icon) { TaskDialog(nullptr, nullptr, kTitle, head.c_str(), text.c_str(), TDCBF_OK_BUTTON, icon, nullptr); }

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    int n = 0; wchar_t** a = CommandLineToArgvW(GetCommandLineW(), &n); const std::wstring what = n > 2 ? a[1] : L"";
    if (what == L"--listen") { auto guy = wake(); return listen(wcstoul(a[2], nullptr, 10), *guy); }
    if (what == L"--add") return rocksmith::putIn(a[2]).empty() ? 0 : 1;
    if (what == L"--remove") return rocksmith::takeOut(a[2]).empty() ? 0 : 1;

    std::filesystem::path game = rocksmith::find();
    if (game.empty()) {
        wchar_t file[2048] = L""; OPENFILENAMEW o{sizeof o}; o.lpstrFilter = L"Rocksmith2014.exe\0Rocksmith2014.exe\0"; o.lpstrFile = file; o.nMaxFile = 2048; o.lpstrTitle = L"Select Rocksmith2014.exe"; o.Flags = OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR;
        if (!GetOpenFileNameW(&o)) return 1;
        game = std::filesystem::path(file).parent_path();
    }
    const bool in = rocksmith::installed(game); const std::wstring text = L"Game folder: " + game.wstring();
    const TASKDIALOG_BUTTON add[] = {{100, L"Install"}}, both[] = {{101, L"Uninstall\nRestores your original files."}, {100, L"Update\nInstalls this version over the one you have."}};
    TASKDIALOGCONFIG c{sizeof c}; c.dwFlags = TDF_USE_COMMAND_LINKS | TDF_ALLOW_DIALOG_CANCELLATION; c.dwCommonButtons = TDCBF_CANCEL_BUTTON; c.pszWindowTitle = kTitle; c.pszMainInstruction = in ? L"Little guy is already installed" : L"Install Little guy?";
    c.pszContent = text.c_str(); c.cButtons = in ? 2 : 1; c.pButtons = in ? both : add; int pressed = 0; if (FAILED(TaskDialogIndirect(&c, &pressed, nullptr, nullptr)) || pressed < 100) return 1;
    const auto wrong = pressed == 100 ? rocksmith::putIn(game) : rocksmith::takeOut(game);
    if (!wrong.empty()) { tell(in && pressed == 101 ? L"Uninstall failed" : L"Install failed", wrong, TD_WARNING_ICON); return 1; }
    if (pressed == 101) tell(L"Uninstalled", L"Your original files have been restored.", TD_INFORMATION_ICON);
    else if (rocksmith::hasAsio(game)) tell(L"Installed", L"Start Rocksmith and play. To change settings, open RSMods and look under Mods.", TD_INFORMATION_ICON);
    else tell(L"Installed, but RS ASIO is missing", L"Little guy gets the guitar signal from RS ASIO, and it isn't in your game folder. Get it from github.com/mdias/rs_asio.", TD_WARNING_ICON);
    return 0;
}

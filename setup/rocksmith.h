// Putting Little guy into Rocksmith 2014 and taking him out again, so that the game folder ends up exactly as it was.
// In the game folder: xinput1_3.dll (RSMods with our mod in it) and LittleGuy\ (this program, and in before\ whatever was there first).
// Next to RSMods.exe, if the player has it: mods.manifest.json, the list RSMods makes its settings window from, with Little guy in it.
#pragma once
#include <windows.h>
#include <tlhelp32.h>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <regex>
#include <string>
#include <vector>

namespace rocksmith {
namespace fs = std::filesystem;
inline const wchar_t* const kGame = L"Rocksmith2014.exe";
inline bool isGame(const fs::path& p) { std::error_code e; return !p.empty() && fs::exists(p / kGame, e); }

inline std::wstring value(HKEY root, const wchar_t* key, const wchar_t* name) {
    wchar_t s[1024]; DWORD n = sizeof s;
    return RegGetValueW(root, key, name, RRF_RT_REG_SZ | RRF_SUBKEY_WOW6432KEY, nullptr, s, &n) ? L"" : s;
}
inline std::wstring wide(const std::string& s) { std::wstring w(MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0), 0); MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), int(w.size())); return w; }

// Steam's folders first, then the games Windows remembers.
inline fs::path find() {
    std::vector<fs::path> steam;
    for (const auto& s : {value(HKEY_CURRENT_USER, L"Software\\Valve\\Steam", L"SteamPath"), value(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Valve\\Steam", L"InstallPath")}) if (!s.empty()) steam.push_back(s);
    for (size_t i = 0, n = steam.size(); i < n; ++i) {
        std::ifstream f(steam[i] / L"steamapps" / L"libraryfolders.vdf"); const std::string t{std::istreambuf_iterator<char>(f), {}}; const std::regex r("\"path\"\\s+\"([^\"]+)\"");
        for (std::sregex_iterator m(t.begin(), t.end(), r), end; m != end; ++m) { std::string p; for (char c : (*m)[1].str()) if (c != '\\' || p.empty() || p.back() != '\\') p += c; steam.push_back(wide(p)); }
    }
    for (const auto& s : steam) if (isGame(s / L"steamapps" / L"common" / L"Rocksmith2014")) return s / L"steamapps" / L"common" / L"Rocksmith2014";
    HKEY k; fs::path found;
    if (!RegOpenKeyExW(HKEY_CURRENT_USER, L"System\\GameConfigStore\\Children", 0, KEY_READ, &k)) {
        wchar_t sub[256];
        for (DWORD i = 0; found.empty() && !RegEnumKeyW(k, i, sub, 256); ++i) {
            wchar_t s[1024]; DWORD n = sizeof s;
            if (!RegGetValueW(k, sub, L"MatchedExeFullPath", RRF_RT_REG_SZ, nullptr, s, &n) && !_wcsicmp(fs::path(s).filename().c_str(), kGame) && isGame(fs::path(s).parent_path())) found = fs::path(s).parent_path();
        }
        RegCloseKey(k);
    }
    return found;
}
// Is the game open from this folder? If Windows will not say where it runs from, yes to be safe.
inline bool running(const fs::path& game) {
    HANDLE h = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0); PROCESSENTRY32W p{sizeof p}; bool yes = false;
    for (BOOL ok = Process32FirstW(h, &p); ok && !yes; ok = Process32NextW(h, &p)) {
        if (_wcsicmp(p.szExeFile, kGame)) continue;
        wchar_t s[2048]; DWORD n = 2048; HANDLE q = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, p.th32ProcessID); std::error_code e;
        yes = !q || !QueryFullProcessImageNameW(q, 0, s, &n) || fs::equivalent(fs::path(s).parent_path(), game, e) || e;
        if (q) CloseHandle(q);
    }
    CloseHandle(h); return yes;
}
// True for our DLL and for our settings list.
inline bool ours(const fs::path& dll) { std::ifstream f(dll, std::ios::binary); const std::string t{std::istreambuf_iterator<char>(f), {}}; return t.find("LittleGuyEnabled") != std::string::npos; }
inline bool installed(const fs::path& game) { return isGame(game) && ours(game / L"xinput1_3.dll"); }
inline bool hasAsio(const fs::path& game) { std::error_code e; return fs::exists(game / L"RS_ASIO.dll", e); }

inline fs::path self() { wchar_t s[2048]; GetModuleFileNameW(nullptr, s, 2048); return s; }
// What RSMods itself writes next to the game. Whatever was not there before him goes when he goes.
inline const wchar_t* const kWritten[] = {L"RSMods.ini", L"RSMods_debug.txt", L"RSMods.cache", L"imgui.ini"};

// Both return "" or what went wrong, in plain words.
inline std::wstring putIn(const fs::path& game) {
    if (!isGame(game)) return L"That isn't the Rocksmith 2014 folder.";
    if (running(game)) return L"Close Rocksmith first.";
    const HRSRC r = FindResourceW(nullptr, MAKEINTRESOURCEW(2), RT_RCDATA); if (!r) return L"The setup file is damaged. Download it again.";
    try {
        const fs::path dll = game / L"xinput1_3.dll", home = game / L"LittleGuy", before = home / L"before", fresh = home / L"new.dll";
        fs::create_directories(before);
        if (!ours(dll)) { // first time, or RSMods was updated since: remember how it was
            fs::remove(before / L"xinput1_3.dll");
            if (fs::exists(dll)) fs::copy_file(dll, before / L"xinput1_3.dll");
            std::wofstream list(before / L"was-there.txt");
            for (const wchar_t* n : kWritten) if (fs::exists(game / n)) list << n << L"\n";
            if (fs::exists(game / L"RSMods.ini")) fs::copy_file(game / L"RSMods.ini", before / L"RSMods.ini", fs::copy_options::overwrite_existing);
            if (!list) return L"Couldn't write to the game folder.";
        }
        if (const fs::path window = game / L"RSMods", list = window / L"mods.manifest.json", kept = before / L"mods.manifest.json"; fs::exists(window / L"RSMods.exe")) { // his settings in the RSMods window
            const HRSRC m = FindResourceW(nullptr, MAKEINTRESOURCEW(3), RT_RCDATA); if (!m) return L"The setup file is damaged. Download it again.";
            if (!ours(list)) { fs::remove(kept); if (fs::exists(list)) fs::copy_file(list, kept); }
            std::ofstream f(list, std::ios::binary); f.write(static_cast<const char*>(LockResource(LoadResource(nullptr, m))), SizeofResource(nullptr, m)); f.close(); if (!f) return L"Couldn't write to the RSMods folder. Is RSMods still open?";
        }
        const fs::path me = self(), there = home / L"LittleGuy.exe"; std::error_code e;
        if (!fs::equivalent(me, there, e)) fs::copy_file(me, there, fs::copy_options::overwrite_existing);
        { std::ofstream f(fresh, std::ios::binary); f.write(static_cast<const char*>(LockResource(LoadResource(nullptr, r))), SizeofResource(nullptr, r)); f.close(); if (!f) return L"Couldn't write to the game folder."; }
        if (!MoveFileExW(fresh.c_str(), dll.c_str(), MOVEFILE_REPLACE_EXISTING)) return L"Couldn't replace xinput1_3.dll. Is Rocksmith still open?";
        return L"";
    } catch (const fs::filesystem_error& e) { return e.code().value() == ERROR_ACCESS_DENIED ? L"Access denied. Right-click the setup and choose Run as administrator." : L"Something in the game folder is in use. Close Rocksmith and try again."; }
}
inline std::wstring takeOut(const fs::path& game) {
    if (!isGame(game)) return L"That isn't the Rocksmith 2014 folder.";
    if (running(game)) return L"Close Rocksmith first.";
    try {
        const fs::path dll = game / L"xinput1_3.dll", home = game / L"LittleGuy", before = home / L"before";
        if (ours(dll)) { // someone else's DLL stays
            if (fs::exists(before / L"xinput1_3.dll")) fs::copy_file(before / L"xinput1_3.dll", dll, fs::copy_options::overwrite_existing); else fs::remove(dll);
            if (fs::exists(before / L"was-there.txt")) {
                std::wifstream f(before / L"was-there.txt"); const std::wstring list{std::istreambuf_iterator<wchar_t>(f), {}};
                for (const wchar_t* n : kWritten) if (list.find(std::wstring(n) + L"\n") == std::wstring::npos) fs::remove(game / n);
            }
            if (fs::exists(before / L"RSMods.ini")) fs::copy_file(before / L"RSMods.ini", game / L"RSMods.ini", fs::copy_options::overwrite_existing);
        }
        if (const fs::path list = game / L"RSMods" / L"mods.manifest.json", kept = before / L"mods.manifest.json"; ours(list)) { if (fs::exists(kept)) fs::copy_file(kept, list, fs::copy_options::overwrite_existing); else fs::remove(list); }
        for (const wchar_t* n : {L"before\\xinput1_3.dll", L"before\\mods.manifest.json", L"before\\was-there.txt", L"before\\RSMods.ini", L"before", L"new.dll", L"matches.csv", L"tuning.txt", L"heard.wav", L"heard_start.txt"}) { std::error_code e; fs::remove(home / n, e); }
        std::error_code e; if (fs::equivalent(self(), home / L"LittleGuy.exe", e)) return L"Uninstalled. Close this window and delete the LittleGuy folder in the game folder.";
        fs::remove(home / L"LittleGuy.exe"); fs::remove(home, e); // the folder stays if something else is in it
        return L"";
    } catch (const fs::filesystem_error&) { return L"Something in the game folder is in use. Close Rocksmith and try again."; }
}
}

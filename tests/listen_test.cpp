// Stands in for the game: feeds a sound (48 kHz, mono, 32-bit floats) to the setup with --listen in real time and prints what comes back.
#include <windows.h>
#include <algorithm>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>
#include "../mod/shared.h"
#include <timeapi.h>
#pragma comment(lib, "winmm.lib")
int wmain(int, wchar_t** a) {
    std::ifstream f(a[2], std::ios::binary); const std::vector<char> d{std::istreambuf_iterator<char>(f), {}}; const float* x = reinterpret_cast<const float*>(d.data()); const size_t n = d.size() / 4;
    wchar_t name[64]; littleguy::MappingName(name, 64, GetCurrentProcessId()); HANDLE m = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(littleguy::Shared), name);
    auto* s = static_cast<littleguy::Shared*>(MapViewOfFile(m, FILE_MAP_ALL_ACCESS, 0, 0, 0)); s->version = littleguy::kVersion; s->wait = 2; s->sampleRate = 48000;
    std::wstring cmd = L"\"" + std::wstring(a[1]) + L"\" --listen " + std::to_wstring(GetCurrentProcessId()); STARTUPINFOW si{sizeof si}; PROCESS_INFORMATION p{};
    if (!CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &p)) return 2;
    timeBeginPeriod(1); Sleep(500); const ULONGLONG t0 = GetTickCount64(); size_t sent = 0; std::string last; int alive = 0, all = 0; const int chords[2][6] = {{40, 47, 52, 56, 59, 64}, {45, 52, 57, 60, 64, 64}}; uint32_t asked[3] = {}; int turn = -1; LARGE_INTEGER f0, q0{}; QueryPerformanceFrequency(&f0); std::vector<double> took; bool open = false;
    while (sent < n && WaitForSingleObject(p.hProcess, 5) == WAIT_TIMEOUT) {
        const size_t due = std::min<size_t>(n, (GetTickCount64() - t0) * 48); uint32_t w = s->written; for (; sent < due; ++sent, ++w) s->audio[w % littleguy::kRing] = x[sent]; MemoryBarrier(); s->written = w;
        // Like the game: every second another chord is asked for, every 5 ms, for 0.2 s. How long until his answers know of it?
        const ULONGLONG ms = GetTickCount64() - t0; if (ms > 1000 && ms % 1000 < 200) {
            if (int(ms / 1000) != turn) { turn = int(ms / 1000); bool on[littleguy::kNotes] = {}; for (int k : chords[turn % 2]) on[k - 21] = true; littleguy::Bits(on, asked); for (int i = 0; i < 3; ++i) s->wanted[i] = asked[i]; QueryPerformanceCounter(&q0); open = true; }
            s->wantedAt = GetTickCount();
        }
        for (int spin = 0; open && spin < 40; ++spin) { if (s->told[0] == asked[0] && s->told[1] == asked[1] && s->told[2] == asked[2] && !(s->answers & 1)) { LARGE_INTEGER q; QueryPerformanceCounter(&q); took.push_back(1000.0 * (q.QuadPart - q0.QuadPart) / f0.QuadPart); open = false; } else Sleep(0); }
        const DWORD now = GetTickCount(); std::string h; for (int i = 0; i < littleguy::kNotes; ++i) if (s->heard[i] && now - s->heard[i] < 60) h += std::to_string(i + 21) + " ";
        if (h != last) std::printf("%6.2f s  %s\n", sent / 48000.0, h.c_str()); last = h; ++all; alive += s->alive && now - s->alive < 1000;
    }
    std::sort(took.begin(), took.end()); if (!took.empty()) std::printf("the ticket: %zu questions, %zu answered, after %.0f ms in the middle, %.0f ms at worst\n", size_t(turn), took.size(), took[took.size() / 2], took.back());
    std::printf("alive %d of %d checks\n", alive, all); return 0; // he must end by himself now
}

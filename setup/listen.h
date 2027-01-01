// --listen PID: started by the mod inside Rocksmith. Hears the guitar through shared memory and ends with the game.
#pragma once
#include <windows.h>
#include <share.h>
#include <timeapi.h>
#pragma comment(lib, "winmm.lib")
#include <cstdio>
#include "engine/Resampler.h"
#include "engine/littleguy.h"
#include "../mod/shared.h"
#include "level.h"
#include "rocksmith.h"
#include "strike.h"

inline int listen(DWORD gamePid, LittleGuy& guy) {
    HANDLE game = OpenProcess(SYNCHRONIZE, FALSE, gamePid); wchar_t name[64]; littleguy::MappingName(name, 64, gamePid);
    HANDLE mapping = OpenFileMappingW(FILE_MAP_ALL_ACCESS, FALSE, name);
    auto* s = mapping ? static_cast<littleguy::Shared*>(MapViewOfFile(mapping, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(littleguy::Shared))) : nullptr;
    if (!game || !s) return 2;
    if (s->version != littleguy::kVersion) return 3;
    SetPriorityClass(GetCurrentProcess(), ABOVE_NORMAL_PRIORITY_CLASS);
    std::unique_ptr<Resampler> down; uint32_t read = 0, rate = 0, saved = 0; DWORD headerAt = 0; FILE* wav = nullptr; bool tried = false; std::vector<float> in, sound; Level level;
    auto strikes = std::make_unique<Strikes>(); size_t struckTo = 0; bool on[LittleGuy::kNotes] = {};
    auto sounds = [&] { const DWORD now = GetTickCount(); s->alive = now; for (int i = 0; i < LittleGuy::kNotes; ++i) { if (guy.on[i]) { if (!on[i]) s->began[i] = now; s->heard[i] = now; } on[i] = guy.on[i]; } };
    timeBeginPeriod(1); // so that a wait of 2 ms is 2 ms
    // The game asks for a note when it is due, every 5 ms and for less than 0.2 s. So a second one of him stays kBack steps behind and is told
    // nothing. When a new question comes he starts from there and hears those steps again, now knowing what is asked.
    constexpr int kBack = 8; auto behind = littleguy::kTicket ? std::make_unique<LittleGuy>(guy) : nullptr; std::vector<float> steps(size_t(kBack) * LittleGuy::kHop, 0.0f); int step = 0; uint32_t told[3] = {};
    float past[kBack][LittleGuy::kNotes]; for (auto& p : past) std::fill(p, p + LittleGuy::kNotes, -12.0f); int turn = 0; // his highest answer in the last 0.16 s counts
    auto hear = [&](const float* x) { const bool loud = guy.hop(x) >= guy.quiet; for (int i = 0; i < LittleGuy::kNotes; ++i) past[turn][i] = loud ? std::clamp(guy.sure[i], -12.0f, 12.0f) : -12.0f; turn = (turn + 1) % kBack; };
    auto tell = [&] { // -> did what he should know change?
        uint32_t want[3] = {}; if (s->wantedAt && GetTickCount() - s->wantedAt < 700) for (int i = 0; i < 3; ++i) want[i] = s->wanted[i];
        if (!memcmp(want, told, sizeof told)) return false;
        memcpy(told, want, sizeof told); bool on[LittleGuy::kNotes]; bool any = false; for (int i = 0; i < LittleGuy::kNotes; ++i) any |= on[i] = want[i / 32] >> (i % 32) & 1;
        const int wait = guy.wait; guy = *behind; guy.wait = wait; guy.tell(any ? on : nullptr); for (int k = 0; k < kBack; ++k) hear(steps.data() + size_t((step + k) % kBack) * LittleGuy::kHop);
        return true;
    };
    auto answer = [&] {
        s->answers = s->answers + 1; MemoryBarrier();
        for (int i = 0; i < LittleGuy::kNotes; ++i) { float top = -12; for (const auto& p : past) top = std::max(top, p[i]); s->sure[i] = top; }
        for (int i = 0; i < 3; ++i) s->told[i] = told[i];
        MemoryBarrier(); s->answers = s->answers + 1; sounds();
    };
    auto header = [&] {
        const uint32_t bytes = saved * 4, sizes[] = {36 + bytes, 16, rate, rate * 4, bytes}; const uint16_t format[] = {3, 1}, frame[] = {4, 32};
        fseek(wav, 0, SEEK_SET); fwrite("RIFF", 1, 4, wav); fwrite(&sizes[0], 4, 1, wav); fwrite("WAVEfmt ", 1, 8, wav); fwrite(&sizes[1], 4, 1, wav); fwrite(format, 2, 2, wav);
        fwrite(&sizes[2], 4, 2, wav); fwrite(frame, 2, 2, wav); fwrite("data", 1, 4, wav); fwrite(&sizes[4], 4, 1, wav); fseek(wav, 0, SEEK_END);
    };
    while (WaitForSingleObject(game, 2) == WAIT_TIMEOUT) {
        if (!s->sampleRate) continue;
        if (!down) { rate = s->sampleRate; read = s->written; down = std::make_unique<Resampler>(static_cast<int>(rate), LittleGuy::kRate); }
        const uint32_t written = s->written; MemoryBarrier();
        if (written - read > littleguy::kRing / 2) read = written - littleguy::kRing / 2;
        in.clear(); for (; read != written; ++read) in.push_back(s->audio[read % littleguy::kRing]);
        if (s->record && !tried) {
            tried = true; const auto home = rocksmith::self().parent_path(); wav = _wfsopen((home / L"heard.wav").c_str(), L"wb", _SH_DENYWR); if (wav) header();
            if (FILE* f = _wfopen((home / L"heard_start.txt").c_str(), L"w")) { fprintf(f, "%lu\n", GetTickCount()); fclose(f); }
        }
        if (wav && s->record && saved < rate * 600u) { fwrite(in.data(), 4, in.size(), wav); saved += static_cast<uint32_t>(in.size()); if (GetTickCount() - headerAt > 1000) { headerAt = GetTickCount(); header(); fflush(wav); } } // at most ten minutes
        down->process(in.data(), in.size(), sound);
        strikes->hear(sound.data() + struckTo, sound.size() - struckTo, [&] { s->struck[s->strikes % littleguy::kStrikes] = GetTickCount(); MemoryBarrier(); s->strikes = s->strikes + 1; });
        size_t at = 0; if (sound.size() > LittleGuy::kRate / 2) at = sound.size() - LittleGuy::kHop * 5; // hopelessly late: skip to now
        for (; sound.size() - at >= LittleGuy::kHop; at += LittleGuy::kHop) {
            level.turn(sound.data() + at, LittleGuy::kHop);
            { const uint32_t wait = s->wait; guy.wait = wait < 4 ? static_cast<int>(wait) : 1; } hear(sound.data() + at); answer();
            if (behind) { float* old = steps.data() + size_t(step) * LittleGuy::kHop; behind->hop(old); std::copy_n(sound.data() + at, LittleGuy::kHop, old); step = (step + 1) % kBack; }
        }
        sound.erase(sound.begin(), sound.begin() + at);
        struckTo = sound.size();
        if (behind && tell()) answer();
        sounds();
    }
    timeEndPeriod(1); if (wav) { header(); fclose(wav); }
    return 0;
}

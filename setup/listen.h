// --listen PID: started by the mod inside Rocksmith. Hears the guitar through shared memory and ends with the game.
#pragma once
#include <windows.h>
#include <share.h>
#include <cstdio>
#include "engine/Resampler.h"
#include "engine/littleguy.h"
#include "../mod/shared.h"
#include "rocksmith.h"

inline int listen(DWORD gamePid, LittleGuy& guy) {
    HANDLE game = OpenProcess(SYNCHRONIZE, FALSE, gamePid); wchar_t name[64]; littleguy::MappingName(name, 64, gamePid);
    HANDLE mapping = OpenFileMappingW(FILE_MAP_ALL_ACCESS, FALSE, name);
    auto* s = mapping ? static_cast<littleguy::Shared*>(MapViewOfFile(mapping, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(littleguy::Shared))) : nullptr;
    if (!game || !s) return 2;
    if (s->version != littleguy::kVersion) return 3;
    SetPriorityClass(GetCurrentProcess(), ABOVE_NORMAL_PRIORITY_CLASS);
    std::unique_ptr<Resampler> down; uint32_t read = 0, rate = 0, saved = 0; DWORD headerAt = 0; FILE* wav = nullptr; bool tried = false; std::vector<float> in, sound;
    float past[8][LittleGuy::kNotes]; for (auto& p : past) std::fill(p, p + LittleGuy::kNotes, -12.0f); int turn = 0;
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
        size_t at = 0; if (sound.size() > LittleGuy::kRate / 2) at = sound.size() - LittleGuy::kHop * 5; // hopelessly late: skip to now
        for (; sound.size() - at >= LittleGuy::kHop; at += LittleGuy::kHop) {
            const bool loud = guy.hop(sound.data() + at) >= guy.quiet; const DWORD now = GetTickCount(); s->alive = now;
            for (int i = 0; i < LittleGuy::kNotes; ++i) past[turn][i] = loud ? std::clamp(guy.sure[i], -12.0f, 12.0f) : -12.0f;
            turn = (turn + 1) % 8;
            for (int i = 0; i < LittleGuy::kNotes; ++i) { float top = -12; for (const auto& p : past) top = std::max(top, p[i]); s->sure[i] = top; }
            for (int i = 0; i < LittleGuy::kNotes; ++i) if (guy.on[i]) s->heard[i] = now;
        }
        sound.erase(sound.begin(), sound.begin() + at);
        { const DWORD now = GetTickCount(); s->alive = now; for (int i = 0; i < LittleGuy::kNotes; ++i) if (guy.on[i]) s->heard[i] = now; }
    }
    if (wav) { header(); fclose(wav); }
    return 0;
}

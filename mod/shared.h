// Memory shared by the 32-bit game mod and the 64-bit listener. Fixed-size fields only.
#pragma once
#include <cstdint>
#include <cwchar>

namespace littleguy {
constexpr uint32_t kVersion = 3;
constexpr uint32_t kRing = 1u << 17; // mono samples, about 2.7 s at 48 kHz
constexpr int kNotes = 88;           // MIDI 21..108

struct Shared {
    uint32_t version;
    // game -> Little guy
    uint32_t sampleRate;
    volatile uint32_t written; // samples put in audio[] so far (wraps)
    volatile uint32_t record;  // keep the guitar sound in heard.wav (only when the player asks for it)
    // Little guy -> game (GetTickCount milliseconds, one clock for both processes)
    volatile uint32_t alive;         // updated while he is listening
    volatile uint32_t heard[kNotes]; // last time each note was heard, 0 = never
    volatile float sure[kNotes];     // his highest sureness for each note in the last 0.16 s
    float audio[kRing];
};

inline void MappingName(wchar_t* out, size_t size, unsigned long gamePid) { swprintf_s(out, size, L"Local\\LittleGuy_%lu", gamePid); }
}

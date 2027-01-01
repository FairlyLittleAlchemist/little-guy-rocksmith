// Memory shared by the 32-bit game mod and the 64-bit listener. Fixed-size fields only.
#pragma once
#include <cstdint>
#include <cwchar>

namespace littleguy {
constexpr uint32_t kVersion = 5;
constexpr uint32_t kRing = 1u << 17; // mono samples, about 2.7 s at 48 kHz
constexpr int kNotes = 88;           // MIDI 21..108
constexpr uint32_t kStrikes = 16;    // he remembers this many strikes
constexpr bool kTicket = false;      // tell him what the game asks for? Only for a model that had such lessons. The judge knows it anyway: no better on 4,400 strums

struct Shared {
    uint32_t version;
    // game -> Little guy
    uint32_t sampleRate;
    volatile uint32_t written; // samples put in audio[] so far (wraps)
    volatile uint32_t record;  // keep the guitar sound in heard.wav (only when the player asks for it)
    volatile uint32_t wait;      // how long he may listen on before he answers: LittleGuy::kWait, 0 = at once .. 3 = 80 ms
    volatile uint32_t wanted[3]; // the notes the game asks for, one bit each, MIDI 21 first
    volatile uint32_t wantedAt;  // GetTickCount of the last question, 0 = none yet
    // Little guy -> game (GetTickCount milliseconds, one clock for both processes)
    volatile uint32_t alive;         // updated while he is listening
    volatile uint32_t heard[kNotes]; // last time each note was heard, 0 = never
    volatile uint32_t began[kNotes]; // when each note last began to sound, 0 = never
    volatile uint32_t strikes;       // how often strings were struck so far
    volatile uint32_t struck[kStrikes]; // when: strike number n is at n % kStrikes
    volatile float sure[kNotes];     // his highest sureness for each note in the last 0.16 s
    volatile uint32_t told[3];       // the wanted notes he knew of when he gave those numbers, all 0 = none
    volatile uint32_t answers;       // counts up when sure[] and told[] have changed; odd while they are being written
    float audio[kRing];
};

inline void Bits(const bool* on, uint32_t* out) { out[0] = out[1] = out[2] = 0; for (int i = 0; i < kNotes; ++i) if (on[i]) out[i / 32] |= 1u << (i % 32); }
inline void MappingName(wchar_t* out, size_t size, unsigned long gamePid) { swprintf_s(out, size, L"Local\\LittleGuy_%lu", gamePid); }
}

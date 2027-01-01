// Which hand position explains best what he heard?
//
// He gives every note a sureness. hand-table.h holds how those numbers are really spread, measured on recordings he never learned
// from: for a note that is played, a note that is not, one that hides in the overtones of a lower one, one beside a played one, and so
// on. So any hand position can be asked "how likely would he have answered this if that was played?", and one search finds the best
// position near a given one. That position is the drawing, and a wanted chord passes when it is part of it: one answer for both.
//
// He is surer of a note when he was told that the game asks for it, also when it is not played. That is why the numbers were measured
// separately for what he was told, with as many wrong questions as right ones, and for every way of waiting.
#pragma once
#include <algorithm>
#include <cmath>
#include "hand-table.h"

namespace hand {
constexpr int kNotes = 88, kStrings = 6, kFrets = 24, kSlide = 3; // MIDI 21 is note 0
struct Tuning { int open[kStrings] = {40, 45, 50, 55, 59, 64}; }; // MIDI of the open strings, low E first
struct Position { int fret[kStrings] = {-1, -1, -1, -1, -1, -1}; }; // low E first, -1 = not played

inline int bin(float sure) { return std::clamp(static_cast<int>(std::floor((sure - kFirst) / kStep)) + 1, 0, kBins - 1); }
inline int kind(int n, const bool* on) { // what a note is to the notes that are played
    auto has = [&](int i) { return i >= 0 && i < kNotes && on[i]; };
    const int over = has(n - 12) ? 1 : has(n - 19) || has(n - 24) || has(n - 28) || has(n - 31) ? 2 : 0;
    return (((has(n) * 3 + over) * 2 + (has(n - 1) || has(n + 1))) * 2 + has(n + 12)) * 3 + (n < 31 ? 0 : n < 43 ? 1 : 2);
}

class Listener {
public:
    // wait: 0 .. 4, how long he may listen on. told: the notes he knew were asked for, or none.
    explicit Listener(const float* sure, const Tuning& tuning = {}, int wait = 2, const bool* told = nullptr) : open_(tuning) { for (int i = 0; i < kNotes; ++i) row_[i] = kTable[std::clamp(wait, 0, kWaits - 1)] + (told ? told[i] ? 144 : 72 : 0), bin_[i] = bin(sure[i]); }
    // log of: how likely are his answers if this is played
    float fits(const Position& p) const {
        bool on[kNotes] = {};
        for (int k = 0; k < kStrings; ++k) if (p.fret[k] >= 0) { const int n = open_.open[k] + p.fret[k] - 21; if (n >= 0 && n < kNotes) on[n] = true; }
        float sum = 0; for (int n = 0; n < kNotes; ++n) sum += row_[n][kind(n, on)][bin_[n]];
        return sum;
    }
    // The best position, starting from `from` and preferring to stay near it.
    Position best(const Position& from, float* score = nullptr) const {
        Position p = from; float now = total(p, from);
        for (int round = 0; round < 24; ++round) {
            Position top = p; float most = now + 1e-4f;
            auto ask = [&](const Position& q) { const float s = total(q, from); if (s > most) { most = s; top = q; } };
            for (int k = 0; k < kStrings; ++k) for (int f = -1; f <= kFrets; ++f) { if (f == p.fret[k]) continue; Position q = p; q.fret[k] = f; ask(q); } // one finger moves
            for (int by = -kSlide; by <= kSlide; ++by) { Position q = p; bool ok = by != 0; for (int& f : q.fret) if (f >= 0) { f += by; ok &= f >= 0 && f <= kFrets; } if (ok) ask(q); } // the whole hand moves
            if (most <= now + 1e-4f) break;
            p = top; now = most;
        }
        if (score) *score = now;
        return p;
    }
private:
    float total(const Position& p, const Position& from) const { return fits(p) - effort(p, from); }
    static float effort(const Position& p, const Position& from) { // hands stay together and near where they are
        int lo = 99, hi = -1; for (int f : from.fret) if (f > 0) { lo = std::min(lo, f); hi = std::max(hi, f); }
        const float home = hi < 0 ? 1.0f : (lo + hi) * 0.5f; float cost = 0;
        int a = 99, b = 0; for (int f : p.fret) if (f > 0) { a = std::min(a, f); b = std::max(b, f); cost += 0.15f * std::abs(f - home); }
        int choices = kStrings; // sliding the whole hand is one choice, every finger that then differs is one more
        for (int by = -kSlide; by <= kSlide; ++by) { int c = by != 0; for (int k = 0; k < kStrings; ++k) c += p.fret[k] != (from.fret[k] < 0 ? -1 : from.fret[k] + by); choices = std::min(choices, c); }
        cost += kMove * choices;
        return cost + (b - a > 3 && b ? 1.5f * (b - a - 3) : 0);
    }
    const float (*row_[kNotes])[kBins]; int bin_[kNotes]; Tuning open_;
};
// Are the wanted notes in this position? By pitch, because the same note can sit on two strings.
inline bool holds(const Position& p, const Position& wanted, const Tuning& t = {}) {
    for (int k = 0; k < kStrings; ++k) {
        if (wanted.fret[k] < 0) continue;
        bool there = false; for (int j = 0; j < kStrings; ++j) there |= p.fret[j] >= 0 && t.open[j] + p.fret[j] == t.open[k] + wanted.fret[k];
        if (!there) return false;
    }
    return true;
}
}

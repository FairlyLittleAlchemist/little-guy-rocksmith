// The one search behind the drawing and the verdict: what he draws and whether the wanted chord passes.
#include <cstdio>
#include <string>
#include <vector>
#include "../mod/hand.h"
int main() {
    const hand::Tuning standard, dropD{{38, 45, 50, 55, 59, 64}}, down{{38, 43, 48, 53, 57, 62}};
    struct T { const char* name; hand::Tuning tuning; hand::Position wanted; std::vector<int> heard; const char* drawn; bool passes; } all[] = {
        {"Am(add4) at the 5th fret", standard, {{-1, 5, 7, 5, 5, -1}}, {50, 57, 60, 64}, "x 5 7 5 5 x", true},
        {"the same, hand one fret too low", standard, {{-1, 5, 7, 5, 5, -1}}, {49, 56, 59, 63}, "x 4 6 4 4 x", false},
        {"the same, hand two frets too high", standard, {{-1, 5, 7, 5, 5, -1}}, {52, 59, 62, 66}, "x 7 9 7 7 x", false},
        {"E major", standard, {{0, 2, 2, 1, 0, 0}}, {40, 47, 52, 56, 59, 64}, "0 2 2 1 0 0", true},
        {"E minor where E major is wanted", standard, {{0, 2, 2, 1, 0, 0}}, {40, 47, 52, 55, 59, 64}, "0 2 2 0 0 0", false},
        {"one note", standard, {{-1, -1, 7, -1, -1, -1}}, {57}, "x x 7 x x x", true},
        {"one note, wrong octave", standard, {{-1, -1, 7, -1, -1, -1}}, {45}, "", false},
        {"power chord", standard, {{3, 5, 5, -1, -1, -1}}, {43, 50, 55}, "3 5 5 x x x", true},
        {"nothing", standard, {{0, 2, 2, 1, 0, 0}}, {}, "", false},
        {"drop D, open power chord", dropD, {{0, 0, 0, -1, -1, -1}}, {38, 45, 50}, "0 0 0 x x x", true},
        {"D standard, E minor shape", down, {{0, 2, 2, 0, 0, 0}}, {38, 45, 50, 53, 57, 62}, "0 2 2 0 0 0", true},
    };
    int bad = 0;
    for (const auto& t : all) {
        float sure[hand::kNotes]; for (float& s : sure) s = -9; for (int n : t.heard) sure[n - 21] = 5; // what he gives a played note on real recordings (median 5 to 6)
        const auto p = hand::Listener(sure, t.tuning).best(t.wanted); std::string s; for (int f : p.fret) s += (s.empty() ? "" : " ") + (f < 0 ? std::string("x") : std::to_string(f));
        const bool passes = hand::holds(p, t.wanted, t.tuning), ok = passes == t.passes && (!*t.drawn || s == t.drawn); bad += !ok; std::printf("%s %-36s drawn %-14s passes %d\n", ok ? "ok " : "BAD", t.name, s.c_str(), passes);
    }
    std::printf("%d wrong\n", bad); return bad;
}

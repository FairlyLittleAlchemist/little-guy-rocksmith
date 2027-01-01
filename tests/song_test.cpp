// The song reader on a made-up song laid out like the game's memory, and the rule that one strum pays for one hit.
#include <cstdio>
#include <map>
#include <string>
#include "../mod/song.h"
#include "../mod/strum.h"
#include "../mod/tuned.h"
#include "../mod/place.h"
#include "../mod/steady.h"
int bad = 0; void check(const char* what, bool ok) { bad += !ok; std::printf("%s %s\n", ok ? "ok " : "BAD", what); }
struct Memory { // blocks of bytes at made-up addresses
    std::map<uint32_t, std::vector<uint8_t>> blocks;
    bool ReadBytes(uint32_t at, void* out, size_t n) const { auto b = blocks.upper_bound(at); if (b == blocks.begin()) return false; --b; const size_t from = at - b->first; if (from + n > b->second.size()) return false; memcpy(out, b->second.data() + from, n); return true; }
    template <class T> void put(uint32_t block, size_t at, T v) { memcpy(&blocks[block][at], &v, sizeof v); }
};
constexpr uint32_t kChart = 0x100000, kLevels = 0x200000, kNotes0 = 0x300000, kNotes1 = 0x400000, kChords = 0x500000;
void note(Memory& m, uint32_t block, int i, float time, int string, int fret, int chord, uint32_t mask, float sustain = 0) { const size_t a = size_t(i) * 0x1C8; m.put(block, a, mask); m.put(block, a + 0x0C, time); m.put(block, a + 0x10, int8_t(string)); m.put(block, a + 0x11, int8_t(fret)); m.put(block, a + 0x14, int32_t(chord)); m.put(block, a + 0x3C, sustain); }
Memory made() {
    Memory m; m.blocks[kChart].resize(0x200); m.blocks[kLevels].resize(200); m.blocks[kNotes0].resize(0x1C8); m.blocks[kNotes1].resize(0x1C8 * 5); m.blocks[kChords].resize(0x48 * 2);
    m.put(kChart, 0x40, kLevels); m.put(kChart, 0x44, kLevels + 200); m.put(kChart, 0x94, kChords); m.put(kChart, 0x98, kChords + 0x90);
    m.put(kLevels, 0x30, kNotes0); m.put(kLevels, 0x34, kNotes0 + 0x1C8); m.put(kLevels, 100 + 0x30, kNotes1); m.put(kLevels, 100 + 0x34, kNotes1 + 0x1C8 * 5);
    const int8_t E[12] = {0, 2, 2, 1, 0, 0, -1, 2, 3, 1, -1, -1}, F[12] = {1, 3, 3, 2, 1, 1, 1, 3, 4, 2, 1, 1}; memcpy(&m.blocks[kChords][4], E, 12); memcpy(&m.blocks[kChords][0x48 + 4], F, 12); memcpy(&m.blocks[kChords][40], "E", 2); memcpy(&m.blocks[kChords][0x48 + 40], "F", 2);
    note(m, kNotes0, 0, 10, 0, 0, -1, 0x800000); // the easy level: only the low string
    note(m, kNotes1, 0, 10, -1, -1, 0, 2); note(m, kNotes1, 1, 11, -1, -1, 0, 2); note(m, kNotes1, 2, 12, 2, 5, -1, 0x800000 | song::kSustain, 2); note(m, kNotes1, 3, 12.5f, 2, 7, -1, 0x800000 | song::kHammerOn); note(m, kNotes1, 4, 20, -1, -1, 1, 2);
    return m;
}
int main() {
    Memory m = made(); song::Song s; check("the song is read", song::Read(m, kChart, s) && s.notes.size() == 6 && s.chords.size() == 2);
    const int E[6] = {0, 2, 2, 1, 0, 0}, F[6] = {1, 3, 3, 2, 1, 1}, low[6] = {0, -1, -1, -1, -1, -1}, part[6] = {0, 2, 2, -1, -1, -1}, d7[6] = {-1, -1, 7, -1, -1, -1};
    const song::Note* n = s.find(E, 10.1f); check("E major is found, with its name and fingers", n && n->time == 10 && s.chords[n->chord].name == "E" && s.chords[n->chord].finger[2] == 3);
    n = s.find(E, 10.8f); check("the second E major is another one", n && n->time == 11);
    n = s.find(low, 10); check("one low string is the easy level's note", n && n->chord < 0);
    n = s.find(part, 10); check("a chord with muted strings left out", n && n->chord == 0);
    check("F next to E is not in the song there", !s.find(F, 10.1f)); check("F is, later", s.find(F, 20.1f));
    n = s.find(d7, 12.5f); check("the hammer-on needs no strum, and the game judges it", n && n->mask & song::kNoStrum && n->mask & song::kGame);
    n = s.find(E, 10.1f); check("a plain chord is his", n && !(n->mask & song::kGame)); { const int held[6] = {-1, -1, 5, -1, -1, -1}; n = s.find(held, 12); check("a plain held note is his too", n && !(n->mask & song::kGame)); }
    { Memory x = made(); note(x, kNotes1, 2, 12, 2, 5, -1, 0x800000 | song::kBend, 1); song::Song b; const int up[6] = {-1, -1, 7, -1, -1, -1}, other[6] = {-1, 7, -1, -1, -1, -1}; check("a bend on its way is the game's", song::Read(x, kChart, b) && b.moving(up, 12.4f) && !b.moving(other, 12.4f) && !b.moving(up, 15) && !b.moving(E, 12.4f)); }
    { Memory x = made(); note(x, kNotes1, 1, 11, -1, -1, 9, 2); check("a chord that does not exist: refused", !song::Read(x, kChart, s)); }
    { Memory x = made(); x.put(kNotes1, 0x0C, NAN); check("a time that is no number: refused", !song::Read(x, kChart, s)); }
    { Memory x = made(); x.put(kChart, 0x44, kLevels + 150); check("a list that does not fit: refused", !song::Read(x, kChart, s)); }
    { Memory x = made(); x.blocks.erase(kNotes1); check("notes that are gone: refused", !song::Read(x, kChart, s)); } check("no song at all: refused", !song::Read(m, 0, s));

    const int e[6] = {40, 47, 52, 56, 59, 64}, up[6] = {41, 48, 53, 57, 60, 65}, down[6] = {38, 45, 50, 54, 57, 62}, minor[6] = {40, 47, 52, 55, 59, 64}, one[6] = {0, 0, 57, 0, 0, 0}, next[6] = {0, 0, 58, 0, 0, 0};
    check("slid chords are known", strum::slid(e, up) == 1 && strum::slid(e, down) == -2 && !strum::slid(e, minor) && !strum::slid(e, e)); check("a scale is not a slid chord", !strum::slid(one, next));

    uint32_t began[88] = {}, struck[16] = {}, count = 0; strum::Payments p; const auto strike = [&](uint32_t t) { struck[count++ % 16] = t; };
    const auto run = [&](std::vector<int> notes, uint32_t from, uint32_t ms, bool heard = true, bool excused = false) { uint32_t b[3] = {}; for (int i : notes) b[(i - 21) / 32] |= 1u << ((i - 21) % 32); for (uint32_t t = from; t < from + ms; t += 5) if (p.ask(b, t, heard, excused, began, struck, count)) return int(t - from); return -1; };
    const auto sounds = [&](std::vector<int> notes, uint32_t t) { for (int i : notes) began[i - 21] = t; };
    const std::vector<int> Em = {40, 47, 52, 55, 59, 64}, Emaj = {40, 47, 52, 56, 59, 64};
    strike(100000); sounds(Em, 100030); check("the first chord passes at once", run(Em, 100050, 300) == 0);
    check("ringing on does not pass again", run(Em, 101000, 350) < 0);
    strike(102000); check("struck again: passes at once", run(Em, 102040, 350) == 0);
    strike(102150); check("a fast repeat passes", run(Em, 102170, 350) == 0); strike(102300); check("and the next", run(Em, 102320, 350) == 0);
    check("one strum does not pay twice", run(Em, 102420, 100) < 0);
    { uint32_t b[3] = {}; for (int i : Em) b[(i - 21) / 32] |= 1u << ((i - 21) % 32); bool early = false, late = false; for (uint32_t t = 104000; t < 104350; t += 5) { if (t == 104150) strike(t); (t < 104150 ? early : late) |= p.ask(b, t, true, false, began, struck, count); } check("asked before the strum: waits for it", !early && late); }
    check("an excused note passes while it rings", run(Em, 105000, 100, true, true) == 0);
    sounds({56}, 106000); check("a new note among old ones passes without a strike", run(Emaj, 106010, 100) == 0);
    sounds(Emaj, 108000); check("stopped and sounding again passes", run(Emaj, 108010, 100) == 0);
    strike(110000); check("not heard is never right", run(Emaj, 110010, 100, false) < 0); check("and its strum is still there", run(Emaj, 110150, 50) == 0);
    for (int i = 0; i < 40; ++i) strike(111000 + i * 100); check("many strikes later it still works", run(Emaj, 114950, 50) == 0);
    count = 2; struck[0] = struck[1] = 120000; check("a restarted listener does not lock it", run(Emaj, 120050, 50) == 0);
    p.clear(); check("a new song starts empty", run(Emaj, 130000, 50) == 0);
    { strum::Turn t; t.clock(15, 1000); check("a note not played yet needs a strum", !t.excused(15, 1000)); t.hit(15); check("what was right stays right", t.excused(15, 1010) && !t.excused(16, 1010)); t.clock(10, 2000); check("played again from before: a strum again", !t.excused(15, 2000));
      for (uint32_t n = 3000; n < 3400; n += 10) { t.refused(20, n); if (t.excused(20, n + 10)) { check("it is refused all through one question", false); } } check("refused once, and when the game comes back it is fine", !t.excused(20, 3450) && t.excused(20, 3800) && !t.excused(21, 3800));
      t.clock(20, 4000); t.clock(20, 4400); check("a short stop is not waiting", !t.waiting(4400)); t.clock(20, 4600); check("the song waits", t.waiting(4600)); t.clock(20.03f, 4630); check("and goes on", !t.waiting(4630)); strum::Turn m; m.clock(-1, 1); check("no song, no waiting", !m.waiting(9999)); }
    { const hand::Tuning t; hand::Position p; const auto is = [&](std::initializer_list<int> f) { return std::equal(f.begin(), f.end(), p.fret); }; const hand::Position ab = {{4, 6, -1, -1, -1, -1}}, am = {{-1, 5, 7, 5, 5, -1}};
      check("Ab5 sits where the lesson has it, not on the D string", place::on({44, 51}, t, &ab, p) && is({4, 6, -1, -1, -1, -1})); check("without a song it stays low", place::on({40, 47, 52, 56, 59, 64}, t, nullptr, p) && is({0, 2, 2, 1, 0, 0}));
      check("a chord up the neck", place::on({50, 57, 60, 64}, t, &am, p) && is({-1, 5, 7, 5, 5, -1})); check("a wrong finger is drawn next to the right ones", place::on({50, 57, 61, 64}, t, &am, p) && is({-1, 5, 7, 6, 5, -1}));
      check("the chord a fret lower stays on its strings", place::on({43, 50}, t, &ab, p) && is({3, 5, -1, -1, -1, -1})); check("too many notes, or too low: no place", !place::on({40, 45, 50, 55, 59, 64, 67}, t, nullptr, p) && !place::on({30}, t, nullptr, p) && !place::on({}, t, nullptr, p));
      song::Song o; song::Read(m, kChart, o); const song::Note* a = o.around(9.95f); check("the hand just before a chord is at that chord, the full one", a && a->time == 10 && a->chord == 0); check("nothing around: no hand", !o.around(100)); int h[6]; check("a note still ringing stays on its string when the next one is near", o.hand({55}, t.open, 12.4f, h) && h[2] == 5); check("the low chord is found by its sound", o.hand({41, 48, 53, 57, 60, 65}, t.open, 20.5f, h) && h[0] == 1 && h[3] == 2); }
    { song::Song g; g.notes = {{10, 10, 0, -1, {-1, -1, 14, 14, 13, 12}}, {30, 30, 0, -1, {0, -1, -1, -1, -1, -1}}}; const hand::Tuning t; int h[6]; const auto at = [&](int note, float time) { hand::Position s, p; if (!g.hand({note}, t.open, time, h)) return -1; std::copy(h, h + 6, s.fret); return place::on({note}, t, &s, p) ? p.fret[4] : -1; };
      check("in a gap the hand stays where the song had it", at(71, 19) == 12); check("an open string does not pull it down the neck", at(71, 31) == 12); check("and long after the last note too", at(71, 90) == 12); g.notes.clear(); check("an empty song says nothing", !g.hand({71}, t.open, 5, h)); }
    { steady::Clock c; c.runs(5, 1000); check("the song plays", c.runs(5.1f, 1100) && c.runs(5.1f, 1500)); check("paused, or in the menu", !c.runs(5.1f, 1700)); check("and on again", c.runs(5.2f, 1800));
      hand::Position a, b; a.fret[0] = 3; b.fret[0] = 5; steady::Look yes, no; yes.hit = yes.got[0] = true; steady::Repeat r; r.show(a, 1, no, 1000, 1000, true); check("a hit is shown", r.show(a, 1, yes, 1000, 1050, true).hit); r.show(a, 1, yes, 1000, 1500, true);
      check("the same chord again does not blink", r.show(a, 2, no, 1510, 1510, true).hit && r.show(a, 2, no, 1510, 1600, true).hit); check("but a missed one shows", !r.show(a, 2, no, 1510, 1720, true).hit); check("another chord starts empty", r.show(a, 2, yes, 1510, 1800, true).hit && !r.show(b, 3, no, 1810, 1810, true).hit);
      r.show(b, 3, yes, 1810, 1900, true); check("after a break it starts empty too", !r.show(b, 4, no, 9000, 9000, true).hit); r.show(b, 4, yes, 9000, 9100, false); check("and outside a song", !r.show(b, 5, no, 9110, 9110, false).hit);
      check("it fades out at the end", steady::fade(1000, 3000) == 1 && steady::fade(2800, 3000) == 0.5f && steady::fade(3000, 3000) == 0); }
    { using O = tuned::Offsets; const O std{}, eb = {-1, -1, -1, -1, -1, -1}, drop = {-2, 0, 0, 0, 0, 0}; const std::optional<O> no; tuned::Guitar g;
      check("nothing known: standard", !g.look(no, no, 0) && g.now == std); check("the tuner says Eb", g.look(eb, no, 0) && g.now == eb); check("the song agrees", !g.look(no, eb, 7) && g.now == eb);
      check("back in the menu it stays", !g.look(no, no, 0) && g.now == eb); check("a new tuner beats the last song still in memory", g.look(drop, eb, 7) && g.now == drop); check("and stays so until the new song is there", !g.look(no, eb, 7) && g.now == drop);
      check("a song without a tuner before it", g.look(no, std, 9) && g.now == std); check("kept for next time", tuned::read(tuned::write(drop).c_str()) == drop && !tuned::read("") && !tuned::read("1 2 3") && !tuned::read("0 0 0 0 0 99"));
      check("strings are named like guitarists do", tuned::name(0, 39, -1) == "Eb" && tuned::name(1, 44, -1) == "Ab" && tuned::name(5, 63, -1) == "eb" && tuned::name(0, 38, -2) == "D" && tuned::name(5, 64, 0) == "e" && tuned::name(1, 46, 1) == "A#"); }
    std::printf("%d wrong\n", bad); return bad;
}

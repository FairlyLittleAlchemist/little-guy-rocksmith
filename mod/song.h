// The song as the game has it in memory: every note with its time, and every chord with its frets, fingers and name.
// So nobody has to guess what is wanted. Where things are comes from RSMods (ChartPrepSpeedup, AnchorPassSpeedup) and from the
// song file format. Anything that does not look like a song is refused, and then he works without it.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace song {
enum : uint32_t { kTremolo = 0x10, kHammerOn = 0x200, kPullOff = 0x400, kSlide = 0x800, kBend = 0x1000, kSustain = 0x2000, kTap = 0x4000, kIgnore = 0x40000, kOpenSlide = 0x400000, kChild = 0x10000000 };
constexpr uint32_t kNoStrum = kTremolo | kHammerOn | kPullOff | kTap | kIgnore | kChild; // these are not struck one by one
constexpr uint32_t kGame = kHammerOn | kPullOff | kTap | kSlide | kOpenSlide | kBend | kChild; // the game judges these well, so it keeps them

struct Chord { int8_t fret[6], finger[6]; std::string name; }; // -1 = not used
struct Note { float time, until; uint32_t mask; int chord; int8_t fret[6]; }; // chord -1 = a single note
struct Song {
	std::vector<Note> notes; // all difficulty levels together, by time
	std::vector<Chord> chords;

	// The note the game means when it asks for these frets around this time. Muted strings may be left out of a chord.
	const Note* find(const int (&fret)[6], float time, float reach = 0.6f) const {
		const Note* best = nullptr; float least = 1e9f;
		for (auto n = std::lower_bound(notes.begin(), notes.end(), time - reach, [](const Note& a, float t) { return a.time < t; }); n != notes.end() && n->time <= time + reach; ++n) {
			int asked = 0, missing = 0; bool fits = true;
			for (int k = 0; k < 6; ++k) { asked += fret[k] >= 0; if (fret[k] >= 0) fits &= fret[k] == n->fret[k]; else missing += n->fret[k] >= 0; }
			if (!fits || !asked || (missing && (n->chord < 0 || asked < 2))) continue;
			const float off = std::abs(n->time - time) + 0.1f * missing;
			if (off < least) { least = off; best = &*n; }
		}
		return best;
	}

	// What the hand is at around this time: the note nearest to it, the fullest one if several are. None if there is nothing for a while.
	const Note* around(float time, float reach = 4.0f) const {
		const Note* best = nullptr; float least = 1e9f;
		for (auto n = std::lower_bound(notes.begin(), notes.end(), time - reach, [](const Note& a, float t) { return a.time < t; }); n != notes.end() && n->time <= time + reach; ++n) {
			int strings = 0; for (int8_t f : n->fret) strings += f >= 0;
			const float off = (n->time < time - 0.3f ? 1.5f : 1.0f) * std::abs(n->time - time) - 0.001f * strings; // what comes counts a little more than what was
			if (off < least) { least = off; best = &*n; }
		}
		return best;
	}

	// Where the song plays these sounding notes (MIDI): first the one note or chord that has most of them, then the rest one by one,
	// always the nearest in time. Strings it says nothing about keep the hand of around(). In a gap the hand is where the song had it last
	// or wants it next, and open strings say nothing about it: then the nearest note that is held down does.
	bool hand(const std::vector<int>& sounding, const int (&open)[6], float time, int (&out)[6]) const {
		const Note* close = around(time);
		if (!close) close = around(time, 1e6f);
		std::fill(out, out + 6, -1);
		if (close) std::copy(close->fret, close->fret + 6, out);
		if (close && *std::max_element(out, out + 6) <= 0) {
			const Note* held = nullptr;
			for (const Note& n : notes) if (*std::max_element(n.fret, n.fret + 6) > 0 && (!held || std::abs(n.time - time) < std::abs(held->time - time))) held = &n;
			for (int k = 0; held && k < 6; ++k) if (out[k] < 0) out[k] = held->fret[k];
		}
		bool done[128] = {}, fixed[6] = {}, any = close != nullptr;
		for (int round = 0; round < 6; ++round) {
			const Note* best = nullptr; float most = 0;
			for (auto n = std::lower_bound(notes.begin(), notes.end(), time - 3.0f, [](const Note& a, float t) { return a.time < t; }); n != notes.end() && n->time <= time + 1.0f; ++n) {
				int fits = 0, other = 0;
				for (int k = 0; k < 6; ++k) {
					if (n->fret[k] < 0 || fixed[k]) continue;
					const int midi = open[k] + n->fret[k];
					bool there = false; for (int s : sounding) there |= s == midi && s >= 0 && s < 128 && !done[s];
					fits += there; other += !there;
				}
				const float score = fits * 10.0f - other * 0.5f - (n->time > time ? 2.0f : 1.0f) * std::abs(n->time - time);
				if (fits && score > most) { most = score; best = &*n; }
			}
			if (!best) break;
			if (!round) std::copy(best->fret, best->fret + 6, out);
			for (int k = 0; k < 6; ++k) {
				if (best->fret[k] < 0 || fixed[k]) continue;
				const int midi = open[k] + best->fret[k];
				for (int s : sounding) if (s == midi && s >= 0 && s < 128 && !done[s]) { done[s] = fixed[k] = true; out[k] = best->fret[k]; break; }
			}
			any = true;
		}
		return any;
	}

	// Is a slide or a bend going on, on the one string asked for? Then the pitch wanted is on its way and not a fret of the song.
	bool moving(const int (&fret)[6], float time) const {
		int string = -1; for (int k = 0; k < 6; ++k) if (fret[k] >= 0) { if (string >= 0) return false; string = k; }
		if (string < 0) return false;
		for (const Note& n : notes) { if (n.time > time + 0.3f) break; if (n.fret[string] >= 0 && n.mask & (kSlide | kOpenSlide | kBend) && time <= std::max(n.until, n.time) + 0.3f) return true; }
		return false;
	}
};

// Memory: bool ReadBytes(uint32_t address, void* out, size_t size) const
template <class Memory> bool Read(const Memory& memory, uint32_t chart, Song& out) {
	constexpr uint32_t kLevels = 0x40, kLevel = 100, kLevelNotes = 0x30, kNote = 0x1C8, kChords = 0x94, kChord = 0x48;
	const auto list = [&](uint32_t at, uint32_t size, uint32_t most, uint32_t& begin, uint32_t& count) {
		uint32_t ends[2]; if (!memory.ReadBytes(at, ends, sizeof ends)) return false;
		begin = ends[0]; count = (ends[1] - ends[0]) / size;
		return ends[1] >= ends[0] && (ends[1] - ends[0]) % size == 0 && count <= most && (!count || begin >= 0x10000);
	};
	const auto used = [](int8_t fret) { return fret >= 0 && fret <= 30; };
	out = Song(); uint32_t at, count, levels, many;
	if (chart < 0x10000 || !list(chart + kChords, kChord, 5000, at, count)) return false;
	for (uint32_t i = 0; i < count; ++i) {
		uint8_t b[kChord]; if (!memory.ReadBytes(at + i * kChord, b, sizeof b)) return false;
		Chord c; bool any = false;
		for (int k = 0; k < 6; ++k) { const int8_t f = static_cast<int8_t>(b[4 + k]), g = static_cast<int8_t>(b[10 + k]); if (f < -1 || f > 30) return false; c.fret[k] = f; c.finger[k] = g >= 0 && g <= 4 ? g : -1; any |= f >= 0; }
		const char* name = reinterpret_cast<const char*>(b + 40); const size_t length = strnlen(name, 32); bool plain = length < 32;
		for (size_t j = 0; j < length && plain; ++j) plain = name[j] >= 32 && name[j] < 127;
		if (plain) c.name.assign(name, length);
		out.chords.push_back(c);
	}
	if (!list(chart + kLevels, kLevel, 64, levels, many) || !many) return false;
	std::vector<uint8_t> block;
	for (uint32_t l = 0; l < many; ++l) {
		if (!list(levels + l * kLevel + kLevelNotes, kNote, 60000, at, count)) return false;
		for (uint32_t i = 0; i < count; i += 64) {
			const uint32_t here = std::min(64u, count - i); block.resize(size_t(here) * kNote);
			if (!memory.ReadBytes(at + i * kNote, block.data(), block.size())) return false;
			for (uint32_t j = 0; j < here; ++j) {
				const uint8_t* b = &block[size_t(j) * kNote]; Note n; float sustain; int32_t chord;
				memcpy(&n.mask, b, 4); memcpy(&n.time, b + 0x0C, 4); memcpy(&chord, b + 0x14, 4); memcpy(&sustain, b + 0x3C, 4);
				if (!(n.time > -60 && n.time < 20000) || !(sustain >= -1 && sustain < 2000) || chord < -1 || chord >= static_cast<int>(out.chords.size())) return false;
				n.until = n.time + std::max(0.0f, sustain); n.chord = chord; std::fill(n.fret, n.fret + 6, int8_t(-1));
				if (chord >= 0) std::copy(out.chords[chord].fret, out.chords[chord].fret + 6, n.fret);
				else { const int8_t string = static_cast<int8_t>(b[0x10]), fret = static_cast<int8_t>(b[0x11]); if (string < 0 || string > 5 || !used(fret)) return false; n.fret[string] = fret; }
				out.notes.push_back(n);
			}
		}
	}
	std::stable_sort(out.notes.begin(), out.notes.end(), [](const Note& a, const Note& b) { return a.time < b.time; });
	return !out.notes.empty();
}
}

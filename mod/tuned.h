// How the guitar is tuned: the way the game last asked for it. An open tuner knows first, then the song that is on.
// In the menus neither says anything, and then it stays as it was, also when the game is started again.
#pragma once
#include <array>
#include <cstdint>
#include <cstdio>
#include <optional>
#include <string>

namespace tuned {
using Offsets = std::array<int, 6>; // semitones from E standard, low E first

class Guitar {
public:
	// song: the tuning of the chart in memory, which may still be the last song's. True if it changed.
	bool look(const std::optional<Offsets>& tuner, const std::optional<Offsets>& song, uint32_t chart) {
		std::optional<Offsets> next;
		if (tuner) { next = tuner; old_ = chart; }                // the song in memory is older than this tuner
		else if (song && chart && chart != old_) { next = song; old_ = 0; }
		if (!next || *next == now) return false;
		now = *next;
		return true;
	}
	Offsets now{};
private:
	uint32_t old_ = 0;
};

inline std::string write(const Offsets& o) { std::string s; for (int v : o) s += (s.empty() ? "" : " ") + std::to_string(v); return s; }
inline std::optional<Offsets> read(const char* text) {
	Offsets o;
	if (sscanf_s(text, "%d %d %d %d %d %d", &o[0], &o[1], &o[2], &o[3], &o[4], &o[5]) != 6) return std::nullopt;
	for (int v : o) if (v < -24 || v > 24) return std::nullopt;
	return o;
}

// What a guitarist calls the open string: a string tuned down is Eb, not D#. The high one is written small.
inline std::string name(int string, int midi, int offset) {
	static const char* const sharp[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
	static const char* const flat[] = { "C", "Db", "D", "Eb", "E", "F", "Gb", "G", "Ab", "A", "Bb", "B" };
	std::string s = (offset < 0 ? flat : sharp)[midi % 12];
	if (string == 5) s[0] = static_cast<char>(s[0] - 'A' + 'a');
	return s;
}
}

// Keeps the chord box still during a song.
#pragma once
#include <algorithm>
#include <cstdint>
#include "hand.h"

namespace steady {
// Is the song playing? Its clock stands still in the menus and when it is paused.
class Clock {
	float last_ = -1;
	uint32_t at_ = 0;
public:
	bool runs(float time, uint32_t now) {
		if (time != last_) { last_ = time; at_ = now; }
		return at_ && now - at_ < 500;
	}
};

struct Look { bool got[6] = {}; bool hit = false; };

// The same chord again: the box keeps its look until the new strum is judged, so it does not blink on every strum.
class Repeat {
	hand::Position frets_;
	unsigned number_ = 0;
	uint32_t shownAt_ = 0;
	bool again_ = false;
	Look before_, last_;
public:
	Look show(const hand::Position& frets, unsigned number, Look look, uint32_t since, uint32_t now, bool song) {
		if (number != number_) {
			again_ = song && number_ && now - shownAt_ < 200 && std::equal(frets.fret, frets.fret + 6, frets_.fret);
			before_ = last_; number_ = number; frets_ = frets;
		}
		if (again_ && !look.hit && now - since < 200) look = before_;
		shownAt_ = now;
		return last_ = look;
	}
};

// From 1 to 0 over the last moments before the box goes away.
inline float fade(uint32_t age, uint32_t gone, uint32_t over = 400) { return age >= gone ? 0.0f : std::min(1.0f, float(gone - age) / over); }
}

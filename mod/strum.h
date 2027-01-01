// One strum pays for one hit. A chord that only rings on from the last hit is not played again, so it needs a new strike.
// A note that began to sound since then is new by itself, and what the song does not want struck (hammer-ons, held notes) is excused.
#pragma once
#include <cstdint>

namespace strum {
constexpr uint32_t kBefore = 250; // ms: the game starts asking up to 0.2 s after the strum
constexpr uint32_t kPause = 150;  // the game asks every few ms; after a pause it is a new question
constexpr uint32_t kLate = 120;   // his "it sounds" may come this much after the hit
constexpr int kKept = 16, kNotes = 88;

class Payments {
public:
	// notes: one bit each, MIDI 21 first. began: when each note began to sound. struck: when strikes number 0 .. count-1 came, the last
	// 16 of them, number n at n % 16. All times are GetTickCount. -> does his "I hear it" count?
	bool ask(const uint32_t (&notes)[3], uint32_t now, bool heard, bool excused, const uint32_t* began, const uint32_t* struck, uint32_t count) {
		const bool same = asked_ && !hit_ && notes[0] == notes_[0] && notes[1] == notes_[1] && notes[2] == notes_[2] && now - last_ < kPause;
		if (!same) start_ = now;
		for (int i = 0; i < 3; ++i) notes_[i] = notes[i];
		last_ = now; asked_ = true; hit_ = false;
		if (!heard) return false;
		bool ringing = true;
		for (int n = 0; n < kNotes; ++n) if (notes[n / 32] >> (n % 32) & 1) ringing &= counted_[n] && !(began[n] && after(began[n], counted_[n] + kLate));
		// the first strike of this question that has not paid for anything yet
		uint32_t number = count > kKept ? count - kKept : 0; if (number < paid_ && paid_ <= count) number = paid_;
		while (number < count && after(start_ - kBefore, struck[number % kKept])) ++number;
		const bool fresh = number < count;
		if (ringing && !fresh && !excused) return false;
		if (fresh) paid_ = number + 1;
		for (int n = 0; n < kNotes; ++n) if (notes[n / 32] >> (n % 32) & 1) counted_[n] = now ? now : 1;
		return hit_ = true;
	}
	void clear() { *this = Payments(); }
private:
	static bool after(uint32_t a, uint32_t b) { return static_cast<int32_t>(a - b) > 0; }
	uint32_t notes_[3] = {}, start_ = 0, last_ = 0, paid_ = 0, counted_[kNotes] = {}; bool asked_ = false, hit_ = false;
};

// Keeps the rule above from ever getting a player stuck. Times of notes and the clock are the song's, in seconds; now is GetTickCount.
class Turn {
public:
	// Called all the time with the song's clock. When it jumps back, the same notes are to be played again.
	void clock(float time, uint32_t now) {
		if (time < time_ - 0.5f) { hit_ = refused_ = kNone; }
		if (time != time_ || !moved_) { time_ = time; moved_ = now ? now : 1; }
	}
	// Does the song stand still until the player gets it right, as lessons do?
	bool waiting(uint32_t now) const { return time_ > 0 && moved_ && now - moved_ > 500 && now - moved_ < 0x80000000u; }
	// No new strum needed: this very note was right already, or it was refused for that once and the game has come back to it.
	bool excused(float note, uint32_t now) const { return note == hit_ || (note == refused_ && now - refusedAt_ > kPause); }
	void hit(float note) { hit_ = note; }
	void refused(float note, uint32_t now) { if (note != refused_ || now - refusedAt_ <= kPause) { refused_ = note; refusedAt_ = now; } }
	void clear() { *this = Turn(); }
private:
	static constexpr float kNone = -1e9f;
	float hit_ = kNone, refused_ = kNone, time_ = kNone; uint32_t refusedAt_ = 0, moved_ = 0;
};

// After a miss the game also asks for the same chord one and two frets up or down. Which way, or 0 if this is not that.
inline int slid(const int (&from)[6], const int (&to)[6]) {
	int by = 0, strings = 0;
	for (int k = 0; k < 6; ++k) { if ((from[k] > 0) != (to[k] > 0)) return 0; if (from[k] <= 0) continue; const int d = to[k] - from[k]; if (!d || d < -2 || d > 2 || (strings && d != by)) return 0; by = d; ++strings; }
	return strings > 1 ? by : 0;
}
}

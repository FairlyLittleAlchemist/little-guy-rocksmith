// Which strings a few notes are played on. The same note can sit on several strings, so the song decides: the chord it wants now,
// then the place nearest to that hand. Without a song: as low on the neck and as close together as it goes.
#pragma once
#include <algorithm>
#include <cstdlib>
#include <vector>
#include "hand.h"

namespace place {
inline bool on(std::vector<int> notes, const hand::Tuning& tuning, const hand::Position* song, hand::Position& out) {
	std::sort(notes.begin(), notes.end());
	notes.erase(std::unique(notes.begin(), notes.end()), notes.end());
	if (notes.empty() || notes.size() > hand::kStrings) return false;
	int lo = 99, hi = 0;
	if (song) for (int f : song->fret) if (f > 0) { lo = std::min(lo, f); hi = std::max(hi, f); }
	const float home = hi ? (lo + hi) * 0.5f : 1.0f;
	hand::Position now;
	float least = 1e9f;
	int dropped = 0;
	const auto search = [&](const auto& self, size_t i) -> void {
		if (i == notes.size()) {
			int a = 99, b = 0, first = 99, last = 0, count = 0;
			float cost = dropped * 500.0f;
			for (int k = 0; k < hand::kStrings; ++k) {
				const int f = now.fret[k];
				if (f < 0) continue;
				first = std::min(first, k); last = k; ++count;
				if (f) { a = std::min(a, f); b = std::max(b, f); cost += std::abs(f - home); }
				if (song && song->fret[k] == f) cost -= 1000; // exactly what the song has there: that never moves for another note
				else if (song && !f) cost += 5; // a hand that is up the neck does not leave it for an open string
			}
			if (b > a) cost += (b - a) * 2.0f + (b - a > 4 ? 40.0f : 0.0f);
			if (!count) return;
			cost += (last - first + 1 - count) * 3.0f;
			if (cost < least) { least = cost; out = now; }
			return;
		}
		for (int k = 0; k < hand::kStrings; ++k) {
			const int f = notes[i] - tuning.open[k];
			if (now.fret[k] >= 0 || f < 0 || f > hand::kFrets) continue;
			now.fret[k] = f;
			self(self, i + 1);
			now.fret[k] = -1;
		}
		++dropped; // a note that fits nowhere is left out
		self(self, i + 1);
		--dropped;
	};
	search(search, 0);
	return least < 1e9f;
}
}

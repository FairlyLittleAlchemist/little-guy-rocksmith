// The string box: one chord box with what the game wants and what he hears in it, in Rocksmith's string colours.
//   Include imgui.h first (inside RSMods it always is).
//   ring = play this, full = he hears it, white cross = he hears it but the game did not ask
#pragma once
#include <algorithm>
#include <string>
#include "hand.h"

namespace box {
constexpr float kWide = 220, kTall = 224; // before scaling

struct View {
	hand::Position wanted, heard;     // frets, low E first, -1 = not used
	bool asking = false;              // the game wants something now
	bool got[6] = {}, extra[6] = {};  // this string's wanted note is heard; this string's heard note was not asked for
	bool fingers = false;             // write fingers in the dots instead of frets
	int finger[6] = {};               // 0 = thumb, 1 .. 4, -1 = not known
	std::string title, state;
	float alpha = 1;                  // the whole box, for fading out
	int mood = 0;                     // 0 plain, 1 it passes, 2 something is missing
	const char* names[6] = { "E", "A", "D", "G", "B", "e" };
};

// Where its top left corner goes. across: 0 = left edge, 100 = right edge. down: 0 = top, 100 = bottom. It always stays on the screen.
inline ImVec2 Place(ImVec2 screen, float s, int across, int down) {
	const float edge = 14 * s, low = 36; // the line at the bottom of the screen stays readable
	const auto between = [](float from, float to, int part) { return from + std::max(0.0f, to - from) * std::clamp(part, 0, 100) / 100.0f; };
	return ImVec2(between(edge, screen.x - kWide * s - edge, across), between(edge, screen.y - kTall * s - low, down));
}

inline ImU32 fade(ImU32 c, float a) { return (c & ~IM_COL32_A_MASK) | (static_cast<ImU32>((c >> IM_COL32_A_SHIFT) * a) << IM_COL32_A_SHIFT); }

inline void Draw(ImDrawList* draw, ImVec2 at, float s, ImFont* font, const View& v) {
	const ImU32 string[6] = { IM_COL32(255, 82, 82, 255), IM_COL32(250, 214, 60, 255), IM_COL32(70, 170, 255, 255),
		IM_COL32(255, 158, 54, 255), IM_COL32(84, 214, 96, 255), IM_COL32(206, 120, 255, 255) };
	const ImU32 ink = IM_COL32(235, 235, 235, 255), soft = IM_COL32(165, 165, 165, 255), dark = IM_COL32(20, 20, 20, 255), wire = IM_COL32(120, 120, 120, 255);
	const ImU32 mood = v.mood == 1 ? IM_COL32(120, 200, 120, 255) : v.mood == 2 ? IM_COL32(230, 170, 90, 255) : soft;
	const auto text = [&](float x, float y, float size, ImU32 color, const std::string& t) { // centred on x and y
		const ImVec2 m = font->CalcTextSizeA(size * s, FLT_MAX, 0, t.c_str());
		draw->AddText(font, size * s, ImVec2(std::floor(x - m.x / 2), std::floor(y - m.y / 2)), color, t.c_str());
	};
	const auto left = [&](float x, float y, float size, ImU32 color, const std::string& t) {
		draw->AddText(font, size * s, ImVec2(std::floor(at.x + x * s), std::floor(at.y + y * s)), color, t.c_str());
	};

	const int first = draw->VtxBuffer.Size;
	draw->AddRectFilled(at, ImVec2(at.x + kWide * s, at.y + kTall * s), IM_COL32(0, 0, 0, 185));
	left(12, 6, 20, ink, v.title);
	{ // what happens, on the right of the same line
		const ImVec2 m = font->CalcTextSizeA(14 * s, FLT_MAX, 0, v.state.c_str());
		draw->AddText(font, 14 * s, ImVec2(std::floor(at.x + (kWide - 12) * s - m.x), std::floor(at.y + 11 * s)), mood, v.state.c_str());
	}

	// The frets to show: everything the game wants, and as much of the rest as fits in six rows.
	int lo = 99, hi = 0;
	const auto widen = [&](const hand::Position& p) {
		for (int f : p.fret) if (f > 0 && std::max(hi, f) - std::min(lo, f) < 6) { lo = std::min(lo, f); hi = std::max(hi, f); }
	};
	widen(v.wanted); widen(v.heard);
	if (hi <= 4) lo = 1;
	const int rows = std::max(4, hi - lo + 1);
	const float x0 = at.x + 40 * s, dx = 32 * s, y0 = at.y + 60 * s, tall = 144 * s, dy = tall / rows, dot = std::min(13.0f * s, dy * 0.45f);
	for (int f = 0; f <= rows; ++f)
		draw->AddLine(ImVec2(x0, y0 + f * dy), ImVec2(x0 + 5 * dx, y0 + f * dy), f || lo > 1 ? fade(wire, 0.6f) : ink, (f || lo > 1 ? 1.0f : 3.0f) * s);
	if (lo > 1) text(at.x + 16 * s, y0 + 0.5f * dy, 14, soft, std::to_string(lo)); // like a printed chord box: only the first fret, when it is not the nut

	for (int k = 0; k < 6; ++k) {
		const float x = x0 + k * dx;
		const bool used = v.wanted.fret[k] >= 0 || v.heard.fret[k] >= 0;
		draw->AddLine(ImVec2(x, y0), ImVec2(x, y0 + tall), fade(wire, used ? 1.0f : 0.5f), (2.6f - 0.25f * k) * s);
		text(x, at.y + 214 * s, 13, used ? ink : fade(soft, 0.6f), v.names[k]);
	}
	for (int k = 0; k < 6; ++k) {
		const float x = x0 + k * dx;
		const auto place = [&](int fret) { // open strings above the nut; what does not fit sits at the edge, with its number
			return fret <= 0 ? y0 - 17 * s : y0 + (std::clamp(fret - lo, 0, rows - 1) + 0.5f) * dy;
		};
		if (const int f = v.wanted.fret[k]; v.asking && f >= 0) {
			const ImVec2 c(x, place(f));
			const float r = f ? dot : std::min(dot, 11.0f * s);
			if (v.got[k]) draw->AddCircleFilled(c, r + 1 * s, string[k], 32);
			else { draw->AddCircleFilled(c, r, dark, 32); draw->AddCircle(c, r, string[k], 32, 2.6f * s); }
			const std::string number = !v.fingers || !f || v.finger[k] < 0 ? std::to_string(f) : v.finger[k] ? std::to_string(v.finger[k]) : "T";
			text(c.x, c.y, r / s * 1.25f, v.got[k] ? dark : ink, number);
		}
		if (const int f = v.heard.fret[k]; f >= 0 && (!v.asking || v.extra[k])) {
			const ImVec2 c(x, place(f));
			if (!v.asking) {
				const float r = f ? dot : std::min(dot, 11.0f * s);
				draw->AddCircleFilled(c, r + 1 * s, string[k], 32);
				text(c.x, c.y, r / s * 1.25f, dark, std::to_string(f));
			}
			else {
				const float r = 6 * s;
				for (int pass = 0; pass < 2; ++pass) {
					const ImU32 color = pass ? ink : dark; const float w = (pass ? 2.8f : 6.0f) * s;
					draw->AddLine(ImVec2(c.x - r, c.y - r), ImVec2(c.x + r, c.y + r), color, w);
					draw->AddLine(ImVec2(c.x - r, c.y + r), ImVec2(c.x + r, c.y - r), color, w);
				}
			}
		}
	}
	if (v.alpha < 1) for (int i = first; i < draw->VtxBuffer.Size; ++i) draw->VtxBuffer[i].col = fade(draw->VtxBuffer[i].col, v.alpha);
}
}

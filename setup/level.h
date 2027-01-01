// His own calibration: turns a quiet guitar up to the loudness he learned with, while you play.
// The game's calibration changes the sound before he gets it, and he misses notes when that comes out too quiet (12 dB costs him
// about 4 points of 100, 24 dB about 31). Too loud hardly matters, so he never turns anything down.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>

class Level {
public:
    static constexpr float kGoal = -21, kMost = 30, kClear = 25; // dB: loud strums end up here; at most this much louder; a guitar is this far above the noise
    // Turns these samples up in place. Called with every 20 ms.
    void turn(float* x, size_t n) {
        double power = 0; for (size_t i = 0; i < n; ++i) power += double(x[i]) * x[i];
        const float db = static_cast<float>(10 * std::log10(power / n + 1e-20));
        if (db > -110) { // not digital silence
            noise_ = !begun_ || db < noise_ ? db : noise_ + 0.005f; begun_ = true; // the quietest it gets; forgets by 1 dB in 4 s
            if (db > noise_ + kClear) { // only a guitar counts, so hum is never turned up on its own
                loud_ = !heard_ ? db : db > loud_ ? loud_ + 0.3f * (db - loud_) : loud_ - 0.01f; heard_ = true;
            }
        }
        const float want = heard_ ? std::clamp(kGoal - loud_, 0.0f, kMost) : 0.0f, from = gain_;
        gain_ += std::clamp(want - gain_, -1.0f, 1.0f); // no jumps
        if (from == 0 && gain_ == 0) return;
        float g = std::pow(10.0f, from / 20); const float step = (std::pow(10.0f, gain_ / 20) - g) / n;
        for (size_t i = 0; i < n; ++i) { x[i] = std::clamp(x[i] * g, -1.0f, 1.0f); g += step; }
    }
    float gain() const { return gain_; }
private:
    float noise_ = 0, loud_ = -100, gain_ = 0; bool begun_ = false, heard_ = false;
};

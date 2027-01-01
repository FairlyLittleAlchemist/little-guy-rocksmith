// Hears when strings are struck, also while others still ring: many bands of the sound get louder at once.
// Gentle on purpose: a strike that is missed costs the player a note, ringing taken for a strike only gives one away.
#pragma once
#include <algorithm>
#include <cmath>
#include <complex>
#include <vector>

class Strikes {
public:
    static constexpr int kRate = 44100, kSize = 1024, kHop = 220, kBands = 36, kLook = 10, kLong = 400;
    static constexpr float kDeep = 45.0f; // dB
    float need = 1.0f; int apart = 8; // so many dB louder is a strike; one strum is one strike for so many steps of 5 ms
    Strikes() {
        for (int i = 0; i < kSize; ++i) { window_[i] = static_cast<float>(0.5 - 0.5 * std::cos(2 * kPi * i / (kSize - 1))); int r = 0; for (int b = 0; b < 10; ++b) r |= (i >> b & 1) << (9 - b); turn_[i] = r; }
        for (int i = 0; i < kSize / 2; ++i) wheel_[i] = std::polar(1.0f, static_cast<float>(-2 * kPi * i / kSize));
        for (int b = 0; b < kBands; ++b) {
            const double lo = 80 * std::pow(9000.0 / 80, double(b) / kBands), hi = 80 * std::pow(9000.0 / 80, double(b + 1) / kBands), step = double(kRate) / kSize;
            from_[b] = static_cast<int>(std::ceil(lo / step)); to_[b] = static_cast<int>(std::ceil(hi / step)); if (to_[b] <= from_[b]) { from_[b] = static_cast<int>(std::floor((lo + hi) / 2 / step + 0.5)); to_[b] = from_[b] + 1; }
        }
        for (auto& row : past_) std::fill(row, row + kBands, -70.0f); std::fill(tops_, tops_ + kLong, -70.0f);
    }
    // New samples at 44.1 kHz. struck() is called when a strike begins.
    template <class F> void hear(const float* x, size_t n, F struck) {
        for (size_t i = 0; i < n; ++i) { ring_[at_] = x[i]; at_ = (at_ + 1) % kSize; if (++fresh_ == kHop) { fresh_ = 0; if (step()) struck(); } }
    }
    float rise = 0; // of the last 5 ms, in dB
private:
    static constexpr double kPi = 3.14159265358979323846;
    bool step() {
        std::complex<float> z[kSize]; for (int i = 0; i < kSize; ++i) z[turn_[i]] = ring_[(at_ + i) % kSize] * window_[i];
        for (int half = 1; half < kSize; half *= 2) for (int a = 0; a < kSize; a += 2 * half) for (int i = 0; i < half; ++i) { const auto u = z[a + i], v = z[a + i + half] * wheel_[i * (kSize / 2 / half)]; z[a + i] = u + v; z[a + i + half] = u - v; }
        float now[kBands], up[kBands], top = -70;
        for (int b = 0; b < kBands; ++b) { float sum = 1e-7f; for (int i = from_[b]; i < to_[b]; ++i) sum += std::norm(z[i]); now[b] = 10 * std::log10(sum); top = std::max(top, now[b]); }
        tops_[frame_ % kLong] = top; if (frame_ % 20 == 0 || top > recent_) recent_ = *std::max_element(tops_, tops_ + kLong);
        const float floor = recent_ - kDeep;
        for (int b = 0; b < kBands; ++b) { float old = -1e9f; for (int back = 4; back < kLook; ++back) old = std::max(old, past_[(frame_ + kLook - back) % kLook][b]); up[b] = std::max(0.0f, std::max(now[b], floor) - std::max(old, floor)); }
        std::copy(now, now + kBands, past_[frame_ % kLook]); ++frame_;
        std::nth_element(up, up + 12, up + kBands, std::greater<float>()); rise = 0; for (int b = 0; b < 12; ++b) rise += up[b] / 12;
        const bool high = rise > need && frame_ > kLook, begins = high && !high_ && since_ >= apart; high_ = high; since_ = begins ? 0 : since_ + 1;
        return begins;
    }
    float ring_[kSize] = {}, window_[kSize], past_[kLook][kBands], tops_[kLong], recent_ = -70; int turn_[kSize], from_[kBands], to_[kBands], at_ = 0, fresh_ = 0, since_ = 99; long long frame_ = 0; bool high_ = false;
    std::complex<float> wheel_[kSize / 2];
};

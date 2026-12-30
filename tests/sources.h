// Our own drum loop, 808, chord and bass line (the demos and the level tests).
#pragma once
#include <cstdint>
#include <vector>
static uint32_t srcRs = 3;
static float srcNz() { srcRs ^= srcRs << 13; srcRs ^= srcRs >> 17; srcRs ^= srcRs << 5; return float(int32_t(srcRs)) * 4.6566129e-10f; }
static float tone(float hz, float t) { return float(std::sin(6.283185307179586 * double(hz) * t)); }
static std::vector<float> source(int k, int n)
{
    std::vector<float> v(n, 0.f);
    for (int i = 0; i < n * 3 / 4; i++) {                    // the last quarter is silent: the tail
        const float t = float(i) / kSr, beat = t * 2, b = beat - int(beat), e8 = beat * 2 - int(beat * 2);
        float x = 0;
        if (k == 0) {                                        // drums
            x = .6f * tone(55 + 90 * std::exp(-b * 30), b * .5f) * std::exp(-b * 9) + .12f * srcNz() * std::exp(-e8 * 14);
            if (int(beat) & 1) x += .3f * srcNz() * std::exp(-b * 10);
        } else if (k == 1) { const float p = t - int(t); x = .55f * tone(41 + 30 * std::exp(-p * 18), p) * std::exp(-p * 2.2f) * std::min(1.f, p * 300); }
        else if (k == 2) { for (float f : {220.f, 261.63f, 329.63f, 392.f}) x += .07f * (tone(f, t) + .3f * tone(f * 2, t) + .12f * tone(f * 3, t)); x *= std::min(1.f, t * 20); }
        else { static const float n4[8] = {55, 55, 82.41f, 65.41f, 55, 98, 73.42f, 82.41f}; const float f = n4[int(beat) & 7]; x = .3f * (tone(f, t) + .4f * tone(2 * f, t) + .2f * tone(3 * f, t)) * std::min(1.f, b * 100) * std::exp(-b * 3); }
        v[size_t(i)] = x;
    }
    return v;
}

// Our own test signal (plucked notes, -18 dBFS rms) and a plain engine runner.
#pragma once
static std::vector<float> guitarish(int n)
{
    static const float notes[8] = {110, 146.83f, 196, 246.94f, 329.63f, 196, 82.41f, 261.63f};
    std::vector<float> v((size_t)n, 0.f);
    for (int i = 0; i < n; i++) {
        const float t = i / kSr, b = t * 3 - int(t * 3);
        const float f = notes[int(t * 3) & 7];
        float x = 0;
        for (int h = 1; h <= 8; h++) x += float(std::sin(6.283185307179586 * double(f) * h * t)) / float(h * h > 1 ? h * 1.6f : 1);
        v[(size_t)i] = x * std::exp(-b * 2.5f) * std::min(1.f, b * 150);
    }
    double e = 0; for (float x : v) e += double(x) * x;
    const float g = .126f / float(std::sqrt(e / n));
    for (float& x : v) x *= g;
    return v;
}
struct Out { std::vector<float> l, r; };

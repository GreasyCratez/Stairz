// Test helpers: sources, levels, the lone-step click finder and a small FFT.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstdint>
#include <functional>
#include <vector>
static int fails = 0;
static void check(bool ok, const char* what) { std::printf("  %s  %s\n", ok ? "ok  " : "FAIL", what); if (!ok) ++fails; }
static const float kSr = 44100;
static uint32_t rs = 7;
static float noise() { rs ^= rs << 13; rs ^= rs >> 17; rs ^= rs << 5; return float(int32_t(rs)) * 4.6566129e-10f; }
using Src = std::function<float(int)>;
static Src sine(float hz, float a = .3f) { return [=](int i) { return a * float(std::sin(6.283185307179586 * double(hz) * i / double(kSr))); }; }
static Src hiss(float a = .2f) { return [=](int) { return a * noise(); }; }
static Src quiet() { return [](int) { return 0.f; }; }
static float rms(const std::vector<float>& v, size_t from = 0) { double s = 0; for (size_t i = from; i < v.size(); i++) s += double(v[i]) * v[i]; return float(std::sqrt(s / double(v.size() - from + 1e-9))); }
static float peak(const std::vector<float>& v) { float p = 0; for (float x : v) p = std::max(p, std::fabs(x)); return p; }
static float db(float x) { return 20 * std::log10(x + 1e-9f); }
// lone steps: the second difference against the median of its neighbourhood (handbook, "Click tests that can see clicks")
static int steps(const std::vector<float>& v) {
    std::vector<float> d(v.size(), 0.f);
    for (size_t i = 1; i + 1 < v.size(); i++) d[i] = std::fabs(v[i + 1] - 2 * v[i] + v[i - 1]);
    int k = 0;
    for (size_t i = 220; i + 220 < d.size(); i++) {
        if (d[i] <= .0006f) continue;
        std::vector<float> m(d.begin() + i - 220, d.begin() + i + 220);
        std::nth_element(m.begin(), m.begin() + 220, m.end());
        if (d[i] / (m[220] + 1e-6f) > 6) { if (getenv("DBG") && k < 4) std::printf("      at %zu: d2 %.5f ratio %.1f\n", i, d[i], d[i] / (m[220] + 1e-6f)); k++; i += 220; }
    }
    return k;
}
static float freq(const std::vector<float>& v, size_t a, size_t b) {
    double first = -1, last = -1; int n = 0;
    for (size_t i = a + 1; i < b; i++) if (v[i - 1] <= 0 && v[i] > 0) { const double x = i - 1 + v[i - 1] / (v[i - 1] - v[i]); if (first < 0) first = x; else n++; last = x; }
    return n > 0 ? float(n * double(kSr) / (last - first)) : 0;
}
static void fft(std::vector<double>& re, std::vector<double>& im) {
    const size_t n = re.size();
    for (size_t i = 1, j = 0; i < n; i++) { size_t bit = n >> 1; for (; j & bit; bit >>= 1) j ^= bit; j ^= bit; if (i < j) { std::swap(re[i], re[j]); std::swap(im[i], im[j]); } }
    for (size_t len = 2; len <= n; len <<= 1) {
        const double a = -6.283185307179586 / double(len);
        for (size_t i = 0; i < n; i += len) for (size_t k = 0; k < len / 2; k++) {
            const double c = std::cos(a * double(k)), s = std::sin(a * double(k)), ur = re[i + k], ui = im[i + k];
            const double vr = re[i + k + len / 2] * c - im[i + k + len / 2] * s, vi = re[i + k + len / 2] * s + im[i + k + len / 2] * c;
            re[i + k] = ur + vr; im[i + k] = ui + vi; re[i + k + len / 2] = ur - vr; im[i + k + len / 2] = ui - vi;
        }
    }
}
// long-term power spectrum, Hann frames of 8192
static std::vector<double> power(const std::vector<float>& v, size_t from = 4096) {
    const size_t N = 8192; std::vector<double> p(N / 2, 0); int k = 0;
    for (size_t at = from; at + N <= v.size(); at += N / 2, k++) {
        std::vector<double> re(N), im(N, 0);
        for (size_t i = 0; i < N; i++) re[i] = v[at + i] * (.5 - .5 * std::cos(6.283185307179586 * double(i) / N));
        fft(re, im);
        for (size_t i = 0; i < N / 2; i++) p[i] += re[i] * re[i] + im[i] * im[i];
    }
    for (double& x : p) x /= std::max(1, k);
    return p;
}

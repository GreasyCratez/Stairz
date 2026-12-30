// sz_engine.h - Stairz DSP: two pitch lines walking a staircase of up to 16 steps.
//
// SPDX-License-Identifier: MIT, (c) 2026 GreasyCratez.
//
// Signal flow (the dry path stays stereo; the wet path is mono until the two lines are spread):
//
//   in L/R --+------------------------------------------------------------ x dry(mix) --+
//            +-> mono x --+--> ring --> shifter 1 (line 1) --+                          +--> x Level --> out
//                         |      \----> shifter 2 (line 2) --+-> tone -> spread -> x wet(mix)
//                         |      ^                           |
//                         |      +-- soft clip <- feedback <- 80 ms <-+
//                         +-> attack detector (restarts the read heads; clocks the steps in Play mode)
//
// The shifter is a read head on a delay line that moves at the new speed. When it runs out of line it jumps and
// cross-fades, to the spot a short correlation search finds best (our copy of the Tralalaz / Triadz method). Two
// changes: the head reads through a band-limiting filter chosen by the pitch ratio, and on a new attack the head is
// placed so that the attack is heard once, about 24 ms later, and no jump may go back over it.
//
// Realtime: all memory is taken in the constructor; process() allocates, locks and prints nothing.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace sz {

constexpr int kSteps = 16, kCtl = 32, kLanes = 6;
constexpr int kOff = 100;                       // "line 2 off" as a semitone value
constexpr float kLatencyMs = 24.f, kFbkMs = 80.f;

// ---- scales: intervals above the played note, one bit per semitone -------------------------------------------------
constexpr int kScales = 15, kDetune = 13;
inline const char* const* scaleNames()
{
    static const char* const n[kScales] = {"Major", "Minor", "Pent Maj", "Pent Min", "Maj Triad", "Min Triad", "Major 7", "Minor 7",
                                           "Melodic Min", "Harm Min", "Blues 6", "Blues 7", "Chromatic", "Detune", "5ths+Oct"};
    return n;
}
inline int scaleMask(int s)
{
    auto m = [](std::initializer_list<int> v) { int b = 0; for (int x : v) b |= 1 << x; return b; };
    static const int t[kScales] = {
        m({0, 2, 4, 5, 7, 9, 11}), m({0, 2, 3, 5, 7, 8, 10}), m({0, 2, 4, 7, 9}), m({0, 3, 5, 7, 10}), m({0, 4, 7}), m({0, 3, 7}),
        m({0, 4, 7, 11}), m({0, 3, 7, 10}), m({0, 2, 3, 5, 7, 9, 11}), m({0, 2, 3, 5, 7, 8, 11}), m({0, 3, 5, 6, 7, 10}),
        m({0, 2, 3, 5, 6, 9, 10}), 0xfff, 0xfff, m({0, 7})};
    return t[std::max(0, std::min(kScales - 1, s))];
}
// the nearest scale interval to v (-12..12); ties go towards unison. Detune: the knob's travel is +-2 semitones.
inline float snap(int v, int scale)
{
    if (scale == kDetune) return float(v) * (2.f / 12.f);
    const int mask = scaleMask(scale);
    for (int d = 0; d < 7; d++) {
        const int a = v > 0 ? v - d : v + d, b = v > 0 ? v + d : v - d;
        if (mask & (1 << ((a % 12 + 12) % 12))) return float(a);
        if (mask & (1 << ((b % 12 + 12) % 12))) return float(b);
    }
    return float(v);
}

// ---- the reading filter: windowed sinc, one bank per range of pitch ratios -----------------------------------------
struct Sinc
{
    static constexpr int kTaps = 48, kPhases = 256, kBanks = 5;
    float t[kBanks][kPhases + 1][kTaps];
    static double bessel(double x) { double s = 1, k = 1; for (int i = 1; i < 30; i++) { k *= (x / 2) / i; s += k * k; } return s; }
    Sinc()
    {
        static const double cut[kBanks] = {.90, .70, .57, .47, .415};   // of Nyquist
        const double beta = 6.2, pi = 3.14159265358979323846;
        for (int b = 0; b < kBanks; b++)
            for (int p = 0; p <= kPhases; p++) {
                double sum = 0;
                for (int i = 0; i < kTaps; i++) {
                    const double x = i - (kTaps / 2 - 1) - double(p) / kPhases;
                    const double r = x / (kTaps / 2);
                    const double w = r * r < 1 ? bessel(beta * std::sqrt(1 - r * r)) / bessel(beta) : 0;
                    const double s = std::fabs(x) < 1e-9 ? cut[b] : std::sin(pi * cut[b] * x) / (pi * x);
                    t[b][p][i] = float(s * w); sum += s * w;
                }
                for (int i = 0; i < kTaps; i++) t[b][p][i] = float(t[b][p][i] / sum);
            }
    }
    static const Sinc& get() { static const Sinc s; return s; }
    static int bankFor(float ratio) { return ratio <= 1.001f ? 0 : ratio <= 1.261f ? 1 : ratio <= 1.499f ? 2 : ratio <= 1.783f ? 3 : 4; }
};

// ---- one line's shifter: reads the shared ring --------------------------------------------------------------------
class Shifter
{
public:
    static constexpr int kCorr = 256;
    void prepare(float fs, int ringLen)
    {
        mask_ = ringLen - 1;
        lo_ = std::max(float(Sinc::kTaps / 2 + 2), .003f * fs);
        hi_ = lo_ + .040f * fs;
        span_ = int(.020f * fs);
        xfBase_ = int(.010f * fs);
        xfAttack_ = int(.001f * fs) + 1;
        lat_ = kLatencyMs * .001f * fs;
        guard_ = .006f * fs;
        reset();
    }
    void reset() { d1_ = d2_ = lat_; xf_ = -1; last_ = last2_ = res_ = 0.f; cut_ = false; }
    void setTorn(float g) { torn_ = g; }
    // a new attack: put the head where it will reach that attack about kLatencyMs from now.
    // A hard hit gets a 1 ms change, so that it is never heard twice. A note that fades in has nothing to hide so
    // short a change behind: it gets the long, matched crossfade of an ordinary splice.
    void attack(const float* ring, int w, float x, float ratio)   // x: the sample that comes after ring[w]
    {
        const float want = std::max(lo_ + 2.f, std::min(hi_, lat_ * ratio));
        cut_ = xf_ >= 0;                                   // a crossfade is under way: process() bridges the cut
        const int recent = xfAttack_ + xfAttack_ / 2, back = recent + xfBase_;
        // level and edge (the second difference), the last 1.5 ms against the 10 ms before
        float now = std::fabs(x), before = 0.f, edge = std::fabs(x - 2.f * ring[w & mask_] + ring[(w - 1) & mask_]), edgeBefore = 0.f;
        for (int j = 0; j < back; j++) {
            const float v = ring[(w - j) & mask_], e = std::fabs(v - 2.f * ring[(w - j - 1) & mask_] + ring[(w - j - 2) & mask_]);
            if (j < recent) { now = std::max(now, std::fabs(v)); edge = std::max(edge, e); }
            else { before = std::max(before, std::fabs(v)); edgeBefore = std::max(edgeBefore, e); }
        }
        if (now > kHard * before || edge > kHard * edgeBefore) { d2_ = want; xfLen_ = xfAttack_; xf_ = 0; return; }
        const int half = span_ / 4, c0 = std::max(int(lo_) + 2, int(want) - half);
        const int ref = int(d1_);
        xfLen_ = xfBase_; xf_ = 0;
        d2_ = float(match(ring, w, ref, c0, std::max(c0 + 32, std::min(int(hi_), int(want) + half)))) + d1_ - float(ref);
    }
    // w = ring index of the newest sample, age = samples since the last attack
    inline float process(const float* ring, int w, float ratio, int bank, float age)
    {
        float y = read(ring, w, ratio, bank, age);
        if (cut_) { res_ = 2.f * last_ - last2_ - y; resN_ = xfBase_ / 3; resAt_ = 0; cut_ = false; }
        if (res_ != 0.f) {
            const float t = float(resAt_) / float(resN_);
            y += res_ * (1.f - t * t * (3.f - 2.f * t));
            if (++resAt_ >= resN_) res_ = 0.f;
        }
        last2_ = last_; last_ = y;
        return y;
    }
    float delay() const { return d1_; }

private:
    static constexpr float kHard = 2.2f;
    inline float read(const float* ring, int w, float ratio, int bank, float age)
    {
        const float adv = ratio - 1.f;
        float y;
        if (xf_ >= 0) {
            const float t = float(xf_) / float(xfLen_), g = t * t * (3.f - 2.f * t);
            y = tap(ring, w, d1_, bank) * (1.f - g) + tap(ring, w, d2_, bank) * g;
            d1_ = clampD(d1_ - adv); d2_ = clampD(d2_ - adv);
            if (++xf_ >= xfLen_) { d1_ = d2_; xf_ = -1; }
            return y;
        }
        y = tap(ring, w, d1_, bank);
        d1_ -= adv;
        const float a = std::fabs(adv);
        const float room = .5f * (hi_ - lo_ - float(span_)) - 2.f;
        int xf = a * float(xfBase_) > room ? std::max(32, int(room / a)) : xfBase_;
        const float need = a * float(xf) + 2.f;
        if (adv > 0.f && d1_ - lo_ < need - 4.f) xf = std::max(32, std::min(xf, int((d1_ - lo_) / a)));   // little room left: a shorter fade, never a stalled head
        if ((adv > 0.f && d1_ < lo_ + need) || (adv < 0.f && d1_ > hi_ - need) || d1_ > hi_ + 1.f) splice(ring, w, adv, xf, need, age);
        d1_ = clampD(d1_);
        return y;
    }
    float clampD(float d) const { return std::max(float(Sinc::kTaps / 2 + 1), std::min(hi_ + 64.f, d)); }
    void splice(const float* ring, int w, float adv, int xf, float need, float age)
    {
        int c0, c1;
        if (adv > 0.f) {                                   // rising pitch: go back, but never over the last attack
            const float top = std::min(hi_, std::max(lo_ + need + 32.f, age - guard_));
            c1 = int(top); c0 = std::max(int(lo_ + need), std::max(c1 - span_, std::min(int(lo_ + 2.f * need), c1 - span_ / 3)));   // room for the next fade too
        } else { c0 = int(lo_ + need); c1 = c0 + span_; }
        if (c1 <= c0) c1 = c0 + 32;
        const int ref = int(d1_);
        const float frac = d1_ - float(ref);
        xfLen_ = xf; xf_ = 0;
        if (torn_ > 0.f) {
            rng_ = rng_ * 1664525u + 1013904223u;
            if (float(rng_ >> 8) * (1.f / 16777216.f) < torn_) {
                rng_ = rng_ * 1664525u + 1013904223u;
                d2_ = float(c0 + int((rng_ >> 8) % uint32_t(c1 - c0))) + frac;
                xfLen_ = std::max(16, int(float(xf) * (1.f - .9f * torn_)));
                return;
            }
        }
        d2_ = float(match(ring, w, ref, c0, c1)) + frac;
    }
    // the place between c0 and c1 whose sound is most like the sound at ref
    int match(const float* ring, int w, int ref, int c0, int c1) const
    {
        float best = -2.f; int bestD = (c0 + c1) / 2;
        for (int pass = 0; pass < 2; ++pass) {
            const int from = pass == 0 ? c0 : std::max(c0, bestD - 3);
            const int to = pass == 0 ? c1 : std::min(c1, bestD + 3);
            const int step = pass == 0 ? 3 : 1, cs = pass == 0 ? 4 : 2;
            float saa = 0.f;
            for (int j = 0; j < kCorr; j += cs) { const float a = ring[(w - ref - j) & mask_]; saa += a * a; }
            best = -2.f;
            for (int d = from; d <= to; d += step) {
                float sab = 0.f, sbb = 0.f;
                for (int j = 0; j < kCorr; j += cs) {
                    const float a = ring[(w - ref - j) & mask_], b = ring[(w - d - j) & mask_];
                    sab += a * b; sbb += b * b;
                }
                const float c = sab / std::sqrt(saa * sbb + 1e-12f);
                if (c > best) { best = c; bestD = d; }
            }
        }
        return bestD;
    }
    inline float tap(const float* ring, int w, float d, int bank) const
    {
        const float pos = float(w) - d + float(mask_ + 1);
        const int i = int(pos);
        const int ph = int((pos - float(i)) * Sinc::kPhases + .5f);
        const float* k = Sinc::get().t[bank][ph];
        const int at = (i - (Sinc::kTaps / 2 - 1)) & mask_;
        const float* s = ring + at;                        // the ring has kTaps mirrored samples past its end
        float a = 0.f, b = 0.f, c = 0.f, e = 0.f;
        for (int j = 0; j < Sinc::kTaps; j += 4) { a += s[j] * k[j]; b += s[j + 1] * k[j + 1]; c += s[j + 2] * k[j + 2]; e += s[j + 3] * k[j + 3]; }
        return a + b + c + e;
    }
    int mask_ = 16383, xf_ = -1, xfLen_ = 441, xfBase_ = 441, xfAttack_ = 45, span_ = 882;
    float d1_ = 1058.f, d2_ = 1058.f, lo_ = 132.f, hi_ = 1896.f, lat_ = 1058.f, guard_ = 265.f, torn_ = 0.f;
    float last_ = 0.f, last2_ = 0.f, res_ = 0.f; int resAt_ = 0, resN_ = 147; bool cut_ = false;
    uint32_t rng_ = 0x2545f491u;
};

// ---- what the plugin hands the engine -----------------------------------------------------------------------------
// Stored step codes (as the parameters give them):
//   p1: 0 Main, 1..25 = -12..+12        p2: the same, 26 = Off        a1, a2: 0 Same, 1..25 (a2 26 = Off)
//   len: 0..5 = 1/4x, 1/2x, 1x (Main), 2x, 3x, 4x          mix, fbk, gld: 0 Main, 1..101 = 0..100 %
struct Step { int p1 = 0, p2 = 0, len = 2, mix = 0, fbk = 0, gld = 0, a1 = 0, a2 = 0; };
struct Settings
{
    float outGain = 1.f;
    double rateQ = .5;                  // quarter notes per step
    int steps = 8, dir = 0, clock = 0;  // dir: Forward, Reverse, Back+Forth, Random, Stumble; clock: Tempo, Play, Button
    int line1 = 0, line2 = kOff, scale = 0, glideType = 0, altEvery = 0;
    float glide = 0.f, fbk = 0.f, tone = 1.f, mix = .4f, sense = .5f, width = 0.f;
    bool engage = true, pause = false;
    int rndMode[kLanes] = {};           // 0 off, 1 every pass, 2 on Roll
    float chance[kLanes] = {};
    Step st[kSteps];
    float shuffle = 0, stuck = 0, drag = 0, sour = 0, torn = 0, flip = 0, hiccup = 0;   // BENT, all 0 = stock
    double bpm = 120.0, ppq = 0.0;
    bool playing = false;
};

struct Rng
{
    uint32_t s = 0x51a1735u;
    uint32_t next() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }
    float uni() { return float(next() >> 8) * (1.f / 16777216.f); }
    int below(int n) { return n > 0 ? int(next() % uint32_t(n)) : 0; }
};

class Engine
{
public:
    static constexpr int kRing = 16384;

    Engine() : ring_(kRing + Sinc::kTaps, 0.f), fbuf_(size_t(kFbkMs * .001f * 192000) + 8, 0.f) { (void)Sinc::get(); }

    void prepare(float fs)
    {
        fs_ = std::max(8000.f, std::min(96000.f, fs));
        sh_[0].prepare(fs_, kRing); sh_[1].prepare(fs_, kRing);
        fLen_ = std::max(16, int(kFbkMs * .001f * fs_));
        slew_ = 1.f - std::exp(-1.f / (.004f * fs_));
        slew2_ = 1.f - std::exp(-1.f / (.0025f * fs_));
        ratK_ = 1.f - std::exp(-1.f / (.002f * fs_));
        actStep_ = 1.f / (.015f * fs_);
        envRel_ = std::exp(-1.f / (.008f * fs_));
        slowA_ = 1.f - std::exp(-1.f / (.030f * fs_));
        fbLpA_ = 1.f - std::exp(-6.2831853f * 6000.f / fs_);
        fbHpA_ = 1.f - std::exp(-6.2831853f * 60.f / fs_);
        reset();
    }
    void reset()
    {
        sh_[0].reset(); sh_[1].reset();
        std::fill(ring_.begin(), ring_.end(), 0.f);
        std::fill(fbuf_.begin(), fbuf_.end(), 0.f);
        w_ = fw_ = 0; ctl_ = 0; env_ = slowEnv_ = 0.f; age_ = 1 << 24; hold_ = 0;
        tone_ = tone2_ = fbLp_ = fbHp_ = 0.f;
        first_ = true; wasPlaying_ = false; onsets_ = 0;
        std::memset(over_, -1, sizeof over_);
        for (int l = 0; l < 2; l++) { target_[l] = aim_[l] = from_[l] = pos_[l] = semis_[l] = 0.f; ratio_[l] = rs_[l] = ra_[l] = 1.f; bank_[l] = 0; gain_[l] = 0.f; }
        g0_ = g1_ = g0a_ = g1a_ = 0.f; dry_ = drya_ = 1.f; wet_ = weta_ = 0.f; og_ = oga_ = 1.f; act_ = actP_ = 1.f; fbS_ = spr_ = fba_ = spra_ = 0.f; toneS_ = 1.f; shuffled_ = -1; stuckNow_ = false; alt_ = false;
        std::memset(flipped_, 0, sizeof flipped_); std::memset(sourness_, 0, sizeof sourness_);
        rng_ = Rng(); bent_ = Rng(); bent_.s = 0xb37u;
        restart();
    }

    // buttons
    void pressStep() { ++stepPress_; }
    void pressRestart() { ++restartPress_; }
    void pressRoll() { ++rollPress_; }

    // read-outs for the tests
    int position() const { return idx_; }
    int steps() const { return advances_; }
    int onsets() const { return onsets_; }
    bool alternate() const { return alt_; }
    float semis(int line) const { return semis_[line]; }
    float target(int line) const { return target_[line]; }
    int overlay(int lane, int step) const { return over_[lane][step]; }

    // in and out may be the same buffers
    void process(const Settings& s, const float* inL, const float* inR, float* outL, float* outR, int n)
    {
        for (int at = 0; at < n;) {
            if (ctl_ == 0) control(s, at);
            const int m = std::min(n - at, kCtl - ctl_);
            run(s, inL + at, inR + at, outL + at, outR + at, m);
            ctl_ = (ctl_ + m) % kCtl;
            at += m;
        }
    }

private:
    void restart()
    {
        idx_ = -1; advances_ = 0; passes_ = 0; alt_ = false; acc_ = 0.0; inPass_ = 0; bounce_ = 1; restarted_ = true;
    }

    // ---- the sequencer ----
    void newPass(const Settings& s)
    {
        ++passes_;
        if (s.altEvery > 0 && passes_ % s.altEvery == 0) alt_ = !alt_;
        for (int l = 0; l < kLanes; l++) if (s.rndMode[l] == 1) roll(s, l);
    }
    // random stands in front of the stored steps; it never writes them
    void roll(const Settings& s, int l)
    {
        for (int i = 0; i < kSteps; i++) {
            int v = -1;
            if (rng_.uni() < s.chance[l]) {
                switch (l) {
                case 0: case 1: v = 1 + rng_.below(25); break;
                case 2: v = 1 + rng_.below(4); break;              // 1/2x .. 3x
                case 3: v = 31 + rng_.below(71); break;            // 30..100 %
                case 4: v = 1 + rng_.below(81); break;             // 0..80 %
                default: v = 1 + rng_.below(101);
                }
            }
            over_[l][i] = v;
        }
    }
    void advance(const Settings& s)
    {
        const int n = std::max(1, std::min(kSteps, s.steps));
        ++advances_;
        if (idx_ < 0) { idx_ = s.dir == 1 ? n - 1 : s.dir == 3 ? rng_.below(n) : 0; inPass_ = 0; for (int l = 0; l < kLanes; l++) if (s.rndMode[l] == 1) roll(s, l); return; }
        if (s.hiccup > 0.f && bent_.uni() < s.hiccup * .6f) return;          // BENT: the same step again
        bool pass = false;
        switch (s.dir) {
        case 1: if (--idx_ < 0 || idx_ >= n) { idx_ = n - 1; pass = true; } break;
        case 2:
            if (n == 1) { idx_ = 0; pass = true; break; }
            idx_ += bounce_;
            if (idx_ >= n) { idx_ = n - 2; bounce_ = -1; }
            else if (idx_ <= 0) { idx_ = 0; bounce_ = 1; pass = true; }
            break;
        case 3: case 4:
            if (n > 1) idx_ = s.dir == 3 ? (std::min(idx_, n - 1) + 1 + rng_.below(n - 1)) % n
                                         : (std::min(idx_, n - 1) + (rng_.uni() < .65f ? 1 : n - 1)) % n;
            else idx_ = 0;
            if (++inPass_ >= n) { inPass_ = 0; pass = true; }
            break;
        default: if (++idx_ >= n) { idx_ = 0; pass = true; }
        }
        if (pass) newPass(s);
    }
    int playStep() const { return std::max(0, std::min(kSteps - 1, idx_)); }
    int value(const Settings& s, int lane, int i, int stored) const { return s.rndMode[lane] && over_[lane][i] >= 0 ? over_[lane][i] : stored; }
    double stepQ(const Settings& s)
    {
        static const float mult[6] = {.25f, .5f, 1.f, 2.f, 3.f, 4.f};
        const int i = playStep();
        const int m = std::max(0, std::min(5, value(s, 2, i, s.st[i].len)));
        return std::max(.0625, s.rateQ * mult[m]);
    }
    // the settings of the step now playing
    void load(const Settings& s)
    {
        const int i = playStep();
        const Step& st = s.st[i];
        for (int l = 0; l < 2; l++) {
            int code = l == 0 ? st.p1 : st.p2;
            const int a = l == 0 ? st.a1 : st.a2;
            if (alt_ && a != 0) code = a;
            code = value(s, l, i, code);
            int v = code == 0 ? (l == 0 ? s.line1 : s.line2) : code == 26 ? kOff : code - 13;
            on_[l] = v != kOff;
            if (v == kOff) continue;                               // an off line keeps its pitch while it fades
            if (s.flip > 0.f && flipped_[i] < s.flip) v = -v;      // BENT: stairs upside down
            float t = snap(v, s.scale);
            if (s.sour > 0.f) t += s.sour * sourness_[i] * .6f;    // BENT: out of tune
            if (l == 1 && s.stuck > 0.f && stuckNow_) continue;   // BENT: line 2 sticks
            target_[l] = t; raw_[l] = float(v);
        }
        const int m = value(s, 3, i, st.mix), f = value(s, 4, i, st.fbk), g = value(s, 5, i, st.gld);
        mix_ = m ? float(m - 1) * .01f : s.mix;
        fbk_ = f ? float(f - 1) * .01f : s.fbk;
        glide_ = g ? float(g - 1) * .01f : s.glide;
    }

    void control(const Settings& s, int offset)
    {
        for (int l = 0; l < 2; l++) sh_[l].setTorn(s.torn);
        const double qps = std::max(1.0, s.bpm) / 60.0 / fs_;
        bool moved = false;
        if (restartPress_ != restartSeen_) { restartSeen_ = restartPress_; restart(); }
        if (rollPress_ != rollSeen_) { rollSeen_ = rollPress_; for (int l = 0; l < kLanes; l++) if (s.rndMode[l] == 2) roll(s, l); moved = true; }
        if (!s.engage) restart();                                  // bypass rewinds the sequence

        // the MPC's transport: start on step 1 with it, and stay on its grid
        if (s.playing && s.clock == 0) {
            const double ppq = s.ppq + offset * s.bpm / 60.0 / fs_;
            if (!wasPlaying_ || std::fabs(ppq - ppqNext_) > .1) { restart(); const double r = std::max(.0625, s.rateQ); acc_ = ppq - r * std::floor(ppq / r); if (acc_ > r - .01) acc_ = 0; }
            ppqNext_ = ppq + qps * kCtl;
        }
        wasPlaying_ = s.playing;

        if (restarted_) { restarted_ = false; if (s.clock != 1) { advance(s); } moved = true; }
        while (stepSeen_ != stepPress_) { ++stepSeen_; advance(s); acc_ = 0; moved = true; }
        if (s.clock == 0 && !s.pause && s.engage) {
            const double d = s.drag > 0.f ? 1.0 - s.drag * (.35 + .15 * std::sin(advances_ * 1.7)) : 1.0;   // BENT: the clock drags
            acc_ += qps * kCtl * d;
            const double len = stepQ(s);
            if (acc_ >= len - qps * kCtl * .5) { acc_ -= len; advance(s); moved = true; }
        }
        if (moved) stuckNow_ = s.stuck > 0.f && bent_.uni() < s.stuck;
        if (moved && s.shuffle > 0.f) shuffled_ = bent_.uni() < s.shuffle ? bent_.below(std::max(1, s.steps)) : -1;
        if (moved) for (int i = 0; i < kSteps; i++) if (first_ || i == idx_) { flipped_[i] = bent_.uni(); sourness_[i] = bent_.uni() * 2.f - 1.f; }
        first_ = false;
        const int keep = idx_;
        if (s.shuffle > 0.f && shuffled_ >= 0) idx_ = shuffled_;       // BENT: another step's settings
        load(s);
        idx_ = keep;

        // glide
        const float sec = .5f * glide_ * glide_;
        for (int l = 0; l < 2; l++) {
            if (moved || target_[l] != aim_[l]) { aim_[l] = target_[l]; from_[l] = pos_[l]; }
            if (sec < .001f) pos_[l] = aim_[l];
            else {
                const float inc = std::max(.5f, std::fabs(aim_[l] - from_[l])) * float(kCtl) / (sec * fs_);
                pos_[l] += std::max(-inc, std::min(inc, aim_[l] - pos_[l]));
            }
            // stepped glide: only the scale's own notes on the way
            semis_[l] = s.glideType == 1 && pos_[l] != aim_[l] && s.scale != kDetune ? snap(int(std::lround(pos_[l])), s.scale) : pos_[l];
            ratio_[l] = std::exp(semis_[l] * .057762265f);
            bank_[l] = Sinc::bankFor(ratio_[l]);
        }
        const bool same = std::fabs(semis_[0] - semis_[1]) < .6f;
        const float g = on_[0] && on_[1] ? (same ? .50f : .61f) : .92f;
        const float g2 = g * (1.f - .2f * fbk_);      // the repeats add level: give it back
        gain_[0] = on_[0] ? g2 : 0.f; gain_[1] = on_[1] ? g2 : 0.f;
        dryT_ = mix_ >= .999f ? 0.f : std::cos(mix_ * 1.5707963f);
        wetT_ = std::sin(mix_ * 1.5707963f);
        toneA_ = s.tone >= .999f ? 1.f : 1.f - std::exp(-6.2831853f * std::min(.45f * fs_, 700.f * std::pow(2.f, s.tone * 4.7f)) / fs_);
        attackK_ = 4.6f - 2.8f * s.sense;
        floor_ = .04f - .036f * s.sense;
    }

    // dry and wet together can pass full scale on hot material: rounded off above 0.9, never past 0.99
    static float ceiling(float y)
    {
        const float a = std::fabs(y);
        if (a <= .9f) return y;
        const float e = a - .9f;
        return std::copysign(.9f + e / (1.f + e / .09f), y);
    }

    void run(const Settings& s, const float* inL, const float* inR, float* outL, float* outR, int n)
    {
        const float actT = s.engage ? 1.f : 0.f;
        const float spread = on_[0] && on_[1] ? s.width : 0.f;
        for (int i = 0; i < n; i++) {
            float l = inL[i], r = inR[i];
            if (!(l > -8.f && l < 8.f)) l = 0.f;
            if (!(r > -8.f && r < 8.f)) r = 0.f;
            const float x = .5f * (l + r), ax = std::fabs(x);

            // attack detector
            env_ = ax > env_ ? ax : env_ * envRel_;
            if (age_ < (1 << 24)) ++age_;
            if (env_ > slowEnv_ * attackK_ + floor_ && age_ > int(.070f * fs_)) {
                age_ = 0; ++onsets_;
                const int was = (w_ - 1) & (kRing - 1); for (int l = 0; l < 2; l++) sh_[l].attack(ring_.data(), was, x, ratio_[l]);
                if (s.clock == 1 && !s.pause && s.engage) { hold_ = 1; }
            }
            slowEnv_ += slowA_ * (ax - slowEnv_);
            if (hold_ && ++hold_ > 8) { hold_ = 0; advance(s); load(s); }

            // feedback path
            float back = fbuf_[size_t(fw_)];
            fbLp_ += fbLpA_ * (back - fbLp_);
            fbHp_ += fbHpA_ * (fbLp_ - fbHp_);
            fba_ += slew2_ * (fbk_ - fba_); fbS_ += slew2_ * (fba_ - fbS_);
            float fb = (fbLp_ - fbHp_) * fbS_ * .93f;
            fb = fb / std::sqrt(1.f + fb * fb);
            if (!(std::fabs(fb) > 1e-15f)) fb = 0.f;

            const float in = x + fb;
            ring_[size_t(w_)] = in;
            if (w_ < Sinc::kTaps) ring_[size_t(kRing + w_)] = in;

            // a few ms between two pitches, so a step change bends and does not knock
            ra_[0] += ratK_ * (ratio_[0] - ra_[0]); ra_[1] += ratK_ * (ratio_[1] - ra_[1]);
            rs_[0] += ratK_ * (ra_[0] - rs_[0]); rs_[1] += ratK_ * (ra_[1] - rs_[1]);
            if (std::fabs(ratio_[0] - rs_[0]) < 2e-5f) rs_[0] = ra_[0] = ratio_[0];
            if (std::fabs(ratio_[1] - rs_[1]) < 2e-5f) rs_[1] = ra_[1] = ratio_[1];
            const float a = sh_[0].process(ring_.data(), w_, rs_[0], bank_[0], float(age_));
            const float b = sh_[1].process(ring_.data(), w_, rs_[1], bank_[1], float(age_));
            w_ = (w_ + 1) & (kRing - 1);
            // two one-poles each, so a change of step starts gently as well as ending gently
            g0a_ += slew2_ * (gain_[0] - g0a_); g0_ += slew2_ * (g0a_ - g0_); g1a_ += slew2_ * (gain_[1] - g1a_); g1_ += slew2_ * (g1a_ - g1_);
            const float va = a * g0_, vb = b * g1_;
            const float sum = va + vb;
            fbuf_[size_t(fw_)] = sum;
            if (++fw_ >= fLen_) fw_ = 0;

            spra_ += slew2_ * (spread - spra_); spr_ += slew2_ * (spra_ - spr_);
            float wl = sum + spr_ * (va - vb), wr = sum - spr_ * (va - vb);
            toneS_ += slew_ * (toneA_ - toneS_);
            tone_ += toneS_ * (wl - tone_); tone2_ += toneS_ * (wr - tone2_);

            drya_ += slew2_ * (dryT_ - drya_); dry_ += slew2_ * (drya_ - dry_);
            weta_ += slew2_ * (wetT_ - weta_); wet_ += slew2_ * (weta_ - wet_);
            oga_ += slew2_ * (s.outGain - oga_); og_ += slew2_ * (oga_ - og_);
            actP_ = actT > actP_ ? std::min(1.f, actP_ + actStep_) : std::max(0.f, actP_ - actStep_);
            act_ = actP_ * actP_ * (3.f - 2.f * actP_);
            const float yl = ceiling((l * dry_ + tone_ * wet_) * og_), yr = ceiling((r * dry_ + tone2_ * wet_) * og_);
            if (act_ == 0.f) { outL[i] = inL[i]; outR[i] = inR[i]; }
            else if (act_ == 1.f) { outL[i] = yl; outR[i] = yr; }
            else { outL[i] = inL[i] + act_ * (yl - inL[i]); outR[i] = inR[i] + act_ * (yr - inR[i]); }
        }
        if (std::fabs(tone_) < 1e-15f) tone_ = 0.f;
        if (std::fabs(tone2_) < 1e-15f) tone2_ = 0.f;
        if (std::fabs(fbLp_) < 1e-15f) fbLp_ = 0.f;
        if (std::fabs(fbHp_) < 1e-15f) fbHp_ = 0.f;
        if (slowEnv_ < 1e-15f) slowEnv_ = 0.f;
        if (env_ < 1e-15f) env_ = 0.f;
    }

    std::vector<float> ring_, fbuf_;
    Shifter sh_[2];
    Rng rng_, bent_;
    float fs_ = 44100.f, slew_ = .006f, envRel_ = .997f, slowA_ = .0008f, fbLpA_ = .5f, fbHpA_ = .01f;
    int w_ = 0, fw_ = 0, fLen_ = 3528, ctl_ = 0, age_ = 1 << 24, hold_ = 0, onsets_ = 0;
    float env_ = 0, slowEnv_ = 0, attackK_ = 3.2f, floor_ = .02f;
    int idx_ = -1, advances_ = 0, passes_ = 0, inPass_ = 0, bounce_ = 1, shuffled_ = -1;
    bool stuckNow_ = false, alt_ = false, restarted_ = true, wasPlaying_ = false, first_ = true;
    double acc_ = 0, ppqNext_ = 0;
    int stepPress_ = 0, stepSeen_ = 0, restartPress_ = 0, restartSeen_ = 0, rollPress_ = 0, rollSeen_ = 0;
    int over_[kLanes][kSteps];
    float flipped_[kSteps] = {}, sourness_[kSteps] = {};
    float target_[2] = {0, 0}, aim_[2] = {0, 0}, from_[2] = {0, 0}, pos_[2] = {0, 0}, semis_[2] = {0, 0}, ratio_[2] = {1, 1}, raw_[2] = {0, 0};
    int bank_[2] = {0, 0};
    bool on_[2] = {true, false};
    float gain_[2] = {0, 0}, g0_ = 0, g1_ = 0, mix_ = .4f, fbk_ = 0, glide_ = 0;
    float dryT_ = 1, wetT_ = 0, dry_ = 1, wet_ = 0, og_ = 1, act_ = 1, fbS_ = 0, spr_ = 0, toneA_ = 1, toneS_ = 1;
    float oga_ = 1, fba_ = 0, spra_ = 0, slew2_ = .009f, drya_ = 1, weta_ = 0, g0a_ = 0, g1a_ = 0, ratK_ = .0075f, actStep_ = .0015f, actP_ = 1, rs_[2] = {1, 1}, ra_[2] = {1, 1};
    float tone_ = 0, tone2_ = 0, fbLp_ = 0, fbHp_ = 0;
};

}  // namespace sz

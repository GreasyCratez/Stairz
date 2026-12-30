// The engine and the plugin, measured. Every line that says "ok" / "FAIL" is a limit; the numbers go into docs/DESIGN.md.
#define STAIRZ_NO_ENTRY
#include "../src/Stairz.cpp"
#include "common.h"
#include "signals.h"
#include "sources.h"
#include <chrono>
#include <cstring>

static Out play(sz::Engine& e, sz::Settings s, const std::vector<float>& in, int block = 128)
{
    Out o; o.l = in; o.r = in;
    const double ppq0 = s.ppq;
    for (size_t at = 0; at < in.size(); at += size_t(block)) {
        const int m = int(std::min(in.size() - at, size_t(block)));
        s.ppq = ppq0 + double(at) * s.bpm / 60.0 / kSr;
        e.process(s, o.l.data() + at, o.r.data() + at, o.l.data() + at, o.r.data() + at, m);
    }
    return o;
}
static std::vector<float> make(const Src& src, float sec) { std::vector<float> v(size_t(sec * kSr)); for (size_t i = 0; i < v.size(); i++) v[i] = src(int(i)); return v; }
// one held line, wet only
static sz::Settings held(int semi)
{
    sz::Settings s; s.scale = 12; s.mix = 1; s.fbk = 0; s.glide = 0; s.steps = 1; s.line1 = semi; s.line2 = sz::kOff; s.tone = 1; return s;
}
static float binAmp(const std::vector<float>& v, double hz, size_t a, size_t b)
{
    double re = 0, im = 0, ws = 0;
    for (size_t i = a; i < b; i++) {
        const double win = .5 - .5 * std::cos(6.283185307179586 * double(i - a) / double(b - a)), w = 6.283185307179586 * hz * double(i) / kSr;
        re += v[i] * win * std::cos(w); im += v[i] * win * std::sin(w); ws += win;
    }
    return float(2 * std::sqrt(re * re + im * im) / ws);
}
static float centsOff(const std::vector<float>& v, double want)
{
    double best = 0, bf = want;
    for (double c = -30; c <= 30; c += 1) { const double f = want * std::pow(2.0, c / 1200); const double a = binAmp(v, f, 22050, v.size()); if (a > best) { best = a; bf = f; } }
    return float(1200 * std::log2(bf / want));
}
// how many separate bursts stand in the output
static int bursts(const std::vector<float>& v, float thr, int gap)
{
    int n = 0, quietFor = gap;
    for (float x : v) { if (std::fabs(x) > thr) { if (quietFor >= gap) n++; quietFor = 0; } else ++quietFor; }
    return n;
}

int main()
{
    std::printf("plugin\n");
    { Stairz p; std::printf("      %d parameters, %d programs\n", p.numParams(), p.numPrograms()); check(p.numParams() == kCount && p.numPrograms() >= 24, "parameter and program count"); }

    std::printf("scales\n");
    {
        bool in = true;
        for (int s = 0; s < sz::kScales; s++) { if (s == sz::kDetune) continue; for (int v = -12; v <= 12; v++) { const int q = int(sz::snap(v, s)); in &= (sz::scaleMask(s) >> ((q % 12 + 12) % 12)) & 1; in &= std::abs(q - v) <= 6; } }
        check(in && sz::kScales == 15, "15 scales; every snapped interval is in its scale");
        check(sz::snap(3, 0) == 2 && sz::snap(-12, 4) == -12 && std::fabs(sz::snap(12, sz::kDetune) - 2.f) < 1e-6f, "Major 3 -> 2; Detune +12 = +2 semitones");
    }

    std::printf("off is dry\n");
    {
        sz::Settings s; s.engage = false; s.fbk = 1; s.mix = 1;
        const auto in = make(hiss(.9f), 1);
        sz::Engine e; e.prepare(kSr); play(e, sz::Settings(), in); play(e, s, in); const Out o = play(e, s, in);
        check(o.l == in && o.r == in, "Engage off: bit-identical");
        sz::Engine f; f.prepare(kSr); sz::Settings d; d.mix = 0; const Out o2 = play(f, d, in);
        float m = 0; for (size_t i = 4410; i < in.size(); i++) m = std::max(m, std::fabs(o2.l[i] - in[i]));
        check(m < 1e-5f, "Mix 0: the input");
    }

    std::printf("pitch\n");
    {
        float worst = 0, weakest = 1e9f; const auto in = make(sine(330, .3f), 2);
        for (int semi = -12; semi <= 12; semi++) {
            sz::Engine e; e.prepare(kSr); const Out o = play(e, held(semi), in);
            const double want = 330 * std::pow(2.0, semi / 12.0);
            worst = std::max(worst, std::fabs(centsOff(o.l, want))); weakest = std::min(weakest, db(rms(o.l, 22050) / rms(in, 22050)));
        }
        std::printf("      worst %.1f cents over -12..+12, weakest level %.1f dB\n", worst, weakest);
        check(worst <= 5.f && weakest > -3.f, "every interval within 5 cents");
        worst = 0;
        for (int sc = 0; sc < sz::kScales; sc++) {
            sz::Engine e; e.prepare(kSr); sz::Settings s = held(7); s.scale = sc; s.line2 = -5; const Out o = play(e, s, in);
            for (int l = 0; l < 2; l++) worst = std::max(worst, std::fabs(centsOff(o.l, 330 * std::pow(2.0, double(sz::snap(l ? -5 : 7, sc)) / 12.0))));
        }
        std::printf("      two lines in all 15 scales: worst %.1f cents\n", worst);
        check(worst <= 6.f, "both lines in tune in every scale");
    }

    std::printf("attacks\n");
    {
        // a short 2 kHz knock every half second
        std::vector<float> in(size_t(kSr * 4), 0.f);
        for (size_t k = 11025; k + 400 < in.size(); k += 22050) for (int i = 0; i < 300; i++) in[k + size_t(i)] = .5f * std::sin(6.2831853f * 2000 * i / kSr) * std::exp(-i / 60.f);
        int wrong = 0; float lo = 99, hi = 0, loud = 99;
        for (int semi = -12; semi <= 12; semi++) {
            sz::Engine e; e.prepare(kSr); const Out o = play(e, held(semi), in);
            const int n = bursts(o.l, .03f, int(kSr * .004f)); if (n != 8) { wrong++; std::printf("      %+d: %d bursts for 8 knocks\n", semi, n); }
            for (size_t k = 11025 + 22050; k + 4000 < in.size(); k += 22050) {
                size_t at = k; float p = 0; for (size_t i = k; i < k + 4000; i++) if (std::fabs(o.l[i]) > p) { p = std::fabs(o.l[i]); at = i; }
                const float ms = float(at - k) * 1000 / kSr; lo = std::min(lo, ms); hi = std::max(hi, ms); loud = std::min(loud, db(p / .4f));
            }
        }
        std::printf("      latency of an attack %.1f .. %.1f ms; quietest knock %.1f dB\n", lo, hi, loud);
        check(wrong == 0, "every knock comes out exactly once, all 25 intervals");
        check(hi < 32, "attack latency under 32 ms");
    }

    std::printf("held chord\n");
    {
        const auto in = make([](int i) { const float t = i / kSr; return .12f * (std::sin(6.2831853f * 220 * t) + std::sin(6.2831853f * 277.18f * t) + std::sin(6.2831853f * 329.63f * t)); }, 6);
        for (int semi : {-12, -5, 0, 4, 7, 12}) {
            sz::Engine e; e.prepare(kSr); const Out o = play(e, held(semi), in);
            std::vector<float> r; for (size_t a = 22050; a + 2205 <= o.l.size(); a += 2205) { double s = 0; for (size_t i = a; i < a + 2205; i++) s += double(o.l[i]) * o.l[i]; r.push_back(float(std::sqrt(s / 2205))); }
            float mn = 1e9f, mx = 0; for (float x : r) { mn = std::min(mn, x); mx = std::max(mx, x); }
            std::printf("      %+3d: level wobble %.1f dB (50 ms windows), mean %+.1f dB, attacks heard %d\n", semi, db(mx / mn), db(rms(o.l, 22050) / rms(in, 22050)), e.onsets());
            check(db(mx / mn) < 9.f && e.onsets() <= 1, "chord: no false attacks, wobble under 9 dB");
        }
    }

    std::printf("aliases (pitched up)\n");
    {
        for (int semi : {4, 7, 12}) {
            const float r = std::pow(2.f, semi / 12.f); float worst = -200;
            for (float hz : {14000.f, 16000.f, 19000.f}) {
                if (hz * r < kSr * .5f) continue;
                sz::Engine e; e.prepare(kSr); const Out o = play(e, held(semi), make(sine(hz, .3f), 2));
                worst = std::max(worst, db(rms(o.l, 22050) / (.3f * .7071f)));
            }
            std::printf("      %+d: what folds back is %.1f dB\n", semi, worst);
            check(worst < -50.f, "input above the new Nyquist stays 50 dB down");
            sz::Engine e; e.prepare(kSr); const Out o = play(e, held(semi), make(sine(4000, .3f), 3));
            const double f = 4000 * std::pow(2.0, semi / 12.0); double out = 0, all = 0;
            const auto p = power(o.l, 22050); const double binHz = kSr / 8192.0;
            for (size_t i = 8; i < p.size(); i++) { all += p[i]; if (std::fabs(i * binHz - f) > 60) out += p[i]; }
            std::printf("      %+d, 4 kHz sine: everything more than 60 Hz from the note %.1f dB\n", semi, 10 * std::log10(out / all));
            check(10 * std::log10(out / all) < -40, "clean shifted treble");
        }
    }

    std::printf("the clock\n");
    {
        const auto in = make(quiet(), 8);
        for (double bpm : {80.0, 160.0}) for (int playing = 0; playing < 2; playing++) {
            float worst = 0;
            for (const Div& d : kRates) {
                sz::Engine e; e.prepare(kSr); sz::Settings s; s.bpm = bpm; s.rateQ = d.quarters; s.steps = 16; s.playing = playing != 0; s.ppq = 0;
                std::vector<double> at; float l[32] = {}, r[32] = {}; int last = 0;
                for (int i = 0; i < int(kSr * 8) / 32; i++) { s.ppq = i * 32 * bpm / 60 / kSr; std::memset(l, 0, sizeof l); e.process(s, l, l, l, r, 32); if (e.steps() != last) { last = e.steps(); at.push_back(i * 32.0 / kSr); } }
                const double want = d.quarters * 60 / bpm;
                for (size_t k = 0; k < at.size(); k++) worst = std::max(worst, float(std::fabs(at[k] - at[0] - k * want) * 1000));
            }
            std::printf("      %.0f bpm, transport %s: worst step %.2f ms from the grid\n", bpm, playing ? "playing" : "stopped", worst);
            check(worst < 2.f, "steps on time at every rate");
        }
        sz::Engine e; e.prepare(kSr); sz::Settings s; s.pause = true; play(e, s, in); const int n = e.steps(); e.pressStep(); play(e, s, make(quiet(), .1f));
        check(e.steps() == n + 1 && n == 1, "Pause holds; Step moves one");
        s.pause = false; play(e, s, in); e.pressRestart(); s.pause = true; play(e, s, make(quiet(), .1f));
        check(e.position() == 0, "Restart goes to step 1");
        e.prepare(kSr); sz::Settings b; b.clock = 2; play(e, b, in); check(e.steps() == 1, "Button clock: nothing moves by itself");
    }

    std::printf("directions and lengths\n");
    {
        auto walk = [](int dir, int n) { sz::Engine e; e.prepare(kSr); sz::Settings s; s.dir = dir; s.steps = n; s.clock = 2; std::vector<int> v; float l[32] = {}, r[32] = {};
            e.process(s, l, l, l, r, 32); v.push_back(e.position()); for (int i = 0; i < 40; i++) { e.pressStep(); e.process(s, l, l, l, r, 32); v.push_back(e.position()); } return v; };
        const auto f = walk(0, 4), rv = walk(1, 4), bf = walk(2, 4), rn = walk(3, 8), st = walk(4, 8);
        check(f[0] == 0 && f[3] == 3 && f[4] == 0 && rv[0] == 3 && rv[1] == 2 && rv[4] == 3, "Forward and Reverse");
        check(bf[3] == 3 && bf[4] == 2 && bf[6] == 0 && bf[7] == 1, "Back+Forth turns at the ends");
        bool a = true, b = true; for (size_t i = 1; i < rn.size(); i++) { a &= rn[i] != rn[i - 1] && rn[i] < 8; const int d = (st[i] - st[i - 1] + 8) % 8; b &= d == 1 || d == 7; }
        check(a && b, "Random never repeats a step; Stumble moves one either way");
        bool ok = true; for (int n = 1; n <= 16; n++) { const auto w = walk(0, n); int mx = 0; for (int x : w) mx = std::max(mx, x); ok &= mx == n - 1; } check(ok, "1 to 16 steps");
        sz::Engine e; e.prepare(kSr); sz::Settings s; s.steps = 2; s.rateQ = .5; s.st[0].len = 4; play(e, s, make(quiet(), 4.f));
        check(e.steps() >= 8 && e.steps() <= 10, "length multiplier: a 3x step lasts three rates");
    }

    std::printf("values per step, alternate lines, random\n");
    {
        sz::Engine e; e.prepare(kSr); sz::Settings s; s.clock = 2; s.steps = 2; s.line1 = 5; s.line2 = 7; s.scale = 12;
        s.st[1].p1 = 25; s.st[1].p2 = 26; s.st[0].a1 = 1; s.altEvery = 1; float l[32] = {}, r[32] = {};
        auto go = [&] { e.process(s, l, l, l, r, 32); };
        go(); check(e.target(0) == 5 && e.target(1) == 7, "Main follows the two line knobs");
        e.pressStep(); go(); check(e.target(0) == 12, "a step's own pitch");
        e.pressStep(); go(); check(e.alternate() && e.target(0) == -12, "after one pass the alternate line is in");
        e.pressStep(); go(); e.pressStep(); go(); check(!e.alternate() && e.target(0) == 5, "and out again");
        sz::Settings q; q.clock = 2; q.rndMode[0] = 2; q.chance[0] = 1; e.prepare(kSr);
        auto g = [&] { e.process(q, l, l, l, r, 32); };
        g(); bool none = true; for (int i = 0; i < 16; i++) none &= e.overlay(0, i) < 0; check(none, "Roll mode: nothing changes until Roll");
        e.pressRoll(); g(); int a[16], same = 0; for (int i = 0; i < 16; i++) a[i] = e.overlay(0, i);
        e.pressStep(); g(); for (int i = 0; i < 16; i++) same += e.overlay(0, i) == a[i]; check(same == 16 && a[3] >= 1, "rolled values stay");
        e.pressRoll(); g(); same = 0; for (int i = 0; i < 16; i++) same += e.overlay(0, i) == a[i]; check(same < 6, "a second Roll rolls again");
        check(q.st[0].p1 == 0, "the stored steps are never written");
        q.rndMode[0] = 1; q.steps = 4; e.prepare(kSr); g(); for (int i = 0; i < 16; i++) a[i] = e.overlay(0, i);
        for (int k = 0; k < 4; k++) { e.pressStep(); g(); } same = 0; for (int i = 0; i < 16; i++) same += e.overlay(0, i) == a[i]; check(same < 6, "Pass mode rolls again every pass");
    }

    std::printf("glide\n");
    {
        sz::Engine e; e.prepare(kSr); sz::Settings s; s.clock = 2; s.steps = 2; s.scale = 0; s.glide = 1; s.line1 = 0; s.st[1].p1 = 25; float l[32] = {}, r[32] = {};
        e.process(s, l, l, l, r, 32); e.pressStep(); std::vector<float> v; for (int i = 0; i < 1000; i++) { e.process(s, l, l, l, r, 32); v.push_back(e.semis(0)); }
        check(v[0] < 1 && v[300] > 3 && v[300] < 9 && v.back() == 12, "smooth: slides over half a second");
        s.glideType = 1; e.prepare(kSr); e.process(s, l, l, l, r, 32); e.pressStep(); bool in = true; int changes = 0; float last = 0;
        for (int i = 0; i < 1000; i++) { e.process(s, l, l, l, r, 32); const float x = e.semis(0); in &= x == std::floor(x) && ((sz::scaleMask(0) >> (int(x) % 12)) & 1); changes += x != last; last = x; }
        check(in && changes == 7 && last == 12, "Steps: climbs through the scale's notes");
    }

    std::printf("the Play clock (each attack, one step)\n");
    {
        sz::Settings s; s.clock = 1; s.steps = 16;
        const auto git = guitarish(int(kSr * 8));              // 24 plucks
        sz::Engine e; e.prepare(kSr); play(e, s, git);
        std::printf("      plucked line: %d steps for 24 plucks\n", e.steps()); check(e.steps() >= 22 && e.steps() <= 26, "plucks counted");
        std::vector<float> knocks(size_t(kSr * 8), 0.f);
        for (size_t k = 4000; k + 3000 < knocks.size(); k += 11025) for (int i = 0; i < 2500; i++) knocks[k + size_t(i)] = .4f * noise() * std::exp(-i / 500.f);
        e.prepare(kSr); play(e, s, knocks); std::printf("      knocks: %d steps for 32\n", e.steps()); check(e.steps() == 32, "drum hits counted");
        e.prepare(kSr); play(e, s, make([](int i) { const float t = i / kSr; return .12f * (std::sin(6.2831853f * 110 * t) + std::sin(6.2831853f * 138.6f * t) + std::sin(6.2831853f * 164.8f * t)); }, 8));
        std::printf("      held chord: %d steps\n", e.steps()); check(e.steps() <= 1, "a held chord does not march");
    }

    std::printf("no clicks\n");
    {
        auto soft = [](int i) { return std::min(1.f, i / 4410.f) * .3f * std::sin(6.2831853f * 220 * i / kSr); };
        const auto in = make(soft, 6);
        sz::Settings s; s.scale = 12; s.mix = .6f; s.width = .5f; s.rateQ = .5; s.steps = 8; s.fbk = .3f;
        const int p[8] = {25, 1, 20, 8, 13, 18, 2, 25};
        for (int i = 0; i < 8; i++) { s.st[i].p1 = p[i]; s.st[i].p2 = i % 3 == 0 ? 26 : p[7 - i]; s.st[i].mix = i % 2 ? 101 : 31; s.st[i].fbk = i % 2 ? 1 : 61; s.st[i].gld = i > 4 ? 40 : 1; }
        sz::Engine e; e.prepare(kSr); const Out o = play(e, s, in);
        std::printf("      lone steps: %d left, %d right (input %d)\n", steps(o.l), steps(o.r), steps(in));
        check(steps(o.l) == 0 && steps(o.r) == 0, "step changes of pitch, mix, feedback, glide, line off");
        sz::Engine f; f.prepare(kSr); sz::Settings a = held(7), b = a; b.engage = false; Out x = play(f, a, make(soft, 1)), y = play(f, b, make([&](int i) { return soft(i + 44100); }, 1));
        x.l.insert(x.l.end(), y.l.begin(), y.l.end()); check(steps(x.l) == 0, "bypass");
    }

    std::printf("soft note starts (six notes each, wet only)\n");
    {
        int cases = 0, bad = 0; float worst = -1;
        auto s3 = [](float x) { x = std::max(0.f, std::min(1.f, x)); return x * x * (3 - 2 * x); };
        for (float hz : {110.f, 220.f, 440.f}) for (float fade : {5.f, 20.f, 50.f, 100.f, 300.f}) for (int semi : {-12, -5, 0, 4, 7, 12}) {
            std::vector<float> v(size_t(kSr * 9), 0.f);
            for (int n = 0; n < 6; n++) {
                const int at = int(kSr * (.5f + n * 1.4f)) + n * 37, len = int(kSr * .8f); const float a = fade * kSr / 1000;
                for (int i = 0; i < len; i++) v[size_t(at + i)] = .3f * s3(i / a) * s3((len - i) / 4410.f) * std::sin(6.2831853f * hz * i / kSr);
            }
            sz::Engine e; e.prepare(kSr); const Out o = play(e, held(semi), v); const int k = steps(o.l); cases++;
            // a lone step counts when it bends the wave more than the steady shifted tone does, by over .002 (about -54 dB)
            float w = 0, wi = 0; for (size_t i = 1; i + 1 < v.size(); i++) { w = std::max(w, std::fabs(o.l[i + 1] - 2 * o.l[i] + o.l[i - 1])); wi = std::max(wi, std::fabs(v[i + 1] - 2 * v[i] + v[i - 1])); }
            const float over = w - wi * std::max(1.f, std::pow(2.f, semi / 6.f)); worst = std::max(worst, over); bad += k > 0 && over > .002f;
            if (k && over > .002f) std::printf("      %.0f Hz, fade %.0f ms, %+d: %d lone steps\n", hz, fade, semi, k);
        }
        std::printf("      %d of %d cases with a click, worst bend over the clean tone %.4f\n", bad, cases, worst); check(bad == 0, "no click when a note fades in");
        int off = 0;
        for (float lev : {.4f, .7f}) for (int semi : {-12, -5, 4, 7, 12}) {
            std::vector<float> v(size_t(kSr * 9)); for (size_t i = 0; i < v.size(); i++) { const float t = i / kSr; v[i] = .05f * (std::sin(6.2831853f * 110 * t) + std::sin(6.2831853f * 138.6f * t) + std::sin(6.2831853f * 164.8f * t)); }
            for (int n = 0; n < 16; n++) for (int i = 0; i < 200; i++) v[size_t(kSr * (.5f + n * .5f)) + n * 61 + i] += lev * noise() * std::exp(-i / 40.f);
            sz::Engine e; e.prepare(kSr); const Out o = play(e, held(semi), v); std::vector<float> h(o.l.size(), 0.f); for (size_t i = 2; i < h.size(); i++) h[i] = o.l[i] - 2 * o.l[i - 1] + o.l[i - 2];
            const int b = bursts(h, lev * .12f * (semi < 0 ? .3f : 1.f), int(kSr * .004f)); if (b != 16) { off++; std::printf("      hit %.1f, %+d: %d bursts for 16\n", lev, semi, b); }
        }
        check(off == 0, "a hit over a held chord sounds once");
    }

    std::printf("knob moves while playing\n");
    {
        static const char* const nm[8] = {"Mix", "Level", "Line 1", "Scale", "Tone", "Feedback", "Width", "Line 2 on / off"};
        for (int k = 0; k < 8; k++) {
            if (k == 5) continue;                          // Feedback: its own test below
            sz::Engine e; e.prepare(kSr); sz::Settings s; s.scale = 12; s.line1 = 4; s.line2 = 7; s.steps = 1; s.mix = .5f; s.fbk = .2f; s.width = .3f;
            std::vector<float> v;
            for (int i = 0; i < 1400; i++) {
                if (i > 400 && i % 100 == 0) {
                    const bool a = (i / 100) & 1;
                    if (k == 0) s.mix = a ? 1.f : .1f; if (k == 1) s.outGain = a ? .3f : 1.f; if (k == 2) s.line1 = a ? 12 : -5; if (k == 3) s.scale = a ? 4 : 12;
                    if (k == 4) s.tone = a ? .2f : 1.f; if (k == 5) s.fbk = a ? .9f : 0.f; if (k == 6) s.width = a ? 1.f : 0.f; if (k == 7) s.line2 = a ? sz::kOff : 7;
                }
                float l[32], r[32]; for (int j = 0; j < 32; j++) { const int n = i * 32 + j; l[j] = std::min(1.f, n / 4410.f) * .3f * std::sin(6.2831853f * 220 * n / kSr); }
                e.process(s, l, l, l, r, 32); v.insert(v.end(), l, l + 32);
            }
            const int n = steps(std::vector<float>(v.begin() + 8820, v.end()));
            std::printf("      %-16s lone steps %d\n", nm[k], n); check(n == 0, nm[k]);
        }
    }

    {   // repeats of a shifted tone beat with each other, and the detector reads some of that as steps even with the knob
        // still. So: 16 tones, the knob moving against the knob still.
        int n[2] = {};
        for (int move = 0; move < 2; move++) for (int semi : {4, 7, 12, -5}) for (int ph = 0; ph < 4; ph++) {
            sz::Engine e; e.prepare(kSr); sz::Settings s; s.scale = 12; s.line1 = semi; s.line2 = ph & 1 ? 7 : sz::kOff; s.steps = 1; s.mix = .5f; s.width = .3f; s.fbk = .9f;
            std::vector<float> v;
            for (int i = 0; i < 4200; i++) {
                if (move && i % 100 == ph * 7) s.fbk = (i / 100) & 1 ? .9f : 0.f;
                float l[32], r[32]; for (int j = 0; j < 32; j++) { const int m = i * 32 + j; l[j] = std::min(1.f, m / 4410.f) * .3f * std::sin(6.2831853f * (180 + ph * 37) * m / kSr); }
                e.process(s, l, l, l, r, 32); v.insert(v.end(), l, l + 32);
            }
            n[move] += steps(std::vector<float>(v.begin() + 8820, v.end()));
        }
        std::printf("      Feedback         lone steps %d while moving, %d with the knob still\n", n[1], n[0]); check(n[1] <= n[0] + 2, "Feedback");
    }

    std::printf("feedback\n");
    {
        for (int semi : {0, 7, 12, -12}) {
            sz::Engine e; e.prepare(kSr); sz::Settings s = held(semi); s.fbk = 1; s.mix = 1; s.line2 = semi;
            float l[512], r[512], pk = 0; bool fin = true;
            for (int i = 0; i < int(kSr * 60) / 512; i++) { for (float& x : l) x = i < 800 ? noise() : 0.f; e.process(s, l, l, l, r, 512); for (float x : l) { fin &= std::isfinite(x); pk = std::max(pk, std::fabs(x)); } }
            std::printf("      %+d, 100 %%, 60 s: peak %.2f\n", semi, pk); check(fin && pk < 4.f, "bounded");
        }
        sz::Engine e; e.prepare(kSr); sz::Settings s = held(0); s.fbk = .5f; std::vector<float> in = make(quiet(), 12); for (int i = 0; i < 4410; i++) in[size_t(i)] = .4f * noise();
        const Out o = play(e, s, in); check(peak(std::vector<float>(o.l.end() - 44100, o.l.end())) < 1e-4f, "at half the tail dies; silence in gives silence");
    }

    std::printf("level\n");
    {
        const auto git = guitarish(int(kSr * 6));
        float hi = -99, lo = 99;
        for (float m : {.5f, 1.f}) for (int l2 : {sz::kOff, 0, 7}) {
            sz::Engine e; e.prepare(kSr); sz::Settings s = held(l2 == 0 ? 0 : 4); s.mix = m; s.line2 = l2;
            const Out o = play(e, s, git); const float d = db(rms(o.l, 4410) / rms(git, 4410)); hi = std::max(hi, d); lo = std::min(lo, d);
        }
        std::printf("      Mix 50 / 100 %%, one and two lines: %+.1f .. %+.1f dB of dry\n", lo, hi);
        check(hi <= 2.0f && lo > -4.f, "near the input");
    }

    std::printf("programs on drums, 808, chord, bass (our own loops)\n");
    {
        Stairz p; mpc::ProcessContext ctx{}; ctx.transport.valid = ctx.transport.tempoValid = true; ctx.transport.bpm = 120;
        static const char* const nm[4] = {"drums", "808", "chord", "bass"};
        for (int src = 0; src < 4; src++) {
            const auto in = source(src, int(kSr) * 8);
            float lo = 99, hi = -99; int li = 0, hj = 0;
            for (int k = 0; k < p.numPrograms(); k++) {
                p.setProgram(k); sz::Engine e; e.prepare(kSr); const Out o = play(e, p.settings(ctx), in);
                double a = 0, b = 0; for (size_t i = 0; i < in.size() * 3 / 4; i++) { a += .5 * (double(o.l[i]) * o.l[i] + double(o.r[i]) * o.r[i]); b += double(in[i]) * in[i]; }
                const float d = float(10 * std::log10(a / b + 1e-12)); if (d < lo) { lo = d; li = k; } if (d > hi) { hi = d; hj = k; }
            }
            std::printf("      %-5s %+.1f dB (%s) .. %+.1f dB (%s)\n", nm[src], lo, p.programName(li), hi, p.programName(hj));
            check(lo > -7.f && hi < 3.f, "programs level");
        }
    }

    std::printf("bends\n");
    {
        const auto git = guitarish(int(kSr * 4));
        Stairz a, b; for (int i = bShuffle; i < bBend; i++) b.set(i, 80.f);
        mpc::ProcessContext ctx{}; sz::Engine e; e.prepare(kSr); const Out x = play(e, a.settings(ctx), git); e.prepare(kSr); const Out y = play(e, b.settings(ctx), git);
        check(x.l == y.l && x.r == y.r, "Bend off: bit-identical with every bend turned up");
        for (int i = bShuffle; i < bBend; i++) { Stairz c; c.set(i, 90.f); c.set(bBend, 1.f); c.set(pLine2, 7.f); Stairz d; d.set(pLine2, 7.f); for (int j = 0; j < 8; j++) { c.set(stepId(1, j), float(1 + 3 * j)); d.set(stepId(1, j), float(1 + 3 * j)); } e.prepare(kSr); const Out u = play(e, c.settings(ctx), git); e.prepare(kSr); const Out v = play(e, d.settings(ctx), git);
            bool fin = true; for (float z : u.l) fin &= std::isfinite(z) && std::fabs(z) < 4; check(fin && u.l != v.l, c.param(i).name.c_str()); }
    }

    std::printf("cpu\n");
    {
        const auto git = guitarish(int(kSr * 20)); float best = 1e9f;
        for (int k = 0; k < 5; k++) {
            sz::Engine e; e.prepare(kSr); sz::Settings s; s.line2 = 7; s.fbk = .5f; s.line1 = 12; s.rateQ = .25;
            const auto t0 = std::chrono::steady_clock::now(); play(e, s, git);
            best = std::min(best, float(std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() / 20 * 100));
        }
        std::printf("      two lines: %.2f %% of one core, best of 5\n", best); check(best < 4.f, "under 4 %");
    }

    std::printf("%s (%d failures)\n", fails ? "FAILED" : "ALL PASSED", fails);
    return fails ? 1 : 0;
}

// Stairz - two pitch lines climbing up to sixteen steps. The sound is made in sz_engine.h (signal flow there); this
// file is the front panel: parameters, programs and the clock.
//
// SPDX-License-Identifier: MIT, (c) 2026 GreasyCratez.
#include "mpc_plugin.h"
#include "gc_preset_report.h"
#include "sz_engine.h"

#include <cmath>
#include <cstdio>
#include <initializer_list>
#include <string>
#include <utility>
#include <vector>

namespace {
// Order and ids are permanent once released.
enum P {
    pLevel, pRate, pSteps, pDir, pClock, pLine1, pLine2, pScale, pGlide, pFbk, pTone, pMix, pEngage, pPause, pStep, pRestart, pRoll,
    pGlideType, pAlt, pSense, pWidth,
    pRnd = pWidth + 1,                                  // 6 modes
    pChance = pRnd + sz::kLanes,                        // 6 chances
    pLanes = pChance + sz::kLanes,                      // 8 lanes of 16 steps
    bShuffle = pLanes + 8 * sz::kSteps, bStuck, bDrag, bSour, bTorn, bFlip, bHiccup, bBend, kCount
};
enum Lane { lLine1, lLine2, lLen, lMix, lFbk, lGlide, lAlt1, lAlt2 };
struct Div { const char* name; double quarters; };
const Div kRates[] = {{"1/1", 4}, {"1/2", 2}, {"1/4.", 1.5}, {"1/2T", 4.0 / 3}, {"1/4", 1}, {"1/8.", .75}, {"1/4T", 2.0 / 3},
                      {"1/8", .5}, {"1/16.", .375}, {"1/8T", 1.0 / 3}, {"1/16", .25}, {"1/16T", 1.0 / 6}, {"1/32", .125}};
constexpr int kNumRates = int(sizeof kRates / sizeof kRates[0]);
inline int stepId(int lane, int step) { return pLanes + lane * sz::kSteps + step; }
}

class Stairz : public mpc::Plugin {
    sz::Engine engine;
    unsigned release = 0;
public:
    static mpc::PluginInfo info()
    {
        mpc::PluginInfo i;
        i.name = "Stairz"; i.vendor = "GreasyCratez"; i.uniqueId = MPC_FOURCC('S', 't', 'a', 'i');   // == "uid" in plugin.json
        i.version = 1000; i.isInstrument = false; i.numInputs = 2; i.numOutputs = 2; i.sendsMidi = false; i.wantsMidi = false;
        i.tailSamples = 0;
        return i;
    }

    Stairz() : mpc::Plugin(info())
    {
        auto pct = [&](const char* id, const char* name, float def) { addParam(mpc::intParam(id, name, 0, 100, int(def), "")); };
        addParam(mpc::floatParam("level", "Level", -24, 12, 0, "", 1));
        std::vector<std::string> rates;
        for (const Div& d : kRates) rates.push_back(d.name);
        addParam(mpc::choiceParam("rate", "Rate", rates, 7));
        addParam(mpc::intParam("steps", "Steps", 1, 16, 8, ""));
        addParam(mpc::choiceParam("direction", "Direction", {"Forward", "Reverse", "Back+Forth", "Random", "Stumble"}, 0));
        addParam(mpc::choiceParam("clock", "Clock", {"Tempo", "Play", "Button"}, 0));
        addParam(mpc::intParam("line1", "Line 1", -12, 12, 0, ""));
        addParam(mpc::intParam("line2", "Line 2", -12, 13, 13, ""));
        addParam(mpc::choiceParam("scale", "Scale", std::vector<std::string>(sz::scaleNames(), sz::scaleNames() + sz::kScales), 0));
        pct("glide", "Glide", 10);
        pct("feedback", "Feedback", 20);
        pct("tone", "Tone", 85);
        pct("mix", "Mix", 45);
        addParam(mpc::boolParam("engage", "Engage", true));
        addParam(mpc::boolParam("pause", "Pause", false));
        addParam(mpc::boolParam("step", "Step", false));
        addParam(mpc::boolParam("restart", "Restart", false));
        addParam(mpc::boolParam("roll", "Roll", false));
        addParam(mpc::choiceParam("glide_type", "Glide Type", {"Smooth", "Steps"}, 0));
        addParam(mpc::intParam("alt_every", "Alt Every", 0, 8, 0, ""));
        pct("sense", "Sense", 50);
        pct("width", "Width", 35);
        static const char* const rid[sz::kLanes] = {"line1", "line2", "length", "mix", "fbk", "glide"};
        static const char* const rname[sz::kLanes] = {"Line 1", "Line 2", "Length", "Mix", "Fbk", "Glide"};
        for (int l = 0; l < sz::kLanes; l++)
            addParam(mpc::choiceParam((std::string("rnd_") + rid[l]).c_str(), (std::string("Rnd ") + rname[l]).c_str(), {"Off", "Pass", "Roll"}, 0));
        for (int l = 0; l < sz::kLanes; l++) pct((std::string("chance_") + rid[l]).c_str(), (std::string("Chance ") + rname[l]).c_str(), 50);
        // the sixteen steps, lane by lane. Init climbs a chord on line 1.
        static const int p1[16] = {13, 17, 20, 25, 20, 17, 0, 8, 13, 15, 17, 18, 20, 22, 24, 25};
        static const char* const lid[8] = {"l1", "l2", "len", "mix", "fbk", "gld", "a1", "a2"};
        static const char* const lname[8] = {"Line 1", "Line 2", "Length", "Mix", "Fbk", "Glide", "Alt 1", "Alt 2"};
        for (int l = 0; l < 8; l++)
            for (int i = 0; i < sz::kSteps; i++) {
                const std::string id = std::string(lid[l]) + "_" + std::to_string(i + 1), name = std::string(lname[l]) + " Step " + std::to_string(i + 1);
                if (l == lLen) addParam(mpc::choiceParam(id.c_str(), name.c_str(), {"1/4x", "1/2x", "Main", "2x", "3x", "4x"}, 2));
                else if (l == lLine1) addParam(mpc::intParam(id.c_str(), name.c_str(), 0, 25, p1[i], ""));
                else if (l == lLine2 || l == lAlt2) addParam(mpc::intParam(id.c_str(), name.c_str(), 0, 26, 0, ""));
                else if (l == lAlt1) addParam(mpc::intParam(id.c_str(), name.c_str(), 0, 25, 0, ""));
                else addParam(mpc::intParam(id.c_str(), name.c_str(), 0, 101, 0, ""));
            }
        pct("b_shuffle", "Shuffle", 0);
        pct("b_stuck", "Stuck", 0);
        pct("b_drag", "Drag", 0);
        pct("b_sour", "Sour", 0);
        pct("b_torn", "Torn", 0);
        pct("b_flip", "Flip", 0);
        pct("b_hiccup", "Hiccup", 0);
        addParam(mpc::boolParam("b_bend", "Bend", false));
        programs();
    }

    void prepare(double rate, int) override { engine.prepare(rate > 0 ? float(rate) : 44100.f); }
    // reset() is deliberately not overridden: the framework calls it after every preset pick, and emptying the buffers
    // there would click. prepare() starts from empty.

    static void semitones(char* s, size_t n, int v) { std::snprintf(s, n, v > 0 ? "+%d" : "%d", v); }
    bool formatValue(int i, float v, std::string& out) override
    {
        char s[32];
        const int n = int(std::floor(v + .5f));
        if (i >= pLanes && i < bShuffle)
        {
            const int lane = (i - pLanes) / sz::kSteps;
            if (lane == lLen) return false;
            if (lane == lMix || lane == lFbk || lane == lGlide)
            { if (n == 0) std::snprintf(s, sizeof s, "Main"); else std::snprintf(s, sizeof s, "%d %%", n - 1); }
            else if (n == 0) std::snprintf(s, sizeof s, lane >= lAlt1 ? "Same" : "Main");
            else if (n == 26) std::snprintf(s, sizeof s, "Off");
            else semitones(s, sizeof s, n - 13);
            out = s;
            return true;
        }
        if (i >= bShuffle && i < bBend) { if (n == 0) std::snprintf(s, sizeof s, "Off"); else std::snprintf(s, sizeof s, "%d %%", n); out = s; return true; }
        switch (i)
        {
        case pLevel: std::snprintf(s, sizeof s, v > .04f ? "+%.1f dB" : v < -.04f ? "%.1f dB" : "0.0 dB", double(v)); break;
        case pLine1: semitones(s, sizeof s, n); break;
        case pLine2: if (n >= 13) std::snprintf(s, sizeof s, "Off"); else semitones(s, sizeof s, n); break;
        case pSteps: std::snprintf(s, sizeof s, "%d", n); break;
        case pAlt: if (n == 0) std::snprintf(s, sizeof s, "Off"); else std::snprintf(s, sizeof s, "%d pass%s", n, n > 1 ? "es" : ""); break;
        case pGlide: case pFbk: case pTone: case pMix: case pSense: case pWidth: std::snprintf(s, sizeof s, "%d %%", n); break;
        default:
            if (i >= pChance && i < pLanes) { std::snprintf(s, sizeof s, "%d %%", n); break; }
            return false;
        }
        out = s;
        return true;
    }

    sz::Settings settings(const mpc::ProcessContext& ctx)
    {
        auto I = [&](int i) { return int(std::floor(get(i) + .5f)); };
        auto U = [&](int i) { return get(i) * .01f; };
        sz::Settings s;
        s.outGain = std::pow(10.f, get(pLevel) * .05f);
        s.rateQ = kRates[std::max(0, std::min(kNumRates - 1, I(pRate)))].quarters;
        s.steps = I(pSteps); s.dir = I(pDir); s.clock = I(pClock);
        s.line1 = I(pLine1); s.line2 = I(pLine2) >= 13 ? sz::kOff : I(pLine2);
        s.scale = I(pScale); s.glideType = I(pGlideType); s.altEvery = I(pAlt);
        s.glide = U(pGlide); s.fbk = U(pFbk); s.tone = U(pTone); s.mix = U(pMix); s.sense = U(pSense); s.width = U(pWidth);
        s.engage = getBool(pEngage); s.pause = getBool(pPause);
        for (int l = 0; l < sz::kLanes; l++) { s.rndMode[l] = I(pRnd + l); s.chance[l] = U(pChance + l); }
        for (int i = 0; i < sz::kSteps; i++)
        {
            sz::Step& t = s.st[i];
            t.p1 = I(stepId(lLine1, i)); t.p2 = I(stepId(lLine2, i)); t.len = I(stepId(lLen, i)); t.mix = I(stepId(lMix, i));
            t.fbk = I(stepId(lFbk, i)); t.gld = I(stepId(lGlide, i)); t.a1 = I(stepId(lAlt1, i)); t.a2 = I(stepId(lAlt2, i));
        }
        if (getBool(bBend))
        {
            s.shuffle = U(bShuffle); s.stuck = U(bStuck); s.drag = U(bDrag); s.sour = U(bSour);
            s.torn = U(bTorn); s.flip = U(bFlip); s.hiccup = U(bHiccup);
        }
        const mpc::Transport& tr = ctx.transport;
        if (tr.valid && tr.tempoValid) s.bpm = tr.bpm;
        s.playing = tr.valid && tr.playing && tr.ppqValid;
        s.ppq = tr.ppqPos;
        return s;
    }

    void process(mpc::ProcessContext& ctx) override
    {
        const int n = ctx.numFrames;
        if (n <= 0 || ctx.numInputs < 1 || ctx.numOutputs < 1 || !ctx.inputs || !ctx.outputs) return;
        // Step, Restart and Roll act once as they are pressed, then let go of themselves
        for (int i = pStep; i <= pRoll; i++)
            if (getBool(i))
            {
                if (i == pStep) engine.pressStep(); else if (i == pRestart) engine.pressRestart(); else engine.pressRoll();
                set(i, 0.f);
                release |= 1u << (i - pStep);
            }
        const sz::Settings s = settings(ctx);
        const float* inL = ctx.inputs[0];
        const float* inR = ctx.numInputs > 1 && ctx.inputs[1] ? ctx.inputs[1] : inL;
        if (ctx.numOutputs > 1 && ctx.outputs[1]) engine.process(s, inL, inR, ctx.outputs[0], ctx.outputs[1], n);
        else
        {
            float spare[sz::kCtl];
            for (int at = 0; at < n; at += sz::kCtl)
            {
                const int m = std::min(sz::kCtl, n - at);
                sz::Settings q = s;
                q.ppq += at * s.bpm / (60.0 * ctx.sampleRate);
                engine.process(q, inL + at, inR + at, ctx.outputs[0] + at, spare, m);
            }
        }
        for (int k = 0; release && k < 3; k++)
            if (release & (1u << k)) { release &= ~(1u << k); notifyHostParameterChanged(pStep + k); }
    }

    const sz::Engine& core() const { return engine; }

private:
    using Set = std::initializer_list<std::pair<int, float>>;
    using Seq = std::initializer_list<int>;
    std::vector<float> v;
    void begin()
    {
        v.assign((size_t)numParams(), 0.f);
        for (int i = 0; i < numParams(); i++) v[(size_t)i] = param(i).def;
    }
    // semitones for a line, one per step, repeated to sixteen; 99 = Main / Same, 100 = Off
    void line(int lane, Seq seq)
    {
        std::vector<int> q(seq);
        for (int i = 0; i < sz::kSteps; i++)
        {
            const int s = q[size_t(i) % q.size()];
            v[(size_t)stepId(lane, i)] = float(s == 99 ? 0 : s == 100 ? 26 : s + 13);
        }
    }
    void prog(const char* name, Set set, Seq a = {}, Seq b = {}, int lane = -1, Seq codes = {})
    {
        begin();
        for (auto& p : set) v[(size_t)p.first] = p.second;
        if (a.size()) line(lLine1, a);
        if (b.size()) line(lLine2, b);
        if (lane >= 0)
        {
            std::vector<int> q(codes);                       // stored codes for one more lane
            for (int i = 0; i < sz::kSteps; i++) v[(size_t)stepId(lane, i)] = float(q[size_t(i) % q.size()]);
        }
        addProgram(name, v);
    }
    void programs()
    {
        enum { Major, Minor, PentMaj, PentMin, MajTriad, MinTriad, Maj7, Min7, Melodic, Harmonic, Blues6, Blues7, Chromatic, Detune, Fifths };
        enum { r1_1, r1_2, r1_4d, r1_2t, r1_4, r1_8d, r1_4t, r1_8, r1_16d, r1_8t, r1_16, r1_16t, r1_32 };
        prog("Init", {});
        // climbing
        prog("Front Steps", {{pRate, r1_8}, {pScale, MajTriad}, {pSteps, 4}, {pMix, 45}}, {0, 4, 7, 12});
        prog("Cellar Stairs", {{pRate, r1_8}, {pScale, Minor}, {pDir, 1}, {pTone, 65}}, {-12, -9, -7, -5, -4, -2, 0, 3});
        prog("Two Flights", {{pSteps, 16}, {pRate, r1_16}, {pScale, PentMaj}, {pFbk, 25}}, {0, 2, 4, 7, 9, 12, 9, 7}, {-12, -12, -8, -8, -5, -5, 0, 0});
        prog("Spiral", {{pRate, r1_8}, {pFbk, 68}, {pMix, 40}, {pScale, Fifths}, {pSteps, 4}}, {7, 7, 12, 7});
        prog("Down The Well", {{pRate, r1_4}, {pFbk, 65}, {pMix, 40}, {pTone, 55}, {pScale, Minor}, {pSteps, 4}}, {-5, -12, -7, -12});
        prog("Landing", {{pRate, r1_2}, {pSteps, 4}, {pGlide, 55}, {pScale, Maj7}, {pWidth, 80}}, {4, 7, 11, 12}, {-12, -5, -8, -12});
        // harmony
        prog("Handrail Thirds", {{pRate, r1_1}, {pSteps, 2}, {pMix, 45}, {pLine2, 7}}, {4, 4}, {99});
        prog("Octave Banister", {{pSteps, 1}, {pLine1, 12}, {pLine2, -12}, {pMix, 42}, {pWidth, 90}}, {99}, {99});
        prog("Fifth Floor", {{pSteps, 1}, {pLine1, 7}, {pScale, Fifths}, {pMix, 48}}, {99});
        prog("Thin Doubling", {{pScale, Detune}, {pSteps, 1}, {pLine1, 1}, {pLine2, -1}, {pWidth, 100}, {pMix, 48}, {pFbk, 0}}, {99}, {99});
        prog("Wobbly Landing", {{pScale, Detune}, {pSteps, 8}, {pRate, r1_8}, {pGlide, 80}, {pMix, 55}}, {-9, -3, 4, 10, 5, -2, -8, 0}, {99});
        // rhythm
        prog("Skipping Up", {{pRate, r1_16}, {pDir, 2}, {pScale, PentMin}, {pFbk, 15}}, {0, 3, 5, 7, 10, 12, 10, 7});
        prog("Gallop", {{pRate, r1_16}, {pScale, MinTriad}, {pSteps, 6}}, {0, 0, 7, 12, 3, 3}, {}, lLen, {3, 2, 2, 3, 2, 2});
        prog("Stair Gate", {{pRate, r1_16}, {pScale, Chromatic}, {pSteps, 8}, {pMix, 55}}, {12, 12, -12, 0, 12, -5, 7, 0}, {}, lMix, {101, 1, 71, 1, 101, 1, 86, 41});
        prog("Triplet Flight", {{pRate, r1_8t}, {pSteps, 6}, {pScale, Major}, {pFbk, 30}}, {0, 4, 7, 12, 11, 7}, {100, 100, 100, 0, 0, 0});
        prog("Slide Down", {{pRate, r1_4}, {pSteps, 4}, {pGlide, 85}, {pScale, Chromatic}, {pDir, 1}}, {-12, -7, -5, 0});
        prog("Scale Walker", {{pRate, r1_4}, {pSteps, 4}, {pGlide, 90}, {pGlideType, 1}, {pScale, Harmonic}}, {12, -12, 7, -5});
        // chance and alternate lines
        prog("Loose Tread", {{pRate, r1_8}, {pDir, 4}, {pScale, PentMaj}, {pRnd, 1}, {pChance, 35}});
        prog("Lost In The Block", {{pRate, r1_16}, {pDir, 3}, {pScale, PentMin}, {pSteps, 16}, {pRnd, 1}, {pRnd + 1, 1}, {pRnd + 2, 1}, {pChance, 70}, {pChance + 1, 40}, {pChance + 2, 30}});
        prog("Roll The Flight", {{pRate, r1_8}, {pScale, Min7}, {pRnd, 2}, {pRnd + 3, 2}, {pChance, 80}, {pChance + 3, 40}});
        prog("Every Other Visit", {{pRate, r1_8}, {pSteps, 4}, {pAlt, 1}, {pScale, Major}}, {0, 4, 7, 4}, {}, lAlt1, {13 + 5 + 0, 13 + 9, 13 + 12, 13 + 9});
        prog("Second Staircase", {{pRate, r1_8}, {pAlt, 2}, {pScale, Blues6}, {pFbk, 30}}, {0, 3, 5, 6, 7, 10, 12, 10}, {-12, 99, 99, 99, -5, 99, 99, 99}, lAlt1, {13 + 12, 13 + 10, 13 + 7, 13 + 6, 13 + 5, 13 + 3, 13 + 0, 13 - 2});
        // played by the hands
        prog("Each Hit Climbs", {{pClock, 1}, {pScale, Major}, {pMix, 50}, {pFbk, 0}}, {0, 2, 4, 5, 7, 9, 11, 12});
        prog("Kit Ladder", {{pClock, 1}, {pSteps, 4}, {pScale, Chromatic}, {pMix, 55}, {pFbk, 0}, {pGlide, 0}}, {0, -12, 7, -5});
        prog("Break Step", {{pClock, 2}, {pScale, Blues7}, {pMix, 50}}, {0, -12, 5, 10, 12, 3, -7, 0});
        // bent
        prog("Bent: Missing Stair", {{bBend, 1}, {bShuffle, 60}, {bHiccup, 45}, {pRate, r1_8}});
        prog("Bent: Loose Banister", {{bBend, 1}, {bStuck, 70}, {bSour, 45}, {pLine2, 7}, {pMix, 50}}, {}, {99, 99, -12, 99});
        prog("Bent: Torn Carpet", {{bBend, 1}, {bTorn, 85}, {bDrag, 55}, {pRate, r1_8}, {pFbk, 45}});
        prog("Bent: Upside Down", {{bBend, 1}, {bFlip, 80}, {bDrag, 25}, {pScale, Minor}, {pGlide, 35}});
    }
};
#ifndef STAIRZ_NO_ENTRY
GC_PLUGIN_ENTRY(Stairz)
#endif

// FENIX LowLock - test + snapshot harness.
//   LowLockHarness --test             run DSP / processor tests (exit code = failures)
//   LowLockHarness --snapshot <dir>   render every editor page to PNG after an offline AUTO MIX run
#include <juce_gui_extra/juce_gui_extra.h>
#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "Dsp/Analysis.h"
#include <cstdio>
#include <random>

using namespace lowlock;

namespace
{
int failures = 0, passes = 0;
juce::String report; // also written to lowlock_test_results.txt (Windows GUI apps have no console)
void check (bool ok, const juce::String& name, const juce::String& detail)
{
    (ok ? passes : failures)++;
    const auto line = juce::String ("[") + (ok ? "PASS" : "FAIL") + "] " + name.paddedRight (' ', 58) + " " + detail;
    report << line << "\n";
    std::printf ("%s\n", line.toRawUTF8());
    std::fflush (stdout);
}
double db (double x) { return 20 * std::log10 (std::max (1e-12, x)); }

// synthetic techno kick: pitch drops 180 -> 50 Hz
std::vector<float> makeKicks (double fs, int n, double bpm, float amp = 0.9f)
{
    std::vector<float> k ((size_t) n, 0.0f);
    const int period = (int) (60.0 / bpm * fs);
    for (int s = 0; s < n; s += period)
    {
        double ph = 0;
        for (int i = 0; i < (int) (0.35 * fs) && s + i < n; ++i)
        {
            const double t = i / fs;
            const double f = 50 + 130 * std::exp (-t * 35);
            ph += 2 * kPi * f / fs;
            k[(size_t) (s + i)] += (float) (amp * std::exp (-t * 9) * std::sin (ph) * std::min (1.0, i / (0.0005 * fs)));
        }
    }
    return k;
}
std::vector<float> sine (double fs, int n, double f, double amp, double phase = 0)
{
    std::vector<float> v ((size_t) n);
    for (int i = 0; i < n; ++i) v[(size_t) i] = (float) (amp * std::sin (2 * kPi * f * i / fs + phase));
    return v;
}
// level of one frequency over a window (Goertzel)
double tone (const float* x, int n, double fs, double f)
{
    const double w = 2 * kPi * f / fs, c = 2 * std::cos (w);
    double s1 = 0, s2 = 0;
    for (int i = 0; i < n; ++i) { const double s = x[i] + c * s1 - s2; s2 = s1; s1 = s; }
    return std::sqrt (s1 * s1 + s2 * s2 - c * s1 * s2) * 2 / n;
}
double rms (const float* x, int n) { double e = 0; for (int i = 0; i < n; ++i) e += (double) x[i] * x[i]; return std::sqrt (e / std::max (1, n)); }

// run the engine offline on stereo bass + mono kick
std::vector<std::vector<float>> runEngine (Engine& e, std::vector<std::vector<float>> bass, const std::vector<float>* kick,
                                           const EngineParams& p, TransportInfo tr = {}, int block = 256)
{
    const int n = (int) bass[0].size();
    const int ch = (int) bass.size();
    const double fs = e.getSampleRate();
    for (int s = 0; s < n; s += block)
    {
        const int m = std::min (block, n - s);
        float* b[2] { bass[0].data() + s, ch > 1 ? bass[1].data() + s : nullptr };
        const float* k[2] { kick ? kick->data() + s : nullptr, kick ? kick->data() + s : nullptr };
        e.process (b, ch, kick ? k : nullptr, kick ? 2 : 0, m, p, tr, nullptr, 0);
        if (tr.playing) tr.ppq += m * tr.bpm / 60.0 / fs;
    }
    return bass;
}

EngineParams neutral()
{
    EngineParams p;
    p.amount = 0; p.subMono = false; p.mix = 1; p.bassLevelDb = 0; p.toneDb = 0; p.delayMs = 0; p.phaseDeg = 0;
    return p;
}

void runTests()
{
    const double fs = 48000;

    // 1. Convolver latency
    {
        FftConvolver cv; cv.prepare ({ 0, 0, 1 }, 256);
        int peak = -1;
        for (int i = 0; i < 2000; ++i) if (std::abs (cv.process (i == 0 ? 1.0f : 0.0f)) > 0.5f) peak = i;
        check (peak == 258, "FFT convolver latency = block + IR delay", "peak at " + juce::String (peak) + " (expect 258)");
    }
    // 2. Allpass phase rotator: flat magnitude + exact phase at the band
    {
        const auto x = sine (fs, 96000, 55, 1.0);
        for (double lag : { 45.0, 90.0, 180.0, 300.0 })
        {
            PhaseRotator r; r.prepare (fs); r.set (fs, 55, lag); r.snap();
            std::vector<float> y (x.size());
            for (size_t i = 0; i < x.size(); ++i) y[i] = r.process (x[i]);
            // measure phase: correlate with sin and cos over the second half
            double si = 0, co = 0;
            for (int i = 48000; i < 96000; ++i) { si += y[(size_t) i] * std::sin (2 * kPi * 55 * i / fs); co += y[(size_t) i] * std::cos (2 * kPi * 55 * i / fs); }
            double meas = -std::atan2 (co, si) * 180 / kPi; meas = std::fmod (meas + 720, 360);
            const double gain = rms (y.data() + 48000, 48000) / rms (x.data() + 48000, 48000);
            check (std::abs (meas - lag) < 0.5 && std::abs (db (gain)) < 0.01, "Phase rotator " + juce::String (lag, 0) + " deg @55 Hz",
                   "measured " + juce::String (meas, 2) + " deg, gain " + juce::String (db (gain), 4) + " dB");
        }
    }
    // 3. Transparency + exact reported latency for every mode / latency mode
    for (int lm = 0; lm < 3; ++lm)
        for (int mode = 0; mode < 3; ++mode)
        {
            Engine e; e.prepare (fs, 256, (LatencyMode) lm);
            std::mt19937 rng (1); std::normal_distribution<float> nd (0, 0.2f);
            std::vector<float> x (48000); for (auto& v : x) v = nd (rng);
            auto p = neutral(); p.mode = (ScMode) mode;
            auto y = runEngine (e, { x, x }, nullptr, p);
            const int L = e.getLatencySamples();
            double err = 0, sig = 0;
            for (int i = L + 8192; i < 48000; ++i) { const double d = y[0][(size_t) i] - x[(size_t) (i - L)]; err += d * d; sig += (double) x[(size_t) (i - L)] * x[(size_t) (i - L)]; }
            const double nullDb = 10 * std::log10 (std::max (1e-30, err / sig));
            const char* lms[] { "NORMAL", "SHORT", "LIVE" }; const char* ms[] { "CLASSIC", "MULTI", "SPECTRAL" };
            check (nullDb < -90, juce::String ("Null test ") + lms[lm] + "/" + ms[mode] + " (latency " + juce::String (L * 1000.0 / fs, 1) + " ms)",
                   "residual " + juce::String (nullDb, 1) + " dB");
        }
    // 4. Linear-phase band split shapes
    {
        Engine e; e.prepare (fs, 256, LatencyMode::Normal);
        auto p = neutral(); p.mode = ScMode::Multi; p.amount = 1; p.bandAmt = { 0, 1, 1 };
        // duck everything but LOW permanently: curve all zeros + constant trigger-free -> use beat trigger with long length
        Curve c; c.add (0, 0); c.add (1, 0); e.setCurve (c);
        p.trigger = Trigger::Beat; p.lengthBeats = 64;
        TransportInfo tr; tr.playing = true; tr.hasPpq = true; tr.bpm = 120; tr.ppq = 0;
        for (double f : { 50.0, 400.0, 3000.0 })
        {
            Engine e2; e2.prepare (fs, 256, LatencyMode::Normal); e2.setCurve (c);
            auto x = sine (fs, 96000, f, 0.5);
            auto y = runEngine (e2, { x, x }, nullptr, p, tr);
            const double g = tone (y[0].data() + 60000, 30000, fs, f) / 0.5;
            const bool ok = f < 100 ? std::abs (db (g)) < 0.2 : db (g) < -40;
            check (ok, "Multi split: only LOW band passes @" + juce::String (f, 0) + " Hz", "level " + juce::String (db (g), 1) + " dB");
        }
    }
    // 5. Alignment estimate: bass = kick low end delayed by 2.0 ms
    {
        const int n = (int) (4 * fs);
        auto k = makeKicks (fs, n, 125);
        std::vector<float> kl (k); lowpassZeroPhase (kl, fs, 150);
        std::vector<float> b ((size_t) n, 0.0f);
        const int d = 96; // 2 ms
        for (int i = d; i < n; ++i) b[(size_t) i] = 0.8f * kl[(size_t) (i - d)];
        auto r = estimateAlignment (k.data(), b.data(), n, fs, 55, 0.01 * fs, 0.01 * fs);
        const double ms = r.delaySamples / fs * 1000;
        double ph = r.phaseLagDeg > 180 ? r.phaseLagDeg - 360 : r.phaseLagDeg;
        check (std::abs (ms + 2.0) < 0.05 && std::abs (ph) < 3, "AUTO ALIGN finds a 2.00 ms late bass",
               "delay " + juce::String (ms, 3) + " ms, phase " + juce::String (ph, 1) + " deg, match " +
               juce::String (r.matchBefore * 100, 0) + "% -> " + juce::String (r.matchAfter * 100, 0) + "%");
    }
    // 6. Phase-only problem: sustained 55 Hz bass 90 deg off the kick tail
    {
        const int n = (int) (4 * fs);
        std::vector<float> k ((size_t) n, 0.0f);
        const int period = (int) (60.0 / 125 * fs);
        for (int s = 0; s < n; s += period)
            for (int i = 0; i < (int) (0.3 * fs) && s + i < n; ++i)
                k[(size_t) (s + i)] = (float) (std::exp (-i / fs * 8) * std::sin (2 * kPi * 55 * (s + i) / fs));
        auto b = sine (fs, n, 55, 0.6, kPi / 2);
        auto r = estimateAlignment (k.data(), b.data(), n, fs, 55, 0.01 * fs, 0.01 * fs);
        check (r.matchBefore < 0.2 && r.matchAfter > 0.97, "AUTO ALIGN fixes a 90 deg phase offset",
               "match " + juce::String (r.matchBefore * 100, 0) + "% -> " + juce::String (r.matchAfter * 100, 1) + "% (delay " + juce::String (r.delaySamples / fs * 1000, 2) + " ms, phase " + juce::String (r.phaseLagDeg, 1) + ")");
    }
    // 7. Engine applies a negative delay (advance) using the latency headroom
    {
        Engine e; e.prepare (fs, 256, LatencyMode::Normal);
        const int n = (int) (2 * fs);
        auto k = makeKicks (fs, n, 125);
        std::vector<float> kl (k); lowpassZeroPhase (kl, fs, 150);
        std::vector<float> b ((size_t) n, 0.0f);
        for (int i = 96; i < n; ++i) b[(size_t) i] = kl[(size_t) (i - 96)];
        auto p = neutral(); p.delayMs = -2.0f;
        std::vector<float> dummyKick ((size_t) n, 0.0f);
        auto y = runEngine (e, { b, b }, nullptr, p);
        const int L = e.getLatencySamples();
        double kb = 0, kk = 0, bb = 0;
        for (int i = 24000; i < n - L; ++i) { const float yy = y[0][(size_t) (i + L)]; kb += kl[(size_t) i] * yy; kk += kl[(size_t) i] * kl[(size_t) i]; bb += yy * yy; }
        const double c = kb / std::sqrt (kk * bb);
        check (c > 0.999, "Delay -2 ms realigns bass with kick (through latency)", "correlation " + juce::String (c, 5));
    }
    // 8. Classic sidechain: duck at the kick, recover afterwards, lookahead starts early
    {
        Engine e; e.prepare (fs, 256, LatencyMode::Normal);
        const int n = (int) (2 * fs);
        auto k = makeKicks (fs, n, 120);
        auto x = sine (fs, n, 45, 0.5);
        auto p = neutral(); p.amount = 1; p.mode = ScMode::Classic; p.trigger = Trigger::Kick; p.crossoverHz = 400;
        p.lookaheadMs = 5; p.attackMs = 1;
        e.setCurve (Curve::named (2)); // TIGHT
        auto y = runEngine (e, { x, x }, &k, p);
        const int L = e.getLatencySamples(), hitOut = (int) fs + L; // kick at 1.0 s
        const double during = rms (y[0].data() + hitOut, (int) (0.01 * fs)) / (0.5 / std::sqrt (2.0));
        const double after = rms (y[0].data() + hitOut + (int) (0.3 * fs), (int) (0.1 * fs)) / (0.5 / std::sqrt (2.0));
        const double pre = rms (y[0].data() + hitOut - (int) (0.002 * fs), (int) (0.002 * fs)) / (0.5 / std::sqrt (2.0));
        check (db (during) < -30 && std::abs (db (after)) < 0.5 && db (pre) < -3, "Classic sidechain ducks under kick and returns",
               "pre-kick " + juce::String (db (pre), 1) + " dB, under kick " + juce::String (db (during), 1) + " dB, 300 ms later " + juce::String (db (after), 2) + " dB");
    }
    // 9. Spectral: ducks the kick's frequencies only
    {
        Engine e; e.prepare (fs, 256, LatencyMode::Normal);
        const int n = (int) (2 * fs);
        std::vector<float> k ((size_t) n, 0.0f);
        for (int i = 0; i < (int) (0.15 * fs); ++i) k[(size_t) (48000 + i)] = (float) (0.9 * std::sin (2 * kPi * 60 * i / fs));
        auto lo = sine (fs, n, 60, 0.3), hi = sine (fs, n, 2000, 0.3);
        std::vector<float> x ((size_t) n); for (int i = 0; i < n; ++i) x[(size_t) i] = lo[(size_t) i] + hi[(size_t) i];
        auto p = neutral(); p.amount = 1; p.mode = ScMode::Spectral;
        auto y = runEngine (e, { x, x }, &k, p);
        const int L = e.getLatencySamples(), w = (int) (0.06 * fs), s = 48000 + L + (int) (0.04 * fs);
        const double l60 = tone (y[0].data() + s, w, fs, 60) / 0.3, l2k = tone (y[0].data() + s, w, fs, 2000) / 0.3;
        check (db (l60) < -8 && std::abs (db (l2k)) < 1, "Spectral ducks 60 Hz under a 60 Hz kick, keeps 2 kHz",
               "60 Hz " + juce::String (db (l60), 1) + " dB, 2 kHz " + juce::String (db (l2k), 2) + " dB");
    }
    // 10. SUB MONO folds lows only
    {
        Engine e; e.prepare (fs, 256, LatencyMode::Live);
        const int n = (int) fs;
        auto a = sine (fs, n, 50, 0.5), h = sine (fs, n, 2000, 0.3);
        std::vector<float> L ((size_t) n), R ((size_t) n);
        for (int i = 0; i < n; ++i) { L[(size_t) i] = a[(size_t) i] + h[(size_t) i]; R[(size_t) i] = -a[(size_t) i]; }
        auto p = neutral(); p.subMono = true;
        auto y = runEngine (e, { L, R }, nullptr, p);
        const double l50 = tone (y[0].data() + 24000, 24000, fs, 50) / 0.5, l2k = tone (y[0].data() + 24000, 24000, fs, 2000) / 0.3;
        check (db (l50) < -25 && std::abs (db (l2k)) < 0.5, "SUB MONO cancels out-of-phase sub, keeps highs",
               "50 Hz side " + juce::String (db (l50), 1) + " dB, 2 kHz " + juce::String (db (l2k), 2) + " dB");
    }
    // 11. Bass type detection
    {
        const int n = (int) (4 * fs); const double bpm = 125; const int per = (int) (60 / bpm * fs);
        auto k = makeKicks (fs, n, bpm);
        auto gated = [&] (std::function<float (int)> env) { auto s = sine (fs, n, 48, 0.6); for (int i = 0; i < n; ++i) s[(size_t) i] *= env (i % per); return s; };
        auto offb = gated ([&] (int t) { return t > per / 2 && t < per * 0.95 ? 1.0f : 0.0f; });
        auto roll = gated ([&] (int t) { const int q = t / (per / 4); const int r = t % (per / 4); return (q >= 1 && r < per / 6) ? 1.0f : 0.0f; });
        auto sus = sine (fs, n, 48, 0.6);
        const char* names[] { "FREE", "ROLLING", "OFFBEAT", "REVERSE", "SUSTAIN", "808" };
        auto t1 = detectBassType (k.data(), offb.data(), n, fs), t2 = detectBassType (k.data(), roll.data(), n, fs), t3 = detectBassType (k.data(), sus.data(), n, fs);
        check (t1 == BassType::Offbeat && t2 == BassType::Rolling && t3 == BassType::Sustain, "Bass type detection (offbeat / rolling / sustain)",
               juce::String (names[(int) t1]) + " / " + names[(int) t2] + " / " + names[(int) t3]);
    }
    // 12. Full AUTO MIX on a loop + per-hit metrics in the engine
    {
        const int n = (int) (4 * fs);
        auto k = makeKicks (fs, n, 126);
        std::vector<float> kl (k); lowpassZeroPhase (kl, fs, 150);
        auto b = sine (fs, n, 50, 0.4);
        for (int i = 0; i < n; ++i) b[(size_t) i] += i >= 120 ? 0.6f * kl[(size_t) (i - 120)] : 0.0f; // 2.5 ms late + sustained sub
        AutoMixSettings s; s.maxAdvanceSamples = 0.01 * fs; s.maxDelaySamples = 0.01 * fs;
        auto r = analyseAutoMix (k.data(), b.data(), n, fs, s, 0);
        check (r.valid && std::abs (r.bpm - 126) < 1 && r.align.matchAfter > r.align.matchBefore,
               "AUTO MIX end-to-end on a 126 BPM loop",
               "bpm " + juce::String (r.bpm, 1) + ", delay " + juce::String (r.align.delaySamples / fs * 1000, 2) + " ms, match " +
               juce::String (r.align.matchBefore * 100, 0) + "% -> " + juce::String (r.align.matchAfter * 100, 0) + "%, level " + juce::String (r.bassLevelDb, 1) + " dB");
    }
    // 13. Per-hit phase: 55 Hz kick tail against a free-running 51.3 Hz bass
    {
        Engine e; e.prepare (fs, 256, LatencyMode::Normal);
        const int n = (int) (3 * fs);
        std::vector<float> k ((size_t) n, 0.0f);
        for (int s = 0; s < n; s += 24000)
            for (int i = 0; i < (int) (0.25 * fs) && s + i < n; ++i)
                k[(size_t) (s + i)] = (float) (0.9 * std::exp (-i / fs * 10) * std::sin (2 * kPi * 55 * i / fs));
        auto b = sine (fs, n, 51.3, 0.5, 1.0); // drifts against the kick: every hit needs a different phase
        auto p = neutral(); p.perHit = true;
        auto y = runEngine (e, { b, b }, &k, p);
        const int L = e.getLatencySamples(), W = (int) (0.02 * fs);
        auto corr = [&] (const std::vector<float>& out, int off)
        {
            double s = 0;
            for (int h = 1; h < 6; ++h)
            {
                double kb = 0, kk = 0, bb = 0;
                for (int i = (int) (0.002 * fs); i < W; ++i)
                { const int ki = h * 24000 + i; const float o = out[(size_t) (ki + off)]; kb += k[(size_t) ki] * o; kk += k[(size_t) ki] * k[(size_t) ki]; bb += o * o; }
                s += kb / std::sqrt (kk * bb);
            }
            return s / 5;
        };
        const double before = corr (b, 0), after = corr (y[0], L);
        check (after > 0.9, "PER HIT re-aligns a free-running bass at every kick",
               "mean kick-window correlation " + juce::String (before, 2) + " -> " + juce::String (after, 2));
    }
    // 14. Plugin processor: buses, latency report, state round trip
    {
        LowLockProcessor proc;
        proc.enableAllBuses(); proc.setRateAndBufferSizeDetails (48000, 512);
        proc.prepareToPlay (48000, 512);
        check (proc.getLatencySamples() == 4320, "Processor reports 90 ms latency at 48 kHz", juce::String (proc.getLatencySamples()) + " samples");
        juce::AudioBuffer<float> buf (4, 512); buf.clear();
        juce::MidiBuffer midi;
        for (int i = 0; i < 20; ++i) proc.processBlock (buf, midi);
        proc.apvts.getParameter (ids::delay)->setValueNotifyingHost (proc.apvts.getParameter (ids::delay)->convertTo0to1 (1.5f));
        Curve c = Curve::named (0); proc.setCurve (c);
        juce::MemoryBlock mb; proc.getStateInformation (mb);
        LowLockProcessor p2; p2.setStateInformation (mb.getData(), (int) mb.getSize());
        const float d = p2.apvts.getRawParameterValue (ids::delay)->load();
        check (std::abs (d - 1.5f) < 0.01f && p2.getCurve().n == c.n, "State save / restore (params + curve)", "delay " + juce::String (d, 2) + " ms, curve pts " + juce::String (p2.getCurve().n));
    }
    // 15. v0.2: misrouting detector (sidechain == main input) vs a real kick
    {
        const int n = (int) (2 * fs);
        auto k = makeKicks (fs, n, 125);
        auto x = sine (fs, n, 45, 0.5);
        Engine e1; e1.prepare (fs, 256, LatencyMode::Normal);
        runEngine (e1, { x, x }, &x, neutral());               // sidechain fed the bass itself
        Engine e2; e2.prepare (fs, 256, LatencyMode::Normal);
        runEngine (e2, { x, x }, &k, neutral());               // proper kick
        const float same = e1.scSameAsMain.load(), real = e2.scSameAsMain.load();
        check (same > 0.95f && real < 0.5f, "Misrouting detector (sidechain = bass vs real kick)",
               "copy " + juce::String (same, 3) + ", real kick " + juce::String (real, 3) + " (warn above 0.95)");
    }
    // 16. v0.2: graph free-runs with no kick and leaves the meters alone
    {
        const int n = (int) (2.5 * fs);
        auto x = sine (fs, n, 45, 0.5);
        Engine e; e.prepare (fs, 256, LatencyMode::Normal);
        runEngine (e, { x, x }, nullptr, neutral());
        ScopeFrame f; const bool got = e.readScope (f);
        float pk = 0; for (int i = 0; i < f.len; ++i) pk = std::max (pk, std::abs (f.bassAligned[(size_t) i]));
        check (got && f.freeRun && f.len > 100 && pk > 0.1f && e.hits.load() == 0 && e.phaseMatch.load() == 0.0f,
               "Graph free-runs without a kick (bass only, no fake metrics)",
               juce::String (got ? "frame" : "no frame") + ", freeRun " + juce::String ((int) f.freeRun) + ", bass peak " + juce::String (pk, 2)
               + ", phase match " + juce::String (e.phaseMatch.load(), 1));
    }
    // 17. v0.2: DUCK off = no ducking even at 100% amount (bit-transparent apart from latency)
    {
        const int n = (int) (2 * fs);
        auto k = makeKicks (fs, n, 120);
        auto x = sine (fs, n, 45, 0.5);
        Engine e; e.prepare (fs, 256, LatencyMode::Normal);
        auto p = neutral(); p.amount = 1; p.duck = false; p.mode = ScMode::Classic; p.crossoverHz = 400;
        auto y = runEngine (e, { x, x }, &k, p);
        const int L = e.getLatencySamples();
        double err = 0, ref = 0;
        for (int i = L + (int) (0.2 * fs); i < n; ++i) { const double d = y[0][(size_t) i] - x[(size_t) (i - L)]; err += d * d; ref += (double) x[(size_t) (i - L)] * x[(size_t) (i - L)]; }
        const double nullDb = 10 * std::log10 (std::max (1e-30, err / ref));
        check (nullDb < -90, "DUCK off: 100% amount leaves bass untouched", "difference " + juce::String (nullDb, 1) + " dB");
    }
    const auto summary = juce::String (passes) + " passed, " + juce::String (failures) + " failed";
    report << "\n" << summary << "\n";
    std::printf ("\n%s\n", summary.toRawUTF8());
    juce::File::getCurrentWorkingDirectory().getChildFile ("lowlock_test_results.txt").replaceWithText (report);
}
} // namespace

//==============================================================================
void renderSnapshots (const juce::File& dir);

class HarnessApp : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override { return "LowLockHarness"; }
    const juce::String getApplicationVersion() override { return LOWLOCK_VERSION; }
    void initialise (const juce::String& cmd) override
    {
        if (cmd.contains ("--test")) { runTests(); setApplicationReturnValue (failures); quit(); return; }
        if (cmd.contains ("--snapshot"))
        {
            const auto dir = juce::File (cmd.fromFirstOccurrenceOf ("--snapshot", false, false).trim().unquoted());
            dir.createDirectory();
            renderSnapshots (dir);
            quit(); return;
        }
        quit();
    }
    void shutdown() override {}
};

// Offline end-to-end run: feed a 126 BPM loop (kick on the sidechain, a rolling bass that is 2.5 ms late
// and 60 deg off), press AUTO MIX, keep playing, then render every page of the real editor.
void renderSnapshots (const juce::File& dir)
{
    const double fs = 48000; const int block = 512;
    LowLockProcessor proc;
    proc.enableAllBuses();
    proc.setRateAndBufferSizeDetails (fs, block);
    proc.prepareToPlay (fs, block);
    const int n = (int) (28 * fs);
    auto kick = makeKicks (fs, n, 126);
    const int per = (int) (60.0 / 126 * fs);
    std::vector<float> bass ((size_t) n, 0.0f);
    double ph = 1.05;
    for (int i = 0; i < n; ++i)
    {
        const int t = (i - 120 + per) % per; // 2.5 ms late
        const int q = t / (per / 4), r = t % (per / 4);
        const float env = (q >= 1 && r < (int) (per / 4 * 0.8)) ? 1.0f : (q == 0 && t < per / 5 ? 0.6f : 0.0f);
        if (r == 0) ph = 1.05;                // synth retriggers its oscillator on every note (60 deg start phase)
        ph += 2 * kPi * 50.0 / fs;               // bass tuned to the kick's 50 Hz tail
        bass[(size_t) i] = (float) (0.5 * env * (std::sin (ph) + 0.35 * std::sin (2 * ph)));
    }
    int pos = 0;
    juce::MidiBuffer midi;
    // offbeat bass: notes only between kicks (what a typical techno offbeat bass looks like under the kick)
    std::vector<float> offbeat ((size_t) n, 0.0f);
    for (int i = 0; i < n; ++i)
    {
        const int t = i % per;
        const float env = (t > per / 2 && t < (int) (per * 0.9)) ? 1.0f : 0.0f;
        offbeat[(size_t) i] = (float) (0.5 * env * std::sin (2 * kPi * 50.0 * i / fs));
    }
    int feedMode = 0; // 0 normal, 1 sidechain = bass (misrouted), 2 no kick, 3 offbeat bass
    auto feed = [&] (double seconds)
    {
        const int end = std::min (n, pos + (int) (seconds * fs));
        juce::AudioBuffer<float> buf (4, block);
        for (; pos + block <= end; pos += block)
        {
            const float* bsrc = feedMode == 3 ? offbeat.data() : bass.data();
            for (int c = 0; c < 2; ++c)
            {
                buf.copyFrom (c, 0, bsrc + pos, block);
                if (feedMode == 1) buf.copyFrom (c + 2, 0, bsrc + pos, block);
                else if (feedMode == 2) buf.clear (c + 2, 0, block);
                else buf.copyFrom (c + 2, 0, kick.data() + pos, block);
            }
            proc.processBlock (buf, midi);
            if ((pos / block) % 8 == 0) juce::Thread::sleep (1);
        }
    };
    auto snap = [&] (LowLockEditor& ed, int page, const juce::String& name)
    {
        ed.showPage (page); ed.refresh();
        auto img = ed.createComponentSnapshot (ed.getLocalBounds(), true, 2.0f);
        juce::FileOutputStream os (dir.getChildFile (name));
        os.setPosition (0); os.truncate();
        juce::PNGImageFormat().writeImageToStream (img, os);
        std::printf ("wrote %s\n", dir.getChildFile (name).getFullPathName().toRawUTF8());
    };
    std::printf ("buses in %d, sc enabled %d, sc ch %d, total in %d\n", proc.getBusCount (true), (int) proc.getBus (true, 1)->isEnabled(), proc.getBus (true, 1)->getNumberOfChannels(), proc.getTotalNumInputChannels());
    feed (3.0);
    {
        LowLockEditor before (proc);
        snap (before, 1, "0_phase_before_automix.png");
    }
    proc.startJob (LowLockProcessor::Job::AutoMix);
    feed (2.0);
    { LowLockEditor mid (proc); snap (mid, 0, "1_align_listening.png"); }
    feed (3.0);
    for (int i = 0; i < 200 && proc.getAmState() != LowLockProcessor::AmState::Done && proc.getAmState() != LowLockProcessor::AmState::Failed; ++i)
    { juce::Thread::sleep (20); proc.applyPendingResults(); }
    std::printf ("analysis match %.0f%% -> %.0f%%\n", proc.getLastResult().align.matchBefore * 100, proc.getLastResult().align.matchAfter * 100);
    std::printf ("auto mix state %d, delay %.2f ms, phase %.1f, type %d, amount %.0f, level %.1f\n", (int) proc.getAmState(),
                 proc.apvts.getRawParameterValue (ids::delay)->load(), proc.apvts.getRawParameterValue (ids::phase)->load(),
                 (int) proc.apvts.getRawParameterValue (ids::bassType)->load(), proc.apvts.getRawParameterValue (ids::amount)->load(),
                 proc.apvts.getRawParameterValue (ids::bassLevel)->load());
    feed (4.0);
    LowLockEditor ed (proc);
    snap (ed, 0, "2_align.png");
    snap (ed, 1, "3_phase.png");
    proc.apvts.getParameter (ids::mode)->setValueNotifyingHost (proc.apvts.getParameter (ids::mode)->convertTo0to1 (1));
    feed (1.0);
    snap (ed, 2, "4_sidechain.png");
    snap (ed, 3, "5_settings.png");
    // ---- v0.2 views
    proc.apvts.getParameter (ids::splitView)->setValueNotifyingHost (1.0f);
    feed (0.6);
    snap (ed, 1, "6_phase_split_view.png");
    proc.apvts.getParameter (ids::splitView)->setValueNotifyingHost (0.0f);
    proc.apvts.getParameter (ids::delay)->setValueNotifyingHost (proc.apvts.getParameter (ids::delay)->convertTo0to1 (0.0f));
    proc.apvts.getParameter (ids::phase)->setValueNotifyingHost (proc.apvts.getParameter (ids::phase)->convertTo0to1 (0.0f));
    feedMode = 3; feed (1.5);
    snap (ed, 1, "7_offbeat_bass_silent_under_kick.png");
    feedMode = 2; feed (2.0);
    snap (ed, 1, "8_no_kick_free_running.png");
    feedMode = 1; feed (1.5);
    snap (ed, 1, "9_misrouted_warning.png");
    std::printf ("misroute corr %.3f\n", proc.engine.scSameAsMain.load());
    std::printf ("meters: match %.0f%%, together %.1f dB, room %.1f dB, balance %.1f dB, hits %d, bpm %.1f\n",
                 proc.engine.phaseMatch.load(), proc.engine.togetherDb.load(), proc.engine.kickRoomDb.load(),
                 proc.engine.balanceDb.load(), proc.engine.hits.load(), proc.engine.bpm.load());
}

START_JUCE_APPLICATION (HarnessApp)

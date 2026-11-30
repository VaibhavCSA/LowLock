#include "Analysis.h"
#include "Filters.h"
#include <numeric>

namespace lowlock
{
void lowpassZeroPhase (std::vector<float>& x, double fs, double fc)
{
    LP4 f; f.set (fs, fc);
    for (auto& v : x) v = f.process (v);
    f.reset();
    for (auto it = x.rbegin(); it != x.rend(); ++it) *it = f.process (*it);
}

std::vector<int> detectOnsets (const float* kick, int n, double fs)
{
    std::vector<float> env ((size_t) n);
    EnvFollower e; e.set (fs, 0.3, 40.0);
    float peak = 0;
    for (int i = 0; i < n; ++i) { env[(size_t) i] = e.process (kick[i]); peak = std::max (peak, env[(size_t) i]); }
    std::vector<int> on;
    if (peak < 1.0e-4f) return on;
    const float thr = 0.3f * peak;
    const int hold = (int) (0.08 * fs);
    int last = -hold;
    for (int i = 1; i < n; ++i)
        if (env[(size_t) i] >= thr && env[(size_t) i - 1] < thr && i - last >= hold)
        {
            // walk back to where the hit actually starts
            int s = i;
            while (s > 0 && s > i - (int) (0.01 * fs) && env[(size_t) s - 1] > 0.05f * peak) --s;
            on.push_back (s); last = i;
        }
    return on;
}

double medianInterval (const std::vector<int>& onsets)
{
    if (onsets.size() < 2) return 0;
    std::vector<int> d;
    for (size_t i = 1; i < onsets.size(); ++i) d.push_back (onsets[i] - onsets[i - 1]);
    std::nth_element (d.begin(), d.begin() + (long) d.size() / 2, d.end());
    return d[d.size() / 2];
}

namespace
{
    // Indices where the kick is actually sounding (where alignment matters).
    std::vector<int> kickMaskIndices (const std::vector<float>& kLP, double fs, int step)
    {
        EnvFollower e; e.set (fs, 0.2, 30.0);
        std::vector<float> env (kLP.size());
        float peak = 0;
        for (size_t i = 0; i < kLP.size(); ++i) { env[i] = e.process (kLP[i]); peak = std::max (peak, env[i]); }
        std::vector<int> idx;
        for (size_t i = 0; i < kLP.size(); i += (size_t) step)
            if (env[i] > 0.12f * peak) idx.push_back ((int) i);
        return idx;
    }

    // Kick-window phase coherence, measured per short frame and weighted by how loud kick AND bass are
    // together in that frame:  sum(k*b) / sum(sqrt(Ek*Eb)).  A decaying kick against a steady, in-phase
    // bass scores 100%, and frames where the bass is ducked away (gain ~0) barely count.
    double corrAt (const std::vector<float>& k, const std::vector<float>& b, const std::vector<int>& idx, int lag,
                   int frame = 0, const std::vector<float>* gain = nullptr)
    {
        if (frame <= 0) frame = 1 << 30;
        double r = 0, den = 0, ek = 0, eb = 0;
        int cur = -1;
        const int n = (int) b.size();
        for (int i : idx)
        {
            const int f = i / frame;
            if (f != cur) { den += std::sqrt (ek * eb); ek = eb = 0; cur = f; }
            const int j = i - lag;
            float bv = (j >= 0 && j < n) ? b[(size_t) j] : 0.0f;
            if (gain != nullptr) bv *= (*gain)[(size_t) i];
            r += k[(size_t) i] * bv; ek += (double) k[(size_t) i] * k[(size_t) i]; eb += (double) bv * bv;
        }
        den += std::sqrt (ek * eb);
        return den > 0 ? r / den : 0.0;
    }

    std::vector<float> rotate (const std::vector<float>& x, double fs, double band, double lag)
    {
        PhaseRotator pr; pr.prepare (fs); pr.set (fs, band, lag); pr.snap();
        std::vector<float> y (x.size());
        for (size_t i = 0; i < x.size(); ++i) y[i] = pr.process (x[i]);
        return y;
    }
}

AlignResult estimateAlignment (const float* kick, const float* bass, int n, double fs,
                               double bandHz, double maxAdvance, double maxDelay, const float* bassGain)
{
    AlignResult res;
    if (n < (int) (0.2 * fs)) return res;
    const double fc = std::clamp (bandHz * 2.0, 90.0, 200.0); // focus on where kick tail and bass overlap
    std::vector<float> k (kick, kick + n), b (bass, bass + n);
    lowpassZeroPhase (k, fs, fc);
    lowpassZeroPhase (b, fs, fc);

    // --- coarse joint search (delay x phase) on a decimated copy (~4 kHz)
    const int D = std::max (1, (int) (fs / 4000.0));
    const double fsd = fs / D;
    std::vector<float> kd, bd, gd, gf;
    for (int i = 0; i < n; i += D) { kd.push_back (k[(size_t) i]); bd.push_back (b[(size_t) i]); gd.push_back (bassGain ? bassGain[i] : 1.0f); }
    if (bassGain) gf.assign (bassGain, bassGain + n);
    const std::vector<float>* gD = bassGain ? &gd : nullptr;
    const std::vector<float>* gF = bassGain ? &gf : nullptr;
    const auto idxD = kickMaskIndices (kd, fsd, 1);
    if (idxD.empty()) return res;
    const int lagMin = -(int) std::floor (maxAdvance / D), lagMax = (int) std::floor (maxDelay / D);
    const double range = std::max (1, std::max (-lagMin, lagMax));

    res.matchBefore = corrAt (kd, bd, idxD, 0, (int) (0.01 * fsd), gD);
    double bestJ = -1e9; int bestLag = 0; double bestL = 0;
    for (int Ldeg = 0; Ldeg < 360; Ldeg += 5)
    {
        const auto br = rotate (bd, fsd, bandHz, Ldeg);
        const double phasePenalty = 0.04 * std::min (Ldeg, 360 - Ldeg) / 180.0;
        for (int lag = lagMin; lag <= lagMax; ++lag)
        {
            const double J = corrAt (kd, br, idxD, lag, (int) (0.01 * fsd), gD) - 0.12 * std::abs (lag) / range - phasePenalty;
            if (J > bestJ) { bestJ = J; bestLag = lag; bestL = Ldeg; }
        }
    }

    // --- refine at full rate
    const auto idx = kickMaskIndices (k, fs, 2);
    double bestLagF = bestLag * (double) D, bestC = -2;
    for (double L = bestL - 4; L <= bestL + 4; L += 1)
    {
        const auto br = rotate (b, fs, bandHz, L);
        std::vector<double> c;
        const int l0 = bestLag * D - D, l1 = bestLag * D + D;
        int bi = 0; double bc = -2;
        for (int lag = l0; lag <= l1; ++lag)
        {
            if (lag < -maxAdvance || lag > maxDelay) { c.push_back (-2); continue; }
            c.push_back (corrAt (k, br, idx, lag, (int) (0.01 * fs), gF) - 0.0004 * std::min (std::abs (L), 360.0 - std::abs (L)));
            if (c.back() > bc) { bc = c.back(); bi = (int) c.size() - 1; }
        }
        if (bc > bestC)
        {
            bestC = bc; bestL = L;
            double frac = 0;
            if (bi > 0 && bi + 1 < (int) c.size() && c[(size_t) bi - 1] > -2 && c[(size_t) bi + 1] > -2)
            {
                const double ym = c[(size_t) bi - 1], y0 = c[(size_t) bi], yp = c[(size_t) bi + 1];
                const double den = ym - 2 * y0 + yp;
                if (std::abs (den) > 1e-12) frac = std::clamp (0.5 * (ym - yp) / den, -0.5, 0.5);
            }
            bestLagF = l0 + bi + frac;
        }
    }
    res.delaySamples = std::clamp (bestLagF, -maxAdvance, maxDelay);
    res.phaseLagDeg = std::fmod (bestL + 360.0, 360.0);

    const auto aligned = applyAlignment (bass, n, fs, res.delaySamples, res.phaseLagDeg, bandHz);
    std::vector<float> a2 (aligned); lowpassZeroPhase (a2, fs, fc);
    res.matchAfter = corrAt (k, a2, idx, 0, (int) (0.01 * fs), gF);
    return res;
}

std::vector<float> applyAlignment (const float* bass, int n, double fs, double delaySamples, double lagDeg, double bandHz)
{
    std::vector<float> y ((size_t) n, 0.0f);
    PhaseRotator pr; pr.prepare (fs); pr.set (fs, bandHz, lagDeg); pr.snap();
    // fractional shift via cubic interpolation, reading "future" samples for advances (offline)
    for (int i = 0; i < n; ++i)
    {
        const double src = i - delaySamples;
        const int i0 = (int) std::floor (src); const float f = (float) (src - i0);
        auto at = [&] (int j) { return (j >= 0 && j < n) ? bass[j] : 0.0f; };
        const float xm1 = at (i0 - 1), x0 = at (i0), x1 = at (i0 + 1), x2 = at (i0 + 2);
        const float c1 = 0.5f * (x1 - xm1), c2 = xm1 - 2.5f * x0 + 2.0f * x1 - 0.5f * x2;
        const float c3 = 0.5f * (x2 - xm1) + 1.5f * (x0 - x1);
        y[(size_t) i] = pr.process (((c3 * f + c2) * f + c1) * f + x0);
    }
    return y;
}

double kickWindowCorrelation (const float* kickLP, const float* bassLP, int n, double fs)
{
    std::vector<float> k (kickLP, kickLP + n), b (bassLP, bassLP + n);
    const auto idx = kickMaskIndices (k, fs, 1);
    return corrAt (k, b, idx, 0, (int) (0.01 * fs));
}

namespace
{
    // Bass low-band energy folded over one kick period -> 32-bin profile.
    std::vector<double> beatProfile (const std::vector<float>& bLP, const std::vector<int>& on, int period)
    {
        std::vector<double> prof (32, 0.0); std::vector<int> cnt (32, 0);
        for (size_t h = 0; h + 1 < on.size(); ++h)
            for (int t = 0; t < period; ++t)
            {
                const int i = on[h] + t;
                if (i >= (int) bLP.size()) break;
                const int bin = std::min (31, t * 32 / period);
                prof[(size_t) bin] += (double) bLP[(size_t) i] * bLP[(size_t) i]; cnt[(size_t) bin]++;
            }
        for (int i = 0; i < 32; ++i) prof[(size_t) i] = cnt[(size_t) i] ? std::sqrt (prof[(size_t) i] / cnt[(size_t) i]) : 0;
        return prof;
    }
}

BassType detectBassType (const float* kick, const float* bass, int n, double fs)
{
    const auto on = detectOnsets (kick, n, fs);
    const int period = (int) medianInterval (on);
    if (period <= 0) return BassType::Free;
    std::vector<float> b (bass, bass + n);
    lowpassZeroPhase (b, fs, 200);
    for (auto& v : b) v = v * v;
    lowpassZeroPhase (b, fs, 25);                         // ~10 ms power envelope
    for (auto& v : b) v = std::sqrt (std::max (0.0f, v));
    const auto p = beatProfile (b, on, period);
    const double mx = *std::max_element (p.begin(), p.end()), mn = *std::min_element (p.begin(), p.end());
    if (mx <= 1e-6) return BassType::Free;
    const double depth = (mx - mn) / mx;
    double first = 0, second = 0;
    for (int i = 0; i < 32; ++i) (i < 16 ? first : second) += p[(size_t) i] * p[(size_t) i];
    // count separate notes in the beat: rises above 60% after having dropped below 30% (cyclic)
    int peaks = 0;
    {
        const double hi = mn + 0.6 * (mx - mn), lo = mn + 0.3 * (mx - mn);
        int start = 0; while (start < 32 && p[(size_t) start] > lo) ++start;
        bool armed = true;
        for (int k = 0; k < 32; ++k)
        {
            const double v = p[(size_t) ((start + k) % 32)];
            if (armed && v > hi) { ++peaks; armed = false; }
            else if (v < lo) armed = true;
        }
    }
    const int peakBin = (int) (std::max_element (p.begin(), p.end()) - p.begin());

    if (depth < 0.25) return BassType::Sustain;
    if (peaks >= 2) return BassType::Rolling;
    if (second > 2.0 * first) return BassType::Offbeat;
    if (peakBin <= 2 && p[31] < 0.4 * mx) return BassType::Eight08; // starts with the kick and decays
    return BassType::Free;
}

Curve curveFromKick (const float* kick, int n, double fs, const std::vector<int>& on, int lengthSamples)
{
    Curve c;
    if (on.empty() || lengthSamples <= 0) return Curve::preset (BassType::Rolling);
    EnvFollower e; e.set (fs, 0.2, 15.0);
    std::vector<double> prof (64, 0.0); std::vector<int> cnt (64, 0);
    for (int h : on)
    {
        e.y = 0;
        for (int t = 0; t < lengthSamples && h + t < n; ++t)
        {
            const int bin = t * 64 / lengthSamples;
            prof[(size_t) bin] += e.process (kick[h + t]); cnt[(size_t) bin]++;
        }
    }
    double mx = 0;
    for (int i = 0; i < 64; ++i) { if (cnt[(size_t) i]) prof[(size_t) i] /= cnt[(size_t) i]; mx = std::max (mx, prof[(size_t) i]); }
    if (mx <= 0) return Curve::preset (BassType::Rolling);
    // place points where the kick envelope crosses these levels
    c.add (0.0f, 0.0f);
    const double levels[] = { 0.7, 0.4, 0.15, 0.05 };
    int bin = 0;
    for (double lv : levels)
    {
        while (bin < 63 && prof[(size_t) bin] / mx > lv) ++bin;
        const float x = (bin + 0.5f) / 64.0f;
        if (x > c.x[(size_t) c.n - 1] + 0.01f) c.add (x, (float) std::clamp (1.0 - lv, 0.0, 1.0));
    }
    if (c.x[(size_t) c.n - 1] < 0.98f) c.add (std::min (1.0f, c.x[(size_t) c.n - 1] + 0.08f), 1.0f);
    c.add (1.0f, 1.0f);
    return c;
}

AutoMixResult analyseAutoMix (const float* kick, const float* bass, int n, double fs, const AutoMixSettings& s, double hostBpm)
{
    AutoMixResult r;
    const auto on = detectOnsets (kick, n, fs);
    r.hits = (int) on.size();
    if (on.size() < 2) return r;
    const double period = medianInterval (on);
    double bpm = 60.0 * fs / period;
    while (bpm < 80) bpm *= 2;
    while (bpm > 180) bpm /= 2;
    r.bpm = hostBpm > 0 ? hostBpm : bpm;

    r.type = s.bassType ? detectBassType (kick, bass, n, fs) : BassType::Free;
    const int beatLen = (int) (60.0 / r.bpm * fs);
    r.curve = s.sidechain ? curveFromKick (kick, n, fs, on, beatLen) : Curve::preset (r.type);
    if (s.sidechain && r.type != BassType::Free && r.type != BassType::Eight08)
    {
        // blend the kick-derived release with the bass-type shape
        const auto shape = Curve::preset (r.type);
        Curve m;
        for (int i = 0; i < shape.n; ++i)
            m.add (shape.x[(size_t) i], std::min (shape.y[(size_t) i], 0.5f * (shape.y[(size_t) i] + r.curve.eval (shape.x[(size_t) i], 0))));
        r.curve = m;
    }
    switch (r.type)
    {
        case BassType::Free:    r.amount = 0.5f; break;
        case BassType::Eight08: r.amount = 0.0f; break;
        case BassType::Reverse: r.amount = 0.85f; break;
        default:                r.amount = 0.75f; break;
    }

    // Align for what will actually be heard: bass after the sidechain the AUTO MIX is about to set.
    std::vector<float> gain ((size_t) n, 1.0f);
    if (s.sidechain && r.amount > 0)
        for (size_t h = 0; h < on.size(); ++h)
            for (int t = 0; t < beatLen && on[h] + t < n; ++t)
                gain[(size_t) (on[h] + t)] = 1.0f - r.amount * (1.0f - r.curve.eval ((float) t / beatLen, 0));
    if (s.phase)
        r.align = estimateAlignment (kick, bass, n, fs, s.bandHz, s.maxAdvanceSamples, s.maxDelaySamples, gain.data());
    else
    {
        std::vector<float> k (kick, kick + n), b (bass, bass + n);
        lowpassZeroPhase (k, fs, 150); lowpassZeroPhase (b, fs, 150);
        r.align.matchBefore = r.align.matchAfter = kickWindowCorrelation (k.data(), b.data(), n, fs);
    }

    // band depths: duck a band in proportion to how much kick lives there
    {
        std::vector<float> k (kick, kick + n), kl (kick, kick + n), km (kick, kick + n);
        lowpassZeroPhase (kl, fs, 120); lowpassZeroPhase (km, fs, 1000);
        double eL = 0, eM = 0, eH = 0;
        for (int i = 0; i < n; ++i)
        {
            const double l = kl[(size_t) i], m = km[(size_t) i] - l, h = k[(size_t) i] - km[(size_t) i];
            eL += l * l; eM += m * m; eH += h * h;
        }
        const double t = eL + eM + eH + 1e-12;
        r.bandLow = (float) std::clamp (0.6 + 0.4 * eL / t, 0.0, 1.0);
        r.bandMid = (float) std::clamp (1.6 * eM / t, 0.1, 0.8);
        r.bandHigh = (float) std::clamp (1.2 * eH / t, 0.0, 0.5);
    }

    if (s.level)
    {
        std::vector<float> k (kick, kick + n), b (bass, bass + n);
        lowpassZeroPhase (k, fs, 150); lowpassZeroPhase (b, fs, 150);
        double ek = 0, eb = 0;
        for (int i = 0; i < n; ++i) { ek += (double) k[(size_t) i] * k[(size_t) i]; eb += (double) b[(size_t) i] * b[(size_t) i]; }
        if (ek > 0 && eb > 0)
        {
            // target: bass low-band RMS about 2 dB under the kick's over the loop
            const double cur = 10 * std::log10 (eb / ek);
            r.bassLevelDb = (float) std::clamp (-2.0 - cur, -12.0, 12.0);
        }
    }
    r.valid = true;
    return r;
}

} // namespace lowlock

// FENIX LowLock - basic DSP building blocks.
// Everything here is allocation-free after prepare(), so it is safe on the audio thread.
#pragma once
#include <juce_dsp/juce_dsp.h>
#include <vector>
#include <complex>
#include <cmath>
#include <algorithm>

namespace lowlock
{
constexpr double kPi = 3.14159265358979323846;

//==============================================================================
// Transposed direct form II biquad (RBJ cookbook designs).
struct Biquad
{
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
    double z1 = 0, z2 = 0;

    inline float process (float xf) noexcept
    {
        const double x = xf;
        const double y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return (float) y;
    }
    void reset() noexcept { z1 = z2 = 0; }

    void setLowpass (double fs, double f, double q)
    {
        const double w = 2 * kPi * f / fs, c = std::cos (w), al = std::sin (w) / (2 * q);
        const double a0 = 1 + al;
        b0 = (1 - c) / 2 / a0; b1 = (1 - c) / a0; b2 = b0;
        a1 = -2 * c / a0; a2 = (1 - al) / a0;
    }
    void setLowShelf (double fs, double f, double gainDb)
    {
        const double A = std::pow (10.0, gainDb / 40.0), w = 2 * kPi * f / fs;
        const double c = std::cos (w), s = std::sin (w), al = s / 2 * std::sqrt (2.0); // S = 1
        const double sa = 2 * std::sqrt (A) * al;
        const double a0 = (A + 1) + (A - 1) * c + sa;
        b0 = A * ((A + 1) - (A - 1) * c + sa) / a0;
        b1 = 2 * A * ((A - 1) - (A + 1) * c) / a0;
        b2 = A * ((A + 1) - (A - 1) * c - sa) / a0;
        a1 = -2 * ((A - 1) + (A + 1) * c) / a0;
        a2 = ((A + 1) + (A - 1) * c - sa) / a0;
    }
};

// 4th-order Butterworth low-pass (two biquads). Used for zero-latency splits:
// low = LP(x), rest = x - low  -> the two parts always sum back to x exactly.
struct LP4
{
    Biquad s1, s2;
    void set (double fs, double f)
    {
        s1.setLowpass (fs, f, 0.54119610);
        s2.setLowpass (fs, f, 1.30656296);
    }
    inline float process (float x) noexcept { return s2.process (s1.process (x)); }
    void reset() noexcept { s1.reset(); s2.reset(); }
};

// 4th-order Butterworth high-pass. Split used for ducking: low = x - HP(x), high = HP(x).
// Unlike x - LP(x), the "low" part here is ~x deep in the stop band, so ducking it removes it fully,
// and low + high == x exactly when nothing is ducked.
struct HP4
{
    Biquad s1, s2;
    void set (double fs, double f)
    {
        auto hp = [&] (Biquad& b, double q)
        {
            const double w = 2 * kPi * f / fs, c = std::cos (w), al = std::sin (w) / (2 * q), a0 = 1 + al;
            b.b0 = (1 + c) / 2 / a0; b.b1 = -(1 + c) / a0; b.b2 = b.b0; b.a1 = -2 * c / a0; b.a2 = (1 - al) / a0;
        };
        hp (s1, 0.54119610); hp (s2, 1.30656296);
    }
    inline float process (float x) noexcept { return s2.process (s1.process (x)); }
    void reset() noexcept { s1.reset(); s2.reset(); }
};

//==============================================================================
// First-order allpass  H(z) = (c + z^-1) / (1 + c z^-1).
// Phase lag at frequency f is 2*atan(tan(pi f/fs) / K) with c = (K-1)/(K+1).
struct Allpass1
{
    float c = 1.0f, z = 0.0f; // c = 1 -> identity
    inline float process (float x) noexcept
    {
        const float y = c * x + z;
        z = x - c * y;
        return y;
    }
    void reset() noexcept { z = 0; }
};

// Phase rotation of the bass at `bandHz` (0..360 deg lag), magnitude exactly flat, zero latency.
// Lags above 180 deg are realised as polarity flip + (lag - 180), so the allpass corner never drops
// below the band frequency: its settling time stays under ~3 ms at 50 Hz.
// Two rotators run in parallel and crossfade (10 ms) on every change -> no zipper noise or clicks,
// and PER HIT can jump to a new phase right before each kick.
struct PhaseRotator
{
    struct Unit
    {
        Allpass1 a[2]; float sign = 1.0f;
        inline float process (float x) noexcept { return sign * a[1].process (a[0].process (x)); }
        void reset() { a[0].reset(); a[1].reset(); }
    };
    Unit u[2];
    int active = 0;
    float fade = 1.0f, fadeStep = 0.001f;
    double curLag = 0, curBand = 55;

    static void params (double fs, double bandHz, double lagDeg, float& c, float& sign)
    {
        double L = std::fmod (lagDeg, 360.0);
        if (L < 0) L += 360.0;
        sign = 1.0f;
        if (L > 180.0) { L -= 180.0; sign = -1.0f; }
        if (L < 0.05) { c = 1.0f; return; }                     // identity
        const double K = std::tan (kPi * bandHz / fs) / std::tan (L * kPi / 180.0 / 4.0);
        c = (float) ((K - 1.0) / (K + 1.0));
    }
    static float coeffFor (double fs, double bandHz, double lagDeg) { float c, s; params (fs, bandHz, lagDeg, c, s); return c; }

    void prepare (double fs) { fadeStep = (float) (1.0 / (0.01 * fs)); reset(); }
    void load (Unit& un, double fs, double bandHz, double lagDeg)
    {
        float c, s; params (fs, bandHz, lagDeg, c, s);
        un.a[0].c = un.a[1].c = c; un.sign = s;
    }
    void set (double fs, double bandHz, double lagDeg)
    {
        if (std::abs (lagDeg - curLag) < 1.0e-4 && bandHz == curBand) return;
        curLag = lagDeg; curBand = bandHz;
        if (fade >= 1.0f) { active ^= 1; fade = 0.0f; } // start fading towards the other unit
        load (u[active], fs, bandHz, lagDeg);
    }
    void snap() { fade = 1.0f; }
    void reset() { u[0].reset(); u[1].reset(); fade = 1.0f; }
    inline float process (float x) noexcept
    {
        const float yA = u[active].process (x);
        const float yB = u[active ^ 1].process (x);       // keep the idle unit's state warm
        if (fade >= 1.0f) return yA;
        fade = std::min (1.0f, fade + fadeStep);
        return yB + (yA - yB) * fade;
    }
};

//==============================================================================
// Fractional delay line, cubic Hermite interpolation.
struct DelayLine
{
    std::vector<float> buf;
    int mask = 0, w = 0;

    void prepare (int maxDelay)
    {
        int n = 1;
        while (n < maxDelay + 8) n <<= 1;
        buf.assign ((size_t) n, 0.0f);
        mask = n - 1; w = 0;
    }
    void reset() { std::fill (buf.begin(), buf.end(), 0.0f); }
    inline void push (float x) noexcept { buf[(size_t) w] = x; w = (w + 1) & mask; }
    // delay 0 returns the most recently pushed sample
    inline float read (float d) const noexcept
    {
        const int di = (int) d; const float f = d - (float) di;
        auto at = [&] (int k) { return buf[(size_t) ((w - 1 - k) & mask)]; };
        if (di < 1) return at (0) + f * (at (1) - at (0)); // no future sample available
        const float xm1 = at (di - 1), x0 = at (di), x1 = at (di + 1), x2 = at (di + 2);
        const float c1 = 0.5f * (x1 - xm1);
        const float c2 = xm1 - 2.5f * x0 + 2.0f * x1 - 0.5f * x2;
        const float c3 = 0.5f * (x2 - xm1) + 1.5f * (x0 - x1);
        return ((c3 * f + c2) * f + c1) * f + x0;
    }
    inline float readInt (int d) const noexcept { return buf[(size_t) ((w - 1 - d) & mask)]; }
};

//==============================================================================
// Windowed-sinc linear-phase low-pass (Blackman-Harris), unity DC gain.
inline std::vector<float> designLowpassFIR (double fs, double fc, int taps)
{
    std::vector<float> h ((size_t) taps);
    const int M = taps - 1;
    double sum = 0;
    for (int n = 0; n < taps; ++n)
    {
        const double m = n - M / 2.0;
        const double sinc = (m == 0) ? 2 * fc / fs : std::sin (2 * kPi * fc / fs * m) / (kPi * m);
        const double t = 2 * kPi * n / M;
        const double w = 0.35875 - 0.48829 * std::cos (t) + 0.14128 * std::cos (2 * t) - 0.01168 * std::cos (3 * t);
        h[(size_t) n] = (float) (sinc * w);
        sum += sinc * w;
    }
    for (auto& v : h) v = (float) (v / sum);
    return h;
}

//==============================================================================
// Uniformly partitioned overlap-save FFT convolver. Latency = block size B.
class FftConvolver
{
public:
    void prepare (const std::vector<float>& ir, int blockSize)
    {
        B = blockSize;
        int order = 0; while ((1 << order) < 2 * B) ++order;
        N = 1 << order;
        fft = std::make_unique<juce::dsp::FFT> (order);
        P = ((int) ir.size() + B - 1) / B;
        H.assign ((size_t) (P * N), {});
        std::vector<std::complex<float>> tmp ((size_t) N);
        for (int p = 0; p < P; ++p)
        {
            std::fill (tmp.begin(), tmp.end(), std::complex<float>{});
            for (int i = 0; i < B; ++i)
            {
                const int k = p * B + i;
                if (k < (int) ir.size()) tmp[(size_t) i] = ir[(size_t) k];
            }
            fft->perform (tmp.data(), H.data() + p * N, false);
        }
        X.assign ((size_t) (P * N), {});
        inFrame.assign ((size_t) N, {});
        work.assign ((size_t) N, {});
        acc.assign ((size_t) N, {});
        inBlock.assign ((size_t) B, 0.0f);
        outBlock.assign ((size_t) B, 0.0f);
        pos = 0; head = 0;
    }
    int getLatency() const { return B; }
    void reset()
    {
        std::fill (X.begin(), X.end(), std::complex<float>{});
        std::fill (inBlock.begin(), inBlock.end(), 0.0f);
        std::fill (outBlock.begin(), outBlock.end(), 0.0f);
        std::fill (prevBlock.begin(), prevBlock.end(), 0.0f);
        pos = 0;
    }
    inline float process (float x) noexcept
    {
        const float y = outBlock[(size_t) pos];
        inBlock[(size_t) pos] = x;
        if (++pos == B) { pos = 0; runBlock(); }
        return y;
    }

private:
    void runBlock()
    {
        if (prevBlock.size() != (size_t) B) prevBlock.assign ((size_t) B, 0.0f);
        for (int i = 0; i < B; ++i)
        {
            inFrame[(size_t) i] = prevBlock[(size_t) i];
            inFrame[(size_t) (i + B)] = inBlock[(size_t) i];
        }
        for (int i = 2 * B; i < N; ++i) inFrame[(size_t) i] = 0;
        head = (head + P - 1) % P;
        fft->perform (inFrame.data(), X.data() + head * N, false);
        std::fill (acc.begin(), acc.end(), std::complex<float>{});
        for (int p = 0; p < P; ++p)
        {
            const auto* xs = X.data() + ((head + p) % P) * N;
            const auto* hs = H.data() + p * N;
            for (int k = 0; k < N; ++k) acc[(size_t) k] += xs[k] * hs[k];
        }
        fft->perform (acc.data(), work.data(), true); // JUCE inverse is normalised by 1/N
        for (int i = 0; i < B; ++i) outBlock[(size_t) i] = work[(size_t) (i + B)].real();
        std::copy (inBlock.begin(), inBlock.end(), prevBlock.begin());
    }

    std::unique_ptr<juce::dsp::FFT> fft;
    int B = 0, N = 0, P = 0, pos = 0, head = 0;
    std::vector<std::complex<float>> H, X, inFrame, work, acc;
    std::vector<float> inBlock, outBlock, prevBlock;
};

//==============================================================================
// One-pole envelope follower.
struct EnvFollower
{
    float att = 0, rel = 0, y = 0;
    void set (double fs, double attMs, double relMs)
    {
        att = (float) std::exp (-1.0 / (attMs * 0.001 * fs));
        rel = (float) std::exp (-1.0 / (relMs * 0.001 * fs));
    }
    inline float process (float x) noexcept
    {
        x = std::abs (x);
        y = x > y ? x + (y - x) * att : x + (y - x) * rel;
        return y;
    }
};

} // namespace lowlock

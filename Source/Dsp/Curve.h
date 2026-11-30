// FENIX LowLock - sidechain volume curve (breakpoints over one trigger period).
#pragma once
#include <array>
#include <cmath>
#include <algorithm>

namespace lowlock
{
enum class BassType { Free = 0, Rolling, Offbeat, Reverse, Sustain, Eight08 };

struct Curve
{
    static constexpr int kMax = 16;
    int n = 0;
    std::array<float, kMax> x {}, y {}; // x: 0..1 of LENGTH, y: gain 0..1, x sorted

    void add (float px, float py)
    {
        if (n >= kMax) return;
        x[(size_t) n] = std::clamp (px, 0.0f, 1.0f);
        y[(size_t) n] = std::clamp (py, 0.0f, 1.0f);
        ++n; sort();
    }
    void sort()
    {
        for (int i = 1; i < n; ++i)
            for (int j = i; j > 0 && x[(size_t) j] < x[(size_t) j - 1]; --j)
            { std::swap (x[(size_t) j], x[(size_t) j - 1]); std::swap (y[(size_t) j], y[(size_t) j - 1]); }
    }
    void remove (int i)
    {
        if (i < 0 || i >= n || n <= 2) return;
        for (int k = i; k < n - 1; ++k) { x[(size_t) k] = x[(size_t) k + 1]; y[(size_t) k] = y[(size_t) k + 1]; }
        --n;
    }

    // tension -1..1 bends each segment (0 = straight line)
    float eval (float t, float tension) const noexcept
    {
        if (n == 0) return 1.0f;
        if (t <= x[0]) return y[0];
        if (t >= x[(size_t) n - 1]) return y[(size_t) n - 1];
        int i = 1;
        while (i < n && t > x[(size_t) i]) ++i;
        const float x0 = x[(size_t) i - 1], x1 = x[(size_t) i], y0 = y[(size_t) i - 1], y1 = y[(size_t) i];
        float u = x1 > x0 ? (t - x0) / (x1 - x0) : 1.0f;
        const float e = std::pow (2.0f, tension * 2.0f);
        u = (y1 > y0) ? std::pow (u, e) : 1.0f - std::pow (1.0f - u, e);
        return y0 + (y1 - y0) * u;
    }

    static Curve preset (BassType t)
    {
        Curve c;
        switch (t)
        {
            case BassType::Free:    c.add (0, 0.55f); c.add (0.06f, 0.55f); c.add (0.35f, 0.92f); c.add (1, 1); break;
            case BassType::Rolling: c.add (0, 0.0f);  c.add (0.08f, 0.0f);  c.add (0.22f, 0.9f);  c.add (0.4f, 1); c.add (1, 1); break;
            case BassType::Offbeat: c.add (0, 0.0f);  c.add (0.3f, 0.05f);  c.add (0.5f, 1.0f);   c.add (1, 1); break;
            case BassType::Reverse: c.add (0, 0.0f);  c.add (0.15f, 0.05f); c.add (0.6f, 0.35f);  c.add (0.95f, 1); c.add (1, 1); break;
            case BassType::Sustain: c.add (0, 0.0f);  c.add (0.18f, 0.0f);  c.add (0.32f, 1.0f);  c.add (1, 1); break;
            case BassType::Eight08: c.add (0, 1); c.add (1, 1); break;
        }
        return c;
    }
    static Curve named (int idx) // PUMP, SOFT, TIGHT, LONG
    {
        Curve c;
        switch (idx)
        {
            case 0:  c.add (0, 0); c.add (0.05f, 0); c.add (0.45f, 0.85f); c.add (0.7f, 1); c.add (1, 1); break;
            case 1:  c.add (0, 0.4f); c.add (0.1f, 0.5f); c.add (0.5f, 1); c.add (1, 1); break;
            case 2:  c.add (0, 0); c.add (0.06f, 0); c.add (0.14f, 1); c.add (1, 1); break;
            default: c.add (0, 0); c.add (0.2f, 0.05f); c.add (0.8f, 0.9f); c.add (1, 1); break;
        }
        return c;
    }
};

} // namespace lowlock

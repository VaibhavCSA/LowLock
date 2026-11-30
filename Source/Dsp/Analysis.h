// FENIX LowLock - offline analysis used by AUTO MIX, AUTO ALIGN and FOLLOW.
// Runs on a background thread, never on the audio thread.
#pragma once
#include "Curve.h"
#include <vector>

namespace lowlock
{
struct AlignResult
{
    double delaySamples = 0;  // >0 = delay the bass, <0 = advance it (needs latency headroom)
    double phaseLagDeg  = 0;  // 0..360 lag at the align band
    double matchBefore  = 0;  // normalised kick/bass correlation while the kick plays (-1..1)
    double matchAfter   = 0;
};

struct AutoMixSettings
{
    bool phase = true, sidechain = true, level = true, bassType = true;
    double maxAdvanceSamples = 0, maxDelaySamples = 0;
    double bandHz = 55;
};

struct AutoMixResult
{
    AlignResult align;
    BassType type = BassType::Free;
    Curve curve;
    float amount = 0.7f;
    float bandLow = 0.9f, bandMid = 0.4f, bandHigh = 0.1f;
    float bassLevelDb = 0;
    double bpm = 0;
    int hits = 0;
    bool valid = false;
};

void lowpassZeroPhase (std::vector<float>& x, double fs, double fc);
std::vector<int> detectOnsets (const float* kick, int n, double fs);
double medianInterval (const std::vector<int>& onsets);

AlignResult estimateAlignment (const float* kick, const float* bass, int n, double fs,
                               double bandHz, double maxAdvance, double maxDelay,
                               const float* bassGain = nullptr); // optional sidechain gain (kick time)

// Applies delay + phase rotation offline (used by tests and AUTO MIX to verify the result)
std::vector<float> applyAlignment (const float* bass, int n, double fs, double delaySamples,
                                   double lagDeg, double bandHz);

double kickWindowCorrelation (const float* kickLP, const float* bassLP, int n, double fs);

BassType detectBassType (const float* kick, const float* bass, int n, double fs);
Curve curveFromKick (const float* kick, int n, double fs, const std::vector<int>& onsets, int lengthSamples);

AutoMixResult analyseAutoMix (const float* kick, const float* bass, int n, double fs,
                              const AutoMixSettings& s, double hostBpm);
} // namespace lowlock

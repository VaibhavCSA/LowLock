// FENIX LowLock - real-time engine.
//
// Signal flow per bass channel (all paths run in parallel so modes switch click-free):
//
//   bass in -> delay line --+-> [read Lat + d]          -> polarity -> phase rotate -> CLASSIC  (IIR split, duck lows)
//                           +-> [read Lat - Lfir + d]   -> polarity -> phase rotate -> MULTI    (linear-phase FIR bands)
//                           +-> [read Lat - Lstft + d]  -> polarity -> phase rotate -> SPECTRAL (STFT mask from kick)
//                   crossfade by mode -> SUB MONO -> tone shelf -> level -> dry/wet -> out
//
// Lat is the latency reported to the host (90/38/0 ms). The kick side-chain is analysed
// un-delayed, so the sidechain gain can start up to `lookahead` before the kick is heard.
#pragma once
#include "Filters.h"
#include "Curve.h"
#include <atomic>
#include <array>

namespace lowlock
{
enum class LatencyMode { Normal = 0, Short, Live };
enum class ScMode { Classic = 0, Multi, Spectral };
enum class Trigger { Beat = 0, Kick, Midi };

struct EngineParams
{
    float delayMs = 0, phaseDeg = 0, bandHz = 55;
    bool invert = false, perHit = false;
    ScMode mode = ScMode::Classic;
    Trigger trigger = Trigger::Kick;
    float lengthBeats = 1, amount = 0.7f, tension = 0, crossoverHz = 140, attackMs = 2, lookaheadMs = 5;
    BassType bassType = BassType::Rolling;
    float bassLevelDb = 0, toneDb = 0, mix = 1;
    std::array<float, 3> bandAmt { 0.9f, 0.4f, 0.1f };
    bool subMono = true, linearPhase = true, lowView = true;
    bool duck = true;           // master on/off for sidechain ducking (phase/delay still use the kick)
};

struct TransportInfo
{
    bool playing = false, hasPpq = false;
    double ppq = 0, bpm = 0;
};

struct ScopeFrame
{
    static constexpr int kPoints = 512;
    int len = 0;
    bool freeRun = false;       // captured without a kick trigger (bass only)
    std::array<float, kPoints> kick {}, bassAligned {}, bassOut {}, gain {};
};

struct AnalysisChunk
{
    std::vector<float> kick, bass;
};

class SpectralDucker
{
public:
    void prepare (int fftSize, int channels);
    void reset();
    int getLatency() const { return N; }
    // one sample for all channels; bass[] in/out. kick is mono, time-aligned with bass.
    void process (float* bass, int channels, float kick, float amount, float releaseCoef) noexcept;

private:
    void runFrame (int channels, float amount, float releaseCoef) noexcept;
    int N = 0, hop = 0, order = 0, pos = 0, writeIndex = 0;
    std::unique_ptr<juce::dsp::FFT> fft;
    std::vector<float> win, kickIn, gains;
    std::vector<std::vector<float>> bassIn, outAcc, outQ;
    std::vector<std::complex<float>> tK, fK, tB, fB;
    std::vector<std::vector<std::complex<float>>> fBc;
};

class Engine
{
public:
    static constexpr int kMaxCh = 2;
    static int latencyMs (LatencyMode m) { return m == LatencyMode::Normal ? 90 : m == LatencyMode::Short ? 38 : 0; }

    void prepare (double sampleRate, int maxBlock, LatencyMode mode);
    void reset();
    int getLatencySamples() const { return lat; }
    LatencyMode getLatencyMode() const { return latMode; }
    double getSampleRate() const { return fs; }
    double maxAdvanceSamples() const { return maxAdv; }
    double maxDelaySamples() const { return maxDel; }
    int perHitWindow() const { return phWin; }
    int firLatency() const { return firLat; }
    int stftLatency() const { return stft.getLatency(); }

    // Curve is written by the message thread and picked up at block start (try-lock, never blocks).
    void setCurve (const Curve& c);

    void process (float* const* bass, int numCh, const float* const* kick, int kickCh, int n,
                  const EngineParams& p, const TransportInfo& t, const int* midiOnsets, int numMidi);

    // --- analysis stream (AUTO MIX / FOLLOW). Consumer thread pops chunks.
    std::atomic<bool> streaming { false };
    static constexpr int kChunkSlots = 16;
    juce::AbstractFifo chunkFifo { kChunkSlots };
    std::array<AnalysisChunk, kChunkSlots> chunks;
    int chunkLen = 0;

    // --- GUI meters (written on audio thread)
    std::atomic<float> phaseMatch { 0 }, togetherDb { 0 }, sumPct { 0 }, kickRoomDb { 0 }, bpm { 0 };
    std::atomic<float> clash[4] { {0}, {0}, {0}, {0} };
    std::atomic<float> perHitLag { 0 }, balanceDb { 0 };
    std::atomic<int> hits { 0 };
    std::atomic<bool> sidechainPresent { false };
    std::atomic<float> scSameAsMain { 0 }; // |correlation| of sidechain vs main input, ~1 = misrouted
    std::atomic<uint32_t> scopeSeq { 0 };
    ScopeFrame scope;           // guarded by scopeSeq (seqlock)
    bool readScope (ScopeFrame& out) const;

private:
    void onKickHit (int64_t tIn, double hostPpq, bool hasPpq);
    void pushChunkSample (float k, float b);
    float evaluatePerHit (int64_t tOn, float delaySamples, const EngineParams& p);

    double fs = 48000;
    LatencyMode latMode = LatencyMode::Normal;
    int lat = 0, firLat = 0, firTaps = 0, convB = 0, phWin = 0;
    double maxAdv = 0, maxDel = 0;
    int64_t sampleCounter = 0;

    // per channel
    DelayLine bassDL[kMaxCh], dryDL[kMaxCh];
    PhaseRotator rotC[kMaxCh], rotM[kMaxCh], rotS[kMaxCh];
    HP4 classicHP[kMaxCh], multiHP120[kMaxCh], multiHP1k[kMaxCh], subHP[kMaxCh], subHP2[kMaxCh];
    float lastXover = -1, lastTone = -100;
    FftConvolver fir120[kMaxCh], fir1k[kMaxCh];
    Biquad tone[kMaxCh];
    SpectralDucker stft;
    float modeW[3] { 1, 0, 0 };
    float smDelay = 0, smLevel = 1, smMix = 1;

    // kick side
    DelayLine kickDL;
    LP4 kickTrigLP, scopeKickLP, scopeBassLP, scopeOutLP, metKickLP, metBassLP;
    float lastMetBand = -1;
    EnvFollower kickEnv;
    float kickPeak = 0, prevEnv = 0;
    int64_t lastHit = -1000000;
    std::array<int64_t, 9> hitTimes {};
    int hitTimeCount = 0;

    // sidechain gain generator (input time) -> gain delay line
    Curve curve, pendingCurve;
    juce::SpinLock curveLock;
    std::atomic<bool> curveDirty { false };
    bool envActive = false;
    double envPos = 0;
    double lastBeatIndex = -1;
    DelayLine gainDL;
    float gainSm = 1;
    float lastTension = 0;

    // per hit
    std::vector<float> phKick, phBass; // input-time rings (LP 200)
    int phMask = 0;
    LP4 phKickLP, phBassLP;
    struct PendingHit { int64_t evalAt = -1, tOn = 0; };
    std::array<PendingHit, 8> pendEval {};
    struct PendingApply { int64_t at = -1; float lag = 0; };
    std::array<PendingApply, 8> pendApply {};
    float perHitCurrent = 0;
    bool perHitHave = false;

    // scope capture / metrics (output time)
    std::array<int64_t, 8> captureStarts {};
    std::array<int, 8> captureBeat {};
    bool capFree = false;
    int64_t lastKickCap = -(int64_t) 1 << 40, lastFreeCap = -(int64_t) 1 << 40;
    double mrKK = 0, mrBB = 0, mrKB = 0; int mrN = 0;
    int64_t capStart = -1; int capPos = 0, capLen = 0, capDecim = 1, capBeat = 0;
    double mK = 0, mB = 0, mKB = 0, mSum = 0, rK = 0, rB = 0, eOut = 0, eKick = 0, fK = 0, fB = 0, fKB = 0, den = 0, denSum = 0, numSum = 0, mW = 0;
    ScopeFrame capFrame;
    int beatsOfHits = 0;

    // analysis chunk writing
    int chunkSlot = -1, chunkPos = 0;
};

} // namespace lowlock

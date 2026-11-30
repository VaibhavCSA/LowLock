#include "Engine.h"

namespace lowlock
{
//==============================================================================
void SpectralDucker::prepare (int fftSize, int channels)
{
    N = fftSize; hop = N / 4;
    order = 0; while ((1 << order) < N) ++order;
    fft = std::make_unique<juce::dsp::FFT> (order);
    win.resize ((size_t) N);
    for (int i = 0; i < N; ++i) win[(size_t) i] = (float) std::sqrt (0.5 - 0.5 * std::cos (2 * kPi * i / N)); // sqrt periodic Hann
    kickIn.assign ((size_t) N, 0.0f);
    gains.assign ((size_t) N / 2 + 1, 1.0f);
    bassIn.assign ((size_t) channels, std::vector<float> ((size_t) N, 0.0f));
    outAcc.assign ((size_t) channels, std::vector<float> ((size_t) N, 0.0f));
    outQ.assign ((size_t) channels, std::vector<float> ((size_t) hop, 0.0f));
    tK.assign ((size_t) N, {}); fK.assign ((size_t) N, {}); tB.assign ((size_t) N, {}); fB.assign ((size_t) N, {});
    fBc.assign ((size_t) channels, std::vector<std::complex<float>> ((size_t) N));
    pos = 0; writeIndex = 0;
}

void SpectralDucker::reset()
{
    std::fill (kickIn.begin(), kickIn.end(), 0.0f);
    std::fill (gains.begin(), gains.end(), 1.0f);
    for (auto& v : bassIn) std::fill (v.begin(), v.end(), 0.0f);
    for (auto& v : outAcc) std::fill (v.begin(), v.end(), 0.0f);
    for (auto& v : outQ) std::fill (v.begin(), v.end(), 0.0f);
    pos = 0; writeIndex = 0;
}

void SpectralDucker::process (float* bass, int channels, float kick, float amount, float releaseCoef) noexcept
{
    // ring index: total samples written mod N is tracked through pos + frame shifting
    const int w = writeIndex;
    for (int c = 0; c < channels; ++c)
    {
        const float y = outQ[(size_t) c][(size_t) pos];
        bassIn[(size_t) c][(size_t) w] = bass[c];
        bass[c] = y;
    }
    kickIn[(size_t) w] = kick;
    writeIndex = (w + 1) % N;
    if (++pos == hop) { pos = 0; runFrame (channels, amount, releaseCoef); }
}

void SpectralDucker::runFrame (int channels, float amount, float releaseCoef) noexcept
{
    const int w = writeIndex; // oldest sample
    for (int i = 0; i < N; ++i) tK[(size_t) i] = kickIn[(size_t) ((w + i) % N)] * win[(size_t) i];
    fft->perform (tK.data(), fK.data(), false);
    for (int c = 0; c < channels; ++c)
    {
        for (int i = 0; i < N; ++i) tB[(size_t) i] = bassIn[(size_t) c][(size_t) ((w + i) % N)] * win[(size_t) i];
        fft->perform (tB.data(), fBc[(size_t) c].data(), false);
    }
    const int half = N / 2;
    for (int k = 0; k <= half; ++k)
    {
        const float K = std::abs (fK[(size_t) k]);
        float B = 0;
        for (int c = 0; c < channels; ++c) B += std::abs (fBc[(size_t) c][(size_t) k]);
        B /= (float) std::max (1, channels);
        const float r = K / (B + 1.0e-9f);
        const float s = r * r / (1.0f + r * r);           // 0 = no kick here, 1 = kick dominates the bin
        const float raw = 1.0f - amount * s;
        float& g = gains[(size_t) k];
        g = raw < g ? raw : raw + (g - raw) * releaseCoef; // instant duck, smooth release
    }
    for (int c = 0; c < channels; ++c)
    {
        auto& F = fBc[(size_t) c];
        for (int k = 0; k <= half; ++k)
        {
            F[(size_t) k] *= gains[(size_t) k];
            if (k > 0 && k < half) F[(size_t) (N - k)] *= gains[(size_t) k];
        }
        fft->perform (F.data(), tB.data(), true);
        auto& acc = outAcc[(size_t) c];
        for (int i = 0; i < N; ++i) acc[(size_t) i] += tB[(size_t) i].real() * win[(size_t) i];
        auto& q = outQ[(size_t) c];
        for (int i = 0; i < hop; ++i) q[(size_t) i] = acc[(size_t) i] * 0.5f; // sqrt-Hann^2 at 75% overlap sums to 2
        std::move (acc.begin() + hop, acc.end(), acc.begin());
        std::fill (acc.end() - hop, acc.end(), 0.0f);
    }
}

//==============================================================================
void Engine::prepare (double sampleRate, int /*maxBlock*/, LatencyMode mode)
{
    fs = sampleRate; latMode = mode;
    lat = (int) std::lround (latencyMs (mode) * fs / 1000.0);
    maxDel = 0.010 * fs;
    maxAdv = lat > 0 ? 0.010 * fs : 0.0;
    const int budget = lat - (int) maxAdv - 2;

    if (lat > 0)
    {
        convB = mode == LatencyMode::Normal ? 512 : 256;
        firTaps = 8191;
        while (firTaps > 63 && (firTaps - 1) / 2 + convB > budget) firTaps = (firTaps + 1) / 2 - 1;
        firLat = (firTaps - 1) / 2 + convB;
        int N = 4096;
        while (N > 256 && (N > budget || N > fs * 0.05)) N /= 2;
        stft.prepare (N, kMaxCh);
        const int fade = (int) (0.010 * fs); // PER HIT crossfade must finish before the kick
        phWin = std::max ((int) (0.012 * fs), std::min ((int) (0.02 * fs), lat - fade - (int) maxAdv - firLat));
    }
    else
    {
        convB = 0; firTaps = 0; firLat = 0; phWin = 0;
        stft.prepare (256, kMaxCh);
    }

    for (int c = 0; c < kMaxCh; ++c)
    {
        bassDL[c].prepare (lat + (int) maxDel + 16);
        dryDL[c].prepare (lat + 16);
        for (auto* r : { &rotC[c], &rotM[c], &rotS[c] }) r->prepare (fs);
        multiHP120[c].set (fs, 120); multiHP1k[c].set (fs, 1000); subHP[c].set (fs, 100); subHP2[c].set (fs, 100);
        classicHP[c].set (fs, 140); lastXover = 140;
        tone[c].setLowShelf (fs, 80, 0);
        if (firTaps > 0)
        {
            fir120[c].prepare (designLowpassFIR (fs, 120, firTaps), convB);
            fir1k[c].prepare (designLowpassFIR (fs, 1000, firTaps), convB);
        }
    }
    kickDL.prepare (lat + 16);
    gainDL.prepare (lat + 16);
    kickTrigLP.set (fs, 300);
    scopeKickLP.set (fs, 200); scopeBassLP.set (fs, 200); scopeOutLP.set (fs, 200);
    phKickLP.set (fs, 200); phBassLP.set (fs, 200);
    kickEnv.set (fs, 0.3, 40);

    int ring = 1; while (ring < (int) (0.25 * fs)) ring <<= 1;
    phKick.assign ((size_t) ring, 0.0f); phBass.assign ((size_t) ring, 0.0f); phMask = ring - 1;

    chunkLen = (int) (0.5 * fs);
    for (auto& ch : chunks) { ch.kick.assign ((size_t) chunkLen, 0.0f); ch.bass.assign ((size_t) chunkLen, 0.0f); }
    chunkFifo.reset(); chunkSlot = -1; chunkPos = 0;

    capDecim = std::max (1, (int) std::ceil (0.5 * fs / ScopeFrame::kPoints));
    curve = Curve::preset (BassType::Rolling);
    reset();
}

void Engine::reset()
{
    for (int c = 0; c < kMaxCh; ++c)
    {
        bassDL[c].reset(); dryDL[c].reset();
        rotC[c].reset(); rotM[c].reset(); rotS[c].reset();
        classicHP[c].reset(); multiHP120[c].reset(); multiHP1k[c].reset(); subHP[c].reset(); subHP2[c].reset(); tone[c].reset();
        if (firTaps > 0) { fir120[c].reset(); fir1k[c].reset(); }
    }
    stft.reset(); kickDL.reset(); gainDL.reset();
    envActive = false; gainSm = 1; kickPeak = 0; prevEnv = 0; kickEnv.y = 0;
    for (auto& p : pendEval) p.evalAt = -1;
    for (auto& p : pendApply) p.at = -1;
    for (auto& s : captureStarts) s = -1;
    capStart = -1; lastBeatIndex = -1; capFree = false;
    lastKickCap = lastFreeCap = -((int64_t) 1 << 40);
    mrKK = mrBB = mrKB = 0; mrN = 0; scSameAsMain = 0;
    smDelay = 0; smLevel = 1; smMix = 1;
}

void Engine::setCurve (const Curve& c)
{
    const juce::SpinLock::ScopedLockType l (curveLock);
    pendingCurve = c;
    curveDirty = true;
}

bool Engine::readScope (ScopeFrame& out) const
{
    const auto s1 = scopeSeq.load (std::memory_order_acquire);
    if (s1 & 1u) return false;
    out = scope;
    std::atomic_thread_fence (std::memory_order_acquire);
    return s1 == scopeSeq.load (std::memory_order_relaxed) && s1 != 0;
}

void Engine::pushChunkSample (float k, float b)
{
    if (chunkSlot < 0)
    {
        int s1, n1, s2, n2;
        chunkFifo.prepareToWrite (1, s1, n1, s2, n2);
        if (n1 < 1) return; // consumer is behind: drop
        chunkSlot = s1; chunkPos = 0;
    }
    chunks[(size_t) chunkSlot].kick[(size_t) chunkPos] = k;
    chunks[(size_t) chunkSlot].bass[(size_t) chunkPos] = b;
    if (++chunkPos == chunkLen) { chunkFifo.finishedWrite (1); chunkSlot = -1; }
}

void Engine::onKickHit (int64_t tIn, double hostPpq, bool hasPpq)
{
    hits.fetch_add (1);
    hitTimes[(size_t) (hitTimeCount++ % (int) hitTimes.size())] = tIn;
    const int nT = std::min (hitTimeCount, (int) hitTimes.size());
    if (nT >= 4)
    {
        std::array<int64_t, 9> s = hitTimes;
        std::sort (s.begin(), s.begin() + nT);
        std::vector<double> d;
        for (int i = 1; i < nT; ++i) d.push_back ((double) (s[(size_t) i] - s[(size_t) i - 1]));
        std::nth_element (d.begin(), d.begin() + (long) d.size() / 2, d.end());
        double b = 60.0 * fs / d[d.size() / 2];
        if (b > 0) { while (b < 80) b *= 2; while (b > 180) b /= 2; bpm.store ((float) b); }
    }
    const int beat = hasPpq ? ((int) std::floor (hostPpq + 0.5)) & 3 : (beatsOfHits++ & 3);
    for (size_t i = 0; i < captureStarts.size(); ++i)
        if (captureStarts[i] < 0) { captureStarts[i] = tIn + lat; captureBeat[i] = beat; break; }
}

float Engine::evaluatePerHit (int64_t tOn, float delaySamples, const EngineParams& p)
{
    const int warm = (int) (0.01 * fs);
    const int d = (int) std::lround (delaySamples);
    auto corrFor = [&] (float lag)
    {
        PhaseRotator r; r.prepare (fs); r.set (fs, p.bandHz, lag); r.snap();
        double kb = 0, kk = 0, bb = 0;
        for (int i = -warm; i < phWin; ++i)
        {
            const int64_t t = tOn + i;
            float b = phBass[(size_t) ((t - d) & phMask)];
            if (p.invert) b = -b;
            const float y = r.process (b);
            if (i >= 0)
            {
                const float k = phKick[(size_t) (t & phMask)];
                kb += k * y; kk += k * k; bb += y * y;
            }
        }
        return (kk > 0 && bb > 0) ? kb / std::sqrt (kk * bb) : -2.0;
    };
    float best = 0; double bc = -3;
    for (int L = 0; L < 360; L += 10) { const double c = corrFor ((float) L); if (c > bc) { bc = c; best = (float) L; } }
    const float coarse = best;
    for (int L = -8; L <= 8; L += 2) { const double c = corrFor (coarse + (float) L); if (c > bc) { bc = c; best = coarse + (float) L; } }
    return std::fmod (best + 360.0f, 360.0f);
}

//==============================================================================
void Engine::process (float* const* bass, int numCh, const float* const* kick, int kickCh, int n,
                      const EngineParams& p, const TransportInfo& tr, const int* midiOnsets, int numMidi)
{
    numCh = std::min (numCh, (int) kMaxCh);
    if (curveDirty.load())
    {
        const juce::SpinLock::ScopedTryLockType tl (curveLock);
        if (tl.isLocked()) { curve = pendingCurve; curveDirty = false; }
    }

    // ---- block-rate settings
    bool scPresent = false;
    if (kick != nullptr && kickCh > 0)
        for (int c = 0; c < kickCh && ! scPresent; ++c)
            for (int i = 0; i < n; ++i) if (std::abs (kick[c][i]) > 1.0e-6f) { scPresent = true; break; }
    if (scPresent) sidechainPresent = true;

    if (p.crossoverHz != lastXover) { for (int c = 0; c < kMaxCh; ++c) classicHP[c].set (fs, p.crossoverHz); lastXover = p.crossoverHz; }
    if (p.bandHz != lastMetBand)
    {   // phase metrics use the same band as the AUTO ALIGN analysis
        const double f = std::clamp ((double) p.bandHz * 2.0, 90.0, 200.0);
        metKickLP.set (fs, f); metBassLP.set (fs, f); lastMetBand = p.bandHz;
    }
    if (p.toneDb != lastTone) { for (int c = 0; c < kMaxCh; ++c) tone[c].setLowShelf (fs, 80, p.toneDb); lastTone = p.toneDb; }
    double tempo = tr.bpm > 0 ? tr.bpm : (bpm.load() > 0 ? bpm.load() : 120.0);
    const double lenSamples = std::max (1.0, p.lengthBeats * 60.0 / tempo * fs);
    const int capLenNow = (int) std::min (0.5 * fs, 0.97 * 60.0 / tempo * fs);

    const bool spectralOk = lat > 0;
    const bool firOk = lat > 0 && p.linearPhase && firTaps > 0;
    float wT[3] = { 0, 0, 0 };
    const int m = (int) p.mode == 2 && ! spectralOk ? 1 : (int) p.mode;
    wT[m] = 1;
    const float wC = (float) std::exp (-1.0 / (0.02 * fs));
    const float dC = (float) std::exp (-1.0 / (0.03 * fs));
    const float targetDelay = (float) std::clamp ((double) p.delayMs * fs / 1000.0, -maxAdv, maxDel);
    const float targetLevel = juce::Decibels::decibelsToGain (p.bassLevelDb);
    const float amt = (! p.duck || p.bassType == BassType::Eight08) ? 0.0f : p.amount;
    const float attC = (float) std::exp (-1.0 / (std::max (0.1f, p.attackMs) * 0.001 * fs));
    const float relC = (float) std::exp (-1.0 / (0.001 * fs));
    const float specRel = (float) std::exp (-(double) stft.getLatency() / 4.0 / (0.06 * fs));
    const int la = (int) std::min ((double) lat, p.lookaheadMs * 0.001 * fs);
    const int N = stft.getLatency();
    const float pol = p.invert ? -1.0f : 1.0f;
    const double ppqPerSample = tr.bpm / 60.0 / fs;
    const float peakDecay = (float) std::exp (-1.0 / (3.0 * fs));

    if (! p.perHit || lat == 0) perHitHave = false;
    if (! perHitHave)
        for (int c = 0; c < numCh; ++c) { rotC[c].set (fs, p.bandHz, p.phaseDeg); rotM[c].set (fs, p.bandHz, p.phaseDeg); rotS[c].set (fs, p.bandHz, p.phaseDeg); }

    int midiIdx = 0;
    for (int i = 0; i < n; ++i)
    {
        const int64_t t = sampleCounter;
        float kickM = 0;
        if (kick != nullptr && kickCh > 0)
        {
            for (int c = 0; c < kickCh; ++c) kickM += kick[c][i];
            kickM /= (float) kickCh;
        }
        float bassM = 0;
        for (int c = 0; c < numCh; ++c) bassM += bass[c][i];
        bassM /= (float) std::max (1, numCh);

        // ---- misrouting check: is the sidechain just a copy of the main input?
        mrKK += (double) kickM * kickM; mrBB += (double) bassM * bassM; mrKB += (double) kickM * bassM;
        if (++mrN >= (int) (0.25 * fs))
        {
            const double floor = 1.0e-6 * mrN;     // ~ -60 dBFS RMS
            if (mrKK > floor && mrBB > floor)
            {
                const double cMr = std::abs (mrKB) / std::sqrt (mrKK * mrBB);
                scSameAsMain.store ((float) (0.5 * scSameAsMain.load() + 0.5 * cMr));
            }
            else scSameAsMain.store (0.5f * scSameAsMain.load());
            mrKK = mrBB = mrKB = 0; mrN = 0;
        }

        // ---- kick onset detection (input time)
        const float env = kickEnv.process (kickTrigLP.process (kickM));
        kickPeak = std::max (env, kickPeak * peakDecay);
        const float thr = 0.3f * kickPeak;
        const bool hit = env > 1.0e-3f && env >= thr && prevEnv < thr && t - lastHit > (int64_t) (0.08 * fs);
        prevEnv = env;
        const double ppqNow = tr.ppq + i * ppqPerSample;
        if (hit)
        {
            lastHit = t;
            onKickHit (t, ppqNow, tr.hasPpq && tr.playing);
            if (p.perHit && lat > 0)
                for (auto& pe : pendEval) if (pe.evalAt < 0) { pe.evalAt = t + phWin + (int64_t) maxAdv; pe.tOn = t; break; }
        }

        // ---- per-hit phase rings + evaluation
        phKick[(size_t) (t & phMask)] = phKickLP.process (kickM);
        phBass[(size_t) (t & phMask)] = phBassLP.process (bassM);
        for (auto& pe : pendEval)
            if (pe.evalAt >= 0 && pe.evalAt <= t)
            {
                const float lag = evaluatePerHit (pe.tOn, smDelay, p);
                perHitLag.store (lag > 180 ? lag - 360 : lag);
                for (auto& pa : pendApply) if (pa.at < 0) { pa.at = pe.tOn + lat - (int64_t) (0.010 * fs); pa.lag = lag; break; }
                pe.evalAt = -1;
            }
        for (auto& pa : pendApply)
        {
            if (pa.at < 0) continue;
            if (t >= pa.at - N) for (int c = 0; c < numCh; ++c) rotS[c].set (fs, p.bandHz, pa.lag);
            if (t >= pa.at - firLat) for (int c = 0; c < numCh; ++c) rotM[c].set (fs, p.bandHz, pa.lag);
            if (t >= pa.at)
            {
                for (int c = 0; c < numCh; ++c) rotC[c].set (fs, p.bandHz, pa.lag);
                perHitCurrent = pa.lag; perHitHave = true; pa.at = -1;
            }
        }

        // ---- sidechain trigger + curve (input time)
        bool trig = false;
        if (p.trigger == Trigger::Kick) trig = hit;
        else if (p.trigger == Trigger::Midi)
        {
            while (midiIdx < numMidi && midiOnsets[midiIdx] < i) ++midiIdx;
            if (midiIdx < numMidi && midiOnsets[midiIdx] == i) { trig = true; ++midiIdx; }
        }
        else if (tr.playing && tr.hasPpq)
        {
            const double bi = std::floor (ppqNow + 1.0e-9);
            if (lastBeatIndex < 0) { if (ppqNow - bi < ppqPerSample * 1.5) trig = true; }
            else if (bi > lastBeatIndex) trig = true;
            lastBeatIndex = bi;
        }
        else lastBeatIndex = -1;
        if (trig) { envActive = true; envPos = 0; }
        float g = 1.0f;
        if (envActive)
        {
            g = curve.eval ((float) (envPos / lenSamples), p.tension);
            envPos += 1;
            if (envPos >= lenSamples) envActive = false;
        }
        gainDL.push (g);
        const float gRaw = gainDL.readInt (lat - la);
        gainSm = gRaw < gainSm ? gRaw + (gainSm - gRaw) * attC : gRaw + (gainSm - gRaw) * relC;
        const float duck = 1.0f - amt * (1.0f - gainSm);
        const float dL = 1.0f - amt * p.bandAmt[0] * (1.0f - gainSm);
        const float dM = 1.0f - amt * p.bandAmt[1] * (1.0f - gainSm);
        const float dH = 1.0f - amt * p.bandAmt[2] * (1.0f - gainSm);

        // ---- smoothed controls
        for (int k = 0; k < 3; ++k) modeW[k] = wT[k] + (modeW[k] - wT[k]) * wC;
        smDelay = targetDelay + (smDelay - targetDelay) * dC;
        smLevel = targetLevel + (smLevel - targetLevel) * wC;
        smMix = p.mix + (smMix - p.mix) * wC;

        kickDL.push (kickM);
        const float kS = lat >= N ? kickDL.readInt (lat - N) : kickM;

        // ---- bass paths
        float yC[kMaxCh], yM[kMaxCh], yS[kMaxCh], xcA[kMaxCh];
        for (int c = 0; c < numCh; ++c)
        {
            const float x = bass[c][i];
            bassDL[c].push (x); dryDL[c].push (x);
            const float xc = rotC[c].process (bassDL[c].read ((float) lat + smDelay) * pol);
            xcA[c] = xc;
            const float hi = classicHP[c].process (xc);
            yC[c] = hi + (xc - hi) * duck;

            if (firOk)
            {
                const float xm = rotM[c].process (bassDL[c].read ((float) (lat - firLat) + smDelay) * pol);
                const float l = fir120[c].process (xm), lm = fir1k[c].process (xm);
                yM[c] = l * dL + (lm - l) * dM + (xc - lm) * dH;
            }
            else
            {
                const float l = xc - multiHP120[c].process (xc), lm = xc - multiHP1k[c].process (xc);
                yM[c] = l * dL + (lm - l) * dM + (xc - lm) * dH;
            }
            yS[c] = spectralOk ? rotS[c].process (bassDL[c].read ((float) (lat - N) + smDelay) * pol) : yM[c];
        }
        if (spectralOk) stft.process (yS, numCh, kS, amt, specRel);

        float y[kMaxCh];
        for (int c = 0; c < numCh; ++c) y[c] = modeW[0] * yC[c] + modeW[1] * yM[c] + modeW[2] * yS[c];

        // ---- SUB MONO (fold < 100 Hz to mono)
        if (numCh == 2)
        {
            const float l0 = y[0] - subHP2[0].process (subHP[0].process (y[0]));
            const float l1 = y[1] - subHP2[1].process (subHP[1].process (y[1]));
            if (p.subMono) { const float mid = 0.5f * (l0 + l1); y[0] += mid - l0; y[1] += mid - l1; }
        }
        float outM = 0, xcM = 0;
        for (int c = 0; c < numCh; ++c)
        {
            float v = tone[c].process (y[c]) * smLevel;
            const float dry = dryDL[c].readInt (lat);
            v = dry + (v - dry) * smMix;
            bass[c][i] = v;
            outM += v; xcM += xcA[c];
        }
        outM /= (float) std::max (1, numCh); xcM /= (float) std::max (1, numCh);

        // ---- scope capture + metrics (output time)
        const float kAl = kickDL.readInt (lat);
        const float kLP = scopeKickLP.process (kAl), bLP = scopeBassLP.process (xcM), oLP = scopeOutLP.process (outM);
        const float kM = metKickLP.process (kAl), bM = metBassLP.process (outM); // what is heard together
        if (capStart < 0)
        {
            for (size_t s = 0; s < captureStarts.size(); ++s)
                if (captureStarts[s] >= 0 && captureStarts[s] <= t)
                {
                    if (t - captureStarts[s] <= 2) { capStart = t; capFree = false; lastKickCap = t; capPos = 0; capBeat = captureBeat[s]; capLen = capLenNow; mK = mB = mKB = rK = rB = 0; eOut = eKick = 0; fK = fB = fKB = 0; den = denSum = numSum = mW = 0; }
                    captureStarts[s] = -1;
                }
            // no kick for 1 s: keep the graph alive with a bass-only capture (no metrics)
            if (capStart < 0 && t - lastKickCap > (int64_t) fs && t - lastFreeCap > (int64_t) capLenNow + (int64_t) (0.1 * fs))
            {
                capStart = t; capFree = true; lastFreeCap = t; capPos = 0; capLen = capLenNow;
            }
        }
        if (capStart >= 0)
        {
            const int idx = capPos / capDecim;
            if (capPos % capDecim == 0 && idx < ScopeFrame::kPoints)
            {
                capFrame.kick[(size_t) idx] = p.lowView ? kLP : kAl;
                capFrame.bassAligned[(size_t) idx] = p.lowView ? bLP : xcM;
                capFrame.bassOut[(size_t) idx] = p.lowView ? oLP : outM;
                capFrame.gain[(size_t) idx] = duck;
            }
            if (capPos < (int) (0.3 * fs))
            {
                mK += kM * kM; mB += bM * bM; mKB += kM * bM;
                fK += kM * kM; fB += bM * bM; fKB += kM * bM;
                if ((capPos + 1) % (int) (0.01 * fs) == 0) // per-10 ms-frame normalisation
                {
                    mW += fKB; den += std::sqrt (fK * fB); // frames where both are loud count most
                    numSum += fK + fB + 2 * fKB; denSum += std::pow (std::sqrt (fK) + std::sqrt (fB), 2.0);
                    fK = fB = fKB = 0;
                }
            }
            if (capPos < (int) (0.03 * fs)) { rK += kLP * kLP; rB += oLP * oLP; }
            eOut += oLP * oLP; eKick += kLP * kLP;
            if (++capPos >= capLen)
            {
                capFrame.len = std::min (ScopeFrame::kPoints, capLen / capDecim);
                capFrame.freeRun = capFree;
                if (! capFree && mK > 1e-9 && mB > 1e-9 && den > 0)
                {
                    const double corr = mW / den;
                    const double tog = 10 * std::log10 (std::max (1e-9, mK + mB + 2 * mKB) / (mK + mB));
                    const double sum = std::clamp (numSum / std::max (1e-12, denSum), 0.0, 1.0);
                    auto upd = [] (std::atomic<float>& a, double v) { a.store ((float) (0.6 * a.load() + 0.4 * v)); };
                    upd (phaseMatch, std::max (0.0, corr) * 100.0);
                    upd (togetherDb, tog);
                    upd (sumPct, sum * 100.0);
                    upd (clash[capBeat], (1.0 - sum) * 100.0);
                }
                if (! capFree && rK > 1e-9)
                {
                    const double room = 10 * std::log10 (rK / std::max (1e-12, rB));
                    kickRoomDb.store ((float) (0.6 * kickRoomDb.load() + 0.4 * std::clamp (room, -30.0, 40.0)));
                }
                if (! capFree && eKick > 1e-9 && eOut > 1e-12)
                    balanceDb.store ((float) (0.6 * balanceDb.load() + 0.4 * 10 * std::log10 (eOut / eKick)));
                scopeSeq.fetch_add (1, std::memory_order_acq_rel);
                scope = capFrame;
                scopeSeq.fetch_add (1, std::memory_order_release);
                capStart = -1;
            }
        }

        if (streaming.load (std::memory_order_relaxed)) pushChunkSample (kickM, bassM);
        ++sampleCounter;
    }
}

} // namespace lowlock
